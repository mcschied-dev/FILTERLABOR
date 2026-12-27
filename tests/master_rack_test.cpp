#include "PluginEditor.h"
#include "MasterRackView.h"
#include "EncoderProtocol.h"
#include <CoreFoundation/CFRunLoop.h>
#include <cstdio>
#include <iostream>
#include <cmath>

using namespace juce;

static int failures;
static void check (bool ok, const String& msg)
{
    std::printf ("%s  %s\n", ok ? "OK" : "FAIL", msg.toRawUTF8());
    if (! ok) ++failures;
}

struct Probe final : AudioPluginInstance
{
    explicit Probe (float multiplier, float offset = 0, int delay = 0)
        : AudioPluginInstance (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                                .withOutput ("Out", AudioChannelSet::stereo(), true)),
          gain (multiplier), add (offset) { setLatencySamples (delay); }
    float gain, add;
    int samples = 0, maxBlock = 0;
    float history[2] {};
    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override
    {
        maxBlock = jmax (maxBlock, b.getNumSamples());
        samples += b.getNumSamples();
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                float v = b.getSample (c, i);
                if (getLatencySamples()) std::swap (v, history[c]);
                b.setSample (c, i, v * gain + add);
            }
    }
    void fillInPluginDescription (PluginDescription&) const override {}
    const String getName() const override { return "Probe"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

static void sequenceTests()
{
    MidiSequencer seq;
    seq.prepare (44100, 509);
    check (seq.start().failed(), "empty sequencer cannot start");
    MidiSequencer::Score s;
    s.bpm = 113;
    s.bars = 1;
    s.clips[0].add ({ 0, 60, 16, 49 });
    s.clips[0].add ({ 0, 64, 3, 73 });
    s.clips[1].add ({ 3, 67, 2, 45 });
    auto invalid = s;
    invalid.clips[0].add ({ 1, 60, 1, 36 });
    check (seq.set (invalid).failed() && seq.score().empty(), "reject overlapping identical pitches");
    check (seq.set (s).wasOk() && seq.start().wasOk(), "start sequencer");
    const double interval = 44100. * 15. / s.bpm;
    int64 time = 0;
    int attacks = 0, transitions = 0, layer = 0;
    bool correct = true;
    while (time < interval * 16 * 50)
    {
        const int n = (time % 2 == 0 ? 509 : 233);
        seq.render (n);
        for (auto e : seq.midi (0))
        {
            auto msg = e.getMessage();
            if (msg.isNoteOn() && msg.getNoteNumber() == 60)
            {
                correct &= time + e.samplePosition == std::llround (interval * 16 * attacks);
                correct &= msg.getVelocity() == 49 && attacks == transitions;
                ++attacks;
            }
            if (msg.isNoteOff() && msg.getNoteNumber() == 60) ++transitions;
            if (msg.isNoteOn() && msg.getNoteNumber() == 64) correct &= msg.getVelocity() == 73;
        }
        for (auto e : seq.midi (1))
            if (e.getMessage().isNoteOn())
            {
                correct &= time + e.samplePosition == std::llround (interval * (16 * layer + 3));
                ++layer;
            }
        time += n;
    }
    check (correct && attacks >= 50 && layer == 50, "sample offsets, velocity, chords and 50 loops without drift");
    seq.stop();
    seq.render (200);
    check (! seq.playing() && seq.midi (0).getNumEvents() >= 1 && (*seq.midi (0).begin()).getMessage().isNoteOff(),
           "stop releases sequenced notes");
    s.bpm = 60;
    s.loop = false;
    s.bars = 15;
    seq.set (s);
    seq.start();
    seq.render (440);
    check (seq.midi (0).getNumEvents() == 2, "play chord at start");
    s.clips[0].remove (1);
    seq.set (s);
    seq.render (100);
    check (seq.midi (0).getNumEvents() == 1 && (*seq.midi (0).begin()).getMessage().getNoteNumber() == 64
           && (*seq.midi (0).begin()).getMessage().isNoteOff(), "edit releases deleted note, preserves other held note");
    int left = 60 * 44100 - 540;
    while (left > 0) { const int n = jmin (left, 509); seq.render (n); left -= n; }
    check (seq.playing(), "one-shot runs through the final sample");
    seq.render (1);
    check (! seq.playing() && seq.position() == 0, "one-shot ends at exactly 60 seconds");
    seq.start();
    seq.render (512);
    seq.prepare (96000, 960);
    check (! seq.playing() && seq.score().bars == 15, "device change disarms playback and retains score");
}

static void unitTests()
{
    sequenceTests();
    MasterRack r;
    r.prepare (48000, 64);
    AudioBuffer<float> b (2, 1025);
    auto render = [&]
    {
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            b.setSample (0, i, .25f);
            b.setSample (1, i, -.25f);
        }
        r.process (b);
        return b.getSample (0, 1024);
    };
    check (render() == .25f && b.getSample (1, 0) == -.25f, "empty rack is transparent");
    auto first = std::make_unique<Probe> (2);
    auto* p = first.get();
    r.insert (std::move (first), {});
    r.insert (std::make_unique<Probe> (1, .25f), {});
    check (render() == .75f && p->samples == 1025 && p->maxBlock <= 64, "serial effects, oversized callback split");
    r.move (0, 1);
    check (render() == 1, "reorder changes signal flow");
    r.bypass (1, true);
    check (render() == .5f && b.getSample (0, 0) > .99f, "smoothed slot bypass");
    r.bypassAll = true;
    check (render() == .25f, "global bypass");
    r.remove (1);
    r.remove (0);
    r.bypassAll = false;
    auto delayed = std::make_unique<Probe> (1);
    auto* latencyProbe = delayed.get();
    r.insert (std::move (delayed), {});
    latencyProbe->setLatencySamples (1);
    check (r.latency (0) == 1 && std::abs (r.latencyMs() - 1.0 / 48) < 1.e-6, "dynamic latency change");
    r.bypass (0, true);
    b.clear();
    b.setSample (0, 799, 1);
    check (r.process (b) == 1, "bypassed rack reports applied latency to mixer");
    check (b.getSample (0, 800) == 1 && b.getSample (0, 799) == 0, "delayed dry path in bypass");
    r.remove (0);
    r.insert (std::make_unique<Probe> (NAN), {});
    check (render() == .25f && r.fault (0), "invalid samples isolate the slot");
    auto invalid = r.snapshot();
    check (r.restore (*invalid).failed() && r.size() == 1 && r.fault (0), "failed load leaves rack intact");
    r.remove (0);
    r.trimDb = -6;
    auto saved = r.snapshot();
    r.trimDb = 0;
    check (r.restore (*saved).wasOk() && std::abs (render() - .1253f) < .001f, "input trim round trip");
    r.release();
    check (render() == .25f, "device stopped");
    r.prepare (44100, 128);
    check (std::abs (render() - .1253f) < .001f, "device restarted");
    PluginDescription instrument;
    instrument.isInstrument = true;
    check (r.add (instrument).failed() && r.size() == 0, "reject instruments on master bus");

    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_VST3);
    auto synth = std::make_unique<FilterlaborProcessor>();
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Standalone);
    auto app = std::make_unique<FilterlaborProcessor>();
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Undefined);
    check (! synth->masterRack && app->masterRack != nullptr, "standalone only");
    if (! app->masterRack) return;
    app->setRateAndBufferSizeDetails (48000, 256);
    app->prepareToPlay (48000, 256);
    {
        TemporaryFile folder;
        FilterlaborProcessor::setUserDronePresetFolder (folder.getFile().getChildFile ("Drone-Presets"));
        auto& studio = *app->studio;
        auto& v = studio.profile.video;
        v.particles = true;
        v.particleColour = 3;
        v.animate = false;
        check (studio.save ("Veil").wasOk(), "save particle profile");
        v = {};
        check (studio.load ("Veil").wasOk() && v.particles && v.particleColour == 3 && ! v.animate,
               "particle source and palette survive profile recall");
        auto file = studio.directory().getChildFile ("Veil.fllive");
        auto xml = parseXML (file);
        if (xml)
        {
            xml->setAttribute ("particleColour", 12);
            check (xml->writeTo (file) && studio.load ("Veil").failed() && v.particleColour == 3, "reject invalid palette");
            xml->removeAttribute ("particleColour");
            xml->removeAttribute ("particles");
            check (xml->writeTo (file) && studio.load ("Veil").wasOk() && ! v.particles && ! v.animate,
                   "legacy still profile keeps original artwork mode");
        }
        particle::Frame gesture;
        gesture.colour = 4;
        gesture.pointerPull = .8f;
        gesture.seconds = 32.;
        studio.broadcast.ambientFrame (gesture);
        const auto follow = studio.broadcast.particleFrame (0);
        check (follow.colour == 4 && follow.pointerPull > .5f && follow.seconds >= 32.
               && studio.broadcast.particleFrame (2).colour == 2, "follow Ambient or pin a palette");
        auto panel = makeLivePanel (*app, 2);
        auto* menu = dynamic_cast<ActionDrop*> (panel->findChildWithID ("videoQuality"));
        auto* slider = dynamic_cast<Slider*> (panel->findChildWithID ("videoBitrate"));
        check (menu && slider, "broadcast controls");
        if (menu && slider)
        {
            PopupMenu items;
            menu->onBuildMenu (items);
            check (items.getNumItems() == 5, "four resolutions and lower bandwidth 720p");
            for (auto [id, height, kbps] : { std::array { 1, 720, 4000 }, { 2160, 2160, 42000 },
                                              { 1440, 1440, 21000 }, { 720, 720, 8000 }, { 1080, 1080, 14000 } })
            {
                menu->onChoose (id);
                check (v.valid() && v.height == height && v.kbps == kbps && slider->getValue() == kbps,
                       "selected video preset " + String (height) + " at " + String (kbps));
                const String name = "Stream " + String (kbps);
                check (studio.save (name).wasOk(), "save resolution");
                v = {};
                check (studio.load (name).wasOk() && v.height == height && v.kbps == kbps, "recall resolution and bitrate");
            }
        }
        check (! encoder::validVideo (2160, 10999) && ! encoder::validVideo (2160, 50001)
               && ! encoder::validVideo (1440, 6999) && ! encoder::validVideo (1440, 30001)
               && ! encoder::validVideo (1800, 21000), "reject unsupported broadcast settings");
        FilterlaborProcessor::setUserDronePresetFolder ({});
    }
    auto& gain = *app->apvts.getParameter ("gain");
    gain.setValueNotifyingHost (gain.convertTo0to1 (-5.63190365f));
    const auto originalGain = app->globalGainDb();
    app->masterRack->trimDb = -3;
    auto profile = parseXML (app->masterProfile()->toString());
    gain.setValueNotifyingHost (gain.convertTo0to1 (-18.f));
    check (profile && app->loadMasterProfile (*profile).wasOk() && app->globalGainDb() == originalGain
           && app->masterRack->trimDb == -3.f, "profile restores full precision gain separately from trim");
    gain.setValueNotifyingHost (gain.convertTo0to1 (originalGain + .00002f));
    check (app->globalGainDb() != originalGain && app->loadMasterProfile (*profile).wasOk()
           && app->globalGainDb() == originalGain, "profile restores even sub-threshold gain differences");
    auto legacy = app->masterRack->snapshot();
    gain.setValueNotifyingHost (gain.convertTo0to1 (-18.f));
    check (! legacy->hasAttribute ("globalGainDb") && app->loadMasterProfile (*legacy).wasOk()
           && app->globalGainDb() == -18.f, "legacy profile preserves gain");
    app->masterRack->trimDb = 0;
    for (auto bad : { "", "-36.1", "12.1", "nan", "inf", "0x04", "-5dB" })
    {
        profile->setAttribute ("globalGainDb", bad);
        check (app->loadMasterProfile (*profile).failed() && app->globalGainDb() == -18.f
               && app->masterRack->trimDb == 0.f, "invalid gain keeps existing state");
    }
    profile->setAttribute ("globalGainDb", 0.0);
    profile->createNewChildElement ("Slot");
    check (app->loadMasterProfile (*profile).failed() && app->globalGainDb() == -18.f,
           "missing plug-in does not apply gain");
    app->masterRack->insert (std::make_unique<Probe> (0, 4), {});
    MidiBuffer midi;
    app->processBlock (b, midi);
    check (b.getSample (0, 0) > .9f && b.getMagnitude (0, 1025) <= 1 && app->masterRack->guard,
           "processor protection and meters after the rack");
    app->masterRack->monitorMuted = true;
    app->prepareToPlay (48000, 256);
    app->masterRack->peaks[0] = 0;
    app->processBlock (b, midi);
    check (b.getMagnitude (0, 1025) == 0 && app->masterRack->peaks[0] > .9f, "silent monitor from first block with live meter");
    app->masterRack->monitorMuted = false;
    app->processBlock (b, midi);
    // SmoothedValue advances one sample before applying each gain.
    const auto peak = app->masterRack->peaks[0].load();
    check (std::abs (b.getSample (0, 0) - peak / 16800.f) < 1.e-6f
           && std::abs (b.getSample (0, 1024) - peak * 1025.f / 16800.f) < 1.e-5f, "monitor fades in");
    MemoryBlock state;
    app->getStateInformation (state);
    app->setStateInformation (state.getData(), (int) state.getSize());
    check (app->masterRack->previous != nullptr, "session offered for explicit recall");
    app->releaseResources();
}

static void draw (Component& c, const File& f)
{
    c.setVisible (true);
    auto image = c.createComponentSnapshot (c.getLocalBounds());
    FileOutputStream out (f);
    out.setPosition (0);
    out.truncate();
    check (out.openedOk() && PNGImageFormat().writeImageToStream (image, out), f.getFileName());
}

// Exercise recall of an actual edit, not just factory states. Keep the
// test tone well below the limiter and measure after the lookahead has filled.
static void editedLimiter (const PluginDescription& desc)
{
    MasterRack r;
    r.prepare (48000, 256);
    String error;
    auto fx = r.library.create (desc, 48000, 256, error);
    if (! fx) { check (false, error); return; }
    AudioProcessorParameter* gain = nullptr;
    for (auto* p : fx->getParameters())
        if (p->getName (64).equalsIgnoreCase ("Gain")) { gain = p; break; }
    if (! gain) { check (false, "Pro-L 2 gain parameter"); return; }
    if (r.insert (std::move (fx), desc).failed()) { check (false, "Pro-L 2 insert"); return; }
    AudioBuffer<float> signal (2, 256);
    auto measure = [&]
    {
        float peak = 0;
        for (int block = 0; block < 180; ++block)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i)
                    signal.setSample (ch, i, .005f * std::sin (.02f * (block * 256 + i)));
            r.process (signal);
            if (block > 140) peak = jmax (peak, signal.getMagnitude (0, 256));
        }
        return peak;
    };
    gain->setValueNotifyingHost (0.f);
    const auto reference = measure();
    gain->setValueNotifyingHost (.15f);
    const auto edited = measure();
    TemporaryFile profile (".flrack");
    check (r.snapshot()->writeTo (profile.getFile()), "save edited limiter profile");
    gain->setValueNotifyingHost (0.f);
    measure();
    auto xml = parseXML (profile.getFile());
    check (xml && r.restore (*xml).wasOk(), "load edited limiter profile");
    const auto recalled = measure();
    check (reference > 0 && edited > reference * 1.05f && std::abs (recalled - edited) < .001f * edited,
           "Pro-L 2 gain, original / edited / recalled peaks  " + String (reference, 6) + " / "
           + String (edited, 6) + " / " + String (recalled, 6));
}

static void smoke (bool editors, File preview)
{
    MasterRack r;
    r.prepare (48000, 256);
    auto result = r.addBroadcastChain();
    check (result.wasOk(), "Broadcast chain " + result.getErrorMessage());
    if (result.failed()) return;
    for (int i = 0; i < r.size(); ++i)
    {
        std::printf ("   %s   %d samples\n", r.name (i).toRawUTF8(), r.latency (i));
        if (editors)
        {
            r.openEditor (i);
            bool native = false;
            for (int w = 0; w < TopLevelWindow::getNumTopLevelWindows(); ++w)
                if (auto* window = dynamic_cast<DocumentWindow*> (TopLevelWindow::getTopLevelWindow (w)))
                    if (window->getName() == r.name (i) && window->isVisible())
                        native = dynamic_cast<AudioProcessorEditor*> (window->getContentComponent()) != nullptr
                              && dynamic_cast<GenericAudioProcessorEditor*> (window->getContentComponent()) == nullptr;
            check (native, "native editor " + r.name (i));
        }
    }
    AudioBuffer<float> b (2, 256);
    auto testSignal = [&]
    {
        float peak = 0;
        for (int block = 0; block < 400; ++block)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 256; ++s)
                    b.setSample (ch, s, .1f * std::sin (.02f * (s + block * 256)));
            r.process (b);
            peak = jmax (peak, b.getMagnitude (0, 256));
        }
        for (int i = 0; i < r.size(); ++i) check (! r.fault (i), "valid samples " + r.name (i));
        check (peak > .01f && std::isfinite (peak), "non-silent output, peak " + String (peak, 4));
    };
    testSignal();
    r.closeEditors();
    r.trimDb = -3;
    r.bypass (1, true);
    auto xml = parseXML (r.snapshot()->toString());
    check (xml != nullptr && xml->getNumChildElements() == 4, "four serialized processors");
    if (! xml) return;
    for (auto* child : xml->getChildIterator())
        check (child->getStringAttribute ("data").length() > 32, "VST3 processor state stored");
    PluginDescription limiter;
    if (limiter.loadFromXml (*xml->getChildElement (2)->getChildByName ("PLUGIN"))) editedLimiter (limiter);
    XmlElement missing (*xml);
    missing.getChildElement (3)->getChildByName ("PLUGIN")->setAttribute ("file", "/missing/Test.vst3");
    check (r.restore (missing).failed() && r.size() == 4 && r.bypassed (1), "missing last plug-in preserves live chain");
    auto loaded = r.restore (*xml);
    check (loaded.wasOk() && r.size() == 4 && r.trimDb == -3 && r.bypassed (1), "real profile " + loaded.getErrorMessage());
    if (preview != File())
    {
        AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Standalone);
        auto app = std::make_unique<FilterlaborProcessor>();
        AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Undefined);
        app->setRateAndBufferSizeDetails (48000, 256);
        app->prepareToPlay (48000, 256);
        app->apvts.state.setProperty ("ambientView", false, nullptr);
        app->apvts.state.setProperty ("uiTab", 1, nullptr);
        app->applyDronePreset (dronePresets::first, true);
        std::unique_ptr<AudioProcessorEditor> ed (app->createEditor());
        draw (*ed, preview.getChildFile ("studio.png"));
        auto& rack = *app->masterRack;
        check (rack.restore (*xml).wasOk(), "rack restored inside standalone processor");
        rack.bypass (1, false);
        MidiBuffer midi;
        for (int i = 0; i < 1200; ++i) app->processBlock (b, midi);
        check (rack.peaks[0] > .0001f && rack.peaks[1] > .0001f && ! rack.guard, "drone through master");
        auto panel = makeMasterPanel (*app);
        draw (*panel, preview.getChildFile ("rack.png"));
        app->releaseResources();
    }
    r.prepare (44100, 128);
    testSignal();
    r.release();
}

static bool addInstalled (InstrumentMixer& mix, Vst3Library& library, const String& name, MasterRack* fx = nullptr)
{
    for (auto file : library.bundles())
    {
        if (File (file).getFileNameWithoutExtension() != name) continue;
        auto plugins = library.inspect (file);
        for (auto* desc : plugins) if (desc->isInstrument == (fx == nullptr))
        {
            auto result = fx ? fx->add (*desc) : mix.add (*desc);
            if (result.failed()) std::cerr << result.getErrorMessage() << std::endl;
            return result.wasOk();
        }
    }
    return false;
}

static void studioTest (File dir, bool withInstrument)
{
    check (dir.createDirectory().wasOk(), "studio output directory");
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Standalone);
    auto app = std::make_unique<FilterlaborProcessor>();
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Undefined);
    auto& studio = *app->studio;
    auto& mix = studio.instruments;
    app->masterRack->monitorMuted = true;
    app->setRateAndBufferSizeDetails (96000, 960);
    app->prepareToPlay (96000, 960);
    AudioBuffer<float> b (2, 960);
    MidiBuffer midi;
    if (withInstrument)
    {
        auto& library = app->masterRack->library;
        bool loaded = addInstalled (mix, library, "FabFilter Twin 3");
        check (loaded && mix.routes (1), "real instrument routes MIDI");
        if (! loaded) return;
        auto* track = mix.at (0);
        track->channel = 3;
        track->level = -22;
        mix.updateRouting();
        midi.addEvent (MidiMessage::noteOn (3, 48, (uint8) 74), 320);
        for (int i = 0; i < 120; ++i) app->processBlock (b, midi);
        check (track->peak > .00001f && ! track->failed && ! mix.routes (1), "instrument produces audio over MIDI");
        midi.clear();
        auto legacy = mix.snapshot();
        legacy->setAttribute ("version", 1);
        legacy->removeChildElement (legacy->getChildByName ("Sequencer"), true);
        auto* entry = legacy->getFirstChildElement();
        for (auto key : { "pan", "solo", "hall" }) entry->removeAttribute (key);
        entry->removeChildElement (entry->getChildByName ("MasterRack"), true);
        check (mix.restore (*legacy).wasOk() && mix.at (0)->pan == 0 && mix.at (0)->hall == 0
               && ! mix.at (0)->solo && ! mix.at (0)->effects.size(), "v1 bank retains original dry balance");
        track = mix.at (0);
        auto& fx = track->effects;
        if (! addInstalled (mix, library, "FabFilter Pro-Q 4", &fx)
            || ! addInstalled (mix, library, "FabFilter Pro-L 2", &fx)
            || ! addInstalled (mix, library, "FabFilter Twin 3"))
        {
            check (false, "load separate track effects and second layer");
            return;
        }
        auto* other = mix.at (1);
        other->channel = 3;
        other->pan = 1;
        track->pan = -1;
        track->solo = true;
        mix.updateRouting();
        ReverbParams hall;
        auto renderMix = [&] (int blocks)
        {
            float peak = 0;
            for (int i = 0; i < blocks; ++i)
            {
                b.clear();
                mix.process (b, midi, 0, hall);
                midi.clear();
                peak = jmax (peak, b.getMagnitude (0, b.getNumSamples()));
            }
            return peak;
        };
        midi.addEvent (MidiMessage::noteOn (3, 48, (uint8) 74), 320);
        renderMix (40);
        check (track->latency > 0 && track->latency == track->processor->getLatencySamples() + fx.latency (0) + fx.latency (1)
               && ! fx.fault (0) && ! fx.fault (1), "real instrument and insert latency");
        check (b.getMagnitude (0, 0, 960) > .00001f && b.getMagnitude (1, 0, 960) == 0,
               "hard left solo silences the other MIDI layer");
        track->solo = false;
        renderMix (10);
        check (b.getMagnitude (1, 0, 960) > .00001f && other->effects.size() == 0
               && app->masterRack->size() == 0, "same channel, independent FX and master");
        track->muted = other->muted = true;
        renderMix (10);
        check (renderMix (5) == 0, "mute both dry paths");
        track->muted = false;
        track->hall = 1;
        renderMix (50);
        track->muted = true;
        renderMix (10);
        check (renderMix (10) > .000001f, "instrument feeds the room and reverb decays past mute");
        track->muted = false;
        track->solo = true;
        track->pan = -.25f;
        track->hall = .375f;
        fx.trimDb = -3;
        fx.bypass (1, true);
        const auto globalGain = app->globalGainDb();
        TemporaryFile fxFile (".flfx");
        check (fx.snapshot()->writeTo (fxFile.getFile()), "save reusable FX profile");
        auto copied = parseXML (fxFile.getFile());
        check (copied && other->effects.restore (*copied).wasOk() && other->effects.size() == 2
               && other->effects.bypassed (1) && other->effects.trimDb == -3 && app->globalGainDb() == globalGain
               && other->effects.token (0) != fx.token (0), "copy FX to second layer without changing global gain");
        other->effects.remove (1);
        other->effects.remove (0);
        other->effects.trimDb = 0;
        auto invalid = mix.snapshot();
        invalid->getFirstChildElement()->setAttribute ("hall", 2);
        check (mix.restore (*invalid).failed() && mix.at (0) == track, "reject malformed mix atomically");
        invalid = mix.snapshot();
        invalid->getFirstChildElement()->getChildByName ("MasterRack")->setAttribute ("trim", 100);
        check (mix.restore (*invalid).failed() && mix.at (0) == track, "reject malformed FX atomically");
        mix.panic();
        auto& seq = mix.sequencer;
        auto roll = makeSequencerView (mix);
        auto gesture = [&] (juce::Point<float> start, juce::Point<float> end, bool right = false)
        {
            auto event = [&] (juce::Point<float> at)
            {
                return MouseEvent (Desktop::getInstance().getMainMouseSource(), at,
                    ModifierKeys (right ? ModifierKeys::rightButtonModifier : ModifierKeys::leftButtonModifier),
                    1.f, 0.f, 0.f, 0.f, 0.f, roll.get(), roll.get(), Time::getCurrentTime(), start, Time::getCurrentTime(), 1, start != at);
            };
            roll->mouseDown (event (start));
            if (start != end) roll->mouseDrag (event (end));
            roll->mouseUp (event (end));
        };
        gesture ({ 90, 265 }, { 185, 265 });
        auto& drawn = seq.score().clips[0];
        check (drawn.count == 1 && drawn.notes[0].pitch == 60 && drawn.notes[0].length == 3, "draw a three-step C4");
        gesture ({ 90, 265 }, { 136, 221 });
        check (drawn.notes[0].pitch == 64 && drawn.notes[0].step == 1, "move note in pitch and time");
        if (auto* u = dynamic_cast<TextKnob*> (roll->findChildWithID ("seqUndo"))) u->onClick();
        check (drawn.count == 1 && drawn.notes[0].pitch == 60 && drawn.notes[0].step == 0, "undo drag");
        gesture ({ 204, 265 }, { 270, 265 });
        check (drawn.notes[0].length == 5, "resize note at right edge");
        gesture ({ 90, 265 }, { 90, 265 }, true);
        check (drawn.count == 0, "right-click deletes note");
        auto* example = dynamic_cast<TextKnob*> (roll->findChildWithID ("seqLeinen"));
        check (example != nullptr, "sequencer example control");
        if (example) example->onClick();
        check (seq.score().bars == 15 && seq.score().clips[0].count == 14 && ! seq.playing(), "load Leinen without auto-play");
        auto s = seq.score();
        s.clips[0].add ({ 0, 60, 7, 42 });
        s.clips[0].add ({ 0, 67, 12, 49 });
        s.clips[0].add ({ 9, 71, 6, 40 });
        s.clips[1].add ({ 0, 47, 10, 52 });
        check (seq.set (s).wasOk(), "independent second voice");
        const auto token = track->token;
        TemporaryFile bank (".fltracks");
        check (studio.saveTracks (bank.getFile()).wasOk(), "save instrument bank");
        mix.remove (0);
        check (! seq.score().clips[0].count && seq.score().clips[1].count, "remove only one lane");
        check (studio.loadTracks (bank.getFile()).wasOk() && mix.routes (3) && mix.at (0)
               && mix.at (0)->level == -22 && ! mix.find (token), "recall bank, mixer settings and new instance");
        check (mix.at (0) && mix.at (0)->heldNote < 0, "bank never recalls a held note");
        if (auto* saved = mix.at (0))
        {
            renderMix (1);
            check (! seq.playing() && seq.score().bars == 15 && seq.score().clips[0].count == 17
                   && seq.score().clips[1].count == 1, "restore sequencer lanes without starting");
            check (seq.start().wasOk() && renderMix (40) > .00001f && seq.playing() && ! saved->failed,
                   "real Twin 3 plays sequenced chord through track FX");
            mix.panic();
            renderMix (1);
            check (! seq.playing(), "instrument panic stops transport");
            check (saved->solo && saved->pan == -.25f && saved->hall == .375f && mix.at (1) && mix.at (1)->muted
                   && saved->effects.size() == 2 && saved->effects.bypassed (1) && saved->effects.trimDb == -3,
                   "restore layers, pan, hall, solo, trim and FX bypass");
            auto window = makeTrackWindow (*app, saved->effects, "FX");
            draw (*window->getContentComponent(), dir.getChildFile ("track-fx.png"));
        }
    }
    app->applyDronePreset (298, true);
    for (int i = 0; i < 4; ++i)
    {
        auto panel = makeLivePanel (*app, i);
        draw (*panel, dir.getChildFile ("live-" + String (i) + ".png"));
    }
    auto master = makeMasterPanel (*app);
    draw (*master, dir.getChildFile ("master.png"));
    auto& encoder = studio.broadcast;
    auto& v = studio.profile.video;
    check (encoder.start (v, 96000, {}, {}).failed(), "no YouTube start without key");
    for (int i = 0; i < 500; ++i) app->processBlock (b, midi);
    for (int source = 0; source < 5; ++source)
    {
        v.animate = source == 1;
        v.particles = source >= 2;
        constexpr int heights[] { 720, 1080, 720, 1440, 2160 };
        v.height = heights[source];
        v.kbps = encoder::qualityFor (v.height)->recommended;
        const String label = source > 2 ? "particles-" + String (v.height) : String ("particles");
        if (v.particles)
        {
            v.picture = dir.getChildFile ("absent.jpg").getFullPathName();
            auto panel = makeLivePanel (*app, 2);
            panel->setVisible (true);
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 1.8, false);
            draw (*panel, dir.getChildFile (label + ".png"));
        }
        auto file = dir.getNonexistentChildFile (v.particles ? label : v.animate ? "animation" : "image", ".mp4");
        const auto started = encoder.start (v, 96000, {}, file);
        check (started.wasOk(), "start encoder " + started.getErrorMessage());
        if (! started.wasOk()) break;
        const auto origin = Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 360; ++i)
        {
            app->processBlock (b, midi);
            if (b.getMagnitude (0, 960) != 0) { check (false, "monitor must stay silent"); break; }
            Thread::sleep (jmax (0, (int) (origin + 10 * (i + 1) - Time::getMillisecondCounterHiRes())));
        }
        encoder.stop();
        for (int i = 0; encoder.running() && i < 500; ++i) Thread::sleep (20);
        check (! encoder.running() && encoder.status().startsWith ("Saved") && ! encoder.lost()
               && file.getSize() > 50000, "recording from muted session " + encoder.status());
        check (encoder.start (v, 96000, {}, file).failed(), "never overwrite a recording");
    }
    app->releaseResources();
}

// Optional 30-second end-to-end rehearsal using the user's own files.
// No audio device, MCP socket, network destination or writes to the originals.
static void rehearsal (File preset, File profile, File movie, bool particles, int height)
{
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Standalone);
    auto app = std::make_unique<FilterlaborProcessor>();
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Undefined);
    FilterlaborProcessor::setUserDronePresetFolder (preset.getParentDirectory());
    app->masterRack->monitorMuted = true;
    app->setRateAndBufferSizeDetails (48000, 480);
    app->prepareToPlay (48000, 480);
    const auto xml = parseXML (profile);
    check (preset.hasFileExtension ("xml") && app->applyUserDronePreset (preset.getFileNameWithoutExtension(), true),
           "Recall user drone");
    check (xml && xml->hasAttribute ("globalGainDb") && app->loadMasterProfile (*xml).wasOk()
           && app->globalGainDb() == (float) xml->getDoubleAttribute ("globalGainDb"), "Recall chain and gain");
    if (failures) return;
    auto& studio = *app->studio;
    auto& encoder = studio.broadcast;
    const auto level = app->globalGainDb();
    const auto cutoff = app->apvts.getParameter ("cutoff")->getValue();
    AudioBuffer<float> audio (2, 480);
    MidiBuffer midi;
    check (studio.conductor.start ({}).wasOk(), "Start subtle mode");
    studio.profile.video.particles = particles;
    const auto* quality = encoder::qualityFor (height);
    if (! quality) { check (false, "unsupported video height"); return; }
    studio.profile.video.height = height;
    studio.profile.video.kbps = quality->recommended;
    auto started = encoder.start (studio.profile.video, 48000, {}, movie);
    check (started.wasOk(), "Start MP4 " + started.getErrorMessage());
    if (failures) return;
    const auto start = Time::getMillisecondCounterHiRes();
    bool moved = false, unchanged = true, silent = true;
    for (int i = 0; i < 3000 && encoder.running(); ++i)
    {
        if (i == 2400)
        {
            studio.conductor.stop();
            app->apvts.getParameter ("droneOn")->setValueNotifyingHost (0.f);
        }
        app->processBlock (audio, midi);
        silent &= audio.getMagnitude (0, 480) == 0;
        unchanged &= app->globalGainDb() == level;
        moved |= app->apvts.getParameter ("cutoff")->getValue() != cutoff;
        const auto until = start + (i + 1) * 10.;
        while (Time::getMillisecondCounterHiRes() < until)
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, .002, true);
    }
    encoder.stop();
    for (int i = 0; encoder.running() && i < 500; ++i) Thread::sleep (20);
    check (silent && moved && unchanged, "Muted monitor, active cutoff and constant global gain");
    for (int i = 0; i < app->masterRack->size(); ++i)
        check (! app->masterRack->fault (i), app->masterRack->name (i));
    check (! encoder.running() && encoder.status().startsWith ("Saved") && ! encoder.lost()
           && movie.getSize() > 50000, encoder.status());
    app->releaseResources();
}

// Local integration fixture. Drive a real processor without sending sound to a device.
static int serve (const File& dir, bool broadcast)
{
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Standalone);
    auto app = std::make_unique<FilterlaborProcessor>();
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Undefined);
    FilterlaborProcessor::setUserDronePresetFolder (dir.getChildFile ("Drone-Presets"));
    app->setRateAndBufferSizeDetails (48000, 480);
    app->prepareToPlay (48000, 480);
    auto& rack = *app->masterRack;
    rack.trimDb = -1;
    rack.previous = rack.snapshot();
    rack.trimDb = 0;
    if (broadcast)
    {
        auto& mix = app->studio->instruments;
        if (rack.addBroadcastChain().failed() || ! addInstalled (mix, rack.library, "FabFilter Twin 3")
            || ! addInstalled (mix, rack.library, "FabFilter Pro-Q 4", &mix.at (0)->effects)) return 2;
    }
    auto started = rack.live->start (dir);
    if (started.failed()) { std::cerr << started.getErrorMessage() << std::endl; return 3; }
    struct Render : Timer
    {
        explicit Render (FilterlaborProcessor& owner) : processor (owner) {}
        FilterlaborProcessor& processor;
        AudioBuffer<float> audio { 2, 480 };
        MidiBuffer midi;
        void timerCallback() override { processor.processBlock (audio, midi); }
    } render (*app);
    render.startTimer (10);
    std::puts ("ready");
    // JUCE posts timers to the main CFRunLoop. An empty rack in this console
    // fixture does not necessarily create the NSApp used by runDispatchLoop.
    CFRunLoopRun();
    return 0;
}

static int syphonServer (const char* name, int height, String mode)
{
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Standalone);
    auto app = std::make_unique<FilterlaborProcessor>();
    AudioProcessor::setTypeOfNextNewPlugin (AudioProcessor::wrapperType_Undefined);
    app->masterRack->monitorMuted = true;
    app->setRateAndBufferSizeDetails (48000, 480);
    app->prepareToPlay (48000, 480);
    app->applyDronePreset (298, true);
    AudioBuffer<float> audio (2, 480);
    MidiBuffer midi;
    auto& local = app->studio->syphon;
    auto& encoderOutput = app->studio->broadcast;
    Broadcast::Settings v;
    v.height = height;
    v.kbps = encoder::qualityFor (height)->recommended;
    v.particles = mode == "particles";
    v.animate = mode != "still";
    TemporaryFile still (".png"), movie (".mp4");
    if (! v.animate)
    {
        Image marker (Image::RGB, 160, 90, true);
        Graphics g (marker);
        g.fillAll (Colours::red);
        g.setColour (Colours::blue);
        g.fillRect (0, 45, 160, 45);
        FileOutputStream out (still.getFile());
        check (PNGImageFormat().writeImageToStream (marker, out), "write test pattern");
        v.picture = still.getFile().getFullPathName();
    }
    const auto started = local.start (v, name);
    check (started.wasOk(), "start Syphon " + started.getErrorMessage());
    if (started.failed()) return 1;
    if (mode == "orbit") check (encoderOutput.start (v, 48000, {}, movie.getFile()).wasOk(), "parallel MP4 start");
    bool seen = false;
    for (int i = 0; i < 950 && local.running(); ++i)
    {
        app->processBlock (audio, midi);
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, .01, false);
        if (local.connected()) seen = true;
        if (seen && ! local.connected() && i > 100) break;
    }
    std::cout << "Sent " << local.frames() << " frames" << std::endl;
    check (seen && ! local.error() && local.frames() >= 15, "Syphon receiver and frame count");
    local.stop();
    if (mode == "orbit")
    {
        check (encoderOutput.running() && ! encoderOutput.lost(), "Syphon stop leaves recording active");
        encoderOutput.stop();
        for (int i = 0; encoderOutput.running() && i < 800; ++i) Thread::sleep (10);
        check (movie.getFile().getSize() > 4096, "MP4 with Syphon");
    }
    check (! local.running() && ! local.connected(), "Syphon shutdown");
    if (mode == "still")
    {
        check (local.start (v, name).wasOk(), "restart Syphon");
        for (int i = 0; i < 50 && ! local.frames(); ++i) CFRunLoopRunInMode (kCFRunLoopDefaultMode, .01, false);
        check (local.frames() == 1 && ! local.error(), "publish first frame without client");
        local.stop();
    }
    app->releaseResources();
    return failures ? 1 : 0;
}

int main (int argc, char** argv)
{
    setbuf (stdout, nullptr);
    ScopedJuceInitialiser_GUI gui;
    if (argc == 5 && String (argv[1]) == "--syphon" && encoder::qualityFor (atoi (argv[3])))
        return syphonServer (argv[2], atoi (argv[3]), argv[4]);
    if ((argc == 5 || ((argc == 6 || argc == 7) && String (argv[5]) == "--particles")) && String (argv[1]) == "--rehearsal")
    {
        const auto dir = File::getCurrentWorkingDirectory();
        rehearsal (dir.getChildFile (argv[2]), dir.getChildFile (argv[3]), dir.getChildFile (argv[4]), argc >= 6,
                   argc == 7 ? String (argv[6]).getIntValue() : 1080);
        return failures ? 1 : 0;
    }
    if (argc > 2 && String (argv[1]) == "--serve")
        return serve (File (argv[2]), argc > 3 && String (argv[3]) == "--broadcast");
    if (argc > 2 && String (argv[1]) == "--studio")
    {
        studioTest (File::getCurrentWorkingDirectory().getChildFile (argv[2]), argc > 3 && String (argv[3]) == "--instrument");
        return failures ? 1 : 0;
    }
    unitTests();
    if (argc > 1 && String (argv[1]) == "--broadcast") smoke (argc > 2 && String (argv[2]) == "--editors",
        argc > 3 && String (argv[2]) == "--preview" ? File::getCurrentWorkingDirectory().getChildFile (argv[3]) : File());
    return failures ? 1 : 0;
}
