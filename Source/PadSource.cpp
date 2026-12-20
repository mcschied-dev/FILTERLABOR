#include "PadSource.h"

#include "DroneEngine.h"
#include "SincResampler.h"
#include "SpectralPad.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <sys/stat.h>

namespace
{
// Every parameter that changes the loop (and morphOn, which decides when the decoded source may be freed).
constexpr const char* listened[] = { "morphOn", "morphTonal", "morphStretch", "morphWidth", "droneRoot", "droneOct",
                                     "droneMood", "droneLift", "droneFugue", "droneFugueMode" };

constexpr double stableMs = 400.0;      // a wanted loop must stay the same this long before it is rendered
constexpr int wakeMs = 150;             // while a request waits to be stable or the source waits to be freed
constexpr int idleMs = 1000;            // nothing to do, a file is set: see run() for why this is not wait (-1)
constexpr double lookEveryMs = 50.0;    // the render compares the wanted loop at most this often
constexpr double freeAfterMs = 3500.0;  // switched off this long (fade 3 s plus hold 0.5 s): the source is freed
constexpr double maxRate = 384000.0;
constexpr int maxChannels = 8;
constexpr int chunkFrames = 65536;
constexpr juce::int64 maxFileBytes = (juce::int64) 2 * 1024 * 1024 * 1024;

double nowMs()                              { return juce::Time::getMillisecondCounterHiRes(); }
int whole (const std::atomic<float>* p)     { return juce::roundToInt (p->load (std::memory_order_relaxed)); }

/** 4th order Butterworth high pass at 60 Hz (two biquads, Q = 1 / (2 cos (pi / 8)) and 1 / (2 cos (3 pi / 8))),
    offline in double precision. The bass belongs to the drone, the Found Sounds mixer has the same corner. */
void highPass60 (std::vector<float>& x, double rate)
{
    constexpr double pi = 3.14159265358979323846;
    const double w0 = 2.0 * pi * 60.0 / rate;
    const double c = std::cos (w0), s = std::sin (w0);
    for (double q : { 1.0 / (2.0 * std::cos (pi / 8.0)), 1.0 / (2.0 * std::cos (3.0 * pi / 8.0)) })
    {
        const double alpha = s / (2.0 * q);
        const double a0 = 1.0 + alpha;
        const double b0 = 0.5 * (1.0 + c) / a0, b1 = -(1.0 + c) / a0, b2 = b0;
        const double a1 = -2.0 * c / a0, a2 = (1.0 - alpha) / a0;
        double z1 = 0.0, z2 = 0.0;
        for (float& v : x)
        {
            const double in = (double) v;
            const double out = b0 * in + z1;
            z1 = b1 * in - a1 * out + z2;
            z2 = b2 * in - a2 * out;
            v = (float) out;
        }
    }
}

uint32_t seedOf (const juce::String& path)
{
    const auto h = (uint64_t) juce::File (path).getFileName().hashCode64();
    return (uint32_t) (h ^ (h >> 32));
}
} // namespace

PadSource::PadSource (pad::Player& p, juce::AudioProcessorValueTreeState& state)
    : juce::Thread ("Filterlabor Klangflaeche"),
      player (p),
      apvts (state),
      on (state.getRawParameterValue ("morphOn")),
      tonal (state.getRawParameterValue ("morphTonal")),
      stretch (state.getRawParameterValue ("morphStretch")),
      width (state.getRawParameterValue ("morphWidth")),
      root (state.getRawParameterValue ("droneRoot")),
      octave (state.getRawParameterValue ("droneOct")),
      mood (state.getRawParameterValue ("droneMood")),
      lift (state.getRawParameterValue ("droneLift")),
      fugue (state.getRawParameterValue ("droneFugue")),
      fugueMode (state.getRawParameterValue ("droneFugueMode"))
{
    jassert (on != nullptr && tonal != nullptr && stretch != nullptr && width != nullptr && root != nullptr
             && octave != nullptr && mood != nullptr && lift != nullptr && fugue != nullptr && fugueMode != nullptr);
    formats.registerBasicFormats();
    for (const char* id : listened)
        apvts.addParameterListener (id, this);
}

PadSource::~PadSource()
{
    for (const char* id : listened)
        apvts.removeParameterListener (id, this);
    // Exit first, then the flag: the loop resets the flag at its top and checks for the exit right after.
    signalThreadShouldExit();
    stopNow.store (true);
    stopThread (10000);
    // From here this thread is the only loader: take back the waiting loop and everything given back. A loop the
    // audio thread still plays is deleted by the player itself.
    outstanding -= player.clear();
    collectAll();
}

bool PadSource::acceptable (const juce::File& f) const
{
    if (f == juce::File())
        return false;
    const auto path = f.getFullPathName();
    if (path.startsWith ("//") || path.startsWith ("\\\\"))
        return false;                               // network paths: opening them can hang
    struct stat info {};
    if (::stat (path.toRawUTF8(), &info) != 0 || ! S_ISREG (info.st_mode))
        return false;                               // missing, directory, FIFO, device: opening a FIFO would block
    if (info.st_size <= 0 || (juce::int64) info.st_size > maxFileBytes)
        return false;
    return formats.findFormatForFileExtension (f.getFileExtension()) != nullptr;
}

void PadSource::setFile (const juce::File& f)
{
    const bool given = f != juce::File();
    const bool ok = given && acceptable (f);
    const juce::int64 time = ok ? f.getLastModificationTime().toMilliseconds() : 0;
    const juce::int64 size = ok ? f.getSize() : 0;
    {
        const juce::ScopedLock sl (lock);
        if (f == currentFile && ok && ! refused && time == stampTime && size == stampSize && state() != State::failed)
            return;             // the same unchanged file again (for example from a loaded state): nothing to do
        currentFile = f;
        refused = given && ! ok;
        stampTime = time;
        stampSize = size;
        ++generation;           // the loader writes a state only for this request from now on
        stateNow.store ((int) (! given ? State::empty : refused ? State::failed : State::rendering));
    }
    stopNow.store (true);
    if (ok && ! isThreadRunning())
        startThread (juce::Thread::Priority::low);
    notify();
}

juce::File PadSource::file() const
{
    const juce::ScopedLock sl (lock);
    return currentFile;
}

juce::String PadSource::name() const
{
    const auto f = file();
    return f == juce::File() ? juce::String() : f.getFileNameWithoutExtension();
}

PadSource::State PadSource::state() const noexcept
{
    return (State) stateNow.load();
}

void PadSource::publish (State s, int forGeneration)
{
    const juce::ScopedLock sl (lock);
    if (forGeneration == generation)
        stateNow.store ((int) s);
}

std::vector<double> PadSource::notes() const
{
    const juce::ScopedLock sl (lock);
    return playingNotes;
}

void PadSource::setSampleRate (double rate) noexcept
{
    if (hostRate.exchange (rate) != rate)
    {
        stopNow.store (true);
        notify();
    }
}

void PadSource::setUserFugueLoaded (bool loaded) noexcept
{
    if (userFugue.exchange (loaded) != loaded)
    {
        lookAgain.store (true);
        notify();
    }
}

void PadSource::parameterChanged (const juce::String&, float)
{
    // Any thread, under host automation also the audio thread: there only the atomic flag. Waking the thread takes a
    // mutex (juce::WaitableEvent), so only the message thread does that; the idle loader looks at the flag within
    // idleMs anyway. Whether the change matters is decided on the loader thread, by comparing what is wanted.
    lookAgain.store (true);
    if (juce::MessageManager::existsAndIsCurrentThread())
        notify();
}

std::vector<double> PadSource::chordTones (int rootIndex, int octaveIndex, int moodIndex, int liftSteps,
                                           int fugueChoice, int fugueModeIndex, bool userFugueLoaded)
{
    // As the drone computes its layers: root note 24 + 12 * octave + root, the interval of the layer from the mood,
    // Middle, High and Peak raised by 12 per step of lift. Sub (layer 0) is left out.
    const int base = 24 + 12 * octaveIndex + rootIndex;
    const auto& intervals = DroneEngine::mood (moodIndex);
    const int steps = juce::jlimit (0, 2, liftSteps);
    const bool piece = (bach::fugue (fugueChoice) != nullptr || (fugueChoice == bach::userChoice && userFugueLoaded))
                       && fugueModeIndex != bach::melodyOnly;

    std::vector<int> midi;
    if (piece)
    {
        // The chords of a piece change all the time: only the root of the layer Ground, its fifth and its octave.
        const int ground = base + intervals[1];
        midi = { ground, ground + 7, ground + 12 };
    }
    else
    {
        for (int i = 1; i < DroneEngine::numLayers; ++i)
            midi.push_back (base + intervals[(size_t) i] + (i >= 2 ? 12 * steps : 0));
    }

    std::vector<double> hz;
    for (int m : midi)
    {
        double f = 440.0 * std::pow (2.0, (double) (m - 69) / 12.0);
        while (f < 30.0)
            f *= 2.0;
        if (f <= 4000.0)
            hz.push_back (f);
    }
    std::sort (hz.begin(), hz.end());
    hz.erase (std::unique (hz.begin(), hz.end()), hz.end());
    return hz;
}

PadSource::Wanted PadSource::wanted() const
{
    Wanted w;
    {
        const juce::ScopedLock sl (lock);
        w.path = currentFile.getFullPathName();
        w.generation = generation;
        w.refused = refused;
    }
    w.rate = hostRate.load();
    w.tonal = tonal->load (std::memory_order_relaxed);
    w.stretch = stretch->load (std::memory_order_relaxed);
    w.width = width->load (std::memory_order_relaxed);
    w.notes = chordTones (whole (root), whole (octave), whole (mood), whole (lift), whole (fugue), whole (fugueMode),
                          userFugue.load());
    return w;
}

void PadSource::collectAll()
{
    while (auto* loop = player.collect())
    {
        delete loop;
        --outstanding;
    }
}

void PadSource::freeSource()
{
    std::vector<float>().swap (sourceL);
    std::vector<float>().swap (sourceR);
    sourcePath = {};
    sourceGeneration = -1;
    sourceRate = 0.0;
    sourceFailed = false;
    holdsSource.store (false);
}

void PadSource::forget()
{
    if (playerHolds)
    {
        outstanding -= player.clear();
        playerHolds = false;
    }
    doneValid = false;
    pending = {};
    freeSource();
    const juce::ScopedLock sl (lock);
    playingNotes.clear();
}

bool PadSource::decode (const juce::File& f, double rate)
{
    try
    {
        // Checked again right before opening: the file may have been replaced (a FIFO would block the open).
        if (! acceptable (f))
            return false;
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        if (reader == nullptr)
            return false;

        // The header is not trusted: rate, channels and length are bounded before anything is allocated.
        const double fileRate = reader->sampleRate;
        if (! std::isfinite (fileRate) || fileRate < 8000.0 || fileRate > maxRate)
            return false;
        const int fileChannels = (int) reader->numChannels;
        if (fileChannels < 1 || fileChannels > maxChannels)
            return false;
        if (reader->lengthInSamples <= 0)
            return false;
        juce::int64 length = std::min<juce::int64> (reader->lengthInSamples, (juce::int64) std::ceil (180.0 * fileRate));
        // An uncompressed file cannot hold more frames than its bytes allow (a WAV or AIFF header may claim more, and
        // the reader would fill the rest with zeros). Compressed formats keep the limit of 180 s.
        const auto formatName = reader->getFormatName();
        if ((formatName == "WAV file" || formatName == "AIFF file") && reader->bitsPerSample > 0)
        {
            const juce::int64 bitsPerFrame = (juce::int64) reader->bitsPerSample * fileChannels;
            length = std::min (length, f.getSize() * 8 / bitsPerFrame);
        }
        if (length <= 0)
            return false;

        // Read in pieces: memory grows with what is really read, and a stop request is seen between pieces.
        const int channels = fileChannels >= 2 ? 2 : 1;
        juce::AudioBuffer<float> chunk (channels, chunkFrames);
        std::vector<float> left, right;
        // The length is known and capped: reserve it, so that growing the vectors never holds two copies at once.
        left.reserve ((size_t) length);
        if (channels == 2)
            right.reserve ((size_t) length);
        for (juce::int64 pos = 0; pos < length; pos += chunkFrames)
        {
            if (stopNow.load() || threadShouldExit())
                return false;
            const int n = (int) std::min<juce::int64> (chunkFrames, length - pos);
            if (! reader->read (&chunk, 0, n, pos, true, channels == 2))
                return false;
            left.insert (left.end(), chunk.getReadPointer (0), chunk.getReadPointer (0) + n);
            if (channels == 2)
                right.insert (right.end(), chunk.getReadPointer (1), chunk.getReadPointer (1) + n);
        }
        reader.reset();
        if (channels == 1)
            right = left;                               // a mono file feeds both channels
        for (auto* ch : { &left, &right })
            for (float& v : *ch)
                if (! std::isfinite (v))
                    v = 0.0f;

        if (fileRate != rate)
        {
            left = spectral::resample (left, fileRate, rate, &stopNow);
            if (stopNow.load() || left.empty()) return false;
            right = spectral::resample (right, fileRate, rate, &stopNow);
            if (stopNow.load() || right.empty()) return false;
        }
        highPass60 (left, rate);
        highPass60 (right, rate);
        sourceL = std::move (left);
        sourceR = std::move (right);
        return true;
    }
    catch (...)
    {
        return false;           // for example a file too large for memory: the surface fails, the plugin goes on
    }
}

void PadSource::run()
{
    auto fail = [this] (const Wanted& want)
    {
        if (playerHolds)
        {
            outstanding -= player.clear();
            playerHolds = false;
        }
        done = want;
        doneValid = true;
        doneFailed = true;
        {
            const juce::ScopedLock sl (lock);
            playingNotes.clear();
        }
        publish (State::failed, want.generation);
    };

    for (;;)
    {
        // Reset the flags before the wanted values are read: a change after this point is seen by what follows.
        stopNow.store (false);
        lookAgain.store (false);
        if (threadShouldExit())
            break;

        collectAll();
        const Wanted want = wanted();
        const double now = nowMs();
        if (on->load (std::memory_order_relaxed) > 0.5f) offSince = -1.0;
        else if (offSince < 0.0)                         offSince = now;

        if (want.path.isEmpty())
        {
            forget();
            publish (State::empty, want.generation);
            // Parked until setFile (or the exit), once every loop has come back from the player to be deleted here.
            wait (outstanding > 0 ? wakeMs : -1);
            continue;
        }
        if (want.refused)
        {
            if (! (doneValid && want == done))
                fail (want);
            freeSource();
            wait (outstanding > 0 ? wakeMs : -1);        // nothing will be read until another setFile
            continue;
        }
        if (doneValid && want == done)
        {
            publish (doneFailed ? State::failed : State::ready, want.generation);
            // Switched off for the fade and the hold time: the decoded source goes (it is read again when a render
            // is needed). The loop in the player stays, switching on plays it at once.
            if (offSince >= 0.0 && holdsSource.load())
            {
                if (now - offSince >= freeAfterMs)
                    freeSource();
                else
                {
                    wait (wakeMs);
                    continue;
                }
            }
            // Switched on again after the source was freed: decode it now, so that the next change of a control or
            // of the chord renders without reading the file first. The loop in the player plays meanwhile.
            if (offSince < 0.0 && ! doneFailed && ! holdsSource.load() && want.rate > 0.0)
            {
                const bool ok = decode (juce::File (want.path), want.rate);
                if (! ok)
                {
                    freeSource();
                    if (stopNow.load() || threadShouldExit())
                        continue;
                    fail (want);        // the file went away or changed into something unreadable while off
                    continue;
                }
                sourcePath = want.path;
                sourceGeneration = want.generation;
                sourceRate = want.rate;
                sourceFailed = false;
                holdsSource.store (true);
                decodes.fetch_add (1);
                continue;
            }
            // Nothing to do. Not wait (-1): a watched parameter moved by host automation calls the listener on the
            // audio thread, which must not take the mutex of notify(); the flag is looked at here within idleMs.
            wait (idleMs);
            continue;
        }

        publish (State::rendering, want.generation);
        if (! (want == pending))
        {
            pending = want;
            pendingSince = now;
            wait (wakeMs);
            continue;
        }
        if (now - pendingSince < stableMs || ! (want.rate > 0.0))
        {
            wait (wakeMs);
            continue;
        }

        // Source: decoded once per file and rate, kept for later renders with other controls or chords.
        if (want.path != sourcePath || want.generation != sourceGeneration || want.rate != sourceRate)
        {
            freeSource();
            const bool ok = decode (juce::File (want.path), want.rate);
            if (! ok && (stopNow.load() || threadShouldExit()))
            {
                freeSource();
                continue;           // stopped: start over with what is wanted now
            }
            sourcePath = want.path;
            sourceGeneration = want.generation;
            sourceRate = want.rate;
            sourceFailed = ! ok;
            holdsSource.store (ok);
            if (ok)
                decodes.fetch_add (1);
        }
        if (sourceFailed)
        {
            fail (want);
            continue;
        }

        pad::Settings settings;
        settings.sampleRate = want.rate;
        settings.seconds = loopSeconds;
        settings.stretch = (double) want.stretch;
        settings.tonal = 0.01f * want.tonal;
        settings.widthCents = want.width;
        settings.noteHz = want.notes;
        settings.seed = seedOf (want.path);

        // A watched parameter moved: stop only if what is wanted is really different now (a change that leaves the
        // loop equal, for example the lift while a piece plays in chords, must not start the render again).
        double lastLook = 0.0;
        bool wentStale = false;
        const std::function<bool()> stale = [this, &want, &lastLook, &wentStale]
        {
            if (! lookAgain.load())
                return false;
            const double t = nowMs();
            if (t - lastLook < lookEveryMs)
                return false;
            lastLook = t;
            lookAgain.store (false);
            wentStale = ! (wanted() == want);
            return wentStale;
        };

        starts.fetch_add (1);
        std::unique_ptr<pad::Loop> loop;
        try
        {
            loop = pad::render (sourceL, sourceR, sourceRate, settings, &stopNow, &stale);
        }
        catch (...)
        {
            loop.reset();
        }
        if (threadShouldExit())
            break;
        if (loop == nullptr)
        {
            if (stopNow.load() || wentStale)
            {
                cancels.fetch_add (1);
                continue;           // the file, the rate or the wanted loop changed during the render: start over
            }
            fail (want);            // a silent source or a render that could not run
            continue;
        }

        finishes.fetch_add (1);
        ++outstanding;
        if (auto* back = player.offer (loop.release()))
        {
            delete back;            // an older loop that was still waiting (for example while the surface is off)
            --outstanding;
        }
        playerHolds = true;
        {
            const juce::ScopedLock sl (lock);
            playingNotes = want.notes;
        }
        done = want;
        doneValid = true;
        doneFailed = false;
        publish (State::ready, want.generation);
    }
}
