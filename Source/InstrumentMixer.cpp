#include "LiveStudio.h"
#include <cmath>

using namespace juce;

namespace
{
struct Playhead final : AudioPlayHead
{
    int64 time = 0;
    double rate = 48000, bpm = 60;
    Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (true);
        info.setTimeInSamples (time);
        info.setTimeInSeconds (time / rate);
        info.setPpqPosition (time / rate * bpm / 60.);
        info.setBpm (bpm);
        info.setTimeSignature (TimeSignature { 4, 4 });
        return info;
    }
};

// All paths write their history even with zero latency so a later latency
// change never reads an uninitialised sample.
void alignPath (AudioBuffer<float>& src, AudioBuffer<float>& delay, int& head, int lag, int offset, int n)
{
    const int size = delay.getNumSamples();
    for (int c = 0; c < 2; ++c)
    {
        float* p = src.getWritePointer (c, offset);
        float* history = delay.getWritePointer (c);
        int w = head, r = (head + size - lag) % size;
        for (int i = 0; i < n; ++i)
        {
            history[w] = p[i];
            p[i] = history[r];
            if (++w == size) w = 0;
            if (++r == size) r = 0;
        }
    }
    head = (head + n) % size;
}
}

InstrumentMixer::Track::~Track()
{
    fxWindow.reset();
    window.reset();
    if (prepared) processor->releaseResources();
    if (processor) processor->setPlayHead (nullptr);
}

void InstrumentMixer::Track::prepare (double rate, int block)
{
    if (prepared) processor->releaseResources();
    prepared = false;
    playing = -1;
    heldNote = -1;
    effects.prepare (rate, block);
    if (rate <= 0 || block <= 0) return;
    balance.reset (rate, .025);
    send.reset (rate, .04);
    balance.setCurrentAndTargetValue (pan);
    send.setCurrentAndTargetValue (hall);
    audio.setSize (2, block);
    delay.setSize (2, (int) (rate * 2) + 1);
    delay.clear();
    position = 0;
    midi.ensureSize (65536);
    volume.reset (rate, .025);
    volume.setCurrentAndTargetValue (0);
    head = std::make_unique<Playhead>();
    static_cast<Playhead*> (head.get())->rate = rate;
    processor->setPlayHead (head.get());
    processor->setRateAndBufferSizeDetails (rate, block);
    processor->prepareToPlay (rate, block);
    latency = processor->getLatencySamples();
    prepared = true;
}

void InstrumentMixer::Track::run (const MidiBuffer& events, int offset, int n, const MidiBuffer& sequence, int bpm)
{
    audio.clear();
    midi.clear();
    if (failed || ! prepared) return;
    const int ch = channel;
    if (panic.exchange (false) || lastChannel != ch)
    {
        midi.addEvent (MidiMessage::allNotesOff (1), 0);
        midi.addEvent (MidiMessage::allSoundOff (1), 0);
        lastChannel = ch;
        playing = -1;
    }
    const int note = heldNote;
    if (playing != note)
    {
        if (playing >= 0) midi.addEvent (MidiMessage::noteOff (1, playing), 0);
        if (note >= 0) midi.addEvent (MidiMessage::noteOn (1, note, (uint8) 74), 0);
        playing = note;
    }
    int budget = 4000;
    for (auto e : events)
    {
        if (e.samplePosition >= offset + n) break;
        if (e.samplePosition < offset || e.numBytes < 1 || e.numBytes > 3 || e.data[0] >= 0xf0
            || (e.data[0] & 15) != ch - 1) continue;
        if (--budget < 0) { panic = true; break; }
        auto message = e.getMessage();
        message.setChannel (1);
        midi.addEvent (message, e.samplePosition - offset);
    }
    // Sequenced notes already belong to this instrument. External MIDI is
    // routed by its input channel above, including shared-channel layers.
    midi.addEvents (sequence, 0, n, 0);
    static_cast<Playhead*> (head.get())->bpm = bpm;
    AudioBuffer<float> part (audio.getArrayOfWritePointers(), 2, n);
    int instrumentLatency = 0;
    try
    {
        const ScopedTryLock guard (processor->getCallbackLock());
        if (! guard.isLocked() || processor->isSuspended()) { panic = true; return; }
        processor->processBlock (part, midi);
        static_cast<Playhead*> (head.get())->time += n;
        instrumentLatency = processor->getLatencySamples();
        if (! isPositiveAndBelow (instrumentLatency, delay.getNumSamples())) failed = true;
    }
    catch (...) { failed = true; }
    for (int c = 0; c < 2; ++c)
    {
        auto* p = part.getReadPointer (c);
        for (int i = 0; i < n; ++i)
            if (! std::isfinite (p[i]) || std::abs (p[i]) > 64) { failed = true; break; }
    }
    if (! failed)
    {
        const int combined = instrumentLatency + effects.process (part);
        if (! isPositiveAndBelow (combined, delay.getNumSamples())) failed = true;
        else latency = combined;
    }
    if (failed) { audio.clear(); delay.clear(); latency = 0; return; }
    effects.meterOutput (part, false);
}

InstrumentMixer::InstrumentMixer (Vst3Library& l) : library (l) {}
InstrumentMixer::~InstrumentMixer() { cancelPendingUpdate(); }

void InstrumentMixer::prepare (double newRate, int newBlock)
{
    {
        const ScopedLock l (graph);
        ready = false;
        pendingRate = newRate;
        pendingSize = newBlock;
    }
    if (MessageManager::existsAndIsCurrentThread()) { cancelPendingUpdate(); handleAsyncUpdate(); }
    else triggerAsyncUpdate();
}

void InstrumentMixer::handleAsyncUpdate()
{
    const ScopedLock l (graph);
    block = pendingSize;
    rate = pendingRate;
    sequencer.prepare (rate, block);
    dryPosition = 0;
    dryDelay.setSize (2, (int) (rate * 2) + 1);
    dryDelay.clear();
    tail = 0;
    if (rate > 0 && block > 0)
    {
        wet.setSize (2, block);
        room.prepare (rate);
    }
    for (auto& t : tracks) if (t) t->prepare (rate, block);
    ready = rate > 0 && block > 0;
}

void InstrumentMixer::process (AudioBuffer<float>& b, const MidiBuffer& events, int synthLatency, const ReverbParams& reverb)
{
    if (! channelMask.load()) return;
    const ScopedTryLock l (graph);
    if (! l.isLocked() || ! ready) return;
    bool anySolo = false;
    for (auto& t : tracks) if (t && t->solo && ! t->failed) anySolo = true;
    for (int start = 0; start < b.getNumSamples(); start += block)
    {
        const int n = jmin (block, b.getNumSamples() - start);
        int longest = synthLatency;
        sequencer.render (n);
        for (int i = 0; i < capacity; ++i) if (auto* t = at (i))
        {
            t->run (events, start, n, sequencer.midi (i), sequencer.tempo());
            if (! t->failed) longest = jmax (longest, t->latency.load());
        }
        alignPath (b, dryDelay, dryPosition, longest - synthLatency, start, n);
        wet.clear();
        auto* left = b.getWritePointer (0, start);
        auto* right = b.getWritePointer (1, start);
        auto* sendL = wet.getWritePointer (0);
        auto* sendR = wet.getWritePointer (1);
        for (auto& t : tracks) if (t && ! t->failed)
        {
            alignPath (t->audio, t->delay, t->position, longest - t->latency.load(), 0, n);
            const bool silent = t->muted || (anySolo && ! t->solo);
            t->volume.setTargetValue (silent ? 0.f : Decibels::decibelsToGain (t->level.load()));
            t->balance.setTargetValue (t->pan);
            t->send.setTargetValue (t->hall);
            const auto* lIn = t->audio.getReadPointer (0);
            const auto* rIn = t->audio.getReadPointer (1);
            float peak = 0;
            for (int i = 0; i < n; ++i)
            {
                const float gain = t->volume.getNextValue(), pan = t->balance.getNextValue(), hall = t->send.getNextValue();
                const float l = lIn[i] * gain * jmin (1.f, 1.f - pan);
                const float r = rIn[i] * gain * jmin (1.f, 1.f + pan);
                peak = jmax (peak, std::abs (l), std::abs (r));
                left[i] += l * (1.f - hall);
                right[i] += r * (1.f - hall);
                sendL[i] += l * hall;
                sendR[i] += r * hall;
            }
            if (peak > t->peak) t->peak = peak;
        }

        // All instruments share the ambient room settings, with their own return.
        // This keeps held MIDI notes and their tails outside the Conductor crossfade.
        if (wet.getMagnitude (0, n) > 0.f)
            tail = (int64_t) (rate * (1.5 * reverb.decay + 2.));
        if (tail > 0 || room.level() > 1.e-6f)
        {
            if (! reverb.freeze && tail > 0) tail -= n;
            auto p = reverb;
            p.mix = 1.f;
            room.process (sendL, sendR, n, p);
            b.addFrom (0, start, wet, 0, 0, n);
            b.addFrom (1, start, wet, 1, 0, n);
        }
    }
}

InstrumentMixer::Track* InstrumentMixer::find (const String& token) const
{
    for (auto& t : tracks) if (t && t->token == token) return t.get();
    return nullptr;
}

void InstrumentMixer::updateRouting()
{
    unsigned mask = 0;
    for (auto& t : tracks) if (t) mask |= 1u << t->channel.load();
    channelMask = mask;
    ++revision;
}

Result InstrumentMixer::build (std::unique_ptr<Track>& out, const PluginDescription& desc, const MemoryBlock& data)
{
    if (! desc.isInstrument || rate <= 0 || block <= 0) return Result::fail ("Select a VST3 instrument and an audio device.");
    String error;
    auto fx = library.create (desc, rate, block, error);
    if (! fx) return Result::fail (error);
    auto layout = fx->getBusesLayout();
    if (layout.outputBuses.isEmpty() || ! fx->acceptsMidi()) return Result::fail ("Requires MIDI and stereo output.");
    for (auto& bus : layout.inputBuses) bus = AudioChannelSet::disabled();
    for (auto& bus : layout.outputBuses) bus = AudioChannelSet::disabled();
    layout.outputBuses.set (0, AudioChannelSet::stereo());
    if (! fx->setBusesLayout (layout)) return Result::fail ("Unsupported stereo layout.");
    if (data.getSize()) fx->setStateInformation (data.getData(), (int) data.getSize());
    if (fx->getBusesLayout() != layout) return Result::fail ("Unsupported instrument outputs.");
    auto slot = std::make_unique<Track>();
    slot->processor = std::move (fx);
    slot->description = desc;
    slot->prepare (rate, block);
    out = std::move (slot);
    return Result::ok();
}

Result InstrumentMixer::add (const PluginDescription& desc)
{
    for (int i = 0; i < capacity; ++i) if (! at (i))
    {
        std::unique_ptr<Track> incoming;
        auto result = build (incoming, desc, {});
        if (result.failed()) return result;
        incoming->channel = i + 1;
        const ScopedLock l (graph);
        tracks[(size_t) i] = std::move (incoming);
        updateRouting();
        return Result::ok();
    }
    return Result::fail ("All instrument tracks are occupied.");
}

void InstrumentMixer::remove (int i)
{
    if (! at (i)) return;
    std::unique_ptr<Track> old;
    const ScopedLock l (graph);
    old.swap (tracks[(size_t) i]);
    auto next = sequencer.score();
    next.clips[(size_t) i].count = 0;
    sequencer.set (next);
    updateRouting();
    if (! channelMask && ready) { room.reset(); tail = 0; dryDelay.clear(); }
}

void InstrumentMixer::open (int i)
{
    if (auto* t = at (i))
        showPluginEditor (t->window, t->description.name, *t->processor);
}

void InstrumentMixer::closeEditors()
{
    for (auto& t : tracks) if (t)
    {
        t->window.reset();
        t->fxWindow.reset();
        t->effects.closeEditors();
    }
}
void InstrumentMixer::panic()
{
    sequencer.stop();
    for (auto& t : tracks) if (t) { t->heldNote = -1; t->panic = true; }
}

std::unique_ptr<XmlElement> InstrumentMixer::snapshot() const
{
    auto xml = std::make_unique<XmlElement> ("FilterlaborInstruments");
    xml->setAttribute ("version", 3);
    for (int i = 0; i < capacity; ++i) if (auto* t = at (i))
    {
        auto* node = xml->createNewChildElement ("Track");
        node->setAttribute ("index", i);
        node->setAttribute ("channel", t->channel.load());
        node->setAttribute ("level", t->level.load());
        node->setAttribute ("mute", t->muted.load());
        node->setAttribute ("solo", t->solo.load());
        node->setAttribute ("pan", t->pan.load());
        node->setAttribute ("hall", t->hall.load());
        node->addChildElement (t->effects.snapshot().release());
        node->addChildElement (t->description.createXml().release());
        MemoryBlock data;
        t->processor->getStateInformation (data);
        node->setAttribute ("data", data.toBase64Encoding());
    }
    xml->addChildElement (sequencer.score().snapshot().release());
    return xml;
}

Result InstrumentMixer::restore (const XmlElement& xml)
{
    const auto bad = Result::fail ("Invalid instrument bank or missing instrument.");
    const int version = xml.getIntAttribute ("version");
    if (! xml.hasTagName ("FilterlaborInstruments") || (version < 1 || version > 3)
        || xml.getNumChildElements() > capacity + (version == 3 ? 1 : 0)) return bad;
    auto* sequence = xml.getChildByName ("Sequencer");
    if ((version == 3) != (sequence != nullptr)) return bad;
    MidiSequencer::Score next;
    unsigned allowed = 0;
    Bank staged;
    const auto paths = library.bundles();
    for (auto* node : xml.getChildIterator())
    {
        if (node == sequence) continue;
        int i = node->getIntAttribute ("index", -1), channel = node->getIntAttribute ("channel");
        double level = node->getDoubleAttribute ("level", -100.);
        const double pan = node->getDoubleAttribute ("pan"), hall = node->getDoubleAttribute ("hall");
        if (! std::isfinite (pan) || std::abs (pan) > 1 || ! std::isfinite (hall) || hall < 0 || hall > 1) return bad;
        auto* description = node->getChildByName ("PLUGIN");
        PluginDescription d;
        MemoryBlock data;
        if (! node->hasTagName ("Track") || ! isPositiveAndBelow (i, capacity) || staged[(size_t) i]
            || channel < 1 || channel > 16 || ! std::isfinite (level) || level < -60 || level > 0
            || ! description || ! d.loadFromXml (*description) || ! paths.contains (d.fileOrIdentifier)
            || ! data.fromBase64Encoding (node->getStringAttribute ("data"))) return bad;
        auto available = library.inspect (d.fileOrIdentifier);
        auto match = std::find_if (available.begin(), available.end(), [&] (auto* p) { return p->uniqueId == d.uniqueId; });
        if (match == available.end()) return bad;
        auto& t = staged[(size_t) i];
        auto result = build (t, **match, data);
        if (result.failed()) return result;
        allowed |= 1u << i;
        if (version >= 2)
        {
            const auto* fx = node->getChildByName ("MasterRack");
            if (! fx) return bad;
            result = t->effects.restore (*fx);
            if (result.failed()) return result;
        }
        t->level = (float) level;
        t->pan = (float) pan;
        t->hall = (float) hall;
        t->balance.setCurrentAndTargetValue ((float) pan);
        t->send.setCurrentAndTargetValue ((float) hall);
        t->solo = node->getBoolAttribute ("solo");
        t->channel = channel;
        t->muted = node->getBoolAttribute ("mute");
    }
    if (sequence && next.read (*sequence, allowed).failed()) return bad;
    const ScopedLock l (graph);
    sequencer.stop();
    sequencer.set (next);
    tracks.swap (staged);
    updateRouting();
    if (ready) { room.reset(); tail = 0; dryDelay.clear(); }
    return Result::ok();
}
