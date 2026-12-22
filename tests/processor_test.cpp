// Test with the real processor of the plugin, without host and without screen:
// Hanging notes, stolen voices, many MIDI events, protection at the exit, reverb, condition and presets, found sounds
// with their own reverb share, equalizer, own fugue from a MIDI file.
//   cmake --build build --target processor_test && ./build/processor_test_artefacts/Release/processor_test
#include "PluginProcessor.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <sys/stat.h>
#include <thread>
#include <vector>
#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace
{
int failures = 0;

void check (bool ok, const juce::String& text)
{
    std::printf ("%s  %s\n", ok ? "OK    " : "FEHLER", text.toRawUTF8());
    if (! ok)
        ++failures;
}

struct Rig
{
    explicit Rig (int block = 256, double rate = 48000.0) : blockSize (block), sampleRate (rate)
    {
        proc.setRateAndBufferSizeDetails (rate, block);
        proc.prepareToPlay (rate, block);
    }

    void set (const char* id, float v)
    {
        auto* p = proc.apvts.getParameter (id);
        p->setValueNotifyingHost (p->convertTo0to1 (v));
    }

    float get (const char* id) const    { return proc.apvts.getRawParameterValue (id)->load(); }

    /**
        Renders the duration in seconds, the events come to the first block. Notice top, RMS and whether it
        was all finite.
    */
    void render (double seconds, const juce::MidiBuffer& first = {}, int blockOverride = 0)
    {
        const int size = blockOverride > 0 ? blockOverride : blockSize;
        juce::AudioBuffer<float> buffer (2, size);
        const int blocks = juce::jmax (1, (int) std::ceil (seconds * sampleRate / size));
        double sum = 0.0;
        peak = 0.0f;
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvents (first, 0, size, 0);
            buffer.clear();
            proc.processBlock (buffer, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < size; ++i)
                {
                    const float x = buffer.getSample (ch, i);
                    if (! std::isfinite (x))
                        finite = false;
                    peak = juce::jmax (peak, std::abs (x));
                    sum += (double) x * x;
                }
        }
        rms = (float) std::sqrt (sum / (2.0 * blocks * size));
    }

    /**
        Renders further and delivers how long after the first sample was still slightly above the threshold
        (seconds).
    */
    double soundingSeconds (double seconds, const juce::MidiBuffer& first, float threshold)
    {
        juce::AudioBuffer<float> buffer (2, blockSize);
        const int blocks = (int) std::ceil (seconds * sampleRate / blockSize);
        int last = 0;
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvents (first, 0, blockSize, 0);
            buffer.clear();
            proc.processBlock (buffer, midi);
            for (int i = 0; i < blockSize; ++i)
                if (std::abs (buffer.getSample (0, i)) > threshold || std::abs (buffer.getSample (1, i)) > threshold)
                    last = b * blockSize + i;
        }
        return last / sampleRate;
    }

    /**
        Like render, but with short breaks in real time: the background threads (found sounds) need them for
        reloading.
    */
    void renderSlow (double seconds)
    {
        float worst = 0.0f;
        double sum = 0.0;
        int parts = 0;
        for (double done = 0.0; done < seconds; done += 0.25)
        {
            render (0.25);
            worst = juce::jmax (worst, peak);
            sum += (double) rms * rms;
            ++parts;
            juce::Thread::sleep (40);
        }
        peak = worst;
        rms = (float) std::sqrt (sum / juce::jmax (1, parts));
    }

    static juce::MidiBuffer on (std::initializer_list<int> notes)
    {
        juce::MidiBuffer m;
        for (int n : notes)
            m.addEvent (juce::MidiMessage::noteOn (1, n, 0.9f), 0);
        return m;
    }

    static juce::MidiBuffer off (std::initializer_list<int> notes)
    {
        juce::MidiBuffer m;
        for (int n : notes)
            m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        return m;
    }

    FilterlaborProcessor proc;
    int blockSize;
    double sampleRate;
    float peak = 0.0f, rms = 0.0f;
    bool finite = true;
};

/** Runs the message loop of the main thread for a while (JUCE allows runDispatchLoopUntil only with modal loops). */
void dispatchMessages (int milliseconds)
{
   #if JUCE_MAC
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.001 * milliseconds, false);
   #elif JUCE_MODAL_LOOPS_PERMITTED
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
   #else
    juce::Thread::sleep (milliseconds);
   #endif
}

juce::String db (float gain)    { return juce::String (juce::Decibels::gainToDecibels (gain, -200.0f), 1) + " dB"; }

/** Writes a WAV file (16 bit, mono) with a low tone and some noise. */
void writeWav (const juce::File& file, double seconds, double hz, float amplitude, int rate = 44100)
{
    const int n = (int) (seconds * rate);
    juce::MemoryOutputStream out;
    out.write ("RIFF", 4);  out.writeInt (36 + 2 * n);  out.write ("WAVEfmt ", 8);
    out.writeInt (16);      out.writeShort (1);         out.writeShort (1);
    out.writeInt (rate);    out.writeInt (2 * rate);    out.writeShort (2);     out.writeShort (16);
    out.write ("data", 4);  out.writeInt (2 * n);
    juce::Random random (11);
    for (int i = 0; i < n; ++i)
    {
        const double x = amplitude * (0.8 * std::sin (6.283185307179586 * hz * i / rate) + 0.2 * (2.0 * random.nextDouble() - 1.0));
        out.writeShort ((short) juce::roundToInt (32767.0 * x));
    }
    file.getParentDirectory().createDirectory();
    file.replaceWithData (out.getData(), out.getDataSize());
}

/** Plays a rig in blocks and ticks the journey after every 0.2 s of audio, as the timer of the plugin would. */
struct Player
{
    explicit Player (Rig& r) : rig (r) {}

    /** Up to seconds of audio. until is asked after every tick and ends the run early when it says true. */
    void play (double seconds, const std::function<bool()>& until = {})
    {
        const int block = rig.blockSize;
        juce::AudioBuffer<float> buffer (2, block);
        const int blocks = (int) std::ceil (seconds * rig.sampleRate / block);
        const int tickEvery = (int) std::lround (0.2 * rig.sampleRate);
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            buffer.clear();
            rig.proc.processBlock (buffer, midi);
            for (int i = 0; i < block; ++i)
            {
                const float l = buffer.getSample (0, i), r = buffer.getSample (1, i);
                if (! std::isfinite (l) || ! std::isfinite (r)) { finite = false; continue; }
                peak = juce::jmax (peak, std::abs (l), std::abs (r));
                if (started)
                    step = juce::jmax (step, std::abs (l - lastL), std::abs (r - lastR));
                lastL = l; lastR = r; started = true;
                sum += 0.5 * ((double) l * l + (double) r * r);
                ++count;
            }
            sinceTick += block;
            if (sinceTick >= tickEvery)
            {
                sinceTick -= tickEvery;
                rig.proc.evolutionTick();
                if (until && until())
                    return;
            }
        }
    }

    /** Forgets step, peak and level (the run goes on without a gap). */
    void measureFromHere()    { step = 0.0f; peak = 0.0f; sum = 0.0; count = 0; finite = true; }
    float rmsDb() const       { return (float) (10.0 * std::log10 (sum / (double) std::max<long> (1, count) + 1.0e-20)); }

    Rig& rig;
    float step = 0.0f, peak = 0.0f, lastL = 0.0f, lastR = 0.0f;
    bool started = false, finite = true;
    double sum = 0.0;
    long count = 0;
    int sinceTick = 0;
};

std::vector<float> snapshot (FilterlaborProcessor& p)
{
    std::vector<float> values;
    for (auto* q : p.getParameters())
        values.push_back (q->getValue());
    return values;
}

juce::String idOf (FilterlaborProcessor& p, int i)
{
    return static_cast<juce::RangedAudioParameter*> (p.getParameters()[i])->getParameterID();
}

/** Number of parameters that differ by more than tolerance (skip leaves some out), their IDs go to names. */
int differences (FilterlaborProcessor& p, const std::vector<float>& a, const std::vector<float>& b, float tolerance,
                 const std::function<bool (const juce::String&)>& skip = {}, juce::StringArray* names = nullptr)
{
    int n = 0;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
    {
        const auto id = idOf (p, (int) i);
        if (skip && skip (id))
            continue;
        if (std::abs (a[i] - b[i]) > tolerance)
        {
            ++n;
            if (names != nullptr) names->add (id);
        }
    }
    return n;
}

bool neverTravels (const juce::String& id)    { return id == "droneOn" || id == "droneBinaural" || id == "droneBinauralLevel"; }

/** Evolution and mutation in the processor (Source/Evolution.h, Source/Mutation.h). */
void evolutionAndMutation()
{
    std::printf ("\nEvolution und Mutation\n");
    const double startedAt = juce::Time::getMillisecondCounterHiRes();
    const auto runUntilEnd = [] (Player& player) { player.play (70.0, [&player] { return ! player.rig.proc.evolutionRunning(); }); };
    const auto runUntil = [] (Player& player, float progress) { player.play (70.0, [&player, progress] { return player.rig.proc.evolutionProgress() >= progress; }); };

    Rig ref150 (512), ref100 (512);
    ref150.proc.applyDronePreset (150, true);
    ref100.proc.applyDronePreset (100, true);
    const auto target150 = snapshot (ref150.proc), target100 = snapshot (ref100.proc);

    // 1 to 3: journey from preset 1 to preset 150 over one minute, drone on
    {
        Rig a (512);
        a.proc.applyDronePreset (1, true);
        const float droneBefore = a.get ("droneOn");
        Player player (a);
        player.play (4.0);
        player.measureFromHere();
        const auto start = snapshot (a.proc);
        const bool started = a.proc.startEvolution (150, 1.0);
        const bool runningAtStart = a.proc.evolutionRunning();
        const double secondsAtStart = a.proc.evolutionSecondsLeft();

        runUntil (player, 0.30f);
        const float progressThen = a.proc.evolutionProgress();
        const auto atThirty = snapshot (a.proc);
        juce::StringArray filterMoved, spaceMoved, spaceDiffering;
        for (size_t i = 0; i < start.size(); ++i)
        {
            const auto id = idOf (a.proc, (int) i);
            const int group = evolve::groupFor (id.toRawUTF8());
            if (group == evolve::filter && atThirty[i] != start[i])
                filterMoved.add (id);
            if (group == evolve::space && std::abs (start[i] - target150[i]) > 1.0e-6f && ! neverTravels (id))
            {
                spaceDiffering.add (id);
                if (atThirty[i] != start[i])
                    spaceMoved.add (id);
            }
        }
        check (filterMoved.isEmpty() && ! spaceMoved.isEmpty(),
               "Staffelung bei Fortschritt " + juce::String (progressThen, 3) + ": Gruppe Filter unberuehrt (bewegt: "
                   + (filterMoved.isEmpty() ? juce::String ("keiner") : filterMoved.joinIntoString (", ")) + "), Gruppe Raum bewegt "
                   + juce::String (spaceMoved.size()) + " von " + juce::String (spaceDiffering.size()) + " (" + spaceMoved.joinIntoString (", ") + ")");

        runUntilEnd (player);
        juce::StringArray missed;
        const int off = differences (a.proc, snapshot (a.proc), target150, 1.0e-6f, neverTravels, &missed);
        check (started && runningAtStart && std::abs (secondsAtStart - 60.0) < 0.1 && off == 0 && ! a.proc.evolutionRunning()
                   && a.proc.evolutionProgress() == 1.0f && ! a.proc.dronePresetChanged() && a.proc.dronePresetChoice() == 150
                   && a.proc.evolutionTargetName() == FilterlaborProcessor::dronePresetNames()[150],
               "Reise von Preset 1 zu Preset 150 in einer Minute: alle Parameter am Ziel (Abweichungen " + juce::String (off)
                   + (missed.isEmpty() ? juce::String() : " " + missed.joinIntoString (", ")) + "), danach kein Stern, Auswahl "
                   + juce::String (a.proc.dronePresetChoice()) + " \"" + a.proc.dronePresetName() + "\", anfangs " + juce::String (secondsAtStart, 1) + " s");
        check (a.get ("droneOn") == droneBefore && droneBefore == 1.0f, "droneOn bleibt bei laufendem Drone an");
        const bool arrived = a.proc.evolutionCompleted();
        a.proc.applyDronePreset (150, true);
        check (arrived && ! a.proc.evolutionCompleted(), "nach der ganzen Reise gilt das Ziel als erreicht, ein geladenes Preset setzt das zurueck");

        // 3: no clicks, compared with both presets playing alone for 20 s
        auto alone = [] (int preset)
        {
            Rig r (512);
            r.proc.applyDronePreset (preset, true);
            Player p (r);
            p.play (4.0);
            p.measureFromHere();
            p.play (20.0);
            return std::make_pair (p.step, p.finite && p.peak <= 1.0f);
        };
        const auto [step1, ok1] = alone (1);
        const auto [step150, ok150] = alone (150);
        const float limit = 2.0f * juce::jmax (step1, step150);
        check (player.finite && player.peak <= 1.0f && ok1 && ok150 && player.step <= limit,
               "Keine Knackser: groesster Schritt waehrend der Reise " + juce::String (player.step, 5) + ", Preset 1 allein "
                   + juce::String (step1, 5) + ", Preset 150 allein " + juce::String (step150, 5) + " (Grenze " + juce::String (limit, 5)
                   + "), Spitze " + juce::String (player.peak, 3));
    }

    // 4: the user wins, and 8 with the drone off
    {
        Rig b (512);
        b.proc.applyDronePreset (1, false);
        const float droneBefore = b.get ("droneOn");
        Player player (b);
        b.proc.startEvolution (150, 1.0);
        runUntil (player, 0.5f);
        b.set ("cutoff", 1234.0f);
        const float own = b.proc.apvts.getParameter ("cutoff")->getValue();
        runUntilEnd (player);
        juce::StringArray missed;
        const int off = differences (b.proc, snapshot (b.proc), target150, 1.0e-6f,
                                     [] (const juce::String& id) { return neverTravels (id) || id == "cutoff"; }, &missed);
        const float cutoffNow = b.proc.apvts.getParameter ("cutoff")->getValue();
        check (own != target150[(size_t) b.proc.apvts.getParameter ("cutoff")->getParameterIndex()] && std::abs (cutoffNow - own) < 1.0e-6f
                   && off == 0 && b.proc.dronePresetChanged() && ! b.proc.evolutionRunning(),
               "Der Nutzer gewinnt: Cutoff bei halber Reise auf 1234 Hz gestellt bleibt dort (" + juce::String (b.get ("cutoff"), 1)
                   + " Hz), alle anderen am Ziel (Abweichungen " + juce::String (off) + (missed.isEmpty() ? juce::String() : " " + missed.joinIntoString (", "))
                   + "), Stern gesetzt");
        check (b.get ("droneOn") == droneBefore && droneBefore == 0.0f, "droneOn bleibt bei ausgeschaltetem Drone aus");
    }

    // 5: stop at 0.4, nothing moves afterwards
    {
        Rig c (512);
        c.proc.applyDronePreset (1, false);
        Player player (c);
        c.proc.startEvolution (150, 1.0);
        runUntil (player, 0.4f);
        c.proc.stopEvolution();
        const float progress = c.proc.evolutionProgress();
        const auto stopped = snapshot (c.proc);
        juce::AudioBuffer<float> buffer (2, 512);
        for (int i = 0; i < 100; ++i)
        {
            juce::MidiBuffer midi;
            buffer.clear();
            c.proc.processBlock (buffer, midi);
            c.proc.evolutionTick();
        }
        check (! c.proc.evolutionRunning() && differences (c.proc, snapshot (c.proc), stopped, 0.0f) == 0
                   && c.proc.evolutionProgress() == progress && c.proc.dronePresetChoice() == 1,
               "stopEvolution bei " + juce::String (progress, 3) + ": 100 weitere Ticks mit Audio aendern nichts");
    }

    // 6: loading a preset stops the journey, a second start begins from the current values
    {
        Rig d (512);
        d.proc.applyDronePreset (1, false);
        Player player (d);
        d.proc.startEvolution (150, 1.0);
        runUntil (player, 0.3f);
        d.proc.applyDronePreset (2, false);
        const bool stoppedByPreset = ! d.proc.evolutionRunning();
        d.proc.startEvolution (150, 1.0);
        runUntil (player, 0.3f);
        const auto midway = snapshot (d.proc);
        d.proc.startEvolution (100, 1.0);
        const float restartProgress = d.proc.evolutionProgress();
        d.proc.evolutionTick();
        const int jumped = differences (d.proc, snapshot (d.proc), midway, 1.0e-6f);
        runUntilEnd (player);
        juce::StringArray missed;
        const int off = differences (d.proc, snapshot (d.proc), target100, 1.0e-6f, neverTravels, &missed);
        check (stoppedByPreset && restartProgress == 0.0f && jumped == 0 && off == 0 && d.proc.dronePresetChoice() == 100 && ! d.proc.dronePresetChanged(),
               "applyDronePreset beendet die Reise, ein zweiter Start mitten in einer Reise beginnt bei den Werten von jetzt (Spruenge "
                   + juce::String (jumped) + ") und kommt bei Preset 100 an (Abweichungen " + juce::String (off)
                   + (missed.isEmpty() ? juce::String() : " " + missed.joinIntoString (", ")) + ")");
    }

    // 7: journey to an own preset, in the throw away folder of the tests above
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_test_eqpresets");
    folder.deleteRecursively();
    FilterlaborProcessor::setUserDronePresetFolder (folder);
    {
        Rig e (512);
        e.proc.applyDronePreset (60, false);
        e.set ("cutoff", 777.0f);
        e.set ("droneL3", 0.42f);
        const bool saved = e.proc.saveUserDronePreset ("Wandel-Ziel");
        const auto target = snapshot (e.proc);
        e.proc.applyDronePreset (1, false);
        const bool missing = ! e.proc.startEvolutionToUser ("Gibt es nicht", 1.0);
        Player player (e);
        const bool started = e.proc.startEvolutionToUser ("Wandel-Ziel", 1.0);
        runUntilEnd (player);
        juce::StringArray missed;
        const int off = differences (e.proc, snapshot (e.proc), target, 1.0e-6f, neverTravels, &missed);
        check (saved && missing && started && off == 0 && e.proc.userDronePreset() == "Wandel-Ziel" && ! e.proc.dronePresetChanged()
                   && std::abs (e.get ("cutoff") - 777.0f) < 0.1f,
               "Reise zu einem eigenen Preset kommt an (Abweichungen " + juce::String (off)
                   + (missed.isEmpty() ? juce::String() : " " + missed.joinIntoString (", ")) + "), Auswahl \"" + e.proc.userDronePreset()
                   + "\", ein fehlendes eigenes Preset wird abgelehnt");

        // nothing to move: the values are those of preset 150 already, the selection is an own preset
        Rig z (512);
        z.proc.applyDronePreset (150, false);
        const bool savedSame = z.proc.saveUserDronePreset ("Gleich wie 150");
        const auto same = snapshot (z.proc);
        const bool startedEmpty = z.proc.startEvolution (150, 30.0);
        check (savedSame && startedEmpty && ! z.proc.evolutionRunning() && ! z.proc.evolutionCompleted() && z.proc.evolutionProgress() == 1.0f && z.proc.evolutionSecondsLeft() == 0.0
                   && z.proc.dronePresetChoice() == 150 && z.proc.userDronePreset().isEmpty() && ! z.proc.dronePresetChanged()
                   && differences (z.proc, snapshot (z.proc), same, 0.0f) == 0,
               "Reise ohne etwas zu bewegen: startEvolution liefert true, das Ziel ist sofort die Auswahl (\"" + z.proc.dronePresetName()
                   + "\"), es laeuft keine Reise und keine gilt als erreicht, Fortschritt 1");
    }
    folder.deleteRecursively();
    FilterlaborProcessor::setUserDronePresetFolder ({});

    // 8: targets that do not exist, minutes clamped
    {
        Rig f (512);
        f.proc.applyDronePreset (3, false);
        const auto before = snapshot (f.proc);
        const bool refused = ! f.proc.startEvolution (-1, 5.0) && ! f.proc.startEvolution (dronePresets::count + 1, 5.0);
        const bool untouched = ! f.proc.evolutionRunning() && differences (f.proc, snapshot (f.proc), before, 0.0f) == 0;
        f.proc.startEvolution (150, 0.01);
        const double shortest = f.proc.evolutionSecondsLeft();
        f.proc.startEvolution (150, 1000.0);
        const double longest = f.proc.evolutionSecondsLeft();
        f.proc.stopEvolution();
        check (refused && untouched && std::abs (shortest - 60.0) < 0.01 && std::abs (longest - 3600.0) < 0.01,
               "Preset -1 und " + juce::String (dronePresets::count + 1) + " werden abgelehnt und aendern nichts, Minuten begrenzt auf "
                   + juce::String (shortest, 0) + " bis " + juce::String (longest, 0) + " s");
    }

    // the host prepares at another rate in the middle of a journey: the journey keeps its length in seconds
    {
        Rig g (512);
        g.proc.applyDronePreset (1, false);
        Player player (g);
        g.proc.startEvolution (150, 1.0);
        runUntil (player, 0.5f);
        const float progressBefore = g.proc.evolutionProgress();
        const double leftBefore = g.proc.evolutionSecondsLeft();
        g.proc.setRateAndBufferSizeDetails (96000.0, 512);
        g.proc.prepareToPlay (96000.0, 512);
        g.sampleRate = 96000.0;
        const float progressAfter = g.proc.evolutionProgress();
        const double leftAfter = g.proc.evolutionSecondsLeft();
        const long countBefore = player.count;
        runUntilEnd (player);
        const double played = (double) (player.count - countBefore) / 96000.0;
        juce::StringArray missed;
        const int off = differences (g.proc, snapshot (g.proc), target150, 1.0e-6f, neverTravels, &missed);
        check (std::abs (progressAfter - progressBefore) < 1.0e-6f && std::abs (leftAfter - leftBefore) < 1.0e-3 && std::abs (played - leftBefore) < 0.25
                   && off == 0 && ! g.proc.evolutionRunning(),
               "Neue Abtastrate mitten in der Reise (48 auf 96 kHz bei " + juce::String (progressBefore, 3) + "): noch " + juce::String (leftBefore, 2)
                   + " s vorher, " + juce::String (leftAfter, 2) + " s danach, gespielt " + juce::String (played, 2) + " s bis zum Ziel (Abweichungen "
                   + juce::String (off) + ")");
    }
    std::printf ("  (Evolution: %.1f s)\n", 0.001 * (juce::Time::getMillisecondCounterHiRes() - startedAt));

    // 9: round trip parameters, DronePreset, parameters
    {
        juce::String text;
        int moved = 0;
        bool anyApplied = false;
        for (int n : { 1, 31, 100, 189, 200 })
        {
            Rig r (512);
            r.proc.applyDronePreset (n, true);
            const auto before = snapshot (r.proc);
            anyApplied = r.proc.mutateNow (0.0f, 0, 1) || anyApplied;
            juce::StringArray names;
            const int d = differences (r.proc, snapshot (r.proc), before, 1.0e-6f, {}, &names);
            moved += d;
            text << " " << n << ":" << d << (names.isEmpty() ? juce::String() : "(" + names.joinIntoString (",") + ")");
        }
        check (moved == 0 && ! anyApplied, "Mutation mit Menge 0 aendert nichts (Hin und zurueck ueber DronePreset, Abweichungen je Preset" + text + ")");
    }

    // 10: key locked
    {
        Rig m (512);
        m.proc.applyDronePreset (100, true);
        const auto before = snapshot (m.proc);
        const bool applied = m.proc.mutateNow (0.5f, mutate::key, 4711, 6.0, 4.0);
        juce::StringArray names;
        const int changed = differences (m.proc, snapshot (m.proc), before, 1.0e-6f, {}, &names);
        juce::StringArray kept;
        for (auto* id : { "droneRoot", "droneOct", "droneMood", "droneFugue", "droneOn", "droneBinaural", "gain", "foundOn", "foundLevel", "foundResponse" })
            if (names.contains (id))
                kept.add (id);
        check (applied && changed >= 5 && kept.isEmpty(),
               "Mutation 0,5 mit geschuetzter Tonart: " + juce::String (changed) + " Parameter geaendert, geschuetzte bewegt: "
                   + (kept.isEmpty() ? juce::String ("keiner") : kept.joinIntoString (", ")));
    }

    // 11: loudness stays. The whole output as delivered (hall as the preset sets it, EQ off), parent and children
    //     measured the same way in the plugin: 25 s after applying, the last 20 s count. mutateNow with its default
    //     window (20 s after 5 s, as the mutation in the background). The dry level (hall mix 0) is printed only.
    {
        struct Level { float whole, dry, levelDb; };
        auto level = [] (uint32_t seed)
        {
            Rig r (512);
            r.proc.applyDronePreset (60, true);
            r.set ("eqOn", 0.0f);
            if (seed != 0)
                r.proc.mutateNow (0.6f, 0, seed);
            r.set ("eqOn", 0.0f);
            juce::MemoryBlock state;
            r.proc.getStateInformation (state);
            Rig dryTwin (512);
            dryTwin.proc.setStateInformation (state.getData(), (int) state.getSize());
            dryTwin.set ("revMix", 0.0f);
            dryTwin.set ("eqOn", 0.0f);
            auto measure = [] (Rig& rig)
            {
                Player p (rig);
                p.play (5.0);
                p.measureFromHere();
                p.play (20.0);
                return p.rmsDb();
            };
            return Level { measure (r), measure (dryTwin), r.get ("droneLevel") };
        };
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        const Level parent = level (0);
        juce::String wholeText, dryText;
        std::vector<float> distances;
        for (uint32_t seed : { 101u, 202u, 303u, 404u, 505u, 606u, 707u, 808u })
        {
            const Level child = level (seed);
            distances.push_back (std::abs (child.whole - parent.whole));
            wholeText << " " << juce::String (child.whole, 2) << (child.levelDb >= 5.99f ? " (Pegel +6 dB)" : "");
            dryText << " " << juce::String (child.dry, 2);
        }
        auto sorted = distances;
        std::sort (sorted.begin(), sorted.end());
        const float worst = sorted.back();
        const float median = 0.5f * (sorted[sorted.size() / 2 - 1] + sorted[sorted.size() / 2]);
        check (worst <= 3.0f && median <= 1.5f,
               "Lautheit nach Mutation 0,6 von Preset 60, ganzer Ausgang (Hall wie eingestellt, EQ aus, 20 s nach 5 s): Eltern " + juce::String (parent.whole, 2)
                   + " dB, Kinder" + wholeText + " dB, groesster Abstand " + juce::String (worst, 2) + " dB (hoechstens 3), Median " + juce::String (median, 2)
                   + " dB (hoechstens 1,5)");
        std::printf ("  Lautheit trocken (Hall-Mix 0, EQ aus), nur zur Information: Eltern %.2f dB, Kinder%s dB\n", parent.dry, dryText.toRawUTF8());
        std::printf ("  (Lautheit: %.1f s)\n", 0.001 * (juce::Time::getMillisecondCounterHiRes() - t0));
    }

    // 12: undo, and a mutation stops a journey
    {
        Rig u (512);
        u.proc.applyDronePreset (100, true);
        const bool emptyAtFirst = ! u.proc.canUndoMutation();
        const auto before = snapshot (u.proc);
        u.proc.startEvolution (150, 1.0);
        const bool applied = u.proc.mutateNow (0.5f, 0, 11, 6.0, 4.0);
        const bool journeyStopped = ! u.proc.evolutionRunning();
        u.proc.mutateNow (0.5f, 0, 12, 6.0, 4.0);
        u.proc.mutateNow (0.5f, 0, 13, 6.0, 4.0);
        const int changed = differences (u.proc, snapshot (u.proc), before, 1.0e-6f);
        for (int i = 0; i < 3; ++i)
            u.proc.undoMutation();
        const int left = differences (u.proc, snapshot (u.proc), before, 1.0e-6f);
        check (emptyAtFirst && applied && journeyStopped && changed > 0 && left == 0 && ! u.proc.canUndoMutation(),
               "Drei Mutationen (" + juce::String (changed) + " Parameter anders), drei Mal rueckgaengig: alles wie vorher (Abweichungen "
                   + juce::String (left) + "), danach nichts mehr rueckgaengig zu machen, eine Mutation beendet die Reise");

        u.proc.mutateNow (0.3f, 0, 77, 6.0, 4.0);
        const bool filled = u.proc.canUndoMutation();
        juce::MemoryBlock state;
        u.proc.getStateInformation (state);
        u.proc.setStateInformation (state.getData(), (int) state.getSize());
        check (filled && ! u.proc.canUndoMutation(), "ein geladener Zustand leert den Stapel zum Rueckgaengigmachen");
    }

    // 13: hall and EQ that match no preset stay untouched
    {
        Rig h (512);
        h.proc.applyDronePreset (2, true);
        h.set ("revDecay", 13.37f);
        const int hallMatch = h.proc.matchingReverbPreset();
        auto before = snapshot (h.proc);
        h.proc.mutateNow (1.0f, 0, 31, 6.0, 4.0);
        juce::StringArray names;
        differences (h.proc, snapshot (h.proc), before, 0.0f, {}, &names);
        juce::StringArray rev;
        for (const auto& id : names) if (id.startsWith ("rev")) rev.add (id);

        Rig q (512);
        q.proc.applyDronePreset (2, true);
        q.set ("eq2Freq", 777.0f);
        const int eqMatch = q.proc.matchingEqPreset();
        before = snapshot (q.proc);
        q.proc.mutateNow (1.0f, 0, 32, 6.0, 4.0);
        names.clear();
        const int changed = differences (q.proc, snapshot (q.proc), before, 0.0f, {}, &names);
        juce::StringArray eq;
        for (const auto& id : names) if (id.startsWith ("eq")) eq.add (id);
        check (hallMatch == -1 && rev.isEmpty() && eqMatch == -1 && eq.isEmpty() && changed > 0,
               "Hall und EQ ohne passendes Preset bleiben bei Mutation 1,0 unberuehrt (bewegt: "
                   + (rev.isEmpty() && eq.isEmpty() ? juce::String ("keiner") : rev.joinIntoString (", ") + " " + eq.joinIntoString (", ")) + ")");
    }

    // 14: all six locks
    {
        Rig k (512);
        k.proc.applyDronePreset (100, true);
        const auto before = snapshot (k.proc);
        const unsigned all = mutate::key | mutate::layers | mutate::motion | mutate::filter | mutate::space | mutate::colour;
        const bool applied = k.proc.mutateNow (1.0f, all, 99, 6.0, 4.0);
        check (! applied && differences (k.proc, snapshot (k.proc), before, 0.0f) == 0, "Alle sechs Gruppen geschuetzt: Mutation 1,0 aendert nichts");
    }

    // 15: 30 wild mutations in a row with audio
    {
        Rig w (512);
        w.proc.applyDronePreset (1, true);
        Player player (w);
        player.play (2.0);
        player.measureFromHere();
        int applied = 0;
        for (uint32_t i = 0; i < 30; ++i)
        {
            applied += w.proc.mutateNow (1.0f, 0, 1000 + i, 6.0, 4.0) ? 1 : 0;
            player.play (1.0);
        }
        check (player.finite && player.peak <= 1.0f, "30 Mutationen mit Menge 1,0 hintereinander: endlich, Spitze " + juce::String (player.peak, 3));

        // the same 30 for the depth of undo
        int depth = 0;
        while (w.proc.canUndoMutation()) { w.proc.undoMutation(); ++depth; }
        check (applied == 30 && depth == 16, "Rueckgaengig reicht nach " + juce::String (applied) + " Mutationen 16 Schritte zurueck (" + juce::String (depth) + ")");
    }

    // 16: asynchronous mutation, then the processor is destroyed at once. The message loop runs afterwards, so the
    // posted result really reaches its callback and finds the processor gone.
    const auto dispatchWhile = [] (const std::function<bool()>& busy, double timeoutSeconds)
    {
        const double end = juce::Time::getMillisecondCounterHiRes() + 1000.0 * timeoutSeconds;
        do
            dispatchMessages (20);
        while (busy() && juce::Time::getMillisecondCounterHiRes() < end);
        return ! busy();
    };
    {
        auto p = std::make_unique<FilterlaborProcessor>();
        p->applyDronePreset (100, true);
        p->mutate (0.5f, 0);
        const bool busy = p->mutationBusy();
        p->mutate (0.5f, 0);                 // ignored while busy
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        p.reset();
        const double seconds = 0.001 * (juce::Time::getMillisecondCounterHiRes() - t0);
        dispatchMessages (300);
        check (busy && seconds < 1.0, "mutate im Hintergrund, Processor sofort geloescht, danach laeuft die Nachrichtenschleife: kein Absturz, Destruktor nach "
                                          + juce::String (seconds, 3) + " s (hoechstens 1 s: die Mutation bricht ab)");
    }

    // 17: the result of mutate arrives through the message loop, unless the sound was replaced in between
    {
        Rig plain (512);
        plain.proc.applyDronePreset (100, true);
        const auto before = snapshot (plain.proc);
        plain.proc.mutate (0.5f, 0);
        const bool arrived = dispatchWhile ([&plain] { return plain.proc.mutationBusy(); }, 10.0);
        const int changed = differences (plain.proc, snapshot (plain.proc), before, 1.0e-6f);
        check (arrived && changed > 0 && plain.proc.canUndoMutation(),
               "mutate im Hintergrund kommt ueber die Nachrichtenschleife an (" + juce::String (changed) + " Parameter anders, rueckgaengig moeglich)");

        auto interrupted = [&] (const char* what, const std::function<void (Rig&)>& replace, const std::vector<float>& expected)
        {
            Rig r (512);
            r.proc.applyDronePreset (100, true);
            r.proc.mutate (0.5f, 0);
            const bool busy = r.proc.mutationBusy();
            replace (r);
            const bool done = dispatchWhile ([&r] { return r.proc.mutationBusy(); }, 10.0);
            juce::StringArray names;
            const int off = differences (r.proc, snapshot (r.proc), expected, 1.0e-6f, {}, &names);
            check (busy && done && off == 0 && ! r.proc.canUndoMutation(),
                   juce::String ("mutate im Hintergrund, dazwischen ") + what + ": das veraltete Kind wird verworfen (Abweichungen " + juce::String (off)
                       + (names.isEmpty() ? juce::String() : " " + names.joinIntoString (", ")) + "), nichts rueckgaengig zu machen");
        };
        interrupted ("applyDronePreset (150)", [] (Rig& r) { r.proc.applyDronePreset (150, true); }, target150);

        juce::MemoryBlock project;
        ref150.proc.getStateInformation (project);
        interrupted ("ein geladenes Projekt", [&project] (Rig& r) { r.proc.setStateInformation (project.getData(), (int) project.getSize()); }, target150);

        interrupted ("undoMutation", [] (Rig& r) { r.proc.undoMutation(); }, before);      // before: preset 100
    }

    // 18: what the user moves while a mutation is on its way keeps its value, everything else takes the child
    {
        Rig m (512);
        m.proc.applyDronePreset (100, true);
        m.proc.mutate (0.6f, 0);
        const bool busy = m.proc.mutationBusy();
        m.set ("droneMove", 0.123f);
        m.set ("droneL2", 0.321f);
        m.set ("revDecay", 9.87f);
        const auto moved = snapshot (m.proc);
        const bool done = dispatchWhile ([&m] { return m.proc.mutationBusy(); }, 15.0);
        const bool kept = std::abs (m.get ("droneMove") - 0.123f) < 1.0e-4f && std::abs (m.get ("droneL2") - 0.321f) < 1.0e-4f
                          && std::abs (m.get ("revDecay") - 9.87f) < 1.0e-3f;
        const int changed = differences (m.proc, snapshot (m.proc), moved, 1.0e-6f);
        m.proc.undoMutation();
        juce::StringArray names;
        const int afterUndo = differences (m.proc, snapshot (m.proc), moved, 1.0e-6f, {}, &names);
        check (busy && done && kept && changed > 0 && afterUndo == 0,
               "mutate im Hintergrund, dazwischen droneMove, droneL2 und revDecay bewegt: die drei behalten den Wert des Nutzers, "
                   + juce::String (changed) + " andere nehmen den des Kindes, Rueckgaengig fuehrt genau auf den Stand mit den drei zurueck (Abweichungen "
                   + juce::String (afterUndo) + (names.isEmpty() ? juce::String() : " " + names.joinIntoString (", ")) + ")");
    }

    // 19: a journey running when a mutation is asked for stops at once, and its lanes do not jump back on arrival
    {
        Rig j (512);
        j.proc.applyDronePreset (1, true);
        Player player (j);
        j.proc.startEvolution (150, 1.0);
        runUntil (player, 0.6f);
        j.proc.mutate (0.5f, mutate::key);
        const bool stoppedAtOnce = ! j.proc.evolutionRunning();
        const auto atRequest = snapshot (j.proc);
        player.play (1.0);                                   // five ticks while the child renders
        const bool stillBusy = j.proc.mutationBusy();
        const int movedWhileWaiting = differences (j.proc, snapshot (j.proc), atRequest, 0.0f);
        const bool arrived = dispatchWhile ([&j] { return j.proc.mutationBusy(); }, 15.0);
        player.play (1.0);
        juce::StringArray jumped;
        for (auto* id : { "droneRoot", "droneOct", "droneMood", "droneFugue", "droneFugueMode" })
        {
            const int i = j.proc.apvts.getParameter (id)->getParameterIndex();
            if (snapshot (j.proc)[(size_t) i] != atRequest[(size_t) i])
                jumped.add (id);
        }
        check (stoppedAtOnce && stillBusy && movedWhileWaiting == 0 && arrived && jumped.isEmpty() && ! j.proc.evolutionRunning()
                   && j.proc.canUndoMutation(),
               "mutate bei 60 % einer Reise: die Reise endet sofort, waehrend das Kind rechnet bewegt sich nichts (" + juce::String (movedWhileWaiting)
                   + "), Tonart bleibt beim Stand der Anfrage (gesprungen: " + (jumped.isEmpty() ? juce::String ("keiner") : jumped.joinIntoString (", ")) + ")");
    }

    // 20: a preset, an own preset and a journey clear the undo stack
    {
        const auto presets = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_test_undo");
        presets.deleteRecursively();
        FilterlaborProcessor::setUserDronePresetFolder (presets);
        Rig u (512);
        u.proc.applyDronePreset (60, true);
        const bool saved = u.proc.saveUserDronePreset ("Rueckgaengig-Ziel");
        bool cleared[3] = {};
        for (int way = 0; way < 3; ++way)
        {
            u.proc.applyDronePreset (100, true);
            u.proc.mutateNow (0.5f, 0, 300u + (uint32_t) way, 6.0, 4.0);
            const bool filled = u.proc.canUndoMutation();
            if (way == 0)      u.proc.applyDronePreset (150, true);
            else if (way == 1) u.proc.applyUserDronePreset ("Rueckgaengig-Ziel", true);
            else               u.proc.startEvolution (150, 5.0);
            cleared[way] = filled && ! u.proc.canUndoMutation();
        }
        u.proc.stopEvolution();
        check (saved && cleared[0] && cleared[1] && cleared[2],
               "Mutation, dann Preset, eigenes Preset oder Reise: nichts mehr rueckgaengig zu machen (Werks-Preset " + juce::String (cleared[0] ? "ja" : "nein")
                   + ", eigenes " + (cleared[1] ? "ja" : "nein") + ", Reise " + (cleared[2] ? "ja" : "nein") + ")");

        // 21: saving during a journey stops it, the selection names the saved preset and stays so
        Rig s (512);
        s.proc.applyDronePreset (1, true);
        Player player (s);
        s.proc.startEvolution (150, 1.0);
        runUntil (player, 0.3f);
        const bool savedDuring = s.proc.saveUserDronePreset ("Mitten in der Reise");
        const bool stopped = ! s.proc.evolutionRunning();
        player.play (2.0);
        check (savedDuring && stopped && s.proc.userDronePreset() == "Mitten in der Reise" && s.proc.dronePresetChoice() == 0 && ! s.proc.dronePresetChanged(),
               "Speichern waehrend einer Reise beendet sie, die Auswahl nennt das gespeicherte Preset und bleibt nach 2 s Ticks dabei (\""
                   + s.proc.dronePresetName() + "\")");
        presets.deleteRecursively();
        FilterlaborProcessor::setUserDronePresetFolder ({});
    }

    // 22: a project loaded on another thread while a journey runs and the message thread ticks it, 50 times: after
    //     the next tick the journey is stopped and nothing is left to undo, nothing crashed
    {
        Rig t (512);
        t.proc.applyDronePreset (100, true);
        juce::MemoryBlock project;
        ref150.proc.getStateInformation (project);
        t.proc.mutateNow (0.4f, 0, 4242u, 6.0, 4.0);
        const bool undoBefore = t.proc.canUndoMutation();
        std::atomic<bool> loaded { false };
        std::thread loader ([&] { t.proc.setStateInformation (project.getData(), (int) project.getSize()); loaded.store (true); });
        loader.join();
        const bool hiddenAtOnce = undoBefore && ! t.proc.canUndoMutation();
        t.proc.evolutionTick();
        const bool undoGone = ! t.proc.canUndoMutation();

        int good = 0, ticksDuring = 0;
        for (int round = 0; round < 50; ++round)
        {
            t.proc.startEvolution (1, 60.0);                  // the project is preset 150: there is always a way to go
            const bool running = t.proc.evolutionRunning();
            std::atomic<bool> finished { false };
            std::thread other ([&]
            {
                juce::Thread::sleep (1 + round % 4);
                t.proc.setStateInformation (project.getData(), (int) project.getSize());
                finished.store (true);
            });
            while (! finished.load())
            {
                t.proc.evolutionTick();                      // what the timer does on the message thread
                ++ticksDuring;
            }
            other.join();
            dispatchMessages (5);                            // the timer of the journey may fire here as well
            t.proc.evolutionTick();
            if (running && ! t.proc.evolutionRunning() && ! t.proc.canUndoMutation())
                ++good;
        }
        check (loaded.load() && hiddenAtOnce && undoGone && good == 50,
               "Projekt auf einem anderen Thread geladen: Rueckgaengig sofort aus, nach dem naechsten Tick leer; 50 Mal waehrend einer Reise mit "
                   + juce::String (ticksDuring) + " Ticks dazwischen: danach keine Reise und nichts rueckgaengig zu machen (" + juce::String (good) + " von 50), kein Absturz");
    }

    // 23: the weather value of the ambient view comes to rest in the bypass
    {
        Rig b (256);
        b.proc.foundEventNow.store (0.7f);
        const float before = b.proc.foundEventNow.load();
        juce::AudioBuffer<float> buffer (2, 256);
        for (int i = 0; i < 20; ++i)
        {
            juce::MidiBuffer midi;
            buffer.clear();
            b.proc.processBlockBypassed (buffer, midi);
        }
        check (before > 0.0f && b.proc.foundEventNow.load() == 0.0f, "Bypass in Ruhe: das Wetter der Ambient-Ansicht steht auf 0");
    }
    std::printf ("  (Evolution und Mutation zusammen: %.1f s)\n", 0.001 * (juce::Time::getMillisecondCounterHiRes() - startedAt));
}

/** Writes a WAV file (16 bit, stereo) with independent white noise in both channels. */
void writeNoiseWav (const juce::File& file, double seconds, int rate, float amplitude = 0.3f)
{
    const int n = (int) (seconds * rate);
    juce::MemoryOutputStream out;
    out.write ("RIFF", 4);  out.writeInt (36 + 4 * n);  out.write ("WAVEfmt ", 8);
    out.writeInt (16);      out.writeShort (1);         out.writeShort (2);
    out.writeInt (rate);    out.writeInt (4 * rate);    out.writeShort (4);     out.writeShort (16);
    out.write ("data", 4);  out.writeInt (4 * n);
    juce::Random random (23);
    for (int i = 0; i < 2 * n; ++i)
        out.writeShort ((short) juce::roundToInt (32767.0 * amplitude * (2.0 * random.nextDouble() - 1.0)));
    file.getParentDirectory().createDirectory();
    file.replaceWithData (out.getData(), out.getDataSize());
}

/** Writes a 16 bit WAV file with noise whose header may lie: rate, channels and the size of the data are written as
    given, the file holds frames frames. A claimed size of 0 writes the true one. */
void writeCraftedWav (const juce::File& file, int channels, int rate, int frames, juce::uint32 claimedDataBytes = 0)
{
    const auto bytes = (juce::uint32) (2 * channels * frames);
    const auto claimed = claimedDataBytes > 0 ? claimedDataBytes : bytes;
    juce::MemoryOutputStream out;
    out.write ("RIFF", 4);  out.writeInt ((int) (36 + claimed));   out.write ("WAVEfmt ", 8);
    out.writeInt (16);      out.writeShort (1);                     out.writeShort ((short) channels);
    out.writeInt (rate);    out.writeInt (2 * channels * rate);     out.writeShort ((short) (2 * channels));   out.writeShort (16);
    out.write ("data", 4);  out.writeInt ((int) claimed);
    juce::Random random (29);
    for (int i = 0; i < channels * frames; ++i)
        out.writeShort ((short) juce::roundToInt (32767.0 * 0.3 * (2.0 * random.nextDouble() - 1.0)));
    file.getParentDirectory().createDirectory();
    file.replaceWithData (out.getData(), out.getDataSize());
}

/** Records the output of a processor (both channels), optionally with an input signal (sample, channel). */
struct Tape
{
    void record (FilterlaborProcessor& proc, double rate, double seconds, const std::function<float (long, int)>& input = {}, int block = 256)
    {
        juce::AudioBuffer<float> buffer (2, block);
        const int blocks = juce::jmax (1, (int) std::ceil (seconds * rate / block));
        for (int b = 0; b < blocks; ++b)
        {
            const long at = (long) l.size();
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                    buffer.setSample (ch, i, input ? input (at + i, ch) : 0.0f);
            juce::MidiBuffer midi;
            proc.processBlock (buffer, midi);
            for (int i = 0; i < block; ++i)
            {
                const float a = buffer.getSample (0, i), c = buffer.getSample (1, i);
                if (! std::isfinite (a) || ! std::isfinite (c)) finite = false;
                l.push_back (a);
                r.push_back (c);
            }
        }
    }
    /** Like record, with a short pause in real time after every 0.25 s: the loader thread collects the loops the
        player gives back, and the player hands on the next one only in a later block. */
    void recordSlow (FilterlaborProcessor& proc, double rate, double seconds)
    {
        for (double done = 0.0; done < seconds; done += 0.25)
        {
            record (proc, rate, 0.25);
            juce::Thread::sleep (40);
        }
    }
    size_t size() const                             { return l.size(); }
    double rmsDb (size_t from, size_t to) const
    {
        double s = 0.0;
        long n = 0;
        for (size_t i = from; i < to && i < l.size(); ++i) { s += 0.5 * ((double) l[i] * l[i] + (double) r[i] * r[i]); ++n; }
        return 10.0 * std::log10 (s / (double) std::max<long> (1, n) + 1.0e-30);
    }
    float peak (size_t from, size_t to) const
    {
        float p = 0.0f;
        for (size_t i = from; i < to && i < l.size(); ++i) p = std::max ({ p, std::abs (l[i]), std::abs (r[i]) });
        return p;
    }
    float maxStep (size_t from, size_t to) const
    {
        float p = 0.0f;
        for (size_t i = std::max<size_t> (from, 1); i < to && i < l.size(); ++i)
            p = std::max ({ p, std::abs (l[i] - l[i - 1]), std::abs (r[i] - r[i - 1]) });
        return p;
    }
    std::vector<float> l, r;
    bool finite = true;
};

/** Polls every 50 ms until done says true or the time runs out. Returns whether it came true, seconds the time. */
bool waitUntil (const std::function<bool()>& done, double limitSeconds = 30.0, double* seconds = nullptr)
{
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    bool ok = done();
    while (! ok && juce::Time::getMillisecondCounterHiRes() - t0 < 1000.0 * limitSeconds)
    {
        juce::Thread::sleep (50);
        ok = done();
    }
    if (seconds != nullptr) *seconds = 0.001 * (juce::Time::getMillisecondCounterHiRes() - t0);
    return ok;
}

const char* stateName (PadSource::State s)
{
    switch (s)
    {
        case PadSource::State::empty:     return "empty";
        case PadSource::State::rendering: return "rendering";
        case PadSource::State::ready:     return "ready";
        case PadSource::State::failed:    return "failed";
    }
    return "?";
}

/** The chord tones the surface should take, computed here without the code of the plugin: Ground, Middle, High and
    Peak of the mood "Fifth" (0, 7, 12, 19 semitones above the root note 24 + 12 * octave + root). */
std::vector<double> fifthChord (int root, int octave)
{
    std::vector<double> hz;
    for (int interval : { 0, 7, 12, 19 })
        hz.push_back (440.0 * std::pow (2.0, (double) (24 + 12 * octave + root + interval - 69) / 12.0));
    return hz;
}

bool sameNotes (const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::abs (a[i] - b[i]) > 0.01) return false;
    return true;
}

juce::String noteList (const std::vector<double>& notes)
{
    juce::String s;
    for (double n : notes) s << (s.isEmpty() ? "" : " ") << juce::String (n, 2);
    return s;
}

/** Sound surface in the processor (Source/PadSource.h, Source/PadPlayer.h). */
void soundSurface()
{
    std::printf ("\nKlangflaeche\n");
    const double startedAt = juce::Time::getMillisecondCounterHiRes();
    const double rate = 48000.0;
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_test_eqpresets").getChildFile ("Klangflaeche");
    folder.deleteRecursively();
    const auto noise = folder.getChildFile ("Rauschen.wav");
    writeNoiseWav (noise, 20.0, 44100);
    const int aliveBefore = pad::Loop::alive().load();
    auto isState = [] (FilterlaborProcessor& p, PadSource::State s) { return [&p, s] { return p.padSource.state() == s; }; };
    const size_t second = (size_t) rate;

    // 1. a state saved without the five parameters loads them with their defaults (and without a surface)
    {
        Rig a (256);
        juce::MemoryBlock state;
        a.proc.getStateInformation (state);
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        int removed = 0;
        if (xml != nullptr)
            for (const char* id : { "morphOn", "morphLevel", "morphTonal", "morphStretch", "morphWidth" })
                if (auto* child = xml->getChildByAttribute ("id", id))
                {
                    xml->removeChildElement (child, true);
                    ++removed;
                }
        juce::MemoryBlock old;
        if (xml != nullptr)
            juce::AudioProcessor::copyXmlToBinary (*xml, old);
        Rig b (256);
        b.set ("morphOn", 1.0f); b.set ("morphLevel", 7.0f); b.set ("morphTonal", 12.0f); b.set ("morphStretch", 40.0f); b.set ("morphWidth", 80.0f);
        b.proc.setStateInformation (old.getData(), (int) old.getSize());
        check (removed == 5 && a.proc.getParameters().size() == 931 && b.get ("morphOn") == 0.0f && std::abs (b.get ("morphLevel") + 6.0f) < 1.0e-4f
                   && std::abs (b.get ("morphTonal") - 70.0f) < 1.0e-4f && std::abs (b.get ("morphStretch") - 8.0f) < 1.0e-3f
                   && std::abs (b.get ("morphWidth") - 25.0f) < 1.0e-4f && b.proc.padSource.state() == PadSource::State::empty,
               juce::String (a.proc.getParameters().size()) + " Parameter, ein Zustand ohne die fuenf der Klangflaeche laedt sie in der Grundstellung (Aus, -6 dB, 70 %, 8x, 25 ct)");
        auto* stretch = b.proc.apvts.getParameter ("morphStretch");
        auto* tonal = b.proc.apvts.getParameter ("morphTonal");
        check (std::abs (stretch->convertFrom0to1 (0.5f) - 8.0f) < 0.01f && stretch->getText (stretch->getValue(), 16) == "8.0x"
                   && tonal->getText (0.0f, 16) == "recording" && tonal->getText (1.0f, 16) == "chord",
               "Stretch hat 8x in der Mitte (\"" + stretch->getText (stretch->getValue(), 16) + "\"), Tonal zeigt an den Enden \""
                   + tonal->getText (0.0f, 16) + "\" und \"" + tonal->getText (1.0f, 16) + "\"");
    }

    // 2. switched on without a file: bit-equal to a processor with the surface off
    {
        Rig a (256), b (256);
        for (auto* rig : { &a, &b })
            rig->proc.applyDronePreset (24, true);
        a.set ("morphOn", 1.0f);
        Tape ta, tb;
        ta.record (a.proc, rate, 3.0);
        tb.record (b.proc, rate, 3.0);
        check (ta.l == tb.l && ta.r == tb.r && ta.rmsDb (0, ta.size()) > -60.0,
               "Klangflaeche an, aber ohne Datei: 3 s Drone (Preset 24) bitgleich mit ausgeschalteter Klangflaeche (" + juce::String (ta.rmsDb (0, ta.size()), 1) + " dB)");
    }

    {
        Rig r (256);
        r.proc.setPadSource (noise);
        double took = 0.0;
        const bool ready = waitUntil (isState (r.proc, PadSource::State::ready), 30.0, &took);
        check (ready && r.proc.padSource.file() == noise && r.proc.padSource.name() == "Rauschen",
               "Datei gesetzt (20 s Stereorauschen, 44,1 kHz): Zustand " + juce::String (stateName (r.proc.padSource.state())) + " nach " + juce::String (took, 2) + " s");

        // 3. sound without drone and without notes
        r.set ("morphOn", 1.0f);
        Tape t;
        t.record (r.proc, rate, 6.0);
        const double level = t.rmsDb (5 * second, 6 * second);
        const auto expected = fifthChord (2, 1);
        check (t.finite && level > -50.0 && sameNotes (r.proc.padSource.notes(), expected) && std::isinf (r.proc.getTailLengthSeconds()),
               "Klangflaeche allein (Drone aus, Hall-Mix 0): nach 5 s " + juce::String (level, 1) + " dB, Akkordtoene " + noteList (r.proc.padSource.notes())
                   + " Hz (erwartet " + noteList (expected) + "), Ausklang ohne Ende");
        const float rampStep = t.maxStep (0, 4 * second), steadyStep = t.maxStep (4 * second, 6 * second);
        check (rampStep <= 1.5f * steadyStep, "Einblenden ohne Sprung: groesster Schritt " + juce::String (rampStep, 5) + " gegen " + juce::String (steadyStep, 5) + " im laufenden Klang");

        // 4. through the ladder of the drone (filter movement off so that the cutoff stays where it is set)
        r.set ("droneFilterMove", 0.0f);
        r.set ("cutoff", 8000.0f);
        Tape open, shut;
        open.record (r.proc, rate, 4.0);
        r.set ("cutoff", 200.0f);
        shut.record (r.proc, rate, 4.0);
        const double openDb = open.rmsDb (second, 4 * second), shutDb = shut.rmsDb (second, 4 * second);
        check (shutDb <= openDb - 10.0, "durch das Ladder: Cutoff 8 kHz " + juce::String (openDb, 1) + " dB, Cutoff 200 Hz " + juce::String (shutDb, 1) + " dB");

        // 5. level: Saturation 0 makes the ladder linear, Drive -12 dB and Resonance 0 on top
        r.set ("cutoff", 8000.0f); r.set ("saturation", 0.0f); r.set ("drive", -12.0f); r.set ("resonance", 0.0f); r.set ("morphLevel", 0.0f);
        Tape loud;
        loud.record (r.proc, rate, 5.0);
        r.set ("morphLevel", -30.0f);
        Tape quiet;
        quiet.record (r.proc, rate, 5.0);
        r.set ("morphLevel", 0.0f);
        Tape back;
        back.record (r.proc, rate, 1.0);
        const double difference = loud.rmsDb (second, 5 * second) - quiet.rmsDb (second, 5 * second);
        const float switchStep = back.maxStep (0, second / 2), loudStep = loud.maxStep (second, 5 * second);
        check (std::abs (difference - 30.0) < 1.0 && switchStep <= 1.5f * loudStep,
               "Pegel 0 dB gegen -30 dB (Ladder linear): " + juce::String (difference, 2) + " dB Unterschied, groesster Schritt beim Sprung von -30 auf 0 dB "
                   + juce::String (switchStep, 5) + " gegen " + juce::String (loudStep, 5));
        r.set ("morphLevel", -6.0f); r.set ("saturation", 1.0f); r.set ("drive", 0.0f); r.set ("resonance", 0.3f);

        // 6. off: exact zeros after 4 s, the tail is finite again (one steady second before for the step)
        Tape off;
        off.record (r.proc, rate, 2.0);
        r.set ("morphOn", 0.0f);
        off.record (r.proc, rate, 5.0);
        const float steadyOff = off.maxStep (second, 2 * second), fadeOff = off.maxStep (2 * second, 6 * second);
        check (off.peak (6 * second, 7 * second) == 0.0f && std::isfinite (r.proc.getTailLengthSeconds()) && fadeOff <= 1.5f * steadyOff,
               "Klangflaeche aus: nach 4 s Spitze " + juce::String (off.peak (6 * second, 7 * second), 8) + ", Ausklang " + juce::String (r.proc.getTailLengthSeconds(), 1)
                   + " s, groesster Schritt beim Ausblenden " + juce::String (fadeOff, 5) + " gegen " + juce::String (steadyOff, 5) + " davor");

        // 7. following the drone: root D to F
        r.set ("morphOn", 1.0f);
        Tape on;
        on.record (r.proc, rate, 4.0);
        r.set ("droneRoot", 5.0f);
        double left = 0.0, back2 = 0.0;
        const bool leaves = waitUntil ([&r] { return r.proc.padSource.state() != PadSource::State::ready; }, 5.0, &left);
        const bool returns = waitUntil (isState (r.proc, PadSource::State::ready), 30.0, &back2);
        const auto fNotes = fifthChord (5, 1);
        Tape cross;
        cross.recordSlow (r.proc, rate, 5.0);
        juce::Thread::sleep (500);              // the loader collects the old loop
        const int alive = pad::Loop::alive().load() - aliveBefore;
        check (leaves && returns && sameNotes (r.proc.padSource.notes(), fNotes) && alive <= 2 && cross.rmsDb (4 * second, 5 * second) > -50.0,
               "Grundton D nach F: neu gerendert nach " + juce::String (left + back2, 2) + " s, Akkordtoene " + noteList (r.proc.padSource.notes())
                   + " Hz, nach 5 s Ueberblendung " + juce::String (alive) + " Loops im Speicher");

        // 8. controls: Tonal renders anew, the level does not
        r.set ("morphTonal", 30.0f);
        const bool tonalLeaves = waitUntil ([&r] { return r.proc.padSource.state() != PadSource::State::ready; }, 5.0);
        const bool tonalReturns = waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        r.set ("morphLevel", -12.0f);
        const bool levelLeaves = waitUntil ([&r] { return r.proc.padSource.state() != PadSource::State::ready; }, 1.5);
        r.set ("morphLevel", -6.0f);
        check (tonalLeaves && tonalReturns && ! levelLeaves, juce::String ("Tonal 30 % rendert neu (") + (tonalLeaves && tonalReturns ? "ja" : "nein")
                                                                 + "), der Pegel nicht (" + (levelLeaves ? "doch" : "nein") + ")");

        // 9. state: a second processor takes the file, a deleted file fails and stays silent
        {
            juce::MemoryBlock state;
            r.proc.getStateInformation (state);
            Rig s (256);
            s.proc.setStateInformation (state.getData(), (int) state.getSize());
            const bool sReady = waitUntil (isState (s.proc, PadSource::State::ready), 30.0);
            check (s.proc.padSource.file() == noise && sReady && s.get ("morphOn") > 0.5f,
                   "Zustand in einen zweiten Processor: dieselbe Datei, Zustand " + juce::String (stateName (s.proc.padSource.state())));

            const auto gone = folder.getChildFile ("Weg.wav");
            noise.copyFileTo (gone);
            juce::MemoryBlock goneState;
            {
                Rig g (256);
                g.proc.setPadSource (gone);
                g.set ("morphOn", 1.0f);
                g.proc.getStateInformation (goneState);
            }
            gone.deleteFile();
            Rig h (256);
            h.proc.setStateInformation (goneState.getData(), (int) goneState.getSize());
            const bool failed = waitUntil (isState (h.proc, PadSource::State::failed), 30.0);
            Tape silent;
            silent.record (h.proc, rate, 2.0);
            check (failed && silent.peak (0, silent.size()) == 0.0f && silent.finite && h.proc.padSource.notes().empty(),
                   "Zustand mit geloeschter Datei: " + juce::String (stateName (h.proc.padSource.state())) + ", Spitze " + juce::String (silent.peak (0, silent.size()), 8));

            // an empty file and a file that is no audio fail as well
            const auto empty = folder.getChildFile ("Leer.wav");
            empty.replaceWithText ("");
            h.proc.setPadSource (empty);
            const bool emptyFails = waitUntil (isState (h.proc, PadSource::State::failed), 30.0);
            const auto text = folder.getChildFile ("Text.wav");
            text.replaceWithText ("kein Audio");
            h.proc.setPadSource (text);
            const bool textFails = waitUntil (isState (h.proc, PadSource::State::failed), 30.0);
            silent.record (h.proc, rate, 1.0);
            check (emptyFails && textFails && silent.peak (0, silent.size()) == 0.0f, "leere Datei und Text als WAV: failed, still");
        }

        // 10. removing: fades out to exact zeros, no loop is left
        Tape gone;
        gone.record (r.proc, rate, 2.0);
        r.proc.setPadSource ({});
        const bool empty = waitUntil (isState (r.proc, PadSource::State::empty), 30.0);
        gone.record (r.proc, rate, 5.0);
        gone.recordSlow (r.proc, rate, 5.0);
        juce::Thread::sleep (500);
        const int leftOver = pad::Loop::alive().load() - aliveBefore;
        const float steadyGone = gone.maxStep (second, 2 * second), fadeGone = gone.maxStep (2 * second, 6 * second);
        check (empty && gone.peak (6 * second, gone.size()) == 0.0f && leftOver == 0 && fadeGone <= 1.5f * steadyGone
                   && r.proc.apvts.state.getProperty ("morphSource").toString().isEmpty() && std::isfinite (r.proc.getTailLengthSeconds()),
               "Klangflaeche entfernt: Zustand " + juce::String (stateName (r.proc.padSource.state())) + ", nach 4 s Spitze " + juce::String (gone.peak (6 * second, gone.size()), 8)
                   + ", groesster Schritt " + juce::String (fadeGone, 5) + " gegen " + juce::String (steadyGone, 5) + " davor, " + juce::String (leftOver) + " Loops im Speicher");

        // 11. sample rate: 96 kHz after 48 kHz renders a new loop, the surface sounds again
        r.proc.setPadSource (noise);
        waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        Tape at48;
        at48.record (r.proc, rate, 4.0);
        r.proc.setRateAndBufferSizeDetails (96000.0, 256);
        r.proc.prepareToPlay (96000.0, 256);
        const bool leaves96 = waitUntil ([&r] { return r.proc.padSource.state() != PadSource::State::ready; }, 5.0);
        double took96 = 0.0;
        const bool ready96 = waitUntil (isState (r.proc, PadSource::State::ready), 30.0, &took96);
        Tape at96;
        at96.record (r.proc, 96000.0, 6.0);
        const double level96 = at96.rmsDb (5 * 96000, 6 * 96000);
        check (leaves96 && ready96 && level96 > -50.0 && at96.finite && at48.rmsDb (3 * second, 4 * second) > -50.0,
               "96 kHz nach 48 kHz: neuer Loop nach " + juce::String (took96, 2) + " s, nach 5 s " + juce::String (level96, 1) + " dB (bei 48 kHz "
                   + juce::String (at48.rmsDb (3 * second, 4 * second), 1) + " dB)");
    }

    // 12. limits: everything at the stop with a loud drone preset
    {
        Rig rig (256);
        rig.proc.applyDronePreset (24, true);
        rig.set ("resonance", 1.0f); rig.set ("drive", 30.0f); rig.set ("morphLevel", 12.0f); rig.set ("morphTonal", 100.0f); rig.set ("morphOn", 1.0f);
        rig.proc.setPadSource (noise);
        const bool ready = waitUntil (isState (rig.proc, PadSource::State::ready), 30.0);
        Tape t;
        t.record (rig.proc, rate, 6.0);
        check (ready && t.finite && t.peak (0, t.size()) <= 1.0f,
               "Resonance 100 %, Drive 30 dB, Pegel +12 dB, Tonal 100 %, lauter Drone: endlich, Spitze " + juce::String (t.peak (0, t.size()), 3));
    }

    // 13. destruction while the loader works: at once, and after 0.5 s (decoding or rendering)
    for (int delay : { 0, 500, 700 })
    {
        auto p = std::make_unique<FilterlaborProcessor>();
        p->setRateAndBufferSizeDetails (rate, 256);
        p->prepareToPlay (rate, 256);
        p->setPadSource (noise);
        if (delay > 0) juce::Thread::sleep (delay);
        const auto during = p->padSource.state();
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        p.reset();
        const double seconds = 0.001 * (juce::Time::getMillisecondCounterHiRes() - t0);
        check (seconds < 5.0, "Processor " + juce::String (delay) + " ms nach dem Setzen der Datei geloescht (" + stateName (during) + "): Destruktor nach " + juce::String (seconds, 3) + " s");
    }

    // 14. effect version: input and surface together
    {
        FilterlaborProcessor fx (true);
        fx.setRateAndBufferSizeDetails (rate, 256);
        fx.prepareToPlay (rate, 256);
        auto set = [&fx] (const char* id, float v) { auto* q = fx.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        set ("cutoff", 18000.0f); set ("resonance", 0.0f); set ("droneFilterMove", 0.0f); set ("droneMove", 0.0f); set ("droneWidth", 0.0f);
        fx.setPadSource (noise);
        const bool ready = waitUntil ([&fx] { return fx.padSource.state() == PadSource::State::ready; }, 30.0);
        const auto sine = [rate] (long n, int) { return 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) n / rate); };
        Tape both, input, surface;
        set ("morphOn", 1.0f);
        both.record (fx, rate, 6.0, sine);
        set ("morphOn", 0.0f);
        input.record (fx, rate, 6.0, sine);
        set ("morphOn", 1.0f); set ("inputOn", 0.0f);
        surface.record (fx, rate, 6.0, sine);
        const double pb = both.rmsDb (4 * second, 6 * second), pi = input.rmsDb (4 * second, 6 * second), ps = surface.rmsDb (4 * second, 6 * second);
        const double sum = 10.0 * std::log10 (std::pow (10.0, pi / 10.0) + std::pow (10.0, ps / 10.0));
        check (ready && both.finite && input.finite && surface.finite && pi > -50.0 && ps > -50.0 && pb > pi + 0.5 && pb > ps + 0.5 && std::abs (pb - sum) < 1.5,
               "Effekt-Fassung: Eingang und Klangflaeche zusammen " + juce::String (pb, 1) + " dB, Eingang allein " + juce::String (pi, 1)
                   + " dB, Klangflaeche allein " + juce::String (ps, 1) + " dB (Summe der Leistungen " + juce::String (sum, 1) + " dB)");
    }

    // 15. a new file never shows the ready of the one before; the same unchanged file is not read again, a changed one is
    {
        Rig r (256);
        const auto copy = folder.getChildFile ("Kopie.wav");
        noise.copyFileTo (copy);
        r.proc.setPadSource (noise);
        const bool first = waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        r.proc.setPadSource (copy);
        const auto right = r.proc.padSource.state();
        const bool second = waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        check (first && right == PadSource::State::rendering && second,
               juce::String ("gleich nach dem Setzen einer zweiten Datei: Zustand ") + stateName (right) + " (nicht ready der ersten), danach " + stateName (r.proc.padSource.state()));

        juce::Thread::sleep (300);
        const int decodes0 = r.proc.padSource.decodeCount(), starts0 = r.proc.padSource.renderStarts();
        r.proc.setPadSource (copy);
        const auto same = r.proc.padSource.state();
        juce::Thread::sleep (1500);
        const int sameDecodes = r.proc.padSource.decodeCount() - decodes0, sameStarts = r.proc.padSource.renderStarts() - starts0;
        writeNoiseWav (copy, 21.0, 44100);          // other size, other modification time
        r.proc.setPadSource (copy);
        const auto changed = r.proc.padSource.state();
        double took = 0.0;
        const bool again = waitUntil (isState (r.proc, PadSource::State::ready), 30.0, &took);
        const int changedDecodes = r.proc.padSource.decodeCount() - decodes0, changedStarts = r.proc.padSource.renderStarts() - starts0;
        check (same == PadSource::State::ready && sameDecodes == 0 && sameStarts == 0 && changed == PadSource::State::rendering && again
                   && changedDecodes == 1 && changedStarts == 1,
               juce::String ("dieselbe Datei unveraendert noch einmal: ") + stateName (same) + ", " + juce::String (sameDecodes) + " Mal gelesen, "
                   + juce::String (sameStarts) + " Mal gerendert. Dieselbe Datei geaendert (21 statt 20 s): " + stateName (changed) + ", "
                   + juce::String (changedDecodes) + " Mal gelesen, " + juce::String (changedStarts) + " Mal gerendert, ready nach " + juce::String (took, 2) + " s");
    }

    // 16. a watched control that leaves the wanted loop equal never restarts the render: Lift moved every 100 ms for
    //     3 s while a piece plays in chords (only its root, fifth and octave count) and a render is due
    {
        Rig r (256);
        r.set ("droneFugue", 1.0f);
        r.set ("droneFugueMode", 0.0f);
        r.proc.setPadSource (noise);
        const bool ready = waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        juce::Thread::sleep (300);
        const int starts0 = r.proc.padSource.renderStarts(), finishes0 = r.proc.padSource.renderFinishes(), cancels0 = r.proc.padSource.renderCancels();
        r.set ("morphTonal", 40.0f);                // a real change: one render is due
        bool sawRendering = false;
        for (int i = 0; i < 30; ++i)
        {
            r.set ("droneLift", (float) (i % 3));
            sawRendering = sawRendering || r.proc.padSource.state() == PadSource::State::rendering;
            juce::Thread::sleep (100);
        }
        const bool after = waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        juce::Thread::sleep (1000);
        const int starts = r.proc.padSource.renderStarts() - starts0, finishes = r.proc.padSource.renderFinishes() - finishes0;
        const int cancels = r.proc.padSource.renderCancels() - cancels0;
        check (ready && sawRendering && after && starts == 1 && finishes == 1 && cancels == 0
                   && r.proc.padSource.state() == PadSource::State::ready,
               "Lift alle 100 ms fuer 3 s bei Bach-Stueck in Akkorden, dazu Tonal 40 %: " + juce::String (starts) + " Render gestartet, "
                   + juce::String (finishes) + " fertig, " + juce::String (cancels) + " abgebrochen, Zustand " + stateName (r.proc.padSource.state()));
    }

    // 17. a real chord change during a render stops it at once and the new loop comes (96 kHz: longer renders)
    {
        Rig r (256, 96000.0);
        r.proc.setPadSource (noise);
        const bool ready = waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        juce::Thread::sleep (300);
        const int starts0 = r.proc.padSource.renderStarts(), finishes0 = r.proc.padSource.renderFinishes(), cancels0 = r.proc.padSource.renderCancels();
        r.set ("droneRoot", 5.0f);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        while (r.proc.padSource.renderStarts() == starts0 && juce::Time::getMillisecondCounterHiRes() - t0 < 10000.0)
            juce::Thread::sleep (2);
        juce::Thread::sleep (20);                   // the render runs
        const bool running = r.proc.padSource.renderFinishes() == finishes0;
        r.set ("droneRoot", 7.0f);
        const double t1 = juce::Time::getMillisecondCounterHiRes();
        while (r.proc.padSource.renderCancels() == cancels0 && juce::Time::getMillisecondCounterHiRes() - t1 < 5000.0)
            juce::Thread::sleep (1);
        const double stoppedMs = juce::Time::getMillisecondCounterHiRes() - t1;
        const bool after = waitUntil ([&r] { return r.proc.padSource.state() == PadSource::State::ready; }, 30.0);
        juce::Thread::sleep (500);
        const int starts = r.proc.padSource.renderStarts() - starts0, finishes = r.proc.padSource.renderFinishes() - finishes0;
        const int cancels = r.proc.padSource.renderCancels() - cancels0;
        const auto gNotes = fifthChord (7, 1);
        check (ready && running && after && stoppedMs <= 100.0 && starts == 2 && finishes == 1 && cancels == 1 && sameNotes (r.proc.padSource.notes(), gNotes),
               "Grundton waehrend des Renderns nach F, dann nach G (96 kHz): Render nach " + juce::String (stoppedMs, 1) + " ms abgebrochen, "
                   + juce::String (starts) + " gestartet, " + juce::String (finishes) + " fertig, Akkordtoene " + noteList (r.proc.padSource.notes())
                   + " Hz (erwartet " + noteList (gNotes) + ")");
    }

    // 18. switched off: the decoded file is freed after the fade and the hold time; switched on, it is read again
    {
        Rig r (256);
        r.proc.setPadSource (noise);
        r.set ("morphOn", 1.0f);
        const bool ready = waitUntil (isState (r.proc, PadSource::State::ready), 30.0);
        const bool heldOn = r.proc.padSource.sourceLoaded();
        r.set ("morphOn", 0.0f);
        juce::Thread::sleep (2500);
        const bool heldAfter2 = r.proc.padSource.sourceLoaded();
        double freedAfter = 0.0;
        const bool freed = waitUntil ([&r] { return ! r.proc.padSource.sourceLoaded(); }, 10.0, &freedAfter);
        const int decodes0 = r.proc.padSource.decodeCount(), starts0 = r.proc.padSource.renderStarts();
        const double onAt = juce::Time::getMillisecondCounterHiRes();
        r.set ("morphOn", 1.0f);
        Tape t;
        t.record (r.proc, rate, 0.5);               // the loop plays at once, without waiting for the file
        const bool loaded = waitUntil ([&r] { return r.proc.padSource.sourceLoaded(); }, 10.0);
        const double readAgain = 0.001 * (juce::Time::getMillisecondCounterHiRes() - onAt);
        const int decodes = r.proc.padSource.decodeCount() - decodes0, starts = r.proc.padSource.renderStarts() - starts0;
        r.set ("morphTonal", 20.0f);
        double rerender = 0.0;
        waitUntil ([&r] { return r.proc.padSource.state() != PadSource::State::ready; }, 5.0);
        const bool back = waitUntil (isState (r.proc, PadSource::State::ready), 30.0, &rerender);
        check (ready && heldOn && heldAfter2 && freed && loaded && decodes == 1 && starts == 0 && back && t.rmsDb (0, t.size()) > -90.0
                   && r.proc.padSource.state() == PadSource::State::ready,
               "Klangflaeche aus: Quelle noch da nach 2,5 s, freigegeben " + juce::String (2.5 + freedAfter, 2) + " s nach dem Ausschalten. Wieder an: der Loop spielt sofort (eingeblendet, "
                   + juce::String (t.rmsDb (0, t.size()), 1) + " dB in den ersten 0,5 s), Datei neu gelesen nach " + juce::String (readAgain, 2) + " s, "
                   + juce::String (starts) + " Mal gerendert. Danach Tonal 20 %: ready nach " + juce::String (rerender, 2) + " s");
    }

    // 19. paths that must not be opened: a FIFO, a directory, a network path, an unknown extension; refused at once
    {
        auto p = std::make_unique<FilterlaborProcessor>();
        p->setRateAndBufferSizeDetails (rate, 256);
        p->prepareToPlay (rate, 256);
        const auto fifo = folder.getChildFile ("Rohr.wav");
        const bool made = ::mkfifo (fifo.getFullPathName().toRawUTF8(), 0600) == 0;
        const auto directory = folder.getChildFile ("Ordner.wav");
        directory.createDirectory();
        const auto unknown = folder.getChildFile ("Rauschen.xyz");
        noise.copyFileTo (unknown);
        juce::StringArray seen;
        bool all = made;
        for (const auto& f : { fifo, directory, juce::File ("//server/share/Klang.wav"), unknown })
        {
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            p->setPadSource (f);
            const bool failed = waitUntil ([&p] { return p->padSource.state() == PadSource::State::failed; }, 0.1);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            all = all && failed && ms <= 100.0 && p->padSource.name() == f.getFileNameWithoutExtension();
            seen.add (f.getFileName() + " " + stateName (p->padSource.state()) + " nach " + juce::String (ms, 1) + " ms");
        }
        p->setPadSource (fifo);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        p.reset();
        const double destroyMs = juce::Time::getMillisecondCounterHiRes() - t0;
        check (all && destroyMs < 500.0, "abgelehnt (FIFO, Ordner, Netzpfad, unbekannte Endung): " + seen.joinIntoString (", ") + ", Destruktor nach "
                                             + juce::String (destroyMs, 1) + " ms");
        fifo.deleteFile();
    }

    // 20. a header that lies: rate out of range, too many channels, a claimed length far beyond the file
    {
        Rig r (256);
        juce::StringArray seen;
        bool all = true;
        struct Case { const char* name; int channels, rate, frames; juce::uint32 claimed; PadSource::State expected; };
        for (const Case& c : { Case { "Rate10MHz", 2, 10000000, 44100, 0u, PadSource::State::failed },
                               Case { "Rate1kHz", 2, 1000, 44100, 0u, PadSource::State::failed },
                               Case { "NeunKanaele", 9, 44100, 44100, 0u, PadSource::State::failed },
                               Case { "Luegt", 2, 44100, 5 * 44100, 0xfffffff0u, PadSource::State::failed },   // data longer than the file
                               Case { "Kurz", 2, 44100, 5 * 44100, 0u, PadSource::State::ready } })                 // the same, honest
        {
            const auto f = folder.getChildFile (juce::String (c.name) + ".wav");
            writeCraftedWav (f, c.channels, c.rate, c.frames, c.claimed);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            r.proc.setPadSource (f);
            const bool settled = waitUntil ([&r] { const auto s = r.proc.padSource.state(); return s == PadSource::State::ready || s == PadSource::State::failed; }, 30.0);
            const double seconds = 0.001 * (juce::Time::getMillisecondCounterHiRes() - t0);
            const auto s = r.proc.padSource.state();
            all = all && settled && s == c.expected && seconds < 5.0;
            seen.add (juce::String (c.name) + " " + stateName (s) + " nach " + juce::String (seconds, 2) + " s");
        }
        Tape t;
        t.record (r.proc, rate, 1.0);
        check (all && t.finite, "falsche Kopfdaten: " + seen.joinIntoString (", "));
    }

    juce::Thread::sleep (300);
    const int atEnd = pad::Loop::alive().load() - aliveBefore;
    check (atEnd == 0, "am Ende der Klangflaeche: " + juce::String (atEnd) + " Loops im Speicher");
    folder.deleteRecursively();
    std::printf ("  (Klangflaeche zusammen: %.1f s)\n", 0.001 * (juce::Time::getMillisecondCounterHiRes() - startedAt));
}
}

// Stress every valid filter on each generator. Measure after each 60 ms crossfade has finished.
static void allGeneratorFilters()
{
    auto engine = std::make_unique<DroneEngine>();
    constexpr int size = 1024;
    int hits = 0;
    for (int source = 0; source < drone::numSources; ++source)
    {
        engine->prepare (192000);
        DroneParams p;
        p.on = true;
        p.layer = { 0, 0, .7f, 0, 0 };
        p.source[2] = source;
        p.noise = 0;
        auto& g = p.generators[2];
        g.paired = true;
        g.stereo = { .36f, .81f, .46f, .16f, .74f, .26f, .28f, 1 };
        if (source == drone::wavetable) g.choice = 42;
        if (source == drone::fm) g.choice = 2;
        for (int model = 0; model < fmodel::numModels; ++model)
            for (int type = 0; type < fmodel::numTypes; ++type)
                for (int slope = 0; slope < 4; ++slope)
                {
                    if (! fmodel::has (model, type, slope)) continue;
                    p.model = model;
                    p.type = type;
                    p.slope = slope;
                    double energy = 0;
                    bool finite = true;
                    for (int block = 0; block < 24; ++block)
                    {
                        float left[size] {}, right[size] {};
                        engine->process (left, right, size, p);
                        for (int j = 0; j < size; ++j)
                        {
                            const double power = left[j] * left[j] + right[j] * right[j];
                            finite &= std::isfinite (power);
                            if (block >= 12) energy += power;
                        }
                    }
                    if (finite && energy > 0) ++hits;
                    else check (false, juce::String (layerui::english[source]) + " " + fmodel::modelName (model)
                                       + " " + fmodel::displayResponse ({ model, type, slope }));
                }
    }
    check (hits == 696, "12 stereo generators x 58 filter settings");
}

// FL_WANDER_TEST=1 also measures movement and mono compatibility after the plug-in effects.
// FL_WANDER_EXPORT=<new directory> exports one stereo float clip at 48 kHz and one XML per preset.
static void wanderBank()
{
    const char* output = std::getenv ("FL_WANDER_EXPORT");
    juce::TemporaryFile temp;
    const auto folder = output ? juce::File (juce::String::fromUTF8 (output)) : temp.getFile();
    if (folder.exists() || folder.createDirectory().failed())
    {
        check (false, "Wander export needs a new directory");
        return;
    }
    FilterlaborProcessor::setUserDronePresetFolder (folder);
    if (std::getenv ("FL_WANDER_TEST")) allGeneratorFilters();
    int models[fmodel::numModels] {}, sources[drone::numSources] {};
    bool reels[drone::atlas::first + drone::atlas::count] {};
    for (int i = 0; i < nocturne::count; ++i)
    {
        Rig r (480);
        const auto& scene = nocturne::bank[i].patch;
        const int choice = dronePresets::first + i;
        r.proc.applyDronePreset (choice, true);
        auto matches = [&]
        {
            if (r.get ("filterModel") != scene.cell.model || r.get ("filterType") != scene.cell.type
                || r.get ("slope") != scene.cell.slope || ! fmodel::has (scene.cell.model, scene.cell.type, scene.cell.slope)
                || scene.cell.type != (fmodel::phaseRow (scene.cell.model) ? fmodel::poles : fmodel::lowPass)
                || r.get ("genPair1") || (! r.get ("genPair2") && ! r.get ("genPair3"))
                || ! r.get ("droneEnsemble") || r.get ("revMix") < .57f
                || std::abs (r.get ("revDecay") - nocturne::bank[i].room.decay) > .005f
                || r.proc.dronePresetChanged()) return false;
            for (int j = 0; j < 5; ++j)
            {
                const auto n = juce::String (j + 1);
                const int mode = (int) r.get (("genMode" + n).toRawUTF8());
                const int src = mode ? drone::granular + mode - 1 : (int) r.get (("droneSrc" + n).toRawUTF8());
                const auto& voice = scene.layers[(size_t) j];
                if (src != voice.source || (bool) r.get (("genPair" + n).toRawUTF8()) != voice.g.paired) return false;
                if (src == drone::granular && r.get (("genGrain" + n + "_10").toRawUTF8()) != voice.g.choice) return false;
            }
            return true;
        };
        bool ok = matches();
        if (i == nocturne::count - 1)
        {
            juce::MemoryBlock state;
            r.proc.getStateInformation (state);
            r.proc.applyDronePreset (1, false);
            r.proc.setStateInformation (state.getData(), (int) state.getSize());
            check (matches() && r.proc.dronePresetChoice() == choice, "Project recalls the last 1.1 preset");
            auto legacy = r.proc.apvts.copyState().createXml();
            for (auto id : { "filterModel", "filterType" })
                legacy->removeChildElement (legacy->getChildByAttribute ("id", id), true);
            juce::AudioProcessor::copyXmlToBinary (*legacy, state);
            r.proc.setStateInformation (state.getData(), (int) state.getSize());
            check (r.get ("filterModel") == 0 && r.get ("filterType") == 0, "Previous projects default to the ladder low pass");
            r.proc.applyDronePreset (choice, true);
        }
        ++models[scene.cell.model];
        for (auto& v : scene.layers)
        {
            ++sources[v.source];
            if (v.source == drone::granular && juce::isPositiveAndBelow (v.g.choice, drone::atlas::first + drone::atlas::count)) reels[v.g.choice] = true;
        }
        const auto name = juce::String (i + 1).paddedLeft ('0', 2) + " " + juce::String::fromUTF8 (scene.name);
        ok &= r.proc.saveUserDronePreset (name);
        r.proc.applyDronePreset (1, true);
        ok &= (int) r.get ("filterModel") == fmodel::ladder && (int) r.get ("filterType") == fmodel::lowPass && ! r.get ("genPair3");
        ok &= r.proc.applyUserDronePreset (name, true) && matches();
        check (ok, name + " / factory, filter, stereo, XML recall");
        if (! output && ! std::getenv ("FL_WANDER_TEST")) continue;

        r.proc.applyDronePreset (choice, true);
        r.render (10);
        constexpr int seconds = 30;
        std::unique_ptr<juce::FileOutputStream> file;
        if (output) file = folder.getChildFile (juce::String (choice) + ".f32").createOutputStream();
        double energy = 0, mono = 0, low = 1, high = -1, peak = 0;
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> audio (2, 480);
        float interleaved[960];
        for (int window = 0; window < seconds * 4; ++window)
        {
            double l2 = 0, r2 = 0;
            for (int block = 0; block < 25; ++block)
            {
                audio.clear();
                r.proc.processBlock (audio, midi);
                for (int k = 0; k < 480; ++k)
                {
                    const double l = interleaved[2*k] = audio.getSample (0, k);
                    const double h = interleaved[2*k + 1] = audio.getSample (1, k);
                    peak = std::max ({ peak, std::abs (l), std::abs (h) });
                    l2 += l*l;
                    r2 += h*h;
                    mono += .25 * (l+h) * (l+h);
                }
                if (file) ok &= file->write (interleaved, sizeof (interleaved));
            }
            energy += .5 * (l2 + r2);
            const double balance = (l2 - r2) / (l2 + r2 + 1.e-20);
            low = std::min (low, balance);
            high = std::max (high, balance);
        }
        const double rms = std::sqrt (energy / (seconds * 48000));
        const double retention = std::sqrt (mono / energy);
        check (ok && (! output || file) && std::isfinite (rms) && rms > .002 && peak <= 1.0 && retention > .5 && high - low > .04,
               name + " / RMS " + juce::String (20 * std::log10 (rms), 2) + " dB, peak " + juce::String (peak, 3)
               + ", mono " + juce::String (20 * std::log10 (retention), 2) + " dB, L/R span " + juce::String (high - low, 3));
    }
    check (*std::min_element (std::begin (sources), std::end (sources)) > 0
           && *std::min_element (std::begin (models), std::end (models)) > 0
           && std::all_of (reels + 1, std::end (reels), [] (bool used) { return used; }), "12 generators, eight models, 53 granular materials");
    FilterlaborProcessor::setUserDronePresetFolder ({});
    if (! output) folder.deleteRecursively();
}

static void layerGenerators()
{
    using State = LayerMaterials::State;
    auto ready = [] (Rig& r, size_t i, State state)
    {
        return waitUntil ([&] { return r.proc.materials.info (i).state == state; }, 5);
    };
    juce::TemporaryFile temp;
    const auto folder = temp.getFile();
    folder.createDirectory();
    FilterlaborProcessor::setUserDronePresetFolder (folder);
    {
        LayerMaterials m;
        m.prepare (48000);
        std::vector<float> l (13 * 48000), r (l.size());
        for (size_t i = 0; i < l.size(); ++i)
        {
            l[i] = 0.6f * (float) std::sin (drone::waves::tau * 330.0 * i / 48000);
            r[i] = (float) i / l.size();
        }
        m.record (l.data(), r.data(), (int) l.size());
        const bool ok = m.freeze (0, 110) && waitUntil ([&] { return m.info (0).state == State::frozen; }, 5);
        std::array<drone::GeneratorParams, 5> g {};
        m.beginBlock (g);
        const auto* clip = g[0].clip;
        bool same = ok && clip && clip->samples.size() == 480000;
        for (size_t i = 0; same && i < clip->samples.size(); ++i)
            same = std::abs (clip->samples[i].l - l[i + 144000]) < 0.000016f && std::abs (clip->samples[i].r - r[i + 144000]) < 0.000016f;
        check (same, "Freeze erhaelt beide Kanaele der letzten 480000 Frames in zeitlicher Reihenfolge");
        check (clip && std::abs (clip->spectra[32][0].hz - 330) < 0.5, "FFT erkennt 330 Hz mit weniger als 0,5 Hz Abweichung");
        check (clip && clip->octaves[0].size() == 240000 && clip->octaves[2].size() == 60000,
               "Tiefpassstufen fuer aufwaerts transponierte Koerner");
    }
    {
        // With a centred layer, no noise and no global pan, only the voice pair can create sides.
        auto engine = std::make_unique<DroneEngine>();
        DroneParams p;
        p.on = true;
        p.width = p.noise = p.filterMoveOct = p.move = p.driftCents = 0;
        p.layer = { 0, 0, .7f, 0, 0 };
        p.oversampling = 1;
        auto& model = p.generators[2];
        model.stereo = { .4f, .8f, .55f, .32f, .55f, .32f, .33f, 1.f };
        std::vector<float> l (48000), r (48000);
        auto side = [&]
        {
            std::fill (l.begin(), l.end(), 0.f);
            std::fill (r.begin(), r.end(), 0.f);
            engine->process (l.data(), r.data(), (int) l.size(), p);
            double diff = 0, sum = 0;
            for (size_t j = 0; j < l.size(); ++j)
            {
                diff += std::abs (l[j] - r[j]);
                sum += std::abs (l[j]) + std::abs (r[j]);
            }
            return diff / (1e-10 + sum);
        };
        bool all = true;
        for (int source = 0; source < drone::numSources; ++source)
        {
            p.source[2] = source;
            engine->prepare (48000);
            model.paired = false;
            const double off = side();
            model.paired = true;
            side();
            const double on = side();
            model.paired = false;
            side();
            const double reset = side();
            all &= off < .001 && on > .005 && reset < .001;
            std::printf ("L/R %-15s aus %.4f, an %.4f, aus %.4f\n", layerui::english[source], off, on, reset);
        }
        check (all, "Stereo-Paar erzeugt bei allen Quellen Seitenanteile und kehrt zur Mitte zurueck");
        p.source[2] = drone::classic;
        model.paired = true;
        model.stereo = { 0, 1, .6f, .3f, .6f, .8f, 0, 1 };
        engine->prepare (48000);
        side();
        check (side() > .1, "Gegenphasige Filter- und Pegelbewegung wirkt auch ohne Verstimmung");
    }
    Rig a (127);
    a.render (0.25);
    check (! a.proc.freezeLayer (2), "Stille vor dem Start wird nicht als Freeze geladen");
    a.set ("droneOn", 1);
    a.set ("droneSrc3", 5);
    a.render (12.4, {}, 971);
    check (a.proc.freezeLayer (2) && ready (a, 2, State::frozen) && a.proc.materials.info (2).seconds == 10.0,
           "Freeze nach Ringumlauf erfasst zehn Sekunden");
    a.set ("genMode3", 1);
    a.set ("genPosition3", 0.81f);
    a.set ("genTune3", -7);
    a.set ("droneNoise", 0);
    for (auto* id : { "droneL1", "droneL2", "droneL4", "droneL5" }) a.set (id, 0);
    a.render (3);
    a.render (2);
    check (a.finite && a.rms > 0.0001f && a.peak <= 1, "Granular allein aus Freeze " + db (a.rms));
    const auto wav = folder.getChildFile ("layer.wav");
    writeWav (wav, 0.6, 330, 0.31f);
    const auto tableFile = folder.getChildFile ("cycles.wav");
    writeWav (tableFile, 4096.0 / 48000, 48000.0 / 2048, .64f, 48000);
    a.proc.materials.load (7, tableFile);
    check (ready (a, 7, State::file), "Wavetable mit zwei Frames importiert");
    const auto preview = a.proc.materials.info (7).preview;
    check (preview && preview->data.cycles.size() == 2 && preview->data.cycles.front()[0] == preview->data.cycles.front()[2048],
           "Wavetable-Vorschau mit geschlossenen Perioden");
    a.set ("genMode3", 2);
    a.set ("genTable3_10", 64);
    a.set ("genTable3_0", .27f);
    a.set ("genTable3_4", .36f);
    a.render (1);
    check (a.finite && a.rms > .001f, "Wavetable aus Datei " + db (a.rms));
    a.set ("genMode3", 3);
    a.set ("genFM3_10", 2);
    a.set ("genFM3_27", .47f);
    a.set ("genPair3", 1);
    a.set ("genStereo3_1", .63f);
    a.render (1);
    check (a.finite && a.rms > .001f, "Vier FM-Operatoren " + db (a.rms));
    check (a.proc.freezeLayer (2, 2, true) && ready (a, 12, State::frozen) && a.proc.materials.info (12).seconds == 2
           && a.proc.materials.info (2).seconds == 10 && a.proc.materials.info (7).state == State::file,
           "Granular, Spectral und Wavetable halten ihr eigenes Material in Schicht 3");
    a.set ("genMode3", 1);
    a.proc.materials.load (11, wav);
    a.set ("genMode2", 6);
    check (ready (a, 11, State::file) && a.proc.materials.info (2).state == State::frozen,
           "Eigene Aufnahme und Live Freeze sind pro Schicht unabhaengig");
    juce::MemoryBlock state;
    a.proc.getStateInformation (state);
    Rig b (64, 96000);
    b.proc.setStateInformation (state.getData(), (int) state.getSize());
    check (ready (b, 11, State::file) && ready (b, 2, State::frozen) && ready (b, 7, State::file) && ready (b, 12, State::frozen)
           && b.get ("genPair3") == 1 && std::abs (b.get ("genStereo3_1") - .63f) < .001f
           && b.get ("genTable3_10") == 64 && b.get ("genFM3_10") == 2 && std::abs (b.get ("genFM3_27") - .47f) < .001f && b.get ("genMode3") == 1
           && std::abs (b.get ("genTune3") + 7) < 0.001f && std::abs (b.get ("genPosition3") - 0.81f) < 0.001f
           && b.get ("droneSrc3") == 5 && b.proc.apvts.getParameter ("droneSrc3")->getNumSteps() == 6,
           "Zustand mit Freeze, Datei, XY und alter Automation bei 96 kHz geladen");
    b.set ("droneL2", 0.8f);
    b.set ("droneL3", 0);
    b.render (3);
    check (b.finite && b.rms > 0.001f, "Spectral Freeze aus Datei " + db (b.rms));
    a.proc.apvts.state.setProperty ("genPosition3Axis0", 5, nullptr);
    a.proc.apvts.state.setProperty ("genFilterAxis3", 6, nullptr);
    check (a.proc.saveUserDronePreset ("Wolke"), "Preset mit Freeze schreiben");
    a.proc.applyDronePreset (1, false);
    check (a.get ("genMode3") == 0 && ready (a, 2, State::internal), "Werkspreset holt alte Generatoren zurueck");
    a.proc.apvts.state.setProperty ("genPosition3Axis0", 2, nullptr);
    a.proc.apvts.state.setProperty ("genFilterAxis3", 0, nullptr);
    check (a.proc.applyUserDronePreset ("Wolke", false) && (int) a.proc.apvts.state.getProperty ("genPosition3Axis0") == 5
           && (int) a.proc.apvts.state.getProperty ("genFilterAxis3") == 6 && ready (a, 2, State::frozen) && ready (a, 11, State::file)
           && ready (a, 7, State::file) && ready (a, 12, State::frozen) && a.get ("genTable3_10") == 64
           && std::abs (a.get ("genFM3_27") - .47f) < .001f
           && a.get ("genPair3") == 1 && a.get ("genMode3") == 1 && ! a.proc.dronePresetChanged(), "Preset stellt Freeze und Datei wieder her");
    for (int i = 1; i <= 5; ++i)
    {
        const auto n = juce::String (i);
        a.set (("genMode" + n).toRawUTF8(), 1);
        a.set (("genSize" + n).toRawUTF8(), 1);
        a.set (("genDensity" + n).toRawUTF8(), 1);
        a.set (("droneL" + n).toRawUTF8(), 0.5f);
        a.proc.materials.load ((size_t) i - 1, wav);
    }
    bool loaded = true;
    for (size_t i = 0; i < 5; ++i) loaded &= ready (a, i, State::file);
    a.render (1);
    const auto t = juce::Time::getMillisecondCounterHiRes();
    a.render (4, {}, 64);
    const auto took = (juce::Time::getMillisecondCounterHiRes() - t) / 1000;
    check (loaded && a.finite && a.rms > 0.0001f && a.peak <= 1, "5 Granularschichten bei voller Dichte, 4 s in "
           + juce::String (took, 3) + " s, Spitze " + db (a.peak));
    a.proc.materials.load (1, folder.getChildFile ("missing.wav"));
    check (ready (a, 1, State::failed) && a.proc.dronePresetChanged(), "Fehlende Datei meldet Fehler");
    a.proc.materials.load (1, {});
    check (ready (a, 1, State::internal), "Zurueck zum eingebauten Klang");
    // A project written before model-specific parameters used the granular IDs for all six engines.
    auto old = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
    old->removeAttribute ("genSchema");
    old->getChildByAttribute ("id", "genMode3")->setAttribute ("value", 2);
    old->deleteAllChildElementsWithTagName ("LayerMaterial");
    old->removeChildElement (old->getChildByAttribute ("id", "genTable3_0"), true);
    old->removeChildElement (old->getChildByAttribute ("id", "genTable3_8"), true);
    juce::AudioProcessor::copyXmlToBinary (*old, state);
    b.proc.setStateInformation (state.getData(), (int) state.getSize());
    check (std::abs (b.get ("genTable3_0") - .81f) < .001f && std::abs (b.get ("genTable3_8") + 7) < .001f,
           "Bisherige Projekte uebernehmen Position und Stimmung ins aktive Modell");
    FilterlaborProcessor::setUserDronePresetFolder ({});
    folder.deleteRecursively();
}

// An early host callback must not send MIDI, preview or FX input through an unprepared slot.
static void beforePrepare()
{
    for (bool effect : { false, true })
    {
        FilterlaborProcessor proc (effect);
        proc.setRateAndBufferSizeDetails (44100., 128);
        proc.previewNote (60);
        juce::AudioBuffer<float> audio (2, 128);
        bool silent = true;
        for (bool bypass : { false, true })
        {
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, 48, .8f), 0);
            for (int c = 0; c < 2; ++c)
                std::fill_n (audio.getWritePointer (c), 128, .25f);
            if (bypass) proc.processBlockBypassed (audio, midi);
            else        proc.processBlock (audio, midi);
            for (int c = 0; c < 2; ++c)
                for (int n = 0; n < 128; ++n)
                    silent &= audio.getSample (c, n) == 0.f;
        }
        check (silent, effect ? "FX and bypass are silent before prepareToPlay"
                              : "Instrument and bypass are silent before prepareToPlay");
    }
}

// Real note allocation and note-off at the internal rate. The amplifier follows the filter,
// so the tail must retain the voice without adding samples to the mix.
static void phaseRelease()
{
    constexpr int rate = 192000, block = 192; // one millisecond
    for (int model : { fmodel::allpass, fmodel::phaser, fmodel::lowPassGate })
    {
        VoiceParams p;
        p.cutoffHz = model == fmodel::allpass ? 50.f : model == fmodel::phaser ? 3000.f : 18000.f;
        p.envAmountOct = p.keyTrack = 0;
        p.resonance = .5f;
        p.ampEnv = { .001f, .001f, 1.f, .005f };
        LabSynth synth;
        auto* voice = new LabVoice (p);
        synth.addVoice (voice);
        synth.addSound (new LabSound());
        synth.setCurrentPlaybackSampleRate (rate);
        juce::AudioBuffer<float> audio (2, block);
        const auto step = [&]
        {
            audio.clear();
            voice->renderNextBlock (audio, 0, block);
            return audio.getMagnitude (0, block);
        };
        synth.noteOn (1, 33, .85f);
        for (int i = 0; i < 500; ++i) step();
        const auto cell = fmodel::nearest (model, fmodel::poles, 3);
        p.model = model; p.type = cell.type; p.slope = cell.slope;
        const int beforeOff = model == fmodel::lowPassGate ? 1000 : 20;
        for (int i = 0; i < beforeOff; ++i) step();
        synth.noteOff (1, 33, 0, true);
        const double ring = fmodel::ringSeconds (cell, p.cutoffHz, p.resonance, p.saturation, rate);
        const double fadeLeft = model == fmodel::lowPassGate ? 0 : fmodel::PhaseChain::preRollSeconds + fmodel::Slot::fadeSeconds - .020;
        const double limit = ring + .005 + (fadeLeft > 0. ? fmodel::Slot::phaseTransitionSeconds : 0.);
        int blocks = 0;
        bool silent = true;
        while (voice->isVoiceActive() && blocks < 1000 * (limit + .025))
        {
            const float peak = step();
            if (++blocks > 6) silent &= peak == 0;
        }
        check (silent && ! voice->isVoiceActive() && blocks + .01 >= limit * 1000 && blocks <= limit * 1000 + 3,
               juce::String (fmodel::modelName (model)) + " note off, ring " + juce::String (ring, 5)
               + " s, fade remaining " + juce::String (fadeLeft, 3) + " s, voice released after " + juce::String (blocks) + " ms");
    }

    {
        FilterlaborProcessor fx (true);
        auto set = [&] (const char* id, float v)
        {
            auto* p = fx.apvts.getParameter (id);
            p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        set ("droneMove", 0); set ("droneFilterMove", 0); set ("droneWidth", 0);
        set ("lfoDepth", 0); set ("revMix", 0); set ("inputOn", 1);
        set ("saturation", .5f); set ("resonance", 1);
        set ("filterModel", fmodel::otaCascade);
        const auto infinite = fx.getTailLengthSeconds();
        set ("resonance", .98f);
        const auto finite = fx.getTailLengthSeconds();
        set ("filterModel", fmodel::ladder); set ("resonance", 1);
        check (std::isinf (infinite) && std::isfinite (finite) && std::isfinite (fx.getTailLengthSeconds()),
               "OTA self-oscillation at half saturation is reported independently of the transistor ladder");
        set ("filterModel", fmodel::allpass); set ("filterType", fmodel::poles);
        set ("slope", 3); set ("cutoff", 20); set ("resonance", .9f);
        const auto ring = fmodel::ringSeconds (fx.currentFilter(), fx.apvts.getRawParameterValue ("cutoff")->load(),
                                               fx.apvts.getRawParameterValue ("resonance")->load(), .5, rate);
        check (ring > 4 && std::abs (fx.getTailLengthSeconds() - ring - .360) < .001,
               "FX tail includes the phase warm start and crossfade");
    }

    {
        VoiceParams p;
        p.cutoffHz = 1000.f;
        p.envAmountOct = p.keyTrack = 0;
        p.ampEnv = { .001f, .001f, 1.f, .005f };
        LabVoice v (p);
        v.setCurrentPlaybackSampleRate (rate);
        juce::AudioBuffer<float> data (1, block);
        const auto render = [&]
        {
            data.clear();
            v.renderNextBlock (data, 0, block);
            return data.getMagnitude (0, block);
        };
        v.startNote (45, .8f, nullptr, 8192);
        for (int i = 0; i < 250; ++i) render();
        const float previous = data.getSample (0, block - 1);
        v.stopNote (0, false);
        p.model = fmodel::lowPassGate; p.slope = 1; p.cutoffHz = 20;
        v.startNote (57, .8f, nullptr, 8192);
        render();
        const bool joined = data.getSample (0, 0) == previous;
        render();
        check (joined && render() < 1.e-6f, "Stolen note bridges the last sample into a closed gate without inheriting the ladder");
    }

    // Recall a live pair of factory sounds with different mode and pole count. Watch both
    // stereo channels over the entire 360 ms change and the following 1.5 s.
    Rig r (48);
    juce::AudioBuffer<float> audio (2, 48);
    juce::MidiBuffer midi;
    float prev[2] {}, worst = 0, peak = 0, atRecall = 0;
    bool finite = true;
    const auto sample = [&] (int ms, bool watch)
    {
        for (int i = 0; i < ms; ++i)
        {
            audio.clear();
            r.proc.processBlock (audio, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int j = 0; j < 48; ++j)
                {
                    const float x = audio.getSample (ch, j);
                    finite &= std::isfinite (x);
                    if (watch)
                    {
                        const float delta = std::abs (x - prev[ch]);
                        if (i == 0 && j == 0) atRecall = std::max (atRecall, delta);
                        worst = std::max (worst, delta);
                        peak = std::max (peak, std::abs (x));
                    }
                    prev[ch] = x;
                }
        }
    };
    r.proc.applyDronePreset (dronePresets::first + 10, true); // Zwischen den Stimmen, Allpass 8P
    sample (5000, false);
    const auto first = r.proc.currentFilter();
    r.proc.applyDronePreset (dronePresets::first + 13, true); // Offene Frequenz, Phaser 4P
    const auto last = r.proc.currentFilter();
    sample (1860, true);
    check (first.model == fmodel::allpass && first.slope == 2 && last.model == fmodel::phaser && last.slope == 0
           && finite && peak > .001f && worst < .05f && atRecall < .01f,
           "Factory Allpass 8P to Phaser 4P, peak " + juce::String (peak, 6)
           + ", recall step " + juce::String (atRecall, 7) + ", largest step " + juce::String (worst, 7));
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    if (! std::getenv ("FL_WANDER_EXPORT") && ! std::getenv ("FL_WANDER_TEST"))
    {
        beforePrepare();
        phaseRelease();
    }
    if (std::getenv ("FL_PHASE_TEST")) return failures ? 1 : 0;
    wanderBank();
    if (std::getenv ("FL_WANDER_TEST") || std::getenv ("FL_WANDER_EXPORT")) return failures ? 1 : 0;
    layerGenerators();
    if (std::getenv ("FL_GENERATORS_TEST")) return failures ? 1 : 0;
    if (std::getenv ("FL_MUTATION_TEST"))          // only evolution and mutation
    {
        evolutionAndMutation();
        return failures ? 1 : 0;
    }
    if (std::getenv ("FL_SURFACE_TEST"))           // only the sound surface (its section is at the end)
    {
        soundSurface();
        return failures ? 1 : 0;
    }

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        ResonanceControl control;
        control.prepare (rate);
        ResonanceControl::Settings shape;
        auto tone = [&] (float hz, float amount, float threshold, double seconds, int block, float smoothness = 0.5f, float amplitude = 0.12f)
        {
            std::vector<float> l ((size_t) block), r ((size_t) block);
            double in = 0, out = 0;
            bool linked = true;
            for (int pos = 0; pos < seconds * rate; pos += block)
            {
                for (int i = 0; i < block; ++i)
                {
                    l[i] = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (pos+i) / rate);
                    r[i] = -l[i];
                    if (pos > seconds * rate * 0.8) in += l[i] * l[i];
                }
                control.process (l.data(), r.data(), block, amount, threshold, smoothness, shape);
                for (int i = 0; i < block; ++i)
                {
                    linked &= l[i] == -r[i];
                    if (pos > seconds * rate * 0.8) out += l[i] * l[i];
                }
            }
            return linked ? 10.0 * std::log10 (out / in) : 999.0;
        };
        check (tone (3100, 0, 12, 1, 257) == 0, "Resonance control defaults to transparent bypass");
        check (tone (110, 1, 12, 2, 128) == 0, "Bass fundamentals do not trigger attenuation");
        control.reset();
        const double lowMid = tone (234, 1, 6, 8, 257, 1);
        control.reset();
        const double gentle = tone (234, 0.4f, 6, 8, 257, 1);
        std::printf ("%.0f Hz rate: 234 Hz at threshold 6 dB / smoothness 100%%: full %.2f dB, gentle %.2f dB\n", rate, lowMid, gentle);
        control.reset();
        check (lowMid < -8.0 && lowMid >= -12.1 && gentle > -0.9 && gentle < -0.55,
               "234 Hz: strong suppression with gentle range preserved");
        check (tone (165, 1, 6, 3, 257, 1) == 0, "Maximum depth still protects bass");
        control.reset();
        const double brief = tone (3100, 1, 12, 0.3, 137);
        control.reset();
        const double held = tone (3100, 1, 12, 6, 257);
        check (held < -10.0 && held > -12.1 && brief > -1.5 && control.display().on,
               "Stereo resonance at " + juce::String (rate) + " Hz, brief " + juce::String (brief, 2)
               + " dB, held " + juce::String (held, 2) + " dB");
        check (tone (3100, 0, 12, 1, 67) == 0 && ! control.display().on, "Bypass releases cuts");
        const double strict = tone (3100, 1, 36, 6, 512);
        check (strict > held + 3, "Raising threshold reduces attenuation");
        control.reset();
        const double mid = tone (900, 1, 29, 6, 223);
        control.reset();
        const double presence = tone (3100, 1, 29, 6, 223);
        check (presence < mid - 0.8, "Stronger weighting near 3 kHz at equal contrast");
        control.reset();
        shape.maxCut = 3;
        const double limited = tone (3100, 1, 6, 6, 257);
        check (limited > -3.1 && limited < -2.7, "Maximum cut bounds held peaks");
        control.reset();
        shape = {};
        shape.focus[3] = -12;
        const auto protectedBand = tone (3200, 1, 30, 5, 257);
        control.reset();
        shape.focus[3] = 12;
        shape.detail = 1;
        const auto boostedBand = tone (3200, 1, 30, 5, 257);
        check (protectedBand > -0.1 && boostedBand < -9 && control.display().bands[0].q == 20,
               "Frequency focus and Detail drive the live filter");
        control.reset();
        shape = {};
        shape.attack = 0.02f;
        const double fast = tone (3100, 1, 6, 1, 128);
        control.reset();
        shape.attack = 1.5f;
        const double slow = tone (3100, 1, 6, 1, 128);
        check (fast < slow - 1, "Attack controls onset");
        shape = {};
        shape.hard = true;
        control.reset();
        const auto quiet = tone (3100, 0.7f, 12, 5, 128, 0.5f, 0.003f);
        control.reset();
        check (tone (3100, 0.7f, 12, 5, 128) < quiet - 3, "Hard mode responds to absolute level");
        auto tail = [&] (float release)
        {
            control.reset();
            shape.release = release;
            tone (3100, 1, 6, 4, 128);
            std::vector<float> l ((size_t) (rate / 2)), r (l.size());
            control.process (l.data(), r.data(), (int) l.size(), 1, 6, 0.5f, shape);
            return control.display().bands[0].gainDb;
        };
        const auto shortTail = tail (0.06f);
        check (tail (5) < shortTail - 3, "Release controls recovery");
        shape = {};
        control.reset();
        std::vector<float> noise (251);
        juce::Random random (77);
        double energy = 0, after = 0;
        for (int n = 0; n < rate * 6; n += (int) noise.size())
        {
            for (auto& v : noise) { v = 0.2f * random.nextFloat() - 0.1f; energy += v*v; }
            auto right = noise;
            control.process (noise.data(), right.data(), (int) noise.size(), 1, 16, 0.5f, shape);
            for (float v : noise) after += v*v;
        }
        check (std::abs (10 * std::log10 (after / energy)) < 0.05, "Broadband noise stays neutral");
    }
    if (std::getenv ("FL_RESONANCE_TEST")) return failures ? 1 : 0;

    // --- 1. note-off in each phase of the envelope: the sound must fade out and then be still ---
    {
        struct Case { const char* name; float attack, decay; double holdSeconds; };
        for (const auto& c : { Case { "im Anstieg", 0.4f, 0.3f, 0.1 }, Case { "im Abfall", 0.003f, 0.8f, 0.2 }, Case { "im Halten", 0.003f, 0.05f, 0.5 } })
            for (int block : { 32, 256, 1024 })
            {
                Rig rig (block);
                rig.set ("aAttack", c.attack);
                rig.set ("aDecay", c.decay);
                rig.set ("aRelease", 0.2f);
                rig.render (c.holdSeconds, Rig::on ({ 48, 55 }));
                const float playing = rig.rms;
                rig.render (1.5, Rig::off ({ 48, 55 }));       // End 0.2 s, then rest must be
                rig.render (0.5);
                check (playing > 1.0e-3f && rig.peak < 1.0e-5f && rig.finite,
                       juce::String ("Note-Off ") + c.name + ", Block " + juce::String (block) + ": klingt (" + db (playing) + "), danach still (Spitze " + db (rig.peak) + ")");
            }
    }

    // Duration of ending after early note-off: independent of the sustain (case from the review, previously 5 ms to
    // 2.5 s) ---
    {
        double shortest = 1.0e9, longest = 0.0;
        juce::String list;
        for (float sustain : { 0.0f, 0.1f, 0.8f })
        {
            Rig rig (256);
            rig.set ("aAttack", 0.003f);
            rig.set ("aDecay", 1.0f);
            rig.set ("aSustain", sustain);
            rig.set ("aRelease", 0.25f);
            rig.set ("envAmount", 0.0f);                       // Keep the filter open, the amp envelope curve is measured
            rig.set ("cutoff", 8000.0f);
            rig.render (2.0 * 256.0 / 48000.0, Rig::on ({ 57 }));          // 10.7 ms, i.e. still in waste
            const double t = rig.soundingSeconds (4.0, Rig::off ({ 57 }), 1.0e-4f);
            shortest = juce::jmin (shortest, t);
            longest = juce::jmax (longest, t);
            list << (list.isEmpty() ? "" : ", ") << juce::String (juce::roundToInt (100.0f * sustain)) << " %: " << juce::String (juce::roundToInt (1000.0 * t)) << " ms";
        }
        check (shortest > 0.2 && longest < 0.3 && longest - shortest < 0.01,
               "Ausklang nach Note-Off bei 10,7 ms, Release 250 ms, je Sustain (" + list + ")");
    }

    // --- 2. more tones than voices, fast repetitions: no drops in the numbers, at the end still ---
    {
        Rig rig (128);
        rig.set ("aRelease", 0.3f);
        juce::Random random (7);
        float worst = 0.0f;
        for (int step = 0; step < 400; ++step)
        {
            juce::MidiBuffer m;
            const int note = 36 + random.nextInt (40);
            m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            if (step % 3 == 0)
                m.addEvent (juce::MidiMessage::noteOff (1, 36 + random.nextInt (40)), 0);
            rig.render (0.02, m);
            worst = juce::jmax (worst, rig.peak);
        }
        juce::MidiBuffer allOff;
        allOff.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        for (int n = 36; n < 76; ++n)
            allOff.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        rig.render (2.0, allOff);
        rig.render (0.5);
        check (rig.finite && worst <= 1.0f && rig.peak < 1.0e-5f,
               "400 Toene auf 8 Stimmen mit Stimmenklau: endlich, Spitze " + db (worst) + ", danach still (" + db (rig.peak) + ")");
    }

    // Very many MIDI events in a block and a block that is larger than has occurred ---
    {
        Rig rig (256);
        juce::MidiBuffer flood;
        for (int i = 0; i < 3000; ++i)
        {
            flood.addEvent (juce::MidiMessage::noteOn (1, 40 + i % 30, 0.7f), i % 256);
            flood.addEvent (juce::MidiMessage::noteOff (1, 40 + i % 30), (i + 100) % 256);
        }
        rig.render (0.2, flood);
        const bool floodOk = rig.finite && rig.peak <= 1.0f;
        rig.render (0.5, Rig::on ({ 50 }), 4096);
        check (floodOk && rig.finite && rig.rms > 1.0e-3f, "6000 MIDI-Ereignisse in einem Block und Bloecke mit 4096 statt 256 Samples laufen durch");
    }

    // --- 4. protection at the exit: everything on stop remains finite and does not go above 1.0 ---
    {
        Rig rig (256);
        rig.set ("gain", 12.0f);
        rig.set ("drive", 30.0f);
        rig.set ("resonance", 1.0f);
        rig.set ("fat", 1.0f);
        rig.set ("subLevel", 1.0f);
        rig.set ("droneOn", 1.0f);
        rig.set ("revMix", 1.0f);
        rig.set ("revDecay", 60.0f);
        rig.set ("revShimmer", 1.0f);
        rig.render (6.0, Rig::on ({ 30, 37, 42, 49, 54, 61, 66, 73 }));
        check (rig.finite && rig.peak <= 1.0f, "alles auf Anschlag: endlich, Spitze " + juce::String (rig.peak, 3) + " (Grenze 1,0), Schutz meldet " + juce::String ((int) rig.proc.outGuard.load()));

        Rig quiet (256);
        quiet.render (1.0, Rig::on ({ 48 }));
        check (quiet.proc.outGuard.load() < 0.5f && quiet.peak < 0.8f, "ein einzelner Ton in Grundeinstellung: der Schutz greift nicht ein (Spitze " + juce::String (quiet.peak, 3) + ")");
    }

    // --- 5th reverb: with Mix 0 without effect, with Mix over 0 it sounds and then becomes still ---
    {
        Rig dry (256), wet (256);
        wet.set ("revMix", 0.5f);
        wet.set ("revDecay", 2.0f);
        for (auto* rig : { &dry, &wet })
        {
            rig->set ("aRelease", 0.05f);
            rig->render (0.5, Rig::on ({ 57 }));
            rig->render (0.6, Rig::off ({ 57 }));
        }
        dry.render (0.3);
        wet.render (0.3);
        const float dryTail = dry.rms, wetTail = wet.rms;
        wet.render (12.0);
        wet.render (0.5);
        check (dryTail < 1.0e-6f && wetTail > 1.0e-4f && wet.peak < 1.0e-5f,
               "Hall: ohne Mix nach dem Ton still (" + db (dryTail) + "), mit Mix Nachhall (" + db (wetTail) + "), der ausklingt (" + db (wet.peak) + ")");
        check (std::isinf (wet.proc.getTailLengthSeconds()) == false && wet.proc.getTailLengthSeconds() > dry.proc.getTailLengthSeconds(),
               "der gemeldete Ausklang ist mit Hall laenger (" + juce::String (dry.proc.getTailLengthSeconds(), 1) + " s ohne, " + juce::String (wet.proc.getTailLengthSeconds(), 1) + " s mit)");
        dry.set ("droneOn", 1.0f);
        check (std::isinf (dry.proc.getTailLengthSeconds()), "mit laufendem Drone meldet das Plugin einen Ausklang ohne Ende");
    }

    // --- 5b. How loud is the reverberation really? A tone of 1 s, then the level in sections of 0.5 s ---
    {
        for (float mix : { 0.0f, 0.35f, 1.0f })
        {
            Rig rig (256);
            rig.proc.applyReverbPreset (7);                    // Cathedral, 9 s
            rig.set ("revMix", mix);
            rig.set ("aRelease", 0.05f);
            rig.render (1.0, Rig::on ({ 57 }));
            const float tone = rig.rms;
            juce::String list;
            float atOne = 0.0f;
            for (int part = 0; part < 8; ++part)
            {
                rig.render (0.5, part == 0 ? Rig::off ({ 57 }) : juce::MidiBuffer());
                if (part == 2) atOne = rig.rms;
                if (part == 0 || part == 2 || part == 4 || part == 7)
                    list << (list.isEmpty() ? "" : ", ") << juce::String (0.5 * part, 1) << " s: " << db (rig.rms);
            }
            const bool ok = mix <= 0.0f ? atOne < 1.0e-6f : atOne > tone * 0.02f;
            check (ok, "Hall-Mix " + juce::String (juce::roundToInt (100.0f * mix)) + " %, Preset Kathedrale: Ton " + db (tone) + ", nach dem Loslassen ab " + list);
        }
    }

    // --- 6 latency and spectrum buffer ---
    {
        Rig rig (256);
        check (rig.proc.getLatencySamples() == 2, "gemeldete Latenz: " + juce::String (rig.proc.getLatencySamples()) + " Samples");
        rig.render (1.0, Rig::on ({ 48 }));
        std::vector<float> scope (40000);
        const int got = rig.proc.readScope (scope.data(), (int) scope.size());
        const int again = rig.proc.readScope (scope.data(), (int) scope.size());
        check (got > 0 && got < FilterlaborProcessor::scopeSize && again == 0,
               "Spektrumspuffer: " + juce::String (got) + " Samples abgeholt (voll waere " + juce::String (FilterlaborProcessor::scopeSize) + "), danach leer");
    }

    // --- 7th state: secure, load in a new instance, all parameters equal ---
    {
        Rig a (256);
        a.proc.applyDronePreset (22, true);                    // one of the new presets at the end of the table
        a.set ("cutoff", 2345.0f);
        a.set ("revDecay", 12.5f);
        a.set ("droneSrc3", 4.0f);
        a.set ("revFreeze", 1.0f);
        a.set ("eqOn", 1.0f);
        a.set ("resSoften", 0.62f);
        a.set ("resThreshold", 13.0f);
        a.set ("resSmooth", 0.4f); a.set ("resFocus3", 7.0f); a.set ("resRelease", 2.1f);
        a.set ("eq2Gain", 7.5f);
        a.set ("eq4Type", 7.0f);
        a.set ("foundReverb", 0.8f);
        juce::MemoryBlock state;
        a.proc.getStateInformation (state);

        Rig b (256);
        b.proc.setStateInformation (state.getData(), (int) state.getSize());
        int different = 0;
        for (auto* p : a.proc.getParameters())
            if (auto* with = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (std::abs (a.proc.apvts.getParameter (with->paramID)->getValue() - b.proc.apvts.getParameter (with->paramID)->getValue()) > 1.0e-6f)
                    ++different;
        check (different == 0 && a.proc.getParameters().size() == 931 && std::abs (b.get ("eq2Gain") - 7.5f) < 0.01f && (int) b.get ("eq4Type") == 7 && std::abs (b.get ("foundReverb") - 0.8f) < 0.001f,
               juce::String (a.proc.getParameters().size()) + " Parameter nach dem Laden des Zustands gleich (" + juce::String (different) + " Abweichungen)");
        check (b.proc.dronePresetChoice() == 22 && b.proc.dronePresetName().startsWith (a.proc.dronePresetName().upToFirstOccurrenceOf (" *", false, false)) && b.proc.dronePresetChanged(),
               "Preset-Auswahl ueberlebt das Laden: \"" + b.proc.dronePresetName() + "\", als geaendert erkannt");

        // The name goes before the number: a state with an outdated number finds its preset anyway
        const auto names = FilterlaborProcessor::dronePresetNames();
        a.proc.applyDronePreset (16, false);
        const auto wanted = names[16];
        a.proc.apvts.state.setProperty ("dronePreset", 3, nullptr);
        check (a.proc.dronePresetChoice() == 16, "Preset wird ueber den Namen gefunden, auch wenn die gespeicherte Nummer nicht mehr passt (\"" + wanted + "\")");
        a.proc.apvts.state.setProperty ("dronePresetName", "gibt es nicht", nullptr);
        check (a.proc.dronePresetChoice() == 3, "unbekannter Name: es gilt die gespeicherte Nummer");
    }

    // Each factory preset loads and sounds, the reverb presets are recognized ---
    {
        const auto names = FilterlaborProcessor::dronePresetNames();
        int silent = 0, broken = 0, guarded = 0;
        for (int choice = 1; choice < names.size(); ++choice)
        {
            Rig rig (512);
            rig.proc.applyDronePreset (choice, true);
            rig.render (8.0);
            rig.render (2.0);
            if (rig.rms < 1.0e-3f) ++silent;
            if (! rig.finite || rig.peak > 1.0f) ++broken;
            if (rig.proc.dronePresetChanged()) ++broken;
            if (rig.proc.outGuard.load() > 0.5f) ++guarded;
        }
        check (silent == 0 && broken == 0, juce::String (names.size() - 1) + " Drone-Presets im Plugin: alle klingen, endlich, unveraendert erkannt (still " + juce::String (silent)
                                               + ", fehlerhaft " + juce::String (broken) + ", Schutz aktiv bei " + juce::String (guarded) + ")");

        const auto halls = FilterlaborProcessor::reverbPresetNames();
        int wrong = 0;
        Rig rig (256);
        for (int choice = 0; choice < halls.size(); ++choice)
        {
            rig.proc.applyReverbPreset (choice);
            if (rig.proc.matchingReverbPreset() != choice)
                ++wrong;
        }
        rig.set ("revSize", 0.77f);                          // A value that no preset has
        check (wrong == 0 && rig.proc.matchingReverbPreset() == -1, juce::String (halls.size()) + " Hall-Presets werden nach dem Laden wiedererkannt, nach dem Verstellen keines");

        // EQ presets: recognized as in the reverb, the switch "EQ on" is not one of them
        const auto eqs = FilterlaborProcessor::eqPresetNames();
        int eqWrong = 0;
        rig.set ("eqOn", 1.0f);
        for (int choice = 0; choice < eqs.size(); ++choice)
        {
            rig.proc.applyEqPreset (choice);
            if (rig.proc.matchingEqPreset() != choice || rig.get ("eqOn") < 0.5f)
                ++eqWrong;
        }
        rig.set ("eq2Freq", 777.0f);                         // A value that no preset has
        check (eqWrong == 0 && eqs.size() == eqPresets::count + 1 && rig.proc.matchingEqPreset() == -1,
               juce::String (eqs.size()) + " EQ-Presets werden nach dem Laden wiedererkannt, nach dem Verstellen keines");

        // Each factory preset brings its EQ with it: with curve attached, without curve off and the bands in basic
        // setting
        int eqMismatch = 0, withEq = 0;
        for (int choice = 1; choice <= dronePresets::count; ++choice)
        {
            rig.set ("eqOn", choice % 2 ? 1.0f : 0.0f);
            rig.set ("eq3Gain", 9.0f);
            rig.proc.applyDronePreset (choice, false);
            const int want = dronePresets::all[choice - 1].eq;
            if (want > 0) ++withEq;
            if ((rig.get ("eqOn") > 0.5f) != (want > 0) || rig.proc.matchingEqPreset() != want || rig.proc.dronePresetChanged())
                ++eqMismatch;
        }
        check (eqMismatch == 0, "jedes Werkspreset stellt seinen EQ (" + juce::String (withEq) + " von " + juce::String ((int) dronePresets::count)
                                    + " mit Kurve, die uebrigen schalten ihn aus, Abweichungen " + juce::String (eqMismatch) + ")");
        rig.proc.applyDronePreset (0, false);
        check (rig.get ("eqOn") < 0.5f && rig.proc.matchingEqPreset() == 0, "die Grundeinstellung des Drones stellt auch den EQ zurueck");

        // own presets save the EQ, an older file without EQ loads with EQ
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_test_eqpresets");
        folder.deleteRecursively();
        FilterlaborProcessor::setUserDronePresetFolder (folder);
        {
            Rig u (256);
            u.proc.applyDronePreset (3, false);
            u.proc.applyEqPreset (5);
            u.set ("eqOn", 1.0f);
            u.set ("eq2Gain", -6.5f);
            u.set ("eq4Type", 7.0f);
            u.set ("eq4Freq", 6200.0f);
            const bool saved = u.proc.saveUserDronePreset ("EQ-Probe");
            const bool cleanAfterSave = ! u.proc.dronePresetChanged();
            u.set ("eq2Gain", 3.0f);
            const bool starAfterEq = u.proc.dronePresetChanged();

            Rig v (256);
            const bool loaded = v.proc.applyUserDronePreset ("EQ-Probe", false);
            check (saved && cleanAfterSave && starAfterEq && loaded && v.get ("eqOn") > 0.5f && std::abs (v.get ("eq2Gain") + 6.5f) < 0.01f
                       && (int) v.get ("eq4Type") == 7 && std::abs (v.get ("eq4Freq") / 6200.0f - 1.0f) < 0.002f && ! v.proc.dronePresetChanged(),
                   "eigenes Preset: der EQ wird mitgesichert und in einer zweiten Instanz geladen, ein verstellter EQ setzt den Stern (Gain "
                       + juce::String (v.get ("eq2Gain"), 2) + " dB, High Cut " + juce::String (v.get ("eq4Freq"), 0) + " Hz)");

            // same file without the lines of the EQ: this is how presets from before
            auto xml = juce::parseXML (folder.getChildFile ("EQ-Probe.xml"));
            int removed = 0;
            if (xml != nullptr)
            {
                for (auto* child = xml->getFirstChildElement(); child != nullptr;)
                {
                    auto* next = child->getNextElement();
                    if (child->getStringAttribute ("id").startsWith ("eq")) { xml->removeChildElement (child, true); ++removed; }
                    child = next;
                }
                xml->setAttribute ("name", "Alt");
                xml->writeTo (folder.getChildFile ("Alt.xml"));
            }
            v.proc.applyEqPreset (2);
            v.set ("eqOn", 1.0f);
            const bool oldLoaded = v.proc.applyUserDronePreset ("Alt", false);
            check (removed == 17 && oldLoaded && v.get ("eqOn") < 0.5f && v.proc.matchingEqPreset() == 0 && ! v.proc.dronePresetChanged(),
                   "eigenes Preset aus der Zeit vor dem EQ (" + juce::String (removed) + " Zeilen fehlen): laedt mit EQ aus und Baendern in Grundeinstellung");
        }
        {
            Rig u (256);
            u.proc.applyDronePreset (190, false);
            u.set ("sample2HP", 310);
            u.set ("sample1Gain", -13);
            u.set ("sample3Random", 0.18f);
            const auto mask = u.proc.foundCategoryMask();
            const bool saved = u.proc.saveUserDronePreset ("Mit-Aufnahmen");
            u.proc.applyDronePreset (2, false);
            check (u.get ("foundLink") == 0 && u.get ("foundOn") == 0, "Rückkehr zur Basis beendet gekoppelte Aufnahmen");
            u.set ("foundOn", 1);
            u.proc.applyDronePreset (1, false);
            check (u.get ("foundOn") == 1, "Freie Wiedergabe bleibt beim Wechsel zwischen Basispresets erhalten");
            u.set ("sample2HP", 0);
            u.set ("sample1Gain", 0);
            u.set ("sample3Random", 0);
            check (saved && u.proc.applyUserDronePreset ("Mit-Aufnahmen", false) && ! u.proc.dronePresetChanged()
                   && u.get ("foundLink") == 1 && u.get ("foundOn") == 1 && u.proc.foundCategoryMask() == mask
                   && std::abs (u.get ("sample2HP") - 310) < 0.01f && std::abs (u.get ("sample1Gain") + 13) < 0.01f
                   && std::abs (u.get ("sample3Random") - 0.18f) < 0.001f, "Eigenes Preset lädt Kopplung, Quellen und Mischpult");
        }
        folder.deleteRecursively();
        FilterlaborProcessor::setUserDronePresetFolder ({});
    }

    // Measurement with real recordings, only on request: FL_RESPONSE=<folder of the Found Sounds> [FL_RESPONSE_DENSITY=0..1].
    // How often and how strongly does the drone answer in six minutes? Nothing is written to the folder.
    if (const char* real = std::getenv ("FL_RESPONSE"))
    {
        FoundLibrary::setFolder (juce::File (juce::String::fromUTF8 (real)));
        Rig rig (256);
        const char* densityText = std::getenv ("FL_RESPONSE_DENSITY");
        const float density = densityText != nullptr ? (float) std::atof (densityText) : 0.84f;
        rig.set ("droneOn", 1.0f);
        rig.set ("foundOn", 1.0f);
        rig.set ("foundDensity", density);
        rig.set ("foundResponse", 1.0f);
        for (int i = 1; i <= 12; ++i)
            rig.set (("foundCat" + juce::String (i)).toRawUTF8(), 1.0f);
        const int parts = 4 * 360;
        int active = 0, strong = 0, events = 0, counted = 0;
        double sum = 0.0, liftDb = 0.0;
        bool inEvent = false;
        for (int part = 0; part < parts; ++part)
        {
            rig.render (0.25);
            juce::Thread::sleep (40);
            if (part < 4 * 30)                                  // the first half minute is the landscape setting in
                continue;
            const float r = rig.proc.responseNow.load();
            ++counted;
            sum += r;
            liftDb += 20.0 * std::log10 (1.0 + 0.8 * (double) r);
            if (r > 0.0f) ++active;
            if (r > 0.5f) ++strong;
            if (! inEvent && r > 0.5f) { inEvent = true; ++events; }
            if (inEvent && r == 0.0f) inEvent = false;
        }
        std::printf ("Drone folgt, echte Aufnahmen (%d Dateien, Dichte %.0f %%, 5,5 min nach 30 s): aktiv %.1f %%, ueber 50 %%: %.1f %%, Mittel %.3f, "
                     "Ereignisse %d (%.1f je Minute), obere Schichten im Mittel %+.2f dB, Cutoff im Mittel %+.2f Oktaven\n",
                     rig.proc.foundLibrary.totalCount(), 100.0 * density, 100.0 * active / counted, 100.0 * strong / counted, sum / counted,
                     events, events / (counted / 240.0), liftDb / counted, 1.5 * sum / counted);
        check (rig.finite, "Drone folgt mit echten Aufnahmen: bleibt endlich");
    }

    // Found sounds from a disposable folder (without net): play, delete, turn off, clean up ---
    {
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_found_test");
        temp.deleteRecursively();
        FoundLibrary::setFolder (temp);
        const int aliveBefore = found::Sample::alive.load();
        {
            Rig empty (256);
            empty.set ("foundOn", 1.0f);
            empty.renderSlow (3.0);
            check (empty.finite && empty.peak == 0.0f && empty.proc.foundLibrary.totalCount() == 0, "Fundklaenge an, Ordner leer: still, kein Absturz");

            // very quiet recordings (amplitude 0.004): the level balance must raise them
            for (int i = 0; i < 3; ++i)
                writeWav (FoundLibrary::categoryFolder (0).getChildFile ("wasser" + juce::String (i) + ".wav"), 26.0, 300.0 + 40.0 * i, 0.004f);
            for (int i = 0; i < 2; ++i)
                writeWav (FoundLibrary::categoryFolder (5).getChildFile ("raum" + juce::String (i) + ".wav"), 26.0, 700.0 + 60.0 * i, 0.004f);
            FoundLibrary::categoryFolder (5).getChildFile ("kaputt.ogg").replaceWithText ("keine Audiodatei");
            FoundLibrary::categoryFolder (5).getChildFile ("notiz.txt").replaceWithText ("zaehlt nicht");

            Rig rig (256);
            rig.set ("foundOn", 1.0f);
            rig.set ("foundDensity", 1.0f);
            rig.set ("foundReverb", 0.0f);                      // only without a reverb component: then, after fading out, there is exactly silence
            rig.renderSlow (22.0);
            const float playing = rig.rms;
            int token = 0;
            for (auto& t : rig.proc.foundMixer.tokenNow)
                token = juce::jmax (token, t.load());
            const auto info = rig.proc.foundLibrary.info (token);
            check (rig.proc.foundLibrary.count (0) == 3 && rig.proc.foundLibrary.count (5) == 3 && rig.proc.foundLibrary.totalCount() == 6,
                   "Ordner gelesen: " + juce::String (rig.proc.foundLibrary.count (0)) + " und " + juce::String (rig.proc.foundLibrary.count (5)) + " Audiodateien (eine davon unlesbar), die Textdatei zaehlt nicht");
            check (rig.finite && playing > 0.003f && rig.peak < 0.9f,
                   "Fundklaenge ohne Drone und ohne Noten: klingen mit " + db (playing) + " (die Dateien selbst haben -51 dB), Spitze " + db (rig.peak));
            check (token > 0 && (info.category == 0 || info.category == 5) && (info.name.startsWith ("wasser") || info.name.startsWith ("raum")) && info.author == "eigene Datei",
                   "Anzeige: es laeuft \"" + info.name + "\" (" + info.author + ") aus Topf " + juce::String (info.category + 1));
            check (std::isinf (rig.proc.getTailLengthSeconds()), "mit Fundklaengen meldet das Plugin einen Ausklang ohne Ende");

            rig.set ("foundCat1", 0.0f);
            rig.set ("foundCat6", 0.0f);
            rig.renderSlow (14.0);
            rig.renderSlow (3.0);
            const float deselected = rig.peak;
            rig.set ("foundCat6", 1.0f);
            rig.renderSlow (16.0);
            int category = -1;
            for (auto& t : rig.proc.foundMixer.tokenNow)
                if (t.load() > 0)
                    category = rig.proc.foundLibrary.info (t.load()).category;
            check (deselected < 1.0e-4f && rig.rms > 0.002f && category == 5,
                   "beide Toepfe abgewaehlt: still (" + db (deselected) + "). Einer wieder an: es klingt (" + db (rig.rms) + "), nur aus diesem Topf");

            rig.set ("foundOn", 0.0f);
            rig.renderSlow (3.5);
            rig.renderSlow (1.0);
            check (rig.peak == 0.0f, "Fundklaenge aus: nach dem Ausblenden exakt still");

            // reverb share of the Found Sounds: the reverb mix of the sound is on off, yet they sound like
            rig.set ("foundReverb", 0.6f);
            rig.set ("revDecay", 2.0f);
            rig.set ("foundOn", 1.0f);
            rig.renderSlow (16.0);
            const float withHall = rig.rms, hallLevel = rig.proc.reverbLevel.load();
            rig.set ("foundOn", 0.0f);
            rig.renderSlow (3.25);                              // Hide takes 3 seconds
            rig.render (0.5);
            const float hallTail = rig.rms;
            rig.render (25.0);
            rig.render (0.5);
            check (rig.get ("revMix") == 0.0f && withHall > 0.002f && hallLevel > 1.0e-4f && hallTail > 1.0e-6f && rig.peak == 0.0f && rig.finite,
                   "Hall-Anteil 60 % bei Hall-Mix Aus: die Fundklaenge klingen (" + db (withHall) + "), der Hall arbeitet (Pegel " + db (hallLevel)
                       + "), nach dem Ausblenden bleibt Nachhall (" + db (hallTail) + "), danach exakt still");

            // Drone follows the Found Sounds (foundResponse): a recording that sets in lifts the upper layers and
            // opens the cutoff. Two plugins side by side, the walkers of both drones run alike.
            {
                Rig follow (256), plain (256);
                for (auto* r : { &follow, &plain })
                {
                    r->set ("droneOn", 1.0f);
                    r->set ("foundOn", 1.0f);
                    r->set ("foundDensity", 1.0f);
                    r->set ("foundReverb", 0.0f);
                }
                follow.set ("foundResponse", 1.0f);
                float response = 0.0f, responsePlain = 0.0f, cutoffRatio = 0.0f, layerRatio = 0.0f, subRatio = 0.0f, worst = 0.0f;
                bool finite = true;
                for (int part = 0; part < 120; ++part)
                {
                    follow.render (0.25);
                    plain.render (0.25);
                    juce::Thread::sleep (40);
                    finite = finite && follow.finite && plain.finite;
                    worst = juce::jmax (worst, follow.peak);
                    response = juce::jmax (response, follow.proc.responseNow.load());
                    responsePlain = juce::jmax (responsePlain, plain.proc.responseNow.load());
                    const float c = plain.proc.drone.cutoffNow.load(), l = plain.proc.drone.layerNow[3].load(), sub = plain.proc.drone.layerNow[0].load();
                    if (c > 0.0f) cutoffRatio = juce::jmax (cutoffRatio, follow.proc.drone.cutoffNow.load() / c);
                    if (l > 0.0f) layerRatio = juce::jmax (layerRatio, follow.proc.drone.layerNow[3].load() / l);
                    if (sub > 0.0f) subRatio = juce::jmax (subRatio, follow.proc.drone.layerNow[0].load() / sub);
                }
                check (finite && worst <= 1.0f && response > 0.9f && responsePlain == 0.0f,
                       "Drone folgt: ein einsetzender Fundklang steuert bis " + juce::String (response, 2) + " aus, bei Regler 0 bleibt es bei " + juce::String (responsePlain, 2));
                check (cutoffRatio > 2.0f && cutoffRatio < 3.0f && layerRatio > 1.5f && layerRatio < 1.81f && std::abs (subRatio - 1.0f) < 1.0e-5f,
                       "Drone folgt: Cutoff bis mal " + juce::String (cutoffRatio, 2) + ", Schicht Hoch bis mal " + juce::String (layerRatio, 2)
                           + ", Sub mal " + juce::String (subRatio, 3) + ", Spitze am Ausgang " + juce::String (worst, 3));

                // without Found Sounds the control does nothing at all
                Rig silent (256), reference (256);
                silent.set ("droneOn", 1.0f);
                silent.set ("foundResponse", 1.0f);
                reference.set ("droneOn", 1.0f);
                silent.render (6.0);
                reference.render (6.0);
                check (silent.rms == reference.rms && silent.peak == reference.peak && silent.rms > 0.001f && silent.proc.responseNow.load() == 0.0f,
                       "Drone folgt ohne Fundklaenge: derselbe Klang wie ohne den Regler (RMS " + db (silent.rms) + ")");

                // a project from the time before does not know the parameter
                juce::MemoryBlock state;
                follow.proc.getStateInformation (state);
                auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
                bool removed = false;
                if (xml != nullptr)
                    if (auto* child = xml->getChildByAttribute ("id", "foundResponse"))
                    {
                        xml->removeChildElement (child, true);
                        removed = true;
                    }
                juce::MemoryBlock old;
                if (xml != nullptr)
                    juce::AudioProcessor::copyXmlToBinary (*xml, old);
                Rig loaded (256), full (256);
                loaded.set ("foundResponse", 0.7f);
                loaded.proc.setStateInformation (old.getData(), (int) old.getSize());
                full.proc.setStateInformation (state.getData(), (int) state.getSize());
                check (removed && loaded.get ("foundResponse") == 0.0f && full.get ("foundResponse") == 1.0f,
                       "Drone folgt: ein altes Projekt laedt mit Regler 0, ein neues mit seinem Wert");
            }
        }
        {
            Rig rig (256);
            auto& lib = rig.proc.foundLibrary;
            rig.set ("foundOn", 1);
            rig.set ("foundReverb", 0);
            lib.automatic (1, true);
            lib.automatic (2, true);
            rig.renderSlow (5);
            const int token = rig.proc.foundMixer.tokenNow[0].load();
            const auto sound = lib.info (token);
            lib.assign (0, sound, token);
            rig.render (26);
            check (token > 0 && sound.file.existsAsFile() && rig.proc.foundMixer.tokenNow[0].load() == token
                   && rig.rms > 0.0001 && rig.finite, "Fixierung spielt dieselbe Aufnahme ohne Wechsel weiter");
            lib.automatic (0, true);
            rig.render (0.25);
            rig.render (0.25);
            check (rig.proc.foundMixer.tokenNow[0].load() == 0 && rig.peak < 1e-5 && sound.file.existsAsFile(),
                   "Entfernen blendet aus und erhaelt die Bibliotheksdatei");
            lib.automatic (0);
            rig.renderSlow (3);
            check (rig.proc.foundMixer.tokenNow[0].load() > 0 && rig.proc.foundMixer.tokenNow[0].load() != token,
                   "Zurueck zu Zufall laedt eine neue Aufnahme");
        }
        check (found::Sample::alive.load() == aliveBefore, "nach dem Abbau ist kein Klang mehr im Speicher (" + juce::String (found::Sample::alive.load() - aliveBefore) + " uebrig)");
        temp.deleteRecursively();
        FoundLibrary::setFolder ({});
    }

    {
        check (FoundLibrary::batchSize (40, 3, FoundLibrary::defaultTarget) == 3
               && FoundLibrary::batchSize (99, 3, 100) == 1
               && FoundLibrary::batchSize (101, 3, 100) == 0
               && FoundLibrary::batchSize (500, 3, 0) == 3, "Zufallsziel und unbegrenzte Sammlung");
        juce::TemporaryFile root;
        FoundLibrary::setFolder (root.getFile().getNonexistentSibling());
        const auto dir = FoundLibrary::categoryFolder (found::ice);
        dir.createDirectory();
        for (int i = 0; i < 105; ++i)
            dir.getChildFile ("test" + juce::String (i) + ".ogg").replaceWithText ("test");
        const auto star = dir.getChildFile ("test104.ogg");
        {
            Rig rig (256);
            auto& lib = rig.proc.foundLibrary;
            auto list = [&] (bool only) {
                lib.browse (found::ice, {}, 0, false, only);
                for (int i = 0; i < 500 && lib.busy(); ++i) juce::Thread::sleep (5);
                return lib.results();
            };
            check (list (false).size() == 105 && lib.setFavourite (star, true), "105 Dateien und Favorit markieren");
            const auto fav = list (true);
            check (fav.size() == 1 && fav.front().file == star && fav.front().favourite, "Favorit erneut vom Datentraeger gelesen");
            check (lib.setFavourite (star, false) && list (true).empty() && list (false).size() == 105,
                   "Favorit entfernen behaelt alle Dateien");
        }
        const auto downloaded = dir.getChildFile ("fs123.ogg");
        downloaded.replaceWithText ("test");
        dir.getChildFile ("fs456.ogg").replaceWithText ("personal import");
        dir.getChildFile ("quellen.json").replaceWithText (
            R"([{"id":"123","file":"fs123.ogg"},{"id":"456","file":"test104.ogg"},{"id":"../7","file":"fs../7.ogg"}])");
        check (FoundLibrary::downloads() == std::set<juce::File> { downloaded },
               "Only verified Freesound files qualify for Empty All Downloads");
        FoundLibrary::folder().deleteRecursively();
        FoundLibrary::setFolder ({});
    }

    // --- Only on request (FL_FREESOUND=1), needs network and the lock: real search and download in a disposable
    // folder ---
    if (std::getenv ("FL_FREESOUND") != nullptr)
    {
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_freesound_test");
        temp.deleteRecursively();
        FoundLibrary::setFolder (temp);
        {
            Rig rig (256);
            auto& lib = rig.proc.foundLibrary;
            auto waitDone = [&]
            {
                juce::String last;
                for (int i = 0; i < 3000 && lib.busy(); ++i)
                {
                    if (lib.status() != last)
                        std::printf ("        %s\n", (last = lib.status()).toRawUTF8());
                    juce::Thread::sleep (100);
                }
            };

            const bool started = lib.fetch ((1u << 0) | (1u << 9) | (1u << 11), FoundLibrary::onlyCc0, 2);
            const bool second = lib.fetch (1u, FoundLibrary::onlyCc0, 1);
            waitDone();
            std::printf ("        %s\n", lib.status().toRawUTF8());
            juce::Thread::sleep (400);
            int oggs = 0;
            juce::int64 bytes = 0;
            for (const auto& f : temp.findChildFiles (juce::File::findFiles, true, "*.ogg"))
            {
                ++oggs;
                bytes += f.getSize();
            }
            const auto credits = FoundLibrary::creditsFile().loadFileAsString();
            check (started && ! second && ! lib.busy() && oggs == 6 && lib.status().startsWith ("Done."),
                   "Freesound: 3 Toepfe, je 2 Klaenge mit CC0 geladen (" + juce::String (oggs) + " Dateien, " + juce::String (bytes / 1024) + " kB), ein zweiter Lauf waehrenddessen wird abgelehnt");
            check (credits.contains ("freesound.org/people/") && credits.contains ("Lizenz CC0") && ! credits.contains ("Lizenz CC BY"),
                   "Quellen.txt nennt Urheber, Lizenz und Adresse (" + juce::String (juce::StringArray::fromLines (credits).size()) + " Zeilen)");

            rig.set ("foundOn", 1.0f);
            rig.set ("foundDensity", 1.0f);
            rig.renderSlow (20.0);
            juce::String names;
            bool attributed = false;
            for (auto& t : rig.proc.foundMixer.tokenNow)
                if (t.load() > 0)
                {
                    const auto info = lib.info (t.load());
                    names << (names.isEmpty() ? "" : ", ") << "\"" << info.name << "\" von " << info.author << " (" << info.license << ")";
                    attributed = attributed || (info.license == "CC0" && info.author != "eigene Datei");
                }
            check (rig.finite && rig.rms > 0.002f && rig.peak < 0.9f && attributed, "die geladenen Klaenge spielen (" + db (rig.rms) + "): " + names);

            // false lock: clear message, nothing is loaded
            const auto badKey = temp.getChildFile ("falsch.key");
            badKey.replaceWithText ("0000000000000000000000000000000000000000");
            FoundLibrary::setKeyFile (badKey);
            lib.fetch (1u << 5, FoundLibrary::onlyCc0, 1);
            waitDone();
            check (lib.status().contains ("rejected the API key") && lib.count (5) == 0, "falscher Schluessel: \"" + lib.status() + "\"");
            FoundLibrary::setKeyFile (temp.getChildFile ("gibt-es-nicht.key"));
            lib.fetch (1u << 5, FoundLibrary::onlyCc0, 1);
            waitDone();
            check (lib.status().startsWith ("Missing API key"), "fehlender Schluessel: \"" + lib.status() + "\"");
            FoundLibrary::setKeyFile ({});
        }
        temp.deleteRecursively();
        FoundLibrary::setFolder ({});
    }

    // --- 11.Equalizer: off means off, an forms the sound, every kind remains finite ---
    {
        Rig plain (256), again (256), unused (256), cut (256), boost (256);
        for (auto* rig : { &unused, &cut })
        {
            rig->set ("eq1Type", 7.0f);         // High Cut
            rig->set ("eq1Freq", 150.0f);
        }
        cut.set ("eqOn", 1.0f);
        boost.set ("eq2Type", 3.0f);            // Bell on the root of A3
        boost.set ("eq2Freq", 220.0f);
        boost.set ("eq2Gain", 12.0f);
        boost.set ("eqOn", 1.0f);
        for (auto* rig : { &plain, &again, &unused, &cut, &boost })
        {
            // An oscillator prevents random beats between the comparison runs.
            rig->set ("oscMix", 0.0f);
            rig->set ("gain", -12.0f);          // Distance from exit protection
            rig->render (1.0, Rig::on ({ 57 }));
        }
        // two runs differ (the oscillators start with the same phase): compared to this scatter
        const auto deltaDb = [] (float a, float b) { return std::abs (juce::Decibels::gainToDecibels (a) - juce::Decibels::gainToDecibels (b)); };
        check (deltaDb (unused.rms, plain.rms) < 0.5f,
               "EQ aus: verstellte Baender aendern nichts (" + db (unused.rms) + " gegen " + db (plain.rms) + ", zwei gleiche Laeufe liegen "
                   + juce::String (deltaDb (again.rms, plain.rms), 2) + " dB auseinander, bitgenau geprueft in eq_test)");
        check (cut.rms < 0.8f * plain.rms && cut.finite, "EQ an, High Cut bei 150 Hz: der Ton wird leiser (" + db (plain.rms) + " auf " + db (cut.rms) + ")");
        check (boost.rms > 1.3f * plain.rms && boost.finite, "EQ an, Bell +12 dB auf dem Grundton: der Ton wird lauter (" + db (plain.rms) + " auf " + db (boost.rms) + ")");

        // All kinds in all bands in the running sound through, plus the controls to stop
        float worst = 0.0f;
        for (int type = 0; type < 8; ++type)
            for (int band = 1; band <= 4; ++band)
            {
                const juce::String n (band);
                boost.set (("eq" + n + "Type").toRawUTF8(), (float) type);
                boost.set (("eq" + n + "Freq").toRawUTF8(), type % 2 == 0 ? 20.0f : 20000.0f);
                boost.set (("eq" + n + "Gain").toRawUTF8(), type % 3 == 0 ? 18.0f : -18.0f);
                boost.set (("eq" + n + "Q").toRawUTF8(), type % 2 == 0 ? 10.0f : 0.2f);
                boost.render (0.05);
                worst = juce::jmax (worst, boost.peak);
            }
        boost.set ("eqOn", 0.0f);
        boost.render (0.3, Rig::off ({ 57 }));
        boost.render (6.0);
        boost.render (0.5);
        check (boost.finite && worst <= 1.0f && boost.peak == 0.0f,
               "32 Wechsel von Art und Reglern im laufenden Ton: endlich, Spitze " + db (worst) + ", nach dem Ton exakt still");
    }

    // Own fugue from a MIDI file: read, play, keep in condition, report errors ---
    {
        const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_midi_test");
        temp.deleteRecursively();
        temp.createDirectory();
        const int aliveBefore = bach::UserFugue::alive.load();
        {
            // D minor at Tempo 90: melody in quarters, including a bass in whole notes
            const auto file = temp.getChildFile ("Mein Thema.mid");
            {
                juce::MidiMessageSequence track;
                track.addEvent (juce::MidiMessage::tempoMetaEvent (666667), 0.0);
                const int melody[] = { 62, 65, 69, 74, 72, 70, 69, 67, 65, 64, 62, 61, 62, 64, 65, 62 };
                const int bass[] = { 38, 43, 45, 38 };
                for (int i = 0; i < 16; ++i)
                {
                    track.addEvent (juce::MidiMessage::noteOn (1, melody[i], 0.8f), 480.0 * i);
                    track.addEvent (juce::MidiMessage::noteOff (1, melody[i]), 480.0 * (i + 1) - 10.0);
                }
                for (int i = 0; i < 4; ++i)
                {
                    track.addEvent (juce::MidiMessage::noteOn (2, bass[i], 0.8f), 1920.0 * i);
                    track.addEvent (juce::MidiMessage::noteOff (2, bass[i]), 1920.0 * (i + 1) - 10.0);
                }
                track.addEvent (juce::MidiMessage::noteOn (10, 36, 0.8f), 0.0);         // Drums do not count
                track.addEvent (juce::MidiMessage::noteOff (10, 36), 100.0);
                track.updateMatchedPairs();
                juce::MidiFile midi;
                midi.setTicksPerQuarterNote (480);
                midi.addTrack (track);
                juce::FileOutputStream out (file);
                midi.writeTo (out);
            }

            Rig a (256);
            juce::String message;
            const bool ok = a.proc.loadMidiFugue (file, message);
            const auto info = a.proc.midiFugueInfo();
            check (ok && info.loaded() && info.name == "Mein Thema" && info.key == "D-Moll" && info.notes == 16 && info.sourceNotes == 20 && ! info.truncated,
                   "MIDI-Datei gelesen: \"" + info.name + "\", " + message + " (aus " + juce::String (info.sourceNotes) + " Noten, " + juce::String (info.seconds, 2) + " s)");
            check ((int) a.get ("droneFugue") == bach::userChoice && std::abs (a.get ("droneFugueCycle") - 10.67f) < 0.05f,
                   "die eigene Fuge ist gewaehlt, der Durchlauf steht auf der Dauer der Datei (" + juce::String (a.get ("droneFugueCycle"), 2) + " s)");
            {
                auto* choice = dynamic_cast<juce::AudioParameterChoice*> (a.proc.apvts.getParameter ("droneFugue"));
                const int entries = choice != nullptr ? choice->choices.size() : 0;
                check (entries == bach::numChoices && choice->choices[bach::userChoice] == "Own MIDI File" && bach::userChoice == 8
                       && choice->choices[7] == "Passacaglia c-Moll, BWV 582" && choice->choices[9] == "Air, BWV 1068"
                       && choice->choices[10] == juce::String::fromUTF8 ("Pr\xc3\xa4ludium C-Dur, BWV 846"),
                       "Bach: die eigene Datei bleibt auf Wert 8, die neuen Stuecke stehen dahinter (" + juce::String (entries) + " Eintraege)");
            }

            a.set ("droneOn", 1.0f);
            a.set ("droneFugueMode", 1.0f);
            a.render (5.0);
            const int noteA = a.proc.drone.fugueNoteNow.load();
            check (a.finite && a.rms > 0.001f && noteA >= 5 && noteA <= 9,
                   "der Drone spielt sie: nach 5 s von 10,67 s laeuft Ton " + juce::String (noteA) + " von 16 (" + db (a.rms) + ")");

            // in the state, the notes themselves are: the file may then be missing
            juce::MemoryBlock state;
            a.proc.getStateInformation (state);
            file.deleteFile();
            Rig b (256);
            b.proc.setStateInformation (state.getData(), (int) state.getSize());
            const auto restored = b.proc.midiFugueInfo();
            b.render (5.0);
            const int noteB = b.proc.drone.fugueNoteNow.load();
            check (restored.loaded() && restored.name == info.name && restored.key == info.key && restored.notes == info.notes
                       && (int) b.get ("droneFugue") == bach::userChoice && noteB == noteA && b.rms > 0.001f,
                   "zweite Instanz aus dem Zustand, Datei geloescht: \"" + restored.name + "\" in " + restored.key + " spielt weiter (Ton " + juce::String (noteB) + ")");

            // Error: the previous fugue remains, the message gives the reason
            const auto broken = temp.getChildFile ("kaputt.mid");
            broken.replaceWithText ("das ist keine MIDI-Datei");
            juce::String why;
            const bool brokenOk = a.proc.loadMidiFugue (broken, why);
            juce::String whyMissing;
            const bool missingOk = a.proc.loadMidiFugue (temp.getChildFile ("gibt-es-nicht.mid"), whyMissing);
            const auto silent = temp.getChildFile ("leer.mid");
            {
                juce::MidiMessageSequence track;
                track.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0.0);
                juce::MidiFile midi;
                midi.setTicksPerQuarterNote (480);
                midi.addTrack (track);
                juce::FileOutputStream out (silent);
                midi.writeTo (out);
            }
            juce::String whyEmpty;
            const bool emptyOk = a.proc.loadMidiFugue (silent, whyEmpty);
            check (! brokenOk && ! missingOk && ! emptyOk && why.isNotEmpty() && whyMissing.isNotEmpty() && whyEmpty.startsWith ("No notes in")
                       && a.proc.midiFugueInfo().notes == 16,
                   "unlesbare, fehlende und leere Datei werden abgelehnt (\"" + why + "\", \"" + whyEmpty + "\"), die bisherige Fuge bleibt");

            // chosen, but nothing loaded: the drone keeps the mood
            Rig c (256);
            c.set ("droneFugue", (float) bach::userChoice);
            c.set ("droneOn", 1.0f);
            c.render (5.0);
            check (c.finite && c.rms > 0.001f && c.proc.drone.fugueNoteNow.load() == 0 && ! c.proc.midiFugueInfo().loaded(),
                   "Eintrag gewaehlt, aber keine Datei geladen: der Drone klingt mit der Stimmung (" + db (c.rms) + ")");
        }
        check (bach::UserFugue::alive.load() == aliveBefore, "nach dem Abbau ist keine Fuge mehr im Speicher (" + juce::String (bach::UserFugue::alive.load() - aliveBefore) + " uebrig)");
        temp.deleteRecursively();
    }

    // --- 13th effect version: external audio runs through filter, Fat stage, reverb and EQ ---
    {
        std::printf ("\nEffekt-Fassung\n");
        const double rate = 48000.0;
        struct Fx
        {
            explicit Fx (bool effect, int block = 256) : proc (effect), size (block)
            {
                proc.setRateAndBufferSizeDetails (48000.0, block);
                proc.prepareToPlay (48000.0, block);
            }
            void set (const char* id, float v) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); }
            /** Send input (sample, channel) and collect the left and right outputs. */
            void run (double seconds, const std::function<float (long, int)>& input, int blockOverride = 0)
            {
                const int n = blockOverride > 0 ? blockOverride : size;
                juce::AudioBuffer<float> buffer (2, n);
                for (long done = 0; done < (long) (seconds * 48000.0); done += n)
                {
                    for (int ch = 0; ch < 2; ++ch)
                        for (int i = 0; i < n; ++i)
                            buffer.setSample (ch, i, input (pos + i, ch));
                    juce::MidiBuffer midi;
                    proc.processBlock (buffer, midi);
                    for (int i = 0; i < n; ++i) { left.push_back (buffer.getSample (0, i)); right.push_back (buffer.getSample (1, i)); }
                    pos += n;
                }
            }
            double rms (double from, double to) const
            {
                double s = 0; long n = 0;
                for (size_t i = (size_t) (from * 48000.0); i < (size_t) (to * 48000.0) && i < left.size(); ++i) { s += (double) left[i] * left[i]; ++n; }
                return n ? std::sqrt (s / n) : 0.0;
            }
            FilterlaborProcessor proc;
            int size;
            long pos = 0;
            std::vector<float> left, right;
        };
        auto sine = [rate] (double hz, double amp) { return [=] (long n, int) { return (float) (amp * std::sin (juce::MathConstants<double>::twoPi * hz * (double) n / rate)); }; };
        auto dbOf = [] (double v) { return juce::Decibels::gainToDecibels (v, -200.0); };
        auto neutral = [] (Fx& f) { f.set ("cutoff", 18000.0f); f.set ("resonance", 0.0f); f.set ("drive", 0.0f); f.set ("droneFilterMove", 0.0f); f.set ("droneMove", 0.0f); f.set ("droneWidth", 0.0f); };

        {
            Fx fx (true), inst (false);
            check (fx.proc.isEffect() && fx.proc.getTotalNumInputChannels() == 2 && fx.proc.getTotalNumOutputChannels() == 2 && fx.proc.getName() == "Filterlabor FX"
                   && inst.proc.getTotalNumInputChannels() == 0 && inst.proc.getName() == "Filterlabor",
                   "Effekt-Fassung hat einen Stereo-Eingang, das Instrument keinen");
            check (fx.proc.getLatencySamples() == 4 && inst.proc.getLatencySamples() == 2,
                   "gemeldete Latenz: Effekt " + juce::String (fx.proc.getLatencySamples()) + " Samples (hin und zurueck), Instrument " + juce::String (inst.proc.getLatencySamples()));
            check (fx.proc.apvts.getRawParameterValue ("gain")->load() == 0.0f && inst.proc.apvts.getRawParameterValue ("gain")->load() == -6.0f
                   && fx.proc.apvts.getRawParameterValue ("inputOn")->load() > 0.5f, "Grundeinstellung des Effekts: Eingang an, Gain 0 dB");

            // the instrument does not pay attention to what is in the buffer
            inst.run (0.5, sine (220.0, 0.5));
            check (inst.rms (0.0, 0.5) == 0.0, "Instrument: ein Signal im Puffer wird nicht durchgereicht");
        }
        {
            Fx fx (true);
            neutral (fx);
            fx.run (2.0, sine (220.0, 0.25));
            const double gain = dbOf (fx.rms (1.0, 2.0) / (0.25 / std::sqrt (2.0)));
            check (std::abs (gain) < 0.3, "Sinus 220 Hz mit 0,25, Filter offen: Verstaerkung " + juce::String (gain, 2) + " dB");
            check (std::abs (fx.proc.inPeak.load() - 0.25f) < 0.01f, "Anzeige der Spitze am Eingang: " + juce::String (fx.proc.inPeak.load(), 3));

            fx.set ("cutoff", 200.0f);
            fx.run (1.0, sine (220.0, 0.25));       // Letting cutoff set in
            const size_t from = fx.left.size();
            fx.run (1.0, sine (2000.0, 0.25));
            double s = 0; for (size_t i = from + 24000; i < fx.left.size(); ++i) s += (double) fx.left[i] * fx.left[i];
            const double cut = dbOf (std::sqrt (s / 24000.0) / (0.25 / std::sqrt (2.0)));
            check (cut < -50.0, "Cutoff 200 Hz: ein Ton von 2 kHz kommt mit " + juce::String (cut, 1) + " dB heraus");
        }
        {
            // Duration: a crack in, where does it come out?
            Fx fx (true);
            neutral (fx);
            fx.run (0.2, [] (long n, int) { return n == 4800 ? 0.5f : 0.0f; });
            size_t at = 0; float best = 0.0f;
            for (size_t i = 0; i < fx.left.size(); ++i) if (std::abs (fx.left[i]) > best) { best = std::abs (fx.left[i]); at = i; }
            check (at >= 4802 && at <= 4810, "Knack bei Sample 4800 kommt bei Sample " + juce::String ((int) at) + " heraus (gemeldet sind 4, das offene Filter braucht selbst etwas)");
        }
        {
            Fx fx (true);
            neutral (fx);
            fx.set ("inputOn", 0.0f);
            fx.run (1.0, sine (220.0, 0.5));
            check (fx.rms (0.0, 1.0) == 0.0, "Eingang aus, Drone aus: exakte Stille trotz Signal am Eingang");
            fx.set ("inputOn", 1.0f);
            fx.run (1.0, sine (220.0, 0.5));
            check (fx.rms (1.5, 2.0) > 0.2, "Eingang wieder an: das Signal kommt (" + juce::String (dbOf (fx.rms (1.5, 2.0)), 1) + " dB)");
        }
        {
            // reverb on the input: after the end of the sound it sounds like
            Fx fx (true);
            neutral (fx);
            fx.set ("revMix", 0.4f); fx.set ("revDecay", 4.0f);
            fx.run (1.0, sine (330.0, 0.25));
            fx.run (1.0, [] (long, int) { return 0.0f; });
            check (fx.rms (1.5, 2.0) > 1.0e-4, "Hall-Mix 40 %: eine halbe Sekunde nach dem Ton klingt der Hall mit " + juce::String (dbOf (fx.rms (1.5, 2.0)), 1) + " dB");
        }
        {
            // Drive and loud input: the stages of the circuit show saturation, everything remains finite and below
            // 1.0
            Fx fx (true);
            neutral (fx);
            fx.set ("drive", 24.0f); fx.set ("resonance", 0.9f); fx.set ("cutoff", 800.0f); fx.set ("inputLevel", 24.0f); fx.set ("lfoDepth", 4.0f); fx.set ("lfoRate", 9.0f);
            fx.set ("droneOn", 1.0f); fx.set ("fat", 1.0f); fx.set ("revMix", 0.5f); fx.set ("eqOn", 1.0f); fx.set ("eq2Gain", 18.0f);
            juce::Random random (7);
            fx.run (4.0, [&random] (long n, int) { return n % 5000 == 77 ? std::numeric_limits<float>::quiet_NaN() : random.nextFloat() * 2.0f - 1.0f; }, 1024);
            float peak = 0.0f; bool finite = true;
            for (float v : fx.left) { if (! std::isfinite (v)) finite = false; peak = juce::jmax (peak, std::abs (v)); }
            check (finite && peak <= 1.0f && fx.proc.stageSat[0].load() > 0.05f,
                   "alles auf Anschlag, Bloecke von 1024 statt 256, dazu ungueltige Werte am Eingang: endlich, Spitze " + juce::String (peak, 3) + ", Saettigung Stufe 1 " + juce::String (fx.proc.stageSat[0].load(), 2));
        }
        {
            // Condition Between Instrument and Effect Interchangeable
            Fx inst (false), fx (true);
            inst.set ("cutoff", 432.0f); inst.set ("inputLevel", -7.0f); inst.set ("droneMove", 0.33f);
            juce::MemoryBlock state; inst.proc.getStateInformation (state);
            fx.proc.setStateInformation (state.getData(), (int) state.getSize());
            check (std::abs (fx.proc.apvts.getRawParameterValue ("cutoff")->load() - 432.0f) < 0.5f && std::abs (fx.proc.apvts.getRawParameterValue ("inputLevel")->load() + 7.0f) < 0.01f
                   && fx.proc.getParameters().size() == inst.proc.getParameters().size(), "Zustand des Instruments laesst sich im Effekt laden (gleiche Parameter)");
        }
    }

    // --- 14 findings from the review of 14.12.2026: bypass, reset, block without samples, first block, filter
    // envelope curve ---
    {
        std::printf ("\nBypass, Reset und erster Block (Review vom 14.12.2026)\n");
        const double rate = 48000.0;
        auto dbOf = [] (double v) { return juce::Decibels::gainToDecibels (v, -200.0); };

        // Renders blocks and collects the left channel, optionally via processBlockBypassed
        auto run = [] (FilterlaborProcessor& proc, int block, int blocks, bool bypassed, const juce::MidiBuffer& first,
                       std::vector<float>& left, const std::function<float (long, int)>& input = {}, long* position = nullptr)
        {
            juce::AudioBuffer<float> buffer (2, block);
            long local = 0;
            long& pos = position != nullptr ? *position : local;
            for (int b = 0; b < blocks; ++b)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < block; ++i)
                        buffer.setSample (ch, i, input ? input (pos + i, ch) : 0.0f);
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvents (first, 0, block, 0);
                if (bypassed) proc.processBlockBypassed (buffer, midi);
                else          proc.processBlock (buffer, midi);
                for (int i = 0; i < block; ++i)
                    left.push_back (buffer.getSample (0, i));
                pos += block;
            }
        };
        auto peakOf = [] (const std::vector<float>& v, size_t from, size_t to)
        {
            float p = 0.0f;
            for (size_t i = from; i < to && i < v.size(); ++i) p = std::max (p, std::abs (v[i]));
            return p;
        };
        auto stepOf = [] (const std::vector<float>& v, size_t from, size_t to)
        {
            float p = 0.0f;
            for (size_t i = std::max<size_t> (from, 1); i < to && i < v.size(); ++i) p = std::max (p, std::abs (v[i] - v[i - 1]));
            return p;
        };

        // Note-off during the bypass: after that, nothing must hang
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            Rig rig (256, sr);
            rig.set ("aRelease", 0.25f);
            std::vector<float> tone, bypass, after;
            run (rig.proc, 256, (int) (0.4 * sr / 256), false, Rig::on ({ 57 }), tone);
            run (rig.proc, 256, (int) (0.5 * sr / 256), true, Rig::off ({ 57 }), bypass);
            run (rig.proc, 256, (int) (2.0 * sr / 256), false, {}, after);
            const float toneStep = stepOf (tone, tone.size() / 2, tone.size());
            std::vector<float> joined (tone.end() - 256, tone.end());
            joined.insert (joined.end(), bypass.begin(), bypass.end());
            check (peakOf (tone, tone.size() / 2, tone.size()) > 0.01f && peakOf (bypass, (size_t) (0.02 * sr), bypass.size()) == 0.0f
                   && peakOf (after, 0, after.size()) == 0.0f && stepOf (joined, 1, joined.size()) < 1.5f * toneStep,
                   juce::String ((int) sr) + " Hz: Taste im Bypass losgelassen, danach haengt nichts (im Bypass nach 20 ms Spitze "
                   + juce::String (peakOf (bypass, (size_t) (0.02 * sr), bypass.size()), 6) + ", danach " + juce::String (peakOf (after, 0, after.size()), 6)
                   + ", groesster Schritt beim Umschalten " + juce::String (stepOf (joined, 1, joined.size()), 4) + " gegen " + juce::String (toneStep, 4) + " im Ton)");
        }

        // reset() stopped tones, a note-off in a block without samples arrives
        {
            Rig rig;
            std::vector<float> tone, after;
            run (rig.proc, 256, 60, false, Rig::on ({ 57, 64 }), tone);
            rig.proc.reset();
            run (rig.proc, 256, 200, false, {}, after);
            check (peakOf (tone, 4000, tone.size()) > 0.01f && peakOf (after, 4800, after.size()) == 0.0f,
                   "reset() beendet gehaltene Toene (0,1 s danach Spitze " + juce::String (peakOf (after, 4800, after.size()), 6) + ")");

            Rig zero;
            zero.set ("aRelease", 0.25f);
            zero.render (0.4, Rig::on ({ 57 }));
            juce::AudioBuffer<float> empty (2, 0);
            juce::MidiBuffer offNow = Rig::off ({ 57 });
            zero.proc.processBlock (empty, offNow);
            const double tail = zero.soundingSeconds (2.0, {}, 1.0e-4f);
            check (tail > 0.15 && tail < 0.35, "Note-off in einem Block ohne Samples: der Ton klingt in " + juce::String (tail * 1000.0, 0) + " ms aus (Release 250 ms)");

            Rig late;
            late.set ("aRelease", 0.25f);
            late.render (0.4, Rig::on ({ 57 }));
            juce::AudioBuffer<float> buffer (2, 256);
            juce::MidiBuffer beyond;
            beyond.addEvent (juce::MidiMessage::noteOff (1, 57), 300);          // behind the end of the block
            buffer.clear();
            late.proc.processBlock (buffer, beyond);
            const double lateTail = late.soundingSeconds (2.0, {}, 1.0e-4f);
            check (lateTail > 0.15 && lateTail < 0.35, "Note-off hinter dem Blockende geht nicht verloren (Ausklang " + juce::String (lateTail * 1000.0, 0) + " ms)");
        }

        // Duration of the first block with 6000 MIDI events (previously 16 to 17 ms, available at 256 samples are
        // 5.33 ms)
        {
            Rig rig;
            juce::MidiBuffer flood;
            for (int i = 0; i < 3000; ++i)
            {
                flood.addEvent (juce::MidiMessage::noteOn (1, 36 + i % 48, 0.8f), i % 256);
                flood.addEvent (juce::MidiMessage::noteOff (1, 36 + (i + 7) % 48), i % 256);
            }
            juce::AudioBuffer<float> buffer (2, 256);
            buffer.clear();
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            rig.proc.processBlock (buffer, flood);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            check (ms < 5.0, "6000 MIDI-Ereignisse in einem Block von 256 Samples: " + juce::String (ms, 2) + " ms (verfuegbar 5,33 ms)");
        }

        // Effect: the first stop of a recording is as loud as the same after one second of advance
        for (int block : { 32, 256, 1024 })
        {
            auto impulseAt = [] (long at) { return [at] (long n, int ch) { return n == at && ch == 0 ? 0.25f : 0.0f; }; };
            auto make = [block] (FilterlaborProcessor& proc)
            {
                proc.setRateAndBufferSizeDetails (48000.0, block);
                proc.prepareToPlay (48000.0, block);
            };
            FilterlaborProcessor cold (true), warm (true);
            make (cold); make (warm);
            std::vector<float> a, b;
            run (cold, block, 4096 / block, false, {}, a, impulseAt (0));
            run (warm, block, (48000 + 4096) / block, false, {}, b, impulseAt (48000 / block * block));
            const float first = peakOf (a, 0, 512), later = peakOf (b, (size_t) (48000 / block * block), (size_t) (48000 / block * block) + 512);
            check (first > 0.01f && std::abs (dbOf (first) - dbOf (later)) < 0.2,
                   "Effekt, Block " + juce::String (block) + ": Impuls im ersten Block " + juce::String (dbOf (first) - dbOf (later), 2) + " dB gegen denselben nach 1 s Vorlauf");
        }

        // Effect with reverb 100% and 250 ms pre-delaying: before the pre-delaying nothing dry comes through
        {
            FilterlaborProcessor fx (true);
            fx.setRateAndBufferSizeDetails (rate, 256);
            fx.prepareToPlay (rate, 256);
            auto set = [&fx] (const char* id, float v) { auto* p = fx.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            set ("revMix", 1.0f); set ("revPreDelay", 250.0f);
            std::vector<float> out;
            run (fx, 256, 150, false, {}, out, [] (long n, int) { return n < 2400 ? 0.4f * (float) std::sin (0.05 * (double) n) : 0.0f; });
            check (peakOf (out, 0, 9600) < 1.0e-5f && peakOf (out, 12000, out.size()) > 1.0e-3f,
                   "Hall 100 %, Vorverzoegerung 250 ms: in den ersten 200 ms Spitze " + juce::String (peakOf (out, 0, 9600), 6) + ", danach der Hall mit " + juce::String (peakOf (out, 12000, out.size()), 3));
        }

        // Effect in the bypass: the input comes out delayed by the reported latency, the switch fades
        {
            FilterlaborProcessor fx (true);
            fx.setRateAndBufferSizeDetails (rate, 256);
            fx.prepareToPlay (rate, 256);
            const int latency = fx.getLatencySamples();
            auto input = [] (long n, int) { return 0.3f * (float) std::sin (0.031 * (double) n) + 0.1f * (float) std::sin (0.4 * (double) n + 1.0); };
            std::vector<float> wet, bypass, back;
            long pos = 0;
            run (fx, 256, 80, false, {}, wet, input, &pos);
            const long bypassStart = pos;
            run (fx, 256, 80, true, {}, bypass, input, &pos);
            run (fx, 256, 80, false, {}, back, input, &pos);
            float worst = 0.0f;
            for (size_t i = 2048; i < bypass.size(); ++i)
                worst = std::max (worst, std::abs (bypass[i] - input (bypassStart + (long) i - latency, 0)));
            std::vector<float> all (wet);
            all.insert (all.end(), bypass.begin(), bypass.end());
            all.insert (all.end(), back.begin(), back.end());
            const float inside = std::max (stepOf (wet, 4096, wet.size()), stepOf (bypass, 2048, bypass.size()));      // the input itself has the larger steps
            const float atSwitch = std::max (stepOf (all, wet.size() - 16, wet.size() + 1024), stepOf (all, wet.size() + bypass.size() - 16, wet.size() + bypass.size() + 1024));
            double diffBack = 0.0;
            for (size_t i = back.size() / 2; i < back.size(); ++i)
                diffBack = std::max (diffBack, (double) std::abs (back[i]));
            check (worst == 0.0f && atSwitch < 1.5f * inside && diffBack > 0.05,
                   "Effekt im Bypass: Ausgang gleich Eingang, um " + juce::String (latency) + " Samples verzoegert (Abweichung " + juce::String (worst, 8)
                   + "), groesster Schritt beim Umschalten " + juce::String (atSwitch, 4) + " gegen " + juce::String (inside, 4) + " im Signal");
        }

        // Filter envelope: two equal notes with pause start equally dark (the envelope was previously still open)
        {
            Rig rig;
            rig.set ("cutoff", 500.0f); rig.set ("resonance", 0.0f); rig.set ("envAmount", 3.0f); rig.set ("keyTrack", 0.0f);
            rig.set ("fAttack", 0.2f); rig.set ("fSustain", 1.0f); rig.set ("fRelease", 3.0f); rig.set ("aRelease", 0.01f);
            rig.set ("osc1Wave", 0.0f); rig.set ("oscMix", 0.0f); rig.set ("subLevel", 0.0f); rig.set ("noiseLevel", 0.0f);
            auto brightness = [&] (const std::vector<float>& v)
            {
                double diff = 0.0, sum = 0.0;                      // Percentage of heights in the first 20 ms
                for (size_t i = 9; i < 969 && i < v.size(); ++i) { diff += (double) (v[i] - v[i - 1]) * (v[i] - v[i - 1]); sum += (double) v[i] * v[i]; }
                return std::sqrt (diff / (sum + 1.0e-20));
            };
            double worst = 1.0, first = 0.0, second = 0.0;
            for (int round = 0; round < 6; ++round)
            {
                std::vector<float> one, gap, two;
                run (rig.proc, 256, 190, false, Rig::on ({ 69 }), one);
                run (rig.proc, 256, 790, false, Rig::off ({ 69 }), gap);          // 4.2 seconds pause
                run (rig.proc, 256, 190, false, Rig::on ({ 69 }), two);
                run (rig.proc, 256, 790, false, Rig::off ({ 69 }), gap);
                const double a = brightness (one), b = brightness (two);
                if (round == 0) { first = a; second = b; }
                worst = std::max (worst, std::max (a / b, b / a));
            }
            check (worst < 1.25, "Filter-Huellkurve beginnt bei jedem Ton von vorn: Helligkeit der ersten 20 ms " + juce::String (first, 3) + " und " + juce::String (second, 3)
                                + " (groesstes Verhaeltnis in sechs Runden " + juce::String (worst, 2) + ")");
        }

        // reported ending: as an effect with high resonance without end, otherwise finally
        {
            FilterlaborProcessor fx (true), inst (false);
            auto set = [] (FilterlaborProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
            set (fx, "resonance", 0.3f); set (fx, "cutoff", 1200.0f);
            const double normal = fx.getTailLengthSeconds();
            set (fx, "resonance", 0.9f); set (fx, "cutoff", 20.0f); set (fx, "droneMove", 0.0f); set (fx, "droneFilterMove", 0.0f);
            const double ringing = fx.getTailLengthSeconds();
            set (fx, "resonance", 1.0f);
            set (inst, "resonance", 1.0f);
            check (std::isfinite (normal) && normal >= 4.0 && ringing > normal && std::isinf (fx.getTailLengthSeconds()) && std::isfinite (inst.getTailLengthSeconds()),
                   "Ausklang: Effekt normal " + juce::String (normal, 1) + " s, Resonance 90 % bei 20 Hz " + juce::String (ringing, 1) + " s, Resonance 100 % ohne Ende, Instrument " + juce::String (inst.getTailLengthSeconds(), 1) + " s");
        }
    }

    // 15) Renovations of 14.12.2026: Saturation, disentanglement, upsetting, Fade, Sparkle
    {
        // a state from the time before does not know the five parameters: they are then in the basic position, even
        // if they were previously adjusted (dwindling and Sparkle then follow again beat and air)
        Rig a (256);
        a.proc.applyDronePreset (2, true);
        juce::MemoryBlock state;
        a.proc.getStateInformation (state);
        auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        int removed = 0;
        if (xml != nullptr)
            for (const char* id : { "saturation", "droneThin", "droneDetune", "droneFade", "droneAirLines",
                                    "droneEnsemble", "droneDensity", "droneChange", "droneHold" })
                if (auto* child = xml->getChildByAttribute ("id", id))
                {
                    xml->removeChildElement (child, true);
                    ++removed;
                }
        juce::MemoryBlock old;
        if (xml != nullptr)
            juce::AudioProcessor::copyXmlToBinary (*xml, old);

        Rig b (256);
        b.set ("saturation", 0.2f); b.set ("droneThin", 0.9f); b.set ("droneDetune", 0.1f); b.set ("droneFade", 2.0f); b.set ("droneAirLines", 0.7f);
        b.set ("droneEnsemble", 1); b.set ("droneDensity", 0.3f); b.set ("droneChange", 12); b.set ("droneHold", 1);
        b.proc.setStateInformation (old.getData(), (int) old.getSize());
        check (removed == 9 && b.get ("droneEnsemble") == 0 && b.get ("droneHold") == 0
               && std::abs (b.get ("droneChange") - 32) < 0.001f && std::abs (b.get ("droneDensity") - 0.62f) < 0.0001f,
               "Alte Projekte laden in der Basis mit den Standardwerten des Ensembles");
        check (b.get ("saturation") == 1.0f && b.get ("droneThin") == 0.0f && b.get ("droneDetune") == 1.0f
                   && b.get ("droneFade") == drone::follows && b.get ("droneAirLines") == drone::follows,
               "Zustand ohne die fuenf neuen Parameter: sie stehen in der Grundstellung (Saturation " + juce::String (b.get ("saturation"), 2)
                   + ", Entflechten " + juce::String (b.get ("droneThin"), 2) + ", Verstimmung " + juce::String (b.get ("droneDetune"), 2)
                   + ", Schwinden " + juce::String (b.get ("droneFade"), 2) + ", Glanz " + juce::String (b.get ("droneAirLines"), 2) + ")");

        // same sound: the old state and the new one make the same audio
        auto take = [] (Rig& rig) {
            std::vector<float> out;
            juce::AudioBuffer<float> buffer (2, 256);
            for (int i = 0; i < 1200; ++i)
            {
                juce::MidiBuffer midi;
                buffer.clear();
                rig.proc.processBlock (buffer, midi);
                out.insert (out.end(), buffer.getReadPointer (0), buffer.getReadPointer (0) + 256);
            }
            return out;
        };
        Rig c (256), d (256);
        c.proc.setStateInformation (state.getData(), (int) state.getSize());
        d.proc.setStateInformation (old.getData(), (int) old.getSize());
        const auto withNew = take (c), withOld = take (d);
        double level = 0;
        for (float v : withNew) level += (double) v * v;
        check (withNew == withOld && level > 0.0, "Zustand mit und ohne die neuen Parameter klingt bitgenau gleich (6,4 s Drone-Preset 2)");

        {
            Rig source, dest;
            source.proc.applyDronePreset (190, true);
            source.set ("droneHold", 1);
            source.set ("droneChange", 17);
            source.set ("droneDensity", 0.34f);
            juce::MemoryBlock saved;
            source.proc.getStateInformation (saved);
            dest.proc.setStateInformation (saved.getData(), (int) saved.getSize());
            check (dest.get ("droneEnsemble") == 1 && dest.get ("droneHold") == 1 && dest.proc.dronePresetChanged()
                   && std::abs (dest.get ("droneChange") - 17) < 0.001f && std::abs (dest.get ("droneDensity") - 0.34f) < 0.001f,
                   "Ensemble, Dichte, Wechsel und Halten werden im Projekt gespeichert");
            dest.proc.reapplyDronePreset();
            check (! dest.proc.dronePresetChanged() && dest.get ("droneHold") == 0 && dest.get ("droneEnsemble") == 1,
                   "Ensemble-Preset stellt den Wandel wieder her");
            dest.set ("droneChange", 8);
            dest.render (9);
            check (dest.proc.drone.intervalNow[3].load() != 17 && dest.proc.drone.intervalNow[1].load() == 0
                   && dest.rms > 0.001f && dest.finite, "Polarnacht im Processor wechselt die obere Stimme bei festem Grundton");
            dest.proc.applyDronePreset (2, false);
            check (dest.get ("droneEnsemble") == 0, "Altes Werkspreset schaltet zurück auf Basis");
        }

        // a factory preset sets the five back, and they count to the star behind the name
        Rig e (256);
        e.proc.applyDronePreset (2, true);
        const bool cleanBefore = ! e.proc.dronePresetChanged();
        e.set ("droneThin", 0.5f);
        const bool starred = e.proc.dronePresetChanged();
        e.set ("saturation", 0.0f); e.set ("droneFade", 1.0f); e.set ("droneAirLines", 0.3f); e.set ("droneDetune", 0.0f);
        e.proc.reapplyDronePreset();
        check (cleanBefore && starred && ! e.proc.dronePresetChanged() && e.get ("droneThin") == 0.0f && e.get ("saturation") == 1.0f
                   && e.get ("droneFade") == drone::follows && e.get ("droneAirLines") == drone::follows && e.get ("droneDetune") == 1.0f,
               "Preset: die neuen Regler zaehlen zum Stern, Reset stellt sie zurueck");

        // everything new at the stop, running drone with played notes: finally, top at 1
        Rig f (256);
        f.proc.applyDronePreset (24, true);
        f.set ("saturation", 0.0f); f.set ("resonance", 1.0f); f.set ("drive", 30.0f); f.set ("droneThin", 1.0f); f.set ("droneDetune", 0.0f);
        f.set ("droneFade", 3.0f); f.set ("droneAirLines", 1.0f); f.set ("droneAir", 1.0f); f.set ("gain", 12.0f);
        f.render (6.0, Rig::on ({ 36, 48, 60, 67 }));
        const float hotPeak = f.peak;
        f.set ("saturation", 0.5f);
        f.render (2.0);
        check (f.finite && hotPeak <= 1.0f && f.peak <= 1.0f, "Saturation 0 mit Resonance 100 %, Drive 30 dB und allen neuen Reglern am Anschlag: endlich, Spitze "
                                                             + juce::String (hotPeak, 3) + " und " + juce::String (f.peak, 3));

        // Reported ending of the effect version: below about 78% saturation, the filter never oscillates itself
        FilterlaborProcessor fx (true);
        auto setFx = [&fx] (const char* id, float v) { auto* q = fx.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        setFx ("resonance", 1.0f);
        const bool endless = std::isinf (fx.getTailLengthSeconds());
        setFx ("saturation", 0.5f);
        const double bounded = fx.getTailLengthSeconds();
        check (endless && std::isfinite (bounded), "Ausklang als Effekt bei Resonance 100 %: mit Saturation 100 % ohne Ende, mit 50 % " + juce::String (bounded, 1) + " s");

        // Findings from the viewing of Codex (docs/codex-converted-review-2026-12-14.md) End: the cutoff of the input
        // reaches down to 5 Hz (filter movement, LFO), was calculated with 20 Hz
        setFx ("saturation", 0.75f); setFx ("cutoff", 20.0f); setFx ("droneFilterMove", 2.0f);
        const double deep = fx.getTailLengthSeconds();
        setFx ("cutoff", 80.0f); setFx ("droneFilterMove", 0.0f); setFx ("droneWidth", 0.0f); setFx ("lfoDepth", 4.0f);
        const double swept = fx.getTailLengthSeconds();
        setFx ("lfoDepth", 0.0f);
        const double still = fx.getTailLengthSeconds();
        check (std::isfinite (deep) && deep > 20.0 && swept > 20.0 && still < 0.25 * swept,
               "Ausklang bei tiefem Cutoff (Saturation 75 %, Resonance 100 %): 20 Hz mit 2 Oktaven Filterbewegung " + juce::String (deep, 1)
                   + " s, 80 Hz mit LFO 4 Oktaven " + juce::String (swept, 1) + " s, 80 Hz ohne Bewegung " + juce::String (still, 1) + " s");

        // Star: at Fade and Sparkle, the state counts first. Two values below zero are both "follow", the step from
        // "follow" to 0% is always a change (for Fade only 3 % of the control path).
        Rig g (256);
        g.proc.applyDronePreset (2, true);
        g.set ("droneFade", -0.05f); g.set ("droneAirLines", -0.02f);
        const bool stillFollows = ! g.proc.dronePresetChanged();
        g.set ("droneFade", 0.0f);
        const bool fadeStar = g.proc.dronePresetChanged();
        g.set ("droneFade", drone::follows); g.set ("droneAirLines", 0.0f);
        const bool linesStar = g.proc.dronePresetChanged();
        check (stillFollows && fadeStar && linesStar, "Stern: \"folgt\" bleibt \"folgt\" (kein Stern), der Wechsel auf 0 % setzt ihn bei Schwinden und bei Glanz");

        // the host reads "follows..." instead of a negative number
        auto* fadeParam = g.proc.apvts.getParameter ("droneFade");
        auto* linesParam = g.proc.apvts.getParameter ("droneAirLines");
        const auto textFollow = fadeParam->getText (0.0f, 32), textValue = fadeParam->getText (fadeParam->convertTo0to1 (1.5f), 32);
        const auto textLines = linesParam->getText (0.0f, 32);
        const float back = fadeParam->convertFrom0to1 (fadeParam->getValueForText ("follows Beating"));
        check (textFollow == "follows Beating" && textValue == "150 %" && textLines == "follows Air" && back == drone::follows,
               "Text fuer den Host: Schwinden \"" + textFollow + "\" und \"" + textValue + "\", Glanz \"" + textLines + "\"");
    }

    evolutionAndMutation();
    soundSurface();

    std::printf (failures == 0 ? "\nAlle Tests bestanden\n" : "\n%d Tests fehlgeschlagen\n", failures);
    return failures == 0 ? 0 : 1;
}
