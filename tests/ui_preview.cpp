// Headless PNG renderer and mouse tests. See tools/preview.sh for tab, preset, MIDI, FX, sample library and image
// size options. FL_FOUND performs real downloads from freesound.org.
#include "PluginProcessor.h"
#include <complex>
#define private public
#include "PluginEditor.h"
#include "LayerEditor.h"
#include "FilterMatrixPanel.h"
#include "PresetManager.h"
#undef private
#include "AmbientData.h"
#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

/** Runs the message loop of the main thread for a while (the main run loop of macOS delivers the messages of JUCE). */
static void dispatchMessages (double seconds)
{
   #if JUCE_MAC
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, seconds, false);
   #elif JUCE_MODAL_LOOPS_PERMITTED
    juce::MessageManager::getInstance()->runDispatchLoopUntil ((int) (1000.0 * seconds));
   #else
    juce::Thread::sleep ((int) (1000.0 * seconds));
   #endif
}

// A plausible sound for the particle picture: one loudness, the ranges and the 24 bands follow it.
static particle::Drive particleSound (float level)
{
    particle::Drive d;
    d.level = level;
    d.bass = 0.9f * level;
    d.mid = 0.7f * level;
    d.high = 0.5f * level;
    d.motion = 0.3f * level;
    d.width = 0.3f;
    for (int b = 0; b < particle::numBands; ++b)
        d.bands[(size_t) b] = level * (0.75f + 0.25f * std::sin ((float) b * 1.9f));
    return d;
}

// Small sample file: C major, melody in quarters over three chords
static void writeDemoMidi (const juce::File& file)
{
    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0.0);
    const int melody[] = { 72, 76, 79, 76, 77, 81, 84, 81, 79, 77, 74, 71, 72, 72, 72, 72 };
    const int chords[4][3] = { { 48, 52, 55 }, { 53, 57, 60 }, { 55, 59, 62 }, { 48, 52, 55 } };
    for (int i = 0; i < 16; ++i)
    {
        track.addEvent (juce::MidiMessage::noteOn (1, melody[i], 0.8f), 480.0 * i);
        track.addEvent (juce::MidiMessage::noteOff (1, melody[i]), 480.0 * (i + 1) - 10.0);
    }
    for (int i = 0; i < 4; ++i)
        for (int n : chords[i])
        {
            track.addEvent (juce::MidiMessage::noteOn (2, n, 0.7f), 1920.0 * i);
            track.addEvent (juce::MidiMessage::noteOff (2, n), 1920.0 * (i + 1) - 10.0);
        }
    track.updateMatchedPairs();
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (480);
    midi.addTrack (track);
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream out (file);
    midi.writeTo (out);
}

// 20 s of white noise as a stereo WAV: the recording for the sound surface
static void writeNoiseWav (const juce::File& file, double seconds = 20.0)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    const int rate = 48000, length = (int) (seconds * rate);
    juce::AudioBuffer<float> noise (2, length);
    juce::Random random (7);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < length; ++i)
            noise.setSample (ch, i, 0.25f * (2.0f * random.nextFloat() - 1.0f));
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    if (stream == nullptr) return;
    if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
        writer->writeFromAudioSampleBuffer (noise, 0, length);
}

// A folder in the temporary directory that is gone at the end of the run
struct ThrowAwayFolder
{
    juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("filterlabor_preview_surface", "");
    ~ThrowAwayFolder() { folder.deleteRecursively(); }
};

// The keys of the Ambient view in full screen: they stay for five seconds after the last use, fade, go together
// with the pointer, and only real use brings them back. The handlers are called directly with constructed
// events: what JUCE delivers by itself, a native full screen and the cursor of the system are not covered.
static void fullScreenKeyChecks (AmbientView& ambient, const std::function<void (bool, const juce::String&)>& report)
{
    auto event = [] (juce::Component& on, float x, float y, bool dragged = false) {
        const juce::Point<float> at (x, y);
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &on, &on, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, dragged);
    };
    auto rest = [&] (double ms) { ambient.lastMove -= ms; ambient.timerCallback(); };
    auto shown = [&] { return ambient.visibleControls && ambient.screen.isVisible() && ambient.keysAlpha == 1.0f && ambient.screen.getAlpha() == 1.0f; };
    auto hidden = [&] { return ! ambient.visibleControls && ! ambient.screen.isVisible() && ! ambient.volume.isVisible(); };

    ambient.mouseMove (event (ambient, 300.0f, 300.0f));
    ambient.setFull (true);
    rest (4000);
    const bool stays = shown();
    rest (1300);                        // 5.3 s: in the middle of the fade
    const float halfway = ambient.keysAlpha;
    const bool fading = ambient.visibleControls && halfway > 0.2f && halfway < 0.8f && ambient.screen.isVisible()
                        && std::abs (ambient.screen.getAlpha() - halfway) < 0.01f && std::abs (ambient.volume.getAlpha() - halfway) < 0.01f;
    ambient.mouseMove (event (ambient, 310.0f, 300.0f));      // a movement in the middle of the fade: back at once
    const bool caught = ambient.visibleControls && ambient.screen.isVisible();
    ambient.timerCallback();
    const bool restored = shown();
    rest (5700);
    const bool gone = hidden() && ! ambient.colour.isVisible() && ambient.getMouseCursor() == juce::MouseCursor::NoCursor;
    report (stays && fading && caught && restored && gone, "Vollbild: Tasten bleiben 5 s, blenden aus (Deckkraft in der Mitte " + juce::String (halfway, 2)
            + "), eine Bewegung holt sie zurueck, danach sind sie samt Mauszeiger weg");

    ambient.mouseMove (event (ambient, 310.0f, 300.0f));      // what JUCE sends when a key goes: the old position once more
    for (int i = 0; i < 10; ++i) ambient.timerCallback();
    const bool stayGone = hidden();
    ambient.mouseMove (event (ambient, 312.0f, 301.0f));
    const bool back = shown() && ambient.getMouseCursor() == juce::MouseCursor::NormalCursor;
    report (stayGone && back, "Vollbild: die wiederholte alte Zeigerposition holt die Tasten nicht zurueck, eine echte Bewegung schon");

    // Dragging is a movement too, and where it ends is where the pointer rests.
    rest (5700);
    const bool goneAgain = hidden();
    ambient.mouseDrag (event (ambient, 340.0f, 320.0f, true));
    const bool dragShows = shown();
    ambient.mouseDrag (event (ambient, 400.0f, 350.0f, true));
    ambient.mouseUp (event (ambient, 410.0f, 360.0f, true));  // the button comes up somewhere else than the last drag
    rest (5700);
    ambient.mouseMove (event (ambient, 410.0f, 360.0f));      // the repeated position after the drag
    ambient.timerCallback();
    const bool dragEndKnown = hidden();
    ambient.mouseUp (event (ambient, 410.0f, 360.0f));        // a click on the picture
    const bool clickShows = shown() && ! ambient.grid && ambient.full;
    report (goneAgain && dragShows && dragEndKnown && clickShows, "Vollbild: Ziehen holt die Tasten zurueck, die Position beim Loslassen gilt als Ruheposition, ein Klick holt sie zurueck");

    // Use that moves nothing on the screen: the wheel over the level slider, a movement and a click on a key.
    ambient.lastMove -= 4900;
    ambient.mouseWheelMove (event (ambient.volume, 20.0f, 8.0f), juce::MouseWheelDetails());
    rest (4900);
    const bool wheel = shown();
    ambient.lastMove -= 4900;
    ambient.mouseMove (event (ambient.screen, 11.0f, 9.0f));
    rest (4900);
    const bool overKey = shown();
    ambient.lastMove -= 4900;
    ambient.mouseUp (event (ambient.gallery, 12.0f, 9.0f));
    rest (4900);
    const bool onKey = shown() && ! ambient.grid;
    rest (5700);
    ambient.mouseWheelMove (event (ambient, 500.0f, 400.0f), juce::MouseWheelDetails());
    const bool wheelShows = shown();
    report (wheel && overKey && onKey && wheelShows, "Vollbild: Mausrad am Pegelregler, Bewegung und Klick auf einer Taste zaehlen als Bedienung, das Mausrad holt verborgene Tasten zurueck");

    // A picture dragged over the view holds the keys, and leaving the full screen while they are gone brings
    // keys and pointer back.
    ambient.fileDragEnter ({}, 0, 0);
    rest (60000);
    const bool held = shown();
    ambient.fileDragExit ({});
    rest (60000);
    const bool released = hidden() && ambient.getMouseCursor() == juce::MouseCursor::NoCursor;
    ambient.setFull (false);
    const bool windowed = shown() && ambient.getMouseCursor() == juce::MouseCursor::NormalCursor;
    rest (60000);
    report (held && released && windowed && shown(), "Vollbild: fileDragEnter haelt die Tasten, setFull (false) stellt Tasten und den Zeiger der Ansicht wieder her, im Fenster bleiben die Tasten");
}

int main (int argc, char** argv)
{
    // Optional online test uses its own target, never the user’s sample folder.
    const auto* browserTest = std::getenv ("FL_BROWSER_TEST");
    const auto* dropTest = std::getenv ("FL_DROP_TEST");
    if (dropTest) FoundLibrary::setFolder (juce::File (dropTest).getChildFile ("Library"));
    if (browserTest) FoundLibrary::setFolder (juce::File (browserTest));
    juce::ScopedJuceInitialiser_GUI init;
    juce::TemporaryFile ambientTmp;
    if (std::getenv ("FL_AMBIENT_TEST"))
        FoundLibrary::setFolder (ambientTmp.getFile().getChildFile ("Fundklaenge"));
    if (std::getenv ("FL_MANAGER_TEST") || std::getenv ("FL_MANAGER"))
        FilterlaborProcessor::setUserDronePresetFolder (ambientTmp.getFile().getChildFile ("Presets"));
    // Export factory patches as portable user presets for matching builds.
    const auto* atlasPath = std::getenv ("FL_EXPORT_ATLAS");
    if (const char* path = atlasPath ? atlasPath : std::getenv ("FL_EXPORT_AMBIENT"))
    {
        const juce::File folder (path);
        if (folder.exists() || ! folder.createDirectory().wasOk()) return 6;
        FilterlaborProcessor::setUserDronePresetFolder (folder);
        FoundLibrary::setFolder (ambientTmp.getFile().getChildFile ("Fundklaenge"));
        FilterlaborProcessor writer, reader;
        const int first = atlasPath ? dronePresets::first + nocturne::originalCount : dronePresets::ambientFirst;
        for (int i = first; i <= (atlasPath ? dronePresets::count : dronePresets::ambientLast); ++i)
        {
            writer.applyDronePreset (i, false);
            auto name = (atlasPath ? juce::String (i - first + 1).paddedLeft ('0', 2) + " " : "AO Soft " + juce::String (i) + " - ")
                      + writer.dronePresetName();
            if (! writer.saveUserDronePreset (name) || ! reader.applyUserDronePreset (name, false)
                || reader.dronePresetChanged()) return 7;
            for (auto* param : writer.getParameters())
                if (auto* identified = dynamic_cast<juce::AudioProcessorParameterWithID*> (param))
                    if (std::abs (param->getValue() - reader.apvts.getParameter (identified->paramID)->getValue()) > 1.0e-5f)
                        return 8;
        }
        return 0;
    }
    const bool fx = std::getenv ("FL_FX") != nullptr;       // Effect version: a sawtooth runs into it as a external audio
    FilterlaborProcessor proc (fx);
    proc.setRateAndBufferSizeDetails (48000.0, 512);
    proc.prepareToPlay (48000.0, 512);
    if (std::getenv ("FL_AMBIENT_DEFAULT"))
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditorAndMakeActive());
        auto& view = *static_cast<FilterlaborEditor*> (editor.get());
        bool ok = view.ambientActive == ! fx && proc.apvts.getRawParameterValue ("droneOn")->load() == 0;
        juce::PopupMenu menu;
        view.presets.onBuildMenu (menu);
        juce::StringArray categories;
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            if (it.getItem().subMenu != nullptr) categories.add (it.getItem().text);
        ok &= categories.joinIntoString ("/") == "Half Light/Night Lines/Distant Voices/Deep Field/Wave Gardens/Glass Choirs/Twin Horizons/Velvet Circuits/Low Orbits/Breath & Bow";
        if (! fx)
        {
            view.ambient->play.onClick();
            ok &= proc.dronePresetChoice() == dronePresets::first && proc.apvts.getRawParameterValue ("droneOn")->load() == 1;
            view.ambient->play.onClick();
            proc.applyDronePreset (0, false);
            view.ambient->play.onClick();
            ok &= proc.dronePresetChoice() == 0 && proc.apvts.getRawParameterValue ("droneOn")->load() == 1;
        }
        view.setAmbient (false);
        ok &= ! (bool) proc.apvts.state.getProperty ("ambientView");
        proc.editorBeingDeleted (editor.get());
        return ok ? 0 : 9;
    }
    proc.apvts.state.setProperty ("ambientView", false, nullptr);
    // The Ambient view opens with the particles unless the project says otherwise. The previews and tests below
    // look at the gallery picture, so they say so. The particle test takes the entry away again to see the default.
    proc.apvts.state.setProperty ("ambientParticles", false, nullptr);
    auto set = [&] (const char* id, float v) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
    set ("cutoff", argc > 2 ? (float) atof (argv[2]) : 1240.0f); set ("resonance", 0.72f); set ("drive", 14.0f); set ("envAmount", 1.5f); set ("fSustain", 0.6f); set ("fat", 0.55f);
    const bool droneTab = argc > 3;
    if (droneTab) { set ("droneOn", 1.0f); set ("droneMove", 0.9f); if (argc > 4) { set ("droneFugue", (float) atoi (argv[4])); set ("droneFugueCycle", 20.0f); }
    if (argc > 5)
    {
        // Load preset, adjust a control, reset: the recognition "changed" must be correct
        const int choice = atoi (argv[5]);
        auto raw = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        proc.applyDronePreset (choice, true);
        const float cutoffLoaded = raw ("cutoff");
        std::printf ("Preset %d geladen: Auswahl %d, geaendert %d, Drone an %d, Cutoff %.0f Hz\n", choice, proc.dronePresetChoice(), (int) proc.dronePresetChanged(), (int) raw ("droneOn"), cutoffLoaded);
        set ("cutoff", 5000.0f); set ("droneBeat", 3.0f); set ("droneOn", 0.0f);
        std::printf ("nach dem Verstellen: geaendert %d, Cutoff %.0f Hz\n", (int) proc.dronePresetChanged(), raw ("cutoff"));
        proc.reapplyDronePreset();
        std::printf ("nach Reset: geaendert %d, Cutoff %.0f Hz (%s), Drone an %d (bleibt, wie er war)\n", (int) proc.dronePresetChanged(), raw ("cutoff"), raw ("cutoff") == cutoffLoaded ? "wie geladen" : "FALSCH", (int) raw ("droneOn"));
        set ("droneOn", 1.0f);
        if (argc > 6)
        {
            // own preset in a disposable folder (sixth argument): secure, adjust, reset, load in second instance
            const juce::File folder (argv[6]);
            FilterlaborProcessor::setUserDronePresetFolder (folder);
            set ("cutoff", 3333.0f); set ("droneBinaural", 7.0f); set ("droneMood", 4.0f);
            const bool saved = proc.saveUserDronePreset ("  Mein Test: Drone/1  ");
            const auto names = FilterlaborProcessor::userDronePresetNames();
            std::printf ("eigenes Preset gesichert %d, Name \"%s\", Liste: %s, geaendert %d\n", (int) saved, proc.userDronePreset().toRawUTF8(), names.joinIntoString (", ").toRawUTF8(), (int) proc.dronePresetChanged());
            set ("cutoff", 500.0f);
            std::printf ("verstellt: geaendert %d\n", (int) proc.dronePresetChanged());
            proc.reapplyDronePreset();
            std::printf ("Reset: geaendert %d, Cutoff %.0f Hz\n", (int) proc.dronePresetChanged(), raw ("cutoff"));

            juce::MemoryBlock state; proc.getStateInformation (state);
            FilterlaborProcessor other; other.setStateInformation (state.getData(), (int) state.getSize());
            std::printf ("zweite Instanz aus dem Zustand: Auswahl \"%s\", geaendert %d\n", other.dronePresetName().toRawUTF8(), (int) other.dronePresetChanged());
            FilterlaborProcessor fresh;
            const bool loaded = fresh.applyUserDronePreset (names[0], true);
            std::printf ("dritte Instanz laedt die Datei: %d, Cutoff %.0f Hz, Binaural %.1f Hz, Stimmung %d\n", (int) loaded,
                         fresh.apvts.getRawParameterValue ("cutoff")->load(), fresh.apvts.getRawParameterValue ("droneBinaural")->load(), (int) fresh.apvts.getRawParameterValue ("droneMood")->load());
        }
    }
    if (std::getenv ("FL_UNCHANGED") == nullptr)
    {
        set ("cutoff", 700.0f); set ("resonance", 0.55f); set ("fat", 0.3f);
    }
    proc.apvts.state.setProperty ("uiTab", 1, nullptr); }
    if (const char* choice = std::getenv ("FL_WANDER")) proc.applyDronePreset (atoi (choice), true);
    if (const char* hall = std::getenv ("FL_HALL"))
    {
        proc.applyReverbPreset (atoi (hall));
        set ("revMix", 0.35f);
        std::printf ("Hall-Preset %d: erkannt als %d\n", atoi (hall), proc.matchingReverbPreset());
        set ("revDecay", 9.5f);
        std::printf ("nach dem Verstellen der Nachhallzeit: erkannt als %d (erwartet -1)\n", proc.matchingReverbPreset());
        proc.applyReverbPreset (atoi (hall));
        proc.apvts.state.setProperty ("uiTab", 2, nullptr);
    }
    const char* foundFolder = std::getenv ("FL_FOUND");
    if (foundFolder != nullptr)
    {
        FoundLibrary::setFolder (juce::File (foundFolder));
        proc.apvts.state.setProperty ("uiTab", 3, nullptr);
    }
    if (std::getenv ("FL_EQ") != nullptr)
    {
        set ("eqOn", 1.0f);
        set ("eq1Type", 1.0f); set ("eq1Freq", 60.0f);                            // Low Cut
        set ("eq2Type", 3.0f); set ("eq2Freq", 320.0f); set ("eq2Gain", -7.0f); set ("eq2Q", 2.5f);
        set ("eq3Type", 3.0f); set ("eq3Freq", 2400.0f); set ("eq3Gain", 5.0f);
        set ("eq4Type", 6.0f); set ("eq4Freq", 7000.0f); set ("eq4Gain", 4.0f);  // High shelf
        proc.apvts.state.setProperty ("uiTab", 4, nullptr);
    }
    if (std::getenv ("FL_SOFTEN"))
    {
        set ("resSoften", 0.8f);
        set ("resThreshold", 10.0f);
    }
    if (const char* shownTab = std::getenv ("FL_TAB"))
        proc.apvts.state.setProperty ("uiTab", atoi (shownTab), nullptr);      // Show only the tab, do not use anything
    juce::AudioBuffer<float> buf (2, 512);
    double fxPhase = 0.0;
    auto render = [&] (int blocks, bool notes) {
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            if (notes && ! fx && b == 0) { midi.addEvent (juce::MidiMessage::noteOn (1, 45, 0.9f), 0); midi.addEvent (juce::MidiMessage::noteOn (1, 52, 0.9f), 0); }
            if (fx)
                for (int i = 0; i < buf.getNumSamples(); ++i)
                {
                    fxPhase += 110.0 / 48000.0; if (fxPhase >= 1.0) fxPhase -= 1.0;
                    buf.setSample (0, i, (float) (0.5 * (2.0 * fxPhase - 1.0))); buf.setSample (1, i, (float) (0.5 * (2.0 * fxPhase - 1.0)));
                }
            proc.processBlock (buf, midi);
        }
    };
    render (80, ! droneTab);
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditorAndMakeActive());
    auto* e = dynamic_cast<FilterlaborEditor*> (ed.get());
    if (std::getenv ("FL_MANAGER_TEST"))
    {
        auto check = [] (bool ok, const char* text) { std::printf ("%s  %s\n", ok ? "OK" : "FAIL", text); return ok; };
        e->tabs.select (1);
        e->showTab (1);
        proc.applyDronePreset (dronePresets::count, true);
        e->presetDown.onClick();
        bool ok = check (proc.dronePresetChoice() == dronePresets::first, "Wrap to first public preset");
        e->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
        ok &= check (proc.dronePresetChoice() == dronePresets::count, "Reverse wrap without legacy patches");
        e->presetManage.onClick();
        auto& m = *e->manager;
        ok &= check (m.isVisible() && m.getNumRows() == 68 && ! m.rename.isVisible() && ! m.remove.isVisible(), "Protected factory list");
        m.search.setText ("Wave Gardens", false);
        m.search.onTextChange();
        ok &= check (m.getNumRows() == 8 && proc.dronePresetChoice() == dronePresets::count, "Filter by family without changing sound");
        m.rows.selectRow (1);
        m.edit.onClick();
        ok &= check (proc.dronePresetName() == "Rain Dial" && ! m.isVisible(), "Open selection in Studio");
        set ("cutoff", 1700);
        e->updatePresetState();
        ok &= check (e->presetSave.lit, "Save lights up on edits");
        e->presetSave.onClick();
        e->presetName.setText ("Test A", false);
        e->presetSave.onClick();
        ok &= check (! e->namingPreset && proc.userDronePreset() == "Test A" && ! e->presetSave.lit, "Save factory edit to personal bank");
        proc.apvts.state.setProperty ("genFilterAxis0", 3, nullptr);
        e->updatePresetState();
        ok &= check (e->presetSave.lit, "Pad editing lights up Save");
        set ("cutoff", 1840);
        e->presetSave.onClick();
        ok &= check (! e->namingPreset && ! proc.dronePresetChanged() && proc.userDronePresetNames().size() == 1, "Quick save");
        set ("cutoff", 2500);
        e->presetManage.onClick();
        m.own.onClick();
        m.name.setText ("Rain Dial", false);
        m.rename.onClick();
        ok &= check (proc.userDronePreset() == "Test A" && m.message.isNotEmpty(), "Block duplicate name");
        m.name.setText ("Test B", false);
        m.rename.onClick();
        ok &= check (proc.userDronePreset() == "Test B" && proc.dronePresetChanged(), "Rename preserves unsaved edits");
        m.edit.onClick();
        proc.reapplyDronePreset();
        ok &= check (std::abs (proc.apvts.getRawParameterValue ("cutoff")->load() - 1840) < .1f && ! proc.dronePresetChanged(),
                     "Rename preserves saved XML");
        e->setAmbient (true);
        set ("cutoff", 1730);
        e->ambient->presetTick = 0;
        e->ambient->timerCallback();
        ok &= check (e->ambient->save.isVisible(), "Ambient Save on edits");
        e->ambient->save.onClick();
        ok &= check (! proc.dronePresetChanged() && e->ambientActive, "Ambient quick save");
        e->ambient->soundDown.onClick();
        ok &= check (proc.dronePresetChoice() == dronePresets::first, "Ambient down from last user sound");
        e->ambient->keyPressed (juce::KeyPress (juce::KeyPress::upKey));
        ok &= check (proc.userDronePreset() == "Test B", "Ambient up includes personal sounds");
        e->openPresetManager();
        m.remove.onClick();
        ok &= check (m.confirming && proc.userDronePresetNames().size() == 1, "Confirm before delete");
        m.remove.onClick();
        ok &= check (proc.userDronePresetNames().isEmpty() && proc.userDronePreset().isEmpty(), "Remove user preset");
        m.close.onClick();
        proc.editorBeingDeleted (ed.get());
        return ok ? 0 : 13;
    }
    if (const char* listen = std::getenv ("FL_PARTICLE_LISTEN"))
    {
        // What the particle picture hears from a drone preset, in real time: FL_PARTICLE_LISTEN=<preset>:<seconds>[:<form>]
        // prints the values that move the picture four times a second, how far the picture moved in that quarter
        // of a second (mean difference per channel, 0 .. 255) and its brightness (mean of the largest channel, 0 .. 1).
        // The notes of the general warm-up above are let go first, so the drone is heard alone.
        const auto spec = juce::StringArray::fromTokens (listen, ":", "");
        const int preset = spec[0].getIntValue();
        const double seconds = spec.size() > 1 ? spec[1].getDoubleValue() : 20.0;
        {
            juce::MidiBuffer off;
            for (int note = 0; note < 128; ++note) off.addEvent (juce::MidiMessage::noteOff (1, note), 0);
            off.addEvent (juce::MidiMessage::allSoundOff (1), 0);
            proc.processBlock (buf, off);
            float last = 1.0f;
            for (int i = 0; i < 2000 && last > 0.0f; ++i)       // until the voices and their release are gone
            {
                render (1, false);
                last = buf.getMagnitude (0, buf.getNumSamples());
            }
            if (last > 0.0f) { std::printf ("FEHLER  die Stimmen des Vorlaufs klingen noch (%g)\n", (double) last); return 1; }
        }
        proc.apvts.state.setProperty ("ambientParticles", true, nullptr);
        proc.apvts.state.setProperty ("ambientForm", spec.size() > 2 ? spec[2].getIntValue() : 1, nullptr);
        e->ambientButton.onClick();
        auto& ambient = *e->ambient;
        ambient.offered = { true, true, true };     // the listening run may ask for any form, also one the view does not offer
        // FL_PARTICLE_FIGURE=<0 .. 5>: holds one figure of the veil (0 sheet, 1 band, 2 ring, 3 shell, 4 calyx)
        if (const char* held = std::getenv ("FL_PARTICLE_FIGURE")) ambient.particleFigure = (float) std::atof (held);
        ambient.renderHidden = true;
        if (preset > 0) proc.applyDronePreset (preset, true);
        auto picture = [&] {
            juce::Image image (juce::Image::RGB, 640, 360, true);
            juce::Graphics g (image);
            ambient.drawScene (g, image.getBounds());
            return image;
        };
        auto imagesApart = [&] (const juce::Image& a, const juce::Image& b) {
            double sum = 0;
            for (int y = 0; y < 360; y += 2)
                for (int x = 0; x < 640; x += 2)
                {
                    const auto p = a.getPixelAt (x, y), q = b.getPixelAt (x, y);
                    sum += std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue());
                }
            return sum / (3.0 * 320 * 180);
        };
        const double start = juce::Time::getMillisecondCounterHiRes();
        double rendered = 0, nextPrint = 0.25;
        int takenAtPrint = 0, stale = 0;
        auto last = picture();
        // How restless the picture is, counted from second 10 on (before that the level still finds its place):
        // the difference from one picture to the next, the change of its light, and how far the values travel.
        auto before = last;
        double restFrames = 0, restMoved = 0, restLight = 0, restFlutter = 0, lightBefore = -1.0, restSeconds = 0, restFrom = -1.0;
        double travel[4] {};
        float valuesBefore[4] {};
        int takenAtRest = -1;
        // The same in the large: the light of 32 x 18 fields. A grain that wanders inside its field does not
        // count here, a fold that moves or a light that flutters does.
        std::vector<double> coarse (32 * 18), coarseBefore (32 * 18);
        double restCoarse = 0;
        auto fieldsOf = [] (const juce::Image& image, std::vector<double>& fields) {
            std::fill (fields.begin(), fields.end(), 0.0);
            for (int y = 0; y < 360; y += 2)
                for (int x = 0; x < 640; x += 2)
                    fields[(size_t) ((y / 20) * 32 + x / 20)] += image.getPixelAt (x, y).getBrightness() / 100.0;
        };
        auto lightOf = [] (const juce::Image& image) {
            double light = 0;
            for (int y = 0; y < 360; y += 2)
                for (int x = 0; x < 640; x += 2)
                    light += image.getPixelAt (x, y).getBrightness();
            return light / (320.0 * 180.0);
        };
        std::printf ("    s  level  bass   mid  high  flux motion centr  bands min..max  moved  bright\n");
        // FL_PARTICLE_STREAK=<file.png>: the last half second as one long exposure (the lightest of all its
        // pictures), with one single picture beside it. The length of the streaks is the way of half a second.
        const char* streakFile = std::getenv ("FL_PARTICLE_STREAK");
        juce::Image streak, single;
        int streakFrames = 0;
        // FL_PARTICLE_STRIP=<file.png>: six pictures of the last three seconds, half a second apart, side by side in two rows.
        const char* stripFile = std::getenv ("FL_PARTICLE_STRIP");
        juce::Image strip (juce::Image::RGB, 1920, 720, true);
        int stripTaken = 0;
        for (;;)
        {
            const double now = (juce::Time::getMillisecondCounterHiRes() - start) * 0.001;
            if (now > seconds) break;
            while (rendered < now * 48000.0) { render (1, false); rendered += 512.0; }
            ambient.timerCallback();
            if (stripFile != nullptr && stripTaken < 6 && now > seconds - 3.0 + 0.5 * stripTaken)
            {
                juce::Graphics g (strip);
                g.addTransform (juce::AffineTransform::translation ((float) (640 * (stripTaken % 3)), (float) (360 * (stripTaken / 3))));
                ambient.drawScene (g, { 0, 0, 640, 360 });
                ++stripTaken;
            }
            if (streakFile != nullptr && now > seconds - 0.5)
            {
                juce::Image frame (juce::Image::RGB, 960, 540, true);
                { juce::Graphics g (frame); ambient.drawScene (g, frame.getBounds()); }
                if (! streak.isValid()) { streak = frame.createCopy(); single = frame.createCopy(); }
                else
                {
                    juce::Image::BitmapData to (streak, juce::Image::BitmapData::readWrite), from (frame, juce::Image::BitmapData::readOnly);
                    for (int y = 0; y < 540; ++y)
                    {
                        auto* a = to.getLinePointer (y);
                        const auto* b = from.getLinePointer (y);
                        for (int i = 0; i < 960 * to.pixelStride; ++i) a[i] = std::max (a[i], b[i]);
                    }
                }
                ++streakFrames;
            }
            // from second 10 on, in a short run from its first third, and only when a new picture has arrived.
            // The long exposure draws in another size, so its half second is left out of the count.
            if (now >= (seconds >= 14.0 ? 10.0 : seconds * 0.33) && ambient.picturesTaken != takenAtRest
                && (streakFile == nullptr || now <= seconds - 0.5))
            {
                takenAtRest = ambient.picturesTaken;
                const auto frame = picture();
                const double light = lightOf (frame);
                const auto& d = ambient.heard;
                const float values[4] { d.level, d.bass, d.mid, d.flux };
                fieldsOf (frame, coarse);
                if (restFrom < 0.0) restFrom = now;
                else
                {
                    double apart = 0;
                    for (size_t i = 0; i < coarse.size(); ++i) apart += std::abs (coarse[i] - coarseBefore[i]);
                    restCoarse += apart / (double) coarse.size();
                    restMoved += imagesApart (before, frame);
                    restFlutter += std::abs (light - lightBefore);
                    for (int i = 0; i < 4; ++i) travel[i] += std::abs (values[i] - valuesBefore[i]);
                    restFrames += 1.0;
                    restSeconds = now - restFrom;
                }
                restLight += light;
                lightBefore = light;
                for (int i = 0; i < 4; ++i) valuesBefore[i] = values[i];
                coarseBefore = coarse;
                before = frame;
            }
            if (now >= nextPrint)
            {
                nextPrint += 0.25;
                const auto& d = ambient.heard;
                float low = 1.0f, high = 0.0f;
                for (float band : d.bands) { low = std::min (low, band); high = std::max (high, band); }
                // every stretch has to bring new pictures, or the columns of the picture would repeat an old one
                if (now > 2.0 && ambient.picturesTaken == takenAtPrint) ++stale;
                takenAtPrint = ambient.picturesTaken;
                const auto shot = picture();
                double light = 0;
                for (int y = 0; y < 360; y += 2)
                    for (int x = 0; x < 640; x += 2)
                        light += shot.getPixelAt (x, y).getBrightness();        // the largest of the three channels
                std::printf ("%5.1f  %5.2f %5.2f %5.2f %5.2f %5.2f  %5.2f %5.2f  %4.2f..%4.2f  %5.2f  %6.4f\n", now, d.level, d.bass, d.mid, d.high, d.flux,
                             d.motion, d.centroid, low, high, imagesApart (last, shot), light / (320.0 * 180.0));
                last = shot;
            }
            juce::Thread::sleep (30);
        }
        if (streakFile != nullptr && streak.isValid())
        {
            juce::Image both (juce::Image::RGB, 1920, 540, true);
            { juce::Graphics g (both); g.drawImageAt (single, 0, 0); g.drawImageAt (streak, 960, 0); }
            juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (streakFile));
            out.deleteFile();
            juce::FileOutputStream stream (out);
            if (stream.openedOk()) juce::PNGImageFormat().writeImageToStream (both, stream);
            std::printf ("Belichtung  %d Bilder der letzten halben Sekunde in %s (links ein Bild, rechts alle)\n", streakFrames, out.getFullPathName().toRawUTF8());
        }
        if (stripFile != nullptr && stripTaken > 0)
        {
            juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (stripFile));
            out.deleteFile();
            juce::FileOutputStream stream (out);
            if (stream.openedOk()) juce::PNGImageFormat().writeImageToStream (strip, stream);
            std::printf ("Folge  %d Bilder im Abstand einer halben Sekunde in %s\n", stripTaken, out.getFullPathName().toRawUTF8());
        }
        if (restFrames > 0 && restSeconds > 0)
        {
            const double light = restLight / (restFrames + 1.0);
            std::printf ("Unruhe  %.0f Bilder in %.1f s (%.1f je s): von Bild zu Bild %.3f je Kanal (0..255), gemessen am Licht %.1f %%, "
                         "Licht %.4f und sein Wechsel je Bild %.2f %%\n", restFrames, restSeconds, restFrames / restSeconds,
                         restMoved / restFrames, 100.0 * restMoved / restFrames / std::max (1.0e-6, light * 255.0), light,
                         100.0 * restFlutter / restFrames / std::max (1.0e-6, light));
            std::printf ("Unruhe  im Groben (32 x 18 Felder): %.1f %% des Lichts je Sekunde\n", 100.0 * restCoarse / restSeconds / std::max (1.0e-6, light));
            std::printf ("Unruhe  Weg der Werte je Sekunde: level %.2f  bass %.2f  mid %.2f  flux %.2f\n", travel[0] / restSeconds,
                         travel[1] / restSeconds, travel[2] / restSeconds, travel[3] / restSeconds);
        }
        // A renderer that failed on the way would have left the gallery picture in the columns of the picture.
        const bool drew = ambient.particlesOn && ambient.field != nullptr && ! ambient.field->failed() && ambient.picturesTaken > 10 && stale == 0;
        if (! drew) std::printf ("FEHLER  die Partikel haben nicht bis zum Ende gezeichnet (%d Bilder, %d Viertelsekunden ohne neues Bild)\n", ambient.picturesTaken, stale);
        e->setAmbient (false);
        proc.editorBeingDeleted (ed.get());
        return drew ? 0 : 1;
    }
    if (std::getenv ("FL_PARTICLE_TEST"))
    {
        // The particle picture of the Ambient view: first the renderer alone, then the view with the real processor.
        // Pictures from a graphics card are compared with tolerances, never bit for bit.
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& text) { std::printf ("%s  %s\n", ok ? "OK   " : "FEHLER", text.toRawUTF8()); if (! ok) ++fails; };
        {
            // Only a machine without Metal may skip this test. A shader that does not compile is a failure.
            const double start = juce::Time::getMillisecondCounterHiRes();
            particle::Field probe (320000, 1u, true);
            const double coldMs = juce::Time::getMillisecondCounterHiRes() - start;
            if (probe.unavailable())
            {
                std::printf ("UEBERSPRUNGEN  kein Metal auf diesem Rechner (%s): die Ansicht bleibt beim Galeriebild\n", probe.failure().c_str());
                proc.editorBeingDeleted (ed.get());
                return 77;
            }
            check (probe.ready() && ! probe.failed(), "Aufbau: Shader uebersetzt, Pipelines gebaut, erster Aufbau in diesem Prozess "
                   + juce::String (juce::roundToInt (coldMs)) + " ms" + (probe.failed() ? " (" + juce::String (probe.failure()) + ")" : juce::String()));
            if (probe.failed())
            {
                std::printf ("Partikel: %d Fehler\n", fails);
                proc.editorBeingDeleted (ed.get());
                return 1;
            }
        }
        // Leaving in the middle of the setup: the object is gone when its destructor returns. It waits for the
        // step the setup is in, without a promised limit: what is measured here is a sample.
        {
            double longest = 0.0;
            for (int waitMs : { 0, 1, 3, 8, 20 })
            {
                auto field = std::make_unique<particle::Field>();
                juce::Thread::sleep (waitMs);
                const double start = juce::Time::getMillisecondCounterHiRes();
                field.reset();
                longest = std::max (longest, juce::Time::getMillisecondCounterHiRes() - start);
            }
            // The same with a picture on its way: the destructor waits for it and returns.
            bool started = false;
            double busyMs = 0.0;
            {
                auto busy = std::make_unique<particle::Field> (320000, 1u, true);
                particle::Frame f;
                f.width = 1280;
                f.height = 720;
                started = busy->submit (f);
                const bool second = busy->submit (f);         // either left out or the first was already done
                (void) second;
                const double start = juce::Time::getMillisecondCounterHiRes();
                busy.reset();
                busyMs = juce::Time::getMillisecondCounterHiRes() - start;
            }
            check (started && longest < 1500.0 && busyMs < 1500.0, "Abbau, Stichprobe: fuenf Abbrueche 0 bis 20 ms nach dem Start laengstens "
                   + juce::String (longest, 1) + " ms (unter 1500), Abbau gleich nach dem Start eines Bilds " + juce::String (busyMs, 1)
                   + " ms (unter 1500, ob die Grafikkarte dabei noch rechnete, ist nicht festgestellt)");
        }
        // A size that changes, a failure that is injected: after a failure the object draws nothing, a new one does.
        {
            particle::Field field (100000, 1u, true);
            particle::Frame f;
            std::vector<uint8_t> pixels;
            int gotW = 0, gotH = 0;
            bool sizes = true;
            for (auto size : { std::pair<int, int> { 640, 360 }, { 900, 500 }, { 320, 200 }, { 640, 360 } })
            {
                f.width = size.first;
                f.height = size.second;
                sizes = sizes && field.renderNow (f, 2) && field.take (pixels, gotW, gotH) && gotW == size.first && gotH == size.second
                        && pixels.size() == (size_t) gotW * (size_t) gotH * 4;
            }
            field.injectFailure ("test");
            const bool dead = field.failed() && ! field.ready() && ! field.unavailable() && ! field.submit (f) && ! field.renderNow (f, 0)
                              && field.failure() == "test";
            field.injectFailure ("second");
            particle::Field next (100000, 1u, true);
            check (sizes && dead && field.failure() == "test" && next.renderNow (f, 1) && next.take (pixels, gotW, gotH),
                   "Groessenwechsel liefern Bilder der neuen Groesse, nach einem Fehler zeichnet das Objekt nichts mehr und nennt den ersten Grund, ein neues zeichnet");
        }
        constexpr int w = 640, h = 360;
        struct Shot { std::vector<uint8_t> pixels; double mean = 0, lit = 0, white = 0, gpuMs = 0; bool ok = false; };
        auto shoot = [&] (particle::Form form, const particle::Drive& drive, int count = 320000, float rate = 30.0f, int colour = 0, float figure = -1.0f,
                          float opening = -1.0f, float strands = -1.0f) {
            particle::Field field (count, 1u, true);
            particle::Frame f;
            f.form = form;
            f.colour = colour;
            f.figure = figure;
            f.opening = opening;
            f.strands = strands;
            f.drive = drive;
            f.dt = 1.0f / rate;
            f.seconds = 20.0;
            f.width = w;
            f.height = h;
            Shot shot;
            int gotW = 0, gotH = 0;
            shot.ok = field.renderNow (f, (int) (6.0f * rate)) && field.take (shot.pixels, gotW, gotH) && gotW == w && gotH == h
                      && shot.pixels.size() == (size_t) w * h * 4;
            if (! shot.ok) return shot;
            double sum = 0;
            int lit = 0, white = 0;
            for (size_t i = 0; i < shot.pixels.size(); i += 4)
            {
                const int b = shot.pixels[i], g = shot.pixels[i + 1], r = shot.pixels[i + 2];
                sum += b + g + r;
                if (std::max ({ b, g, r }) > 96) ++lit;         // clearly brighter than the dark room, in any colour
                if (b > 245 && g > 245 && r > 245) ++white;
            }
            shot.mean = sum / (3.0 * 255.0 * w * h);
            shot.lit = 100.0 * lit / (double) (w * h);
            shot.white = 100.0 * white / (double) (w * h);
            shot.gpuMs = field.lastGpuMs();
            return shot;
        };
        auto apart = [&] (const Shot& a, const Shot& b) {       // mean absolute difference per channel, 0 .. 255
            double sum = 0;
            for (size_t i = 0; i < a.pixels.size() && i < b.pixels.size(); i += 4)
                sum += std::abs (a.pixels[i] - b.pixels[i]) + std::abs (a.pixels[i + 1] - b.pixels[i + 1]) + std::abs (a.pixels[i + 2] - b.pixels[i + 2]);
            return sum / (3.0 * w * h);
        };
        const particle::Form forms[] { particle::Form::ember, particle::Form::stream, particle::Form::ferro };
        const char* formNames[] { "Glut", "Schleier", "Ferro" };
        const auto silence = particleSound (0.0f), loud = particleSound (0.8f);
        Shot quiet[3], full[3];
        for (int i = 0; i < 3; ++i)
        {
            quiet[i] = shoot (forms[i], silence);
            full[i] = shoot (forms[i], loud);
            // 1. Silence is a calm picture, not a dead one, and nothing burns out.
            check (quiet[i].ok && quiet[i].lit > 0.03 && quiet[i].mean < 0.25 && quiet[i].white < 1.0,
                   juce::String (formNames[i]) + " in der Stille: mittlere Helligkeit " + juce::String (quiet[i].mean, 3) + ", deutlich leuchtend "
                   + juce::String (quiet[i].lit, 2) + " % der Flaeche (mindestens 0,03), fast weiss " + juce::String (quiet[i].white, 2) + " % (unter 1)");
            // 2. Loud sound is brighter and a different picture. The lit area doubles where grains glow. In Ferro the
            //    pane is lit in silence too and the mass covers part of it: there the area only has to grow.
            const double more = i == 2 ? 1.05 : 2.0;
            check (full[i].ok && full[i].mean > 1.15 * quiet[i].mean && full[i].lit > more * quiet[i].lit && apart (quiet[i], full[i]) > 3.0 && full[i].white < 5.0,
                   juce::String (formNames[i]) + " laut: Helligkeit " + juce::String (full[i].mean, 3) + " (Stille mal " + juce::String (full[i].mean / std::max (quiet[i].mean, 1.0e-9), 2)
                   + ", mindestens 1,15), leuchtend " + juce::String (full[i].lit, 2) + " % (Stille mal " + juce::String (full[i].lit / std::max (quiet[i].lit, 1.0e-9), 2)
                   + ", mindestens " + juce::String (more, 2) + "), Abstand zum stillen Bild " + juce::String (apart (quiet[i], full[i]), 1)
                   + " (mindestens 3), fast weiss " + juce::String (full[i].white, 2) + " % (unter 5)");
        }
        // 3. The three forms are three pictures.
        check (apart (full[0], full[1]) > 4.0 && apart (full[0], full[2]) > 4.0 && apart (full[1], full[2]) > 4.0,
               "Drei Formen, drei Bilder: Abstaende " + juce::String (apart (full[0], full[1]), 1) + ", " + juce::String (apart (full[0], full[2]), 1)
               + ", " + juce::String (apart (full[1], full[2]), 1) + " (je mindestens 4)");
        // 3a. Ferro is one dark mass in a lit cell: a pool at the bottom in silence, lifted by sound.
        {
            auto mass = [&] (const Shot& shot, double& share) {
                // inside 0.8 of the half height around the middle, dark against the brightness of the pane
                std::vector<int> bright;
                const int radius = (int) (0.8 * h / 2);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        if ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) < radius * radius)
                        {
                            const size_t i = ((size_t) y * w + (size_t) x) * 4;
                            bright.push_back (std::max ({ (int) shot.pixels[i], (int) shot.pixels[i + 1], (int) shot.pixels[i + 2] }));
                        }
                auto sorted = bright;
                std::sort (sorted.begin(), sorted.end());
                const int pane = sorted[sorted.size() * 9 / 10];
                double sum = 0, dark = 0;
                size_t n = 0;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        if ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) < radius * radius)
                            if (bright[n++] * 4 < pane) { dark += 1.0; sum += 1.0 - 2.0 * (y + 0.5) / h; }
                share = 100.0 * dark / (double) bright.size();
                return dark > 0 ? sum / dark : 0.0;
            };
            // How much of the dark area hangs together in its largest piece (neighbours left, right, above, below).
            auto connected = [&] (const Shot& shot) {
                const int radius = (int) (0.8 * h / 2);
                std::vector<int> bright ((size_t) w * h, 255);
                std::vector<int> inCell;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        if ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) < radius * radius)
                        {
                            const size_t i = ((size_t) y * w + (size_t) x) * 4;
                            bright[(size_t) y * w + (size_t) x] = std::max ({ (int) shot.pixels[i], (int) shot.pixels[i + 1], (int) shot.pixels[i + 2] });
                            inCell.push_back (bright[(size_t) y * w + (size_t) x]);
                        }
                std::sort (inCell.begin(), inCell.end());
                const int pane = inCell[inCell.size() * 9 / 10];
                std::vector<char> dark ((size_t) w * h, 0);
                int all = 0;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        if ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) < radius * radius && bright[(size_t) y * w + (size_t) x] * 4 < pane)
                        {
                            dark[(size_t) y * w + (size_t) x] = 1;
                            ++all;
                        }
                int largest = 0;
                std::vector<int> stack;
                for (int start = 0; start < w * h; ++start)
                {
                    if (dark[(size_t) start] != 1) continue;
                    int members = 0;
                    stack.assign (1, start);
                    dark[(size_t) start] = 2;
                    while (! stack.empty())
                    {
                        const int at = stack.back();
                        stack.pop_back();
                        ++members;
                        const int x = at % w, y = at / w;
                        for (const int next : { x > 0 ? at - 1 : -1, x < w - 1 ? at + 1 : -1, y > 0 ? at - w : -1, y < h - 1 ? at + w : -1 })
                            if (next >= 0 && dark[(size_t) next] == 1) { dark[(size_t) next] = 2; stack.push_back (next); }
                    }
                    largest = std::max (largest, members);
                }
                return all > 0 ? 100.0 * largest / (double) all : 0.0;
            };
            double stillShare = 0, loudShare = 0;
            const bool shots = quiet[2].ok && full[2].ok;
            const double still = shots ? mass (quiet[2], stillShare) : 0.0, lifted = shots ? mass (full[2], loudShare) : 0.0;
            const double stillPiece = shots ? connected (quiet[2]) : 0.0, loudPiece = shots ? connected (full[2]) : 0.0;
            check (shots && stillShare > 4.0 && loudShare > 4.0 && still < -0.3 && lifted > still + 0.2 && stillPiece > 90.0 && loudPiece > 90.0,
                   "Ferro als eine Masse: dunkle Flaeche in der Stille " + juce::String (stillShare, 1) + " % der Zelle mit Mitte bei " + juce::String (still, 2)
                   + " (unter -0,3), laut " + juce::String (loudShare, 1) + " % mit Mitte bei " + juce::String (lifted, 2) + " (mindestens 0,2 hoeher), davon in einem Stueck "
                   + juce::String (stillPiece, 1) + " und " + juce::String (loudPiece, 1) + " % (je ueber 90)");
        }
        // 3b. A first Ferro picture without a time step shows the liquid all the same: the pool at rest.
        {
            particle::Field field (320000, 1u, true);
            particle::Frame f;
            f.form = particle::Form::ferro;
            f.drive = silence;
            f.dt = 0.0f;
            f.width = w;
            f.height = h;
            Shot shot;
            int gotW = 0, gotH = 0;
            shot.ok = field.renderNow (f, 0) && field.take (shot.pixels, gotW, gotH) && gotW == w && gotH == h && shot.pixels.size() == (size_t) w * h * 4;
            int dark = 0, cell = 0, lit = 0, above = 0;
            if (shot.ok)
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                        if ((x - w / 2) * (x - w / 2) + (y - h / 2) * (y - h / 2) < (int) (0.8 * h / 2) * (int) (0.8 * h / 2))
                        {
                            const size_t i = ((size_t) y * w + (size_t) x) * 4;
                            const int most = std::max ({ (int) shot.pixels[i], (int) shot.pixels[i + 1], (int) shot.pixels[i + 2] });
                            if (y >= h / 2) { ++cell; if (most < 16) ++dark; }         // the lower half, where the pool lies
                            else { ++above; if (most > 40) ++lit; }                    // the upper half: the lit pane, free of liquid
                        }
            const double share = cell > 0 ? 100.0 * dark / (double) cell : 0.0, pane = above > 0 ? 100.0 * lit / (double) above : 0.0;
            check (shot.ok && share > 8.0 && share < 60.0 && pane > 90.0, "Erstes Ferro-Bild ohne Zeitschritt: die Lache ist da, fast schwarz sind "
                   + juce::String (share, 1) + " % der unteren Zellhaelfte (8 bis 60), die obere Haelfte leuchtet zu " + juce::String (pane, 1) + " % (ueber 90)");
        }
        // 3c. The colours alone: same seed, same sound, same moment, only the colour mode differs.
        {
            bool ok = true;
            double nearest = 1.0e9, sameEmber = 0.0, sameVeil = 0.0, sameFerro = 0.0;
            for (int form = 0; form < 3; ++form)
            {
                Shot shots[particle::numColours];
                for (int c = 0; c < particle::numColours; ++c)
                {
                    shots[c] = c == 0 ? full[form] : shoot (forms[form], loud, 320000, 30.0f, c);
                    ok = ok && shots[c].ok;
                }
                if (! ok) break;
                for (int a = 1; a < particle::numColours; ++a)
                    for (int b = a + 1; b < particle::numColours; ++b)
                        nearest = std::min (nearest, apart (shots[a], shots[b]));
                (form == 0 ? sameEmber : form == 1 ? sameVeil : sameFerro) = apart (shots[0], shots[form == 0 ? 1 : 2]);
            }
            check (ok && nearest > 2.0 && sameEmber < 1.5 && sameVeil < 1.5 && sameFerro < 1.5,
                   "Farben allein (gleicher Klang, gleicher Augenblick, alle drei Formen): kleinster Abstand zweier der vier Farbmodi "
                   + juce::String (nearest, 1) + " (mindestens 2), \"Farbe\" gleicht bei Glut der Roehre (" + juce::String (sameEmber, 3) + "), bei Schleier und Ferro der Daemmerung ("
                   + juce::String (sameVeil, 3) + " und " + juce::String (sameFerro, 3) + ", je unter 1,5)");
        }
        // 3d. The figures of the veil: same seed, same sound, same moment, only the figure differs. Each one is
        // a picture of its own, the way between two is neither of them, and none of them is dark or burnt out.
        {
            Shot figures[5], again, between;
            bool ok = true;
            for (int i = 0; i < 5; ++i) { figures[i] = shoot (forms[1], loud, 320000, 30.0f, 0, (float) i); ok = ok && figures[i].ok; }
            again = shoot (forms[1], loud, 320000, 30.0f, 0, 2.0f);
            between = shoot (forms[1], loud, 320000, 30.0f, 0, 2.7f);
            ok = ok && again.ok && between.ok;
            double nearest = 1.0e9, dimmest = 1.0, brightest = 0.0, burnt = 0.0;
            if (ok)
                for (int a = 0; a < 5; ++a)
                {
                    dimmest = std::min (dimmest, figures[a].mean);
                    brightest = std::max (brightest, figures[a].mean);
                    burnt = std::max (burnt, figures[a].white);
                    for (int b = a + 1; b < 5; ++b) nearest = std::min (nearest, apart (figures[a], figures[b]));
                }
            const double same = ok ? apart (figures[2], again) : 1.0e9,
                         way = ok ? std::min (apart (figures[2], between), apart (figures[3], between)) : 0.0;
            check (ok && nearest > 4.0 && same < 1.5 && way > 3.0 && dimmest > 0.02 && brightest < 0.30 && burnt < 0.5,
                   "Gestalten des Schleiers (Tuch, Band, Ring, Schale, Kelch): kleinster Abstand zweier Gestalten " + juce::String (nearest, 1)
                   + " (mindestens 4), dieselbe Gestalt zweimal " + juce::String (same, 3) + " (unter 1,5), der Weg vom Ring zur Schale liegt von beiden "
                   + juce::String (way, 1) + " entfernt (mindestens 3), Helligkeit " + juce::String (dimmest, 3) + " bis " + juce::String (brightest, 3)
                   + " (0,02 bis 0,30), weiss hoechstens " + juce::String (burnt, 2) + " % (unter 0,5)");
        }
        // 3e. The loudest sound on the way from each figure to the next: the flow reaches furthest there and
        // draws the sheet thin in places and close in others. Nothing may burn out and nothing may go dark.
        {
            const auto loudest = particleSound (1.0f);
            double dimmest = 1.0, brightest = 0.0, burnt = 0.0, slowest = 0.0;
            bool ok = true;
            for (int i = 0; i < 5 && ok; ++i)
            {
                const auto shot = shoot (forms[1], loudest, 320000, 30.0f, 0, (float) i + 0.7f);
                ok = shot.ok;
                dimmest = std::min (dimmest, shot.mean);
                brightest = std::max (brightest, shot.mean);
                burnt = std::max (burnt, shot.white);
                slowest = std::max (slowest, shot.gpuMs);
            }
            check (ok && dimmest > 0.02 && brightest < 0.35 && burnt < 1.0,
                   "Schleier beim lautesten Klang auf halbem Weg zwischen je zwei Gestalten: Helligkeit " + juce::String (dimmest, 3) + " bis "
                   + juce::String (brightest, 3) + " (0,02 bis 0,35), weiss hoechstens " + juce::String (burnt, 2) + " % (unter 1), Grafikkarte laengstens "
                   + juce::String (slowest, 2) + " ms je Bild bei 640 mal 360");
        }
        // 3e2. An opening between two folds and threads that span out, held for a look: same seed, same sound,
        // same moment as the plain figure. The opening takes the light from a part of the net and gives it to
        // the folds beside it (it is moved, not put out) and leaves the size and the light of the net as they are. The threads leave the outline on one side only and end
        // inside the picture. Neither costs the graphics card anything worth naming.
        {
            struct Box { int left = 1 << 20, right = -1, top = 1 << 20, bottom = -1; };
            auto boxOf = [&] (const Shot& shot, int least) {
                Box box;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                    {
                        const size_t i = ((size_t) y * w + (size_t) x) * 4;
                        if (std::max ({ (int) shot.pixels[i], (int) shot.pixels[i + 1], (int) shot.pixels[i + 2] }) > least)
                        { box.left = std::min (box.left, x); box.right = std::max (box.right, x); box.top = std::min (box.top, y); box.bottom = std::max (box.bottom, y); }
                    }
                return box;
            };
            // picture points that have become clearly darker (first, by more than 24 of 255) and clearly lighter (second)
            auto moved = [&] (const Shot& before, const Shot& after) {
                std::pair<int, int> count { 0, 0 };
                for (size_t i = 0; i + 3 < before.pixels.size(); i += 4)
                {
                    const int was = std::max ({ (int) before.pixels[i], (int) before.pixels[i + 1], (int) before.pixels[i + 2] });
                    const int is = std::max ({ (int) after.pixels[i], (int) after.pixels[i + 1], (int) after.pixels[i + 2] });
                    if (is < was - 24) ++count.first;
                    if (is > was + 24) ++count.second;
                }
                return count;
            };
            auto rimOf = [&] (const Shot& shot) {
                int count = 0;
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                    {
                        const size_t i = ((size_t) y * w + (size_t) x) * 4;
                        if (std::max ({ (int) shot.pixels[i], (int) shot.pixels[i + 1], (int) shot.pixels[i + 2] }) > 44
                            && (x < w / 50 || x >= w - w / 50 || y < h / 50 || y >= h - h / 50)) ++count;
                    }
                return count;
            };
            bool ok = true;
            juce::String told;
            double slowestPlain = 0.0, slowest = 0.0;
            for (const int figure : { 3, 4 })
            {
                const Shot plain = shoot (forms[1], loud, 320000, 30.0f, 0, (float) figure);
                const Shot open = shoot (forms[1], loud, 320000, 30.0f, 0, (float) figure, 1.0f, -1.0f);
                const Shot spanned = shoot (forms[1], loud, 320000, 30.0f, 0, (float) figure, -1.0f, 1.0f);
                if (! (plain.ok && open.ok && spanned.ok)) { ok = false; break; }
                slowestPlain = std::max (slowestPlain, plain.gpuMs);
                slowest = std::max ({ slowest, open.gpuMs, spanned.gpuMs });
                const Box was = boxOf (plain, 60), is = boxOf (open, 60);
                const int grown = std::max ({ std::abs (is.left - was.left), std::abs (is.right - was.right), std::abs (is.top - was.top), std::abs (is.bottom - was.bottom) });
                const auto light = moved (plain, open);
                const int rimWas = rimOf (plain);
                // threads: lit pixels outside the outline of the plain figure, by side. The outline is taken with
                // the same threshold as the pixels that are counted: a faint glow at the rim of the plain figure
                // is no thread.
                const Box faint = boxOf (plain, 44);
                const Box out = boxOf (spanned, 44);
                int beyond[4] {};
                const int atRim = rimOf (spanned);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x)
                    {
                        const size_t i = ((size_t) y * w + (size_t) x) * 4;
                        if (std::max ({ (int) spanned.pixels[i], (int) spanned.pixels[i + 1], (int) spanned.pixels[i + 2] }) <= 44) continue;
                        if (x < faint.left - 4) ++beyond[0];
                        if (x > faint.right + 4) ++beyond[1];
                        if (y < faint.top - 4) ++beyond[2];
                        if (y > faint.bottom + 4) ++beyond[3];
                    }
                const int across = std::max (beyond[0], beyond[1]), other = std::min (beyond[0], beyond[1]);
                told += juce::String (figure == 3 ? "Schale" : "Kelch") + ": Oeffnung aendert das Bild um " + juce::String (apart (plain, open), 2) + ", Helligkeit "
                      + juce::String (plain.mean, 3) + " auf " + juce::String (open.mean, 3) + ", Umriss verschoben um hoechstens " + juce::String (grown)
                      + " Bildpunkte, " + juce::String (light.first) + " Bildpunkte werden deutlich dunkler und " + juce::String (light.second) + " deutlich heller. Faeden: "
                      + juce::String (beyond[0]) + " helle Bildpunkte links vom Umriss, " + juce::String (beyond[1]) + " rechts, " + juce::String (beyond[2])
                      + " darueber, " + juce::String (beyond[3]) + " darunter, am Bildrand " + juce::String (atRim) + " (ohne Faeden " + juce::String (rimWas) + "), Umriss mit Faeden " + juce::String (out.left) + " bis "
                      + juce::String (out.right) + " (ohne " + juce::String (faint.left) + " bis " + juce::String (faint.right) + "). ";
                ok = ok && apart (plain, open) > 0.15 && std::abs (open.mean - plain.mean) < 0.10 * plain.mean && open.white < 0.5 && grown <= w / 16
                        && light.first >= 150 && light.second * 2 >= light.first && across >= 40 && other * 8 <= across && atRim <= rimWas + 2 && spanned.white < 0.5;
            }
            check (ok, "Oeffnung und gespannte Faeden, festgehalten (640 mal 360, gleicher Klang und Augenblick wie die Gestalt allein). " + told
                   + "Verlangt: die Oeffnung aendert das Bild (ueber 0,15), laesst die Helligkeit innerhalb von 10 % und den Umriss innerhalb eines Sechzehntels der Breite,"
                     " macht mindestens 150 Bildpunkte deutlich dunkler (um mehr als 24 von 255) und mindestens halb so viele deutlich heller (verschoben, nicht geloescht); die Faeden zeigen mindestens 40 helle"
                     " Bildpunkte ausserhalb des Umrisses auf einer Seite, auf der anderen hoechstens ein Achtel davon, und am Bildrand nicht mehr als ohne sie (2 Bildpunkte Spiel). Nur gemessen, nicht verlangt: Grafikkarte laengstens " + juce::String (slowest, 2) + " ms je Bild (ohne beides "
                   + juce::String (slowestPlain, 2) + " ms)");
        }
        // 3f. The ways between the figures in motion. The net no longer goes round by itself: the sound decides
        // when it takes another figure and which. So every way that is allowed is walked here on purpose,
        // picture by picture at 30 a second and as long as a change takes: forward with everything at its
        // highest, back with a calm sound. A way may move more when it is loud, but it must not turn hectic,
        // burn out, lose its light from one picture to the next (which is what grains that are set on their place
        // unseen would show as), reach the rim of the picture or take the graphics card long. The limits are the
        // ones the round of the earlier state had to keep.
        // FL_PARTICLE_ROUND=<file.png> writes the two pictures of the loud ways that differ most, side by side,
        // or, if a picture was lit at its rim, the first of those in place of the second.
        struct Look { double light = 0, moved = 0, white = 0, cell = 0; bool rim = false; };
        auto look = [&] (const std::vector<uint8_t>& now, const std::vector<uint8_t>& before) {
            Look l;
            double light = 0, moved = 0;
            int white = 0;
            std::array<double, 32 * 18> cells {};                 // how near to white the closest field of 20 by 20 pixels is
            std::array<double, 2 * 32 + 2 * 18> rim {};         // the outermost two rows and columns in stretches of 20 pixels:
                                                                // a grain of dust lights one pixel there, a fold that is cut off a stretch
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const size_t at = ((size_t) y * w + (size_t) x) * 4;
                    const int top = std::max ({ now[at], now[at + 1], now[at + 2] });
                    light += top;
                    if (y < 2) rim[(size_t) (x / 20)] += top;
                    if (y >= h - 2) rim[(size_t) (32 + x / 20)] += top;
                    if (x < 2) rim[(size_t) (64 + y / 20)] += top;
                    if (x >= w - 2) rim[(size_t) (82 + y / 20)] += top;
                    cells[(size_t) (y / 20) * 32 + (size_t) (x / 20)] += (now[at] + now[at + 1] + now[at + 2]) / 3.0;
                    if (now[at] > 245 && now[at + 1] > 245 && now[at + 2] > 245) ++white;
                    if (! before.empty())
                        moved += std::abs (now[at] - before[at]) + std::abs (now[at + 1] - before[at + 1]) + std::abs (now[at + 2] - before[at + 2]);
                }
            l.light = light / (255.0 * w * h);
            l.moved = 100.0 * moved / (3.0 * 255.0 * w * h) / std::max (l.light, 1.0e-6);
            l.white = 100.0 * white / (double) (w * h);
            l.cell = *std::max_element (cells.begin(), cells.end()) / (255.0 * 400.0);
            l.rim = *std::max_element (rim.begin(), rim.end()) / 40.0 > 96.0;
            return l;
        };
        auto percentile = [] (std::vector<double> values, double share) {
            if (values.empty()) return 0.0;
            std::sort (values.begin(), values.end());
            return values[std::min (values.size() - 1, (size_t) (share * (double) values.size()))];
        };
        auto savePair = [&] (const char* file, const std::vector<uint8_t>& left, const std::vector<uint8_t>& right) {
            juce::Image pair (juce::Image::ARGB, 2 * w, h, true);
            {
                juce::Image::BitmapData to (pair, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < 2 * w; ++x)
                    {
                        const auto& from = x < w ? left : right;
                        const size_t at = ((size_t) y * w + (size_t) (x % w)) * 4;
                        to.setPixelColour (x, y, juce::Colour (from[at + 2], from[at + 1], from[at]));
                    }
            }
            juce::File out (file);
            out.deleteFile();
            juce::FileOutputStream stream (out);
            juce::PNGImageFormat().writeImageToStream (pair, stream);
        };
        {
            struct Ways { bool ok = true; int ways = 0, pictures = 0, cut = 0; double moved = 0, mostMoved = 0, light = 0, dimmest = 1.0, drop = 0, burnt = 0, cell = 0, gpu = 0;
                          int worstFrom = 0, worstTo = 0; std::vector<uint8_t> worstBefore, worst, atRim; std::vector<double> times; };
            auto walk = [&] (Ways& all, int from, int to, bool loudest) {
                particle::Field field (320000, 1u, true);
                particle::Frame f;
                f.form = forms[1];
                f.dt = 1.0f / 30.0f;
                f.width = w;
                f.height = h;
                f.drive = particleSound (loudest ? 1.0f : 0.3f);
                if (loudest)
                {
                    f.drive.mid = f.drive.high = f.drive.motion = f.drive.bass = 1.0f;
                    for (auto& band : f.drive.bands) band = 1.0f;
                }
                f.pairFrom = from;
                f.pairTo = to;
                const int warm = 150, frames = 390;          // 13 s, the middle of how long a change takes
                std::vector<uint8_t> before, now;
                double lightBefore = 0;
                int gotW = 0, gotH = 0;
                for (int i = 0; i < warm + frames + 60 && all.ok; ++i)
                {
                    f.seconds = 20.0 + (double) i / 30.0;
                    f.pairMix = veil::gentle ((float) (i - warm) / (float) frames);
                    all.ok = field.renderNow (f, 0) && field.take (now, gotW, gotH) && gotW == w && gotH == h && now.size() == (size_t) w * h * 4;
                    if (! all.ok || i < warm - 1) continue;
                    const Look l = look (now, before);
                    if (i >= warm)
                    {
                        all.moved += l.moved;
                        all.light += l.light;
                        ++all.pictures;
                        if (l.moved > all.mostMoved) { all.mostMoved = l.moved; all.worstBefore = before; all.worst = now; all.worstFrom = from; all.worstTo = to; }
                        all.dimmest = std::min (all.dimmest, l.light);
                        all.drop = std::max (all.drop, 100.0 * (lightBefore - l.light) / std::max (lightBefore, 1.0e-6));
                        all.burnt = std::max (all.burnt, l.white);
                        all.cell = std::max (all.cell, l.cell);
                        all.gpu = std::max (all.gpu, field.lastGpuMs());
                        all.times.push_back (field.lastGpuMs());
                        if (l.rim) { if (all.cut == 0) all.atRim = now; ++all.cut; }
                    }
                    lightBefore = l.light;
                    before.swap (now);
                }
                ++all.ways;
            };
            Ways loudWays, calmWays;
            int forbidden = 0;
            for (int a = 0; a < veil::numFigures; ++a)
                for (int b = a + 1; b < veil::numFigures; ++b)
                {
                    if (! veil::allowed[a][b]) { ++forbidden; continue; }
                    walk (loudWays, a, b, true);
                    walk (calmWays, b, a, false);
                }
            loudWays.moved /= std::max (1, loudWays.pictures); loudWays.light /= std::max (1, loudWays.pictures);
            calmWays.moved /= std::max (1, calmWays.pictures); calmWays.light /= std::max (1, calmWays.pictures);
            // The time of the graphics card is judged on its 99th percentile, the longest picture is only named:
            // among several thousand pictures one may wait for something else on the machine.
            const double calmGpu = percentile (calmWays.times, 0.99), loudGpu = percentile (loudWays.times, 0.99);
            if (const char* file = std::getenv ("FL_PARTICLE_ROUND"); file != nullptr && loudWays.ok && ! loudWays.worst.empty())
                savePair (file, loudWays.worstBefore, loudWays.atRim.empty() ? loudWays.worst : loudWays.atRim);
            check (loudWays.ok && calmWays.ok && loudWays.ways == 9 && calmWays.ways == 9 && forbidden == 1
                   && loudWays.moved < 3.0 * std::max (calmWays.moved, 1.0) && loudWays.mostMoved < 25.0 && calmWays.mostMoved < 25.0
                   && loudWays.drop < 6.0 && calmWays.drop < 6.0 && loudWays.burnt < 1.0 && calmWays.burnt < 1.0 && loudWays.cut == 0 && calmWays.cut == 0
                   && loudWays.dimmest > 0.02 && calmWays.dimmest > 0.02 && loudGpu < 12.0 && calmGpu < 12.0,
                   "Die neun erlaubten Wege zwischen den Gestalten des Schleiers Bild fuer Bild (je 13 s, 30 Bilder je Sekunde), hin mit allem am Anschlag, zurueck mit ruhigem Klang: Wechsel von Bild zu Bild "
                   + juce::String (calmWays.moved, 2) + " (ruhig) und " + juce::String (loudWays.moved, 2) + " % des Lichts (laut hoechstens das Dreifache), groesster einzelner Wechsel "
                   + juce::String (calmWays.mostMoved, 1) + " und " + juce::String (loudWays.mostMoved, 1) + " % (unter 25, laut auf dem Weg von " + veil::figureName (loudWays.worstFrom) + " nach "
                   + veil::figureName (loudWays.worstTo) + "), groesster Verlust an Licht von einem Bild zum naechsten " + juce::String (calmWays.drop, 2) + " und " + juce::String (loudWays.drop, 2)
                   + " % (unter 6), Licht im Mittel " + juce::String (calmWays.light, 3) + " und " + juce::String (loudWays.light, 3) + ", dunkelstes Bild "
                   + juce::String (std::min (calmWays.dimmest, loudWays.dimmest), 3) + " (ueber 0,02), weiss hoechstens " + juce::String (std::max (calmWays.burnt, loudWays.burnt), 2)
                   + " % (unter 1), hellstes Feld von 20 mal 20 Bildpunkten " + juce::String (calmWays.cell, 2) + " und " + juce::String (loudWays.cell, 2)
                   + " (ohne Grenze, 1 waere weiss), Bilder mit einem hellen Stueck von 20 Bildpunkten am Bildrand " + juce::String (calmWays.cut) + " und " + juce::String (loudWays.cut)
                   + " (keines), Grafikkarte 99 % der Bilder unter " + juce::String (calmGpu, 2) + " und " + juce::String (loudGpu, 2) + " ms (unter 12), laengstes Bild "
                   + juce::String (calmWays.gpu, 2) + " und " + juce::String (loudWays.gpu, 2) + " ms");
        }
        // 3g. The net left to itself for four minutes and twenty seconds, picture by picture, with a sound that
        // does what a piece does: it stands, takes another colour and keeps it, falls silent, comes back, and
        // at last changes very much. Nothing is held here: the net chooses its figures, lets thread groups go,
        // dissolves once to a cloud and gathers, and the camera goes close when the sound is calm. What is counted
        // as a fault is a figure that reaches the rim of the picture while the camera stands wide and the net
        // holds together. A close-up fills the picture on purpose, and a cloud lets grains leave it: those
        // pictures are counted apart and only have to stay free of burnt areas and steps.
        // FL_PARTICLE_FREE=<file.png> writes the two pictures that differ most, or the first one that was lit at
        // its rim in the wide shot.
        {
            auto colour = [] (float level, float centre, float spread, float width, double t) {
                particle::Drive d;
                if (level <= 0.0f) return d;
                const float swell = 1.0f + 0.04f * (float) std::sin (t * 0.9) + 0.03f * (float) std::sin (t * 0.37 + 1.0);
                for (int i = 0; i < particle::numBands; ++i)
                {
                    const float x = ((float) i - centre) / spread;
                    d.bands[(size_t) i] = std::min (1.0f, level * swell * std::exp (-x * x));
                }
                auto mean = [&] (int from, int to) { float sum = 0.0f; for (int i = from; i < to; ++i) sum += d.bands[(size_t) i]; return sum / (float) (to - from); };
                d.bass = mean (0, 6);
                d.mid = mean (6, 16);
                d.high = mean (16, 24);
                d.level = std::min (1.0f, level * swell);
                d.flux = 0.10f + 0.05f * (float) std::sin (t * 7.0);
                d.motion = 0.2f;
                d.width = width;
                return d;
            };
            auto piece = [&] (double t) {
                if (t < 95.0)  return colour (0.50f, 5.0f, 4.0f, 0.10f, t);       // a calm low sound: time for a close-up
                if (t < 140.0) return colour (0.55f, 16.0f, 4.0f, 0.12f, t);      // it turns bright and stays so
                if (t < 165.0) return colour (0.0f, 0.0f, 1.0f, 0.0f, t);         // silence
                if (t < 200.0) return colour (0.60f, 10.0f, 4.0f, 0.10f, t);      // it comes back
                return colour (0.95f, 16.0f, 9.0f, 0.60f, t);                      // and changes very much
            };
            particle::Field field (320000, 1u, true);
            particle::Frame f;
            f.form = forms[1];
            f.dt = 1.0f / 30.0f;
            f.width = w;
            f.height = h;
            const int settle = 150, frames = 7800;
            bool ok = true;
            std::vector<uint8_t> before, now, worstBefore, worst, atRim;
            double lightBefore = 0, sumMoved = 0, mostMoved = 0, mostMovedAt = 0, drop = 0, dropAt = 0, burnt = 0, burntNear = 0, dimmest = 1.0, dimmestSilent = 1.0, gpu = 0, cell = 0;
            int gotW = 0, gotH = 0, counted = 0, cutWide = 0, cutLoose = 0, cutNear = 0, nearPictures = 0, loosePictures = 0;
            double firstCutAt = 0;
            std::vector<double> times;
            for (int i = 0; i < frames && ok; ++i)
            {
                const double t = (double) i / 30.0;
                f.seconds = t;
                f.drive = piece (t);
                ok = field.renderNow (f, 0) && field.take (now, gotW, gotH) && gotW == w && gotH == h && now.size() == (size_t) w * h * 4;
                if (! ok || i < settle - 1) continue;
                const Look l = look (now, before);
                const auto& score = field.conductor().now();
                const bool near = score.nearness > 0.02f, loose = score.swarm > 0.02f || score.gather > 0.0f;
                if (i >= settle)
                {
                    sumMoved += l.moved;
                    ++counted;
                    if (l.moved > mostMoved) { mostMoved = l.moved; mostMovedAt = t; worstBefore = before; worst = now; }
                    const double fell = 100.0 * (lightBefore - l.light) / std::max (lightBefore, 1.0e-6);
                    if (fell > drop) { drop = fell; dropAt = t; }
                    (near ? burntNear : burnt) = std::max (near ? burntNear : burnt, l.white);
                    cell = std::max (cell, l.cell);
                    gpu = std::max (gpu, field.lastGpuMs());
                    times.push_back (field.lastGpuMs());
                    (f.drive.level > 0.0f ? dimmest : dimmestSilent) = std::min (f.drive.level > 0.0f ? dimmest : dimmestSilent, l.light);
                    nearPictures += near ? 1 : 0;
                    loosePictures += loose && ! near ? 1 : 0;
                    if (l.rim)
                    {
                        if (near) ++cutNear;
                        else if (loose) ++cutLoose;
                        else { if (cutWide == 0) { atRim = now; firstCutAt = t; } ++cutWide; }
                    }
                }
                lightBefore = l.light;
                before.swap (now);
            }
            const auto& c = field.conductor();
            int clouds = 0, inSilence = 0;
            juce::String told;
            for (int i = 0; i < c.changeCount(); ++i)
            {
                const auto& change = c.change (i);
                clouds += change.swarm ? 1 : 0;
                inSilence += change.at > 141.0 && change.at < 165.0 ? 1 : 0;
                told += juce::String (i > 0 ? ", " : "") + juce::String ((int) std::lround (change.at)) + " s " + veil::figureName (change.from) + " nach " + veil::figureName (change.to)
                        + (change.swarm ? " (als Wolke)" : "");
            }
            if (const char* file = std::getenv ("FL_PARTICLE_FREE"); file != nullptr && ok && ! worst.empty())
                savePair (file, worstBefore, atRim.empty() ? worst : atRim);
            check (ok && c.changesEver() >= 3 && c.changesEver() <= 6 && inSilence == 0 && clouds == 1 && c.closeUpsEver() >= 1 && nearPictures > 300
                   && cutWide == 0 && mostMoved < 25.0 && drop < 6.0 && burnt < 1.0 && burntNear < 1.0 && dimmest > 0.02 && percentile (times, 0.99) < 12.0,
                   "Der Schleier sich selbst ueberlassen (260 s Bild fuer Bild, Klang steht, wird hell, schweigt 25 s, kommt wieder, aendert sich sehr): "
                   + juce::String ((int) c.changesEver()) + " groessere Wandlungen (3 bis 6: " + told + "), davon in der Stille " + juce::String (inSilence) + " (keine) und als Wolke "
                   + juce::String (clouds) + " (eine), Nahfahrten " + juce::String ((int) c.closeUpsEver()) + " (mindestens eine, " + juce::String (nearPictures) + " Bilder nah), Wechsel von Bild zu Bild im Mittel "
                   + juce::String (sumMoved / std::max (1, counted), 2) + " % des Lichts, groesster " + juce::String (mostMoved, 1) + " % bei " + juce::String (mostMovedAt, 1)
                   + " s (unter 25), groesster Verlust an Licht von einem Bild zum naechsten " + juce::String (drop, 2) + " % bei " + juce::String (dropAt, 1) + " s (unter 6), weiss hoechstens "
                   + juce::String (burnt, 2) + " % in der Totalen und " + juce::String (burntNear, 2) + " % in der Nahfahrt (je unter 1), dunkelstes Bild mit Klang " + juce::String (dimmest, 3)
                   + " (ueber 0,02), in der Stille " + juce::String (dimmestSilent, 3) + ", hellstes Feld " + juce::String (cell, 2) + ", Bilder mit einem hellen Stueck am Bildrand: in der Totalen bei gehaltenem Netz "
                   + juce::String (cutWide) + (cutWide > 0 ? " (das erste bei " + juce::String (firstCutAt, 1) + " s)" : juce::String()) + " (keines), als Wolke " + juce::String (cutLoose) + " von "
                   + juce::String (loosePictures) + " und in der Nahfahrt " + juce::String (cutNear) + " von " + juce::String (nearPictures) + " (beides nur gezaehlt), Grafikkarte 99 % der Bilder unter "
                   + juce::String (percentile (times, 0.99), 2) + " ms (unter 12), laengstes Bild " + juce::String (gpu, 2) + " ms");
        }
        // 4. The same sound again gives the same picture within the tolerance of the graphics card.
        {
            const auto again = shoot (forms[0], loud);
            check (again.ok && apart (full[0], again) < 1.5, "Dasselbe noch einmal: Abstand " + juce::String (apart (full[0], again), 3) + " (unter 1,5)");
        }
        // 5. Brightness does not hang on the number of particles or on the picture rate.
        {
            const auto fewer = shoot (forms[0], loud, 100000), faster = shoot (forms[0], loud, 320000, 60.0f);
            const double byCount = fewer.mean / full[0].mean, byRate = faster.mean / full[0].mean;
            check (fewer.ok && faster.ok && byCount > 0.75 && byCount < 1.33 && byRate > 0.75 && byRate < 1.33,
                   "Helligkeit mit 100000 statt 320000 Partikeln mal " + juce::String (byCount, 2) + ", mit 60 statt 30 Bildern je Sekunde mal "
                   + juce::String (byRate, 2) + " (je 0,75 bis 1,33)");
        }
        // 6. Numbers that are no numbers give the picture of silence, not a black or white one.
        {
            auto broken = loud;
            broken.level = broken.bass = broken.flux = std::numeric_limits<float>::quiet_NaN();
            broken.mid = std::numeric_limits<float>::infinity();
            for (auto& band : broken.bands) band = std::numeric_limits<float>::quiet_NaN();
            const auto shot = shoot (forms[2], broken);
            check (shot.ok && shot.lit > 0.03 && shot.white < 5.0 && shot.mean < 0.5,
                   "NaN und Unendlich im Klang: Helligkeit " + juce::String (shot.mean, 3) + ", leuchtend " + juce::String (shot.lit, 2) + " %, fast weiss "
                   + juce::String (shot.white, 2) + " %");
        }
        // 7. An onset alone changes the picture.
        {
            auto struck = particleSound (0.4f);
            const auto calm = shoot (forms[0], struck);
            struck.flux = 1.0f;
            const auto hit = shoot (forms[0], struck);
            check (calm.ok && hit.ok && apart (calm, hit) > 2.0, "Einsatzwert sechs Sekunden lang auf 1 statt auf 0: Abstand " + juce::String (apart (calm, hit), 1) + " (mindestens 2)");
        }
        // 8. Time on the graphics card for a full picture at the size of the plugin window on a dense display.
        {
            particle::Field field (320000, 1u, true);
            particle::Frame f;
            f.drive = loud;
            f.dt = 1.0f / 30.0f;
            f.width = 2200;
            f.height = 1656;
            std::vector<double> times;
            std::vector<uint8_t> pixels;
            int gotW = 0, gotH = 0;
            bool ok = field.renderNow (f, 30);
            for (int i = 0; i < 40 && ok; ++i)
            {
                f.seconds += f.dt;
                f.form = forms[i % 3];
                ok = field.renderNow (f, 0) && field.take (pixels, gotW, gotH);
                times.push_back (field.lastGpuMs());
            }
            std::sort (times.begin(), times.end());
            const double median = times.empty() ? 0.0 : times[times.size() / 2], worst = times.empty() ? 0.0 : times.back();
            check (ok && gotW == 2200 && gotH == 1656 && median < 12.0, "Angeforderte 2200 mal 1656 Bildpunkte werden als " + juce::String (gotW) + " mal " + juce::String (gotH)
                   + " gerechnet (eins zu eins), bei reihum wechselnder Form Grafikkarte im Median " + juce::String (median, 2) + " ms, laengstes Bild "
                   + juce::String (worst, 2) + " ms (Median unter 12)");
            // A larger window is rendered smaller and scaled by the view.
            f.width = 3840;
            f.height = 2160;
            const bool large = field.renderNow (f, 0) && field.take (pixels, gotW, gotH);
            check (large && gotW * gotH <= 3700000 && gotW * gotH > 3300000 && std::abs (gotW * 2160 - gotH * 3840) < 3840 * 2,
                   "Angeforderte 3840 mal 2160 werden als " + juce::String (gotW) + " mal " + juce::String (gotH)
                   + " gerechnet (hoechstens 3,7 Millionen Bildpunkte, gleiches Seitenverhaeltnis)");
            bool bounded = true;
            juce::String sizes;
            for (auto size : { std::pair<int, int> { 4000, 4000 }, { 4400, 3312 }, { 6000, 900 }, { 1001, 5003 }, { 64000000, 64 }, { 1, 1 } })
            {
                f.width = size.first;
                f.height = size.second;
                bounded = bounded && field.renderNow (f, 0) && field.take (pixels, gotW, gotH) && gotW * gotH <= 3700000 && gotW % 2 == 0 && gotH % 2 == 0;
                sizes << (sizes.isEmpty() ? "" : ", ") << gotW << " mal " << gotH;
            }
            check (bounded, "Andere Formen bleiben unter der Grenze: 4000 mal 4000, 4400 mal 3312, 6000 mal 900, 1001 mal 5003, 64000000 mal 64 und 1 mal 1 werden als " + sizes + " gerechnet");
        }

        // ---- the view ----
        e->ambientButton.onClick();
        auto& ambient = *e->ambient;
        ambient.renderHidden = true;
        // 7z. As shipped the view offers the veil alone: no form key, the colour key in its place, and a state
        //     that names the embers or the ferro liquid shows the veil and keeps what it says.
        {
            proc.apvts.state.setProperty ("ambientParticles", true, nullptr);
            proc.apvts.state.setProperty ("ambientForm", 0, nullptr);
            ambient.timerCallback();
            const bool fromEmbers = ambient.particlesOn && ambient.particleForm == 1 && (int) proc.apvts.state.getProperty ("ambientForm") == 0;
            proc.apvts.state.setProperty ("ambientForm", 2, nullptr);
            ambient.timerCallback();
            const bool fromFerro = ambient.particleForm == 1 && (int) proc.apvts.state.getProperty ("ambientForm") == 2;
            e->setAmbient (false);
            e->setAmbient (true);
            const bool entered = ambient.particleForm == 1 && (int) proc.apvts.state.getProperty ("ambientForm") == 2;
            const bool keys = ! ambient.form.isVisible() && ambient.colour.isVisible() && ambient.particles.isVisible()
                              && ambient.colour.getRight() <= ambient.particles.getX() && ambient.particles.getX() - ambient.colour.getRight() <= 8
                              && ambient.getComponentAt (ambient.colour.getBounds().getCentre()) == &ambient.colour;
            check (fromEmbers && fromFerro && entered && keys, "Wie ausgeliefert: nur der Schleier, ein Zustand mit Glut oder Ferro zeigt den Schleier und behaelt seinen Eintrag, "
                   "keine Formtaste, die Farbtaste sitzt neben Partikel (Abstand " + juce::String (ambient.particles.getX() - ambient.colour.getRight()) + ")");
            // With one form the colour key has four steps: the colours of the veil stand under their own name.
            proc.apvts.state.setProperty ("ambientColour", 0, nullptr);
            ambient.timerCallback();
            ambient.setColour (0);
            juce::StringArray steps (ambient.colour.getButtonText());
            for (int i = 0; i < 4; ++i) { ambient.colour.onClick(); steps.add (ambient.colour.getButtonText()); }
            proc.apvts.state.setProperty ("ambientColour", 2, nullptr);     // a state that names the dusk colours outright
            ambient.timerCallback();
            const bool named = ambient.particleColour == 2 && ambient.colour.getButtonText() == juce::String::fromUTF8 ("Dämmerung");
            ambient.colour.onClick();
            const bool onward = ambient.particleColour == 1 && ambient.colour.getButtonText() == juce::String::fromUTF8 ("Röhre");
            check (steps.joinIntoString (", ") == juce::String::fromUTF8 ("Dämmerung, Röhre, Polarlicht, Silber, Dämmerung") && named && onward,
                   "Farbtaste mit einer Form: " + steps.joinIntoString (", ").replace (juce::String::fromUTF8 ("ö"), "oe").replace (juce::String::fromUTF8 ("ä"), "ae")
                   + " (kein doppelter Schritt), auch ein Zustand, der die Daemmerung beim Namen nennt, geht zur Roehre weiter");
            proc.apvts.state.removeProperty ("ambientColour", nullptr);
            proc.apvts.state.removeProperty ("ambientForm", nullptr);
            ambient.timerCallback();
            // A preview may still hold the embers: the colour key then names their own colours.
            ambient.setForm (0);            // what holdParticles does first
            const bool emberName = ambient.colour.getButtonText() == juce::String::fromUTF8 ("Röhre");
            ambient.setForm (1);
            check (emberName && ambient.colour.getButtonText() == juce::String::fromUTF8 ("Dämmerung"), "Vorschau mit Glut: die Farbtaste nennt deren eigene Farben, mit dem Schleier wieder die Daemmerung");
            fullScreenKeyChecks (ambient, [&] (bool ok, const juce::String& text) { check (ok, text); });
            // From here on all three forms are offered, so that the form key and the other two stay covered.
            ambient.offered = { true, true, true };
            ambient.resized();
            ambient.timerCallback();
            ambient.setColour (ambient.particleColour);
        }
        auto spin = [&] (auto ready, int limit = 600) {
            for (int i = 0; i < limit && ! ready(); ++i)
            {
                juce::Thread::sleep (10);
                ambient.timerCallback();
            }
            return ready();
        };
        auto picture = [&] {
            juce::Image image (juce::Image::RGB, 640, 360, true);
            juce::Graphics g (image);
            ambient.drawScene (g, image.getBounds());
            return image;
        };
        auto imagesApart = [&] (const juce::Image& a, const juce::Image& b) {
            double sum = 0;
            for (int y = 0; y < 360; y += 2)
                for (int x = 0; x < 640; x += 2)
                {
                    const auto p = a.getPixelAt (x, y), q = b.getPixelAt (x, y);
                    sum += std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue());
                }
            return sum / (3.0 * 320 * 180);
        };
        // 8a. A project that says nothing opens with the particles, and looking does not write the choice.
        {
            e->setAmbient (false);
            proc.apvts.state.removeProperty ("ambientParticles", nullptr);
            e->setAmbient (true);
            const bool on = ambient.particlesOn && ambient.field != nullptr && ambient.form.isVisible() && ambient.colour.isVisible() && ! ambient.lock.isVisible();
            const bool drawn = spin ([&] { return ambient.particleImage.isValid(); });
            const bool unwritten = ! proc.apvts.state.hasProperty ("ambientParticles");
            ambient.particles.onClick();
            const bool written = proc.apvts.state.hasProperty ("ambientParticles") && ! (bool) proc.apvts.state.getProperty ("ambientParticles");
            spin ([&] { return ambient.particleMix <= 0.0f && ambient.field == nullptr; });
            e->setAmbient (false);
            e->setAmbient (true);
            check (on && drawn && unwritten && written && ! ambient.particlesOn,
                   "Ohne Eintrag ambientParticles im Zustand: Partikel an und ein Bild da, der Eintrag bleibt ungeschrieben. Ausgeschaltet: im Zustand gemerkt, beim naechsten Oeffnen das Galeriebild");
        }
        spin ([&] { return ambient.shown >= 0; });
        ambient.fadeStart -= 9000;
        ambient.timerCallback();
        check (! ambient.particlesOn && ambient.particles.isVisible() && ! ambient.form.isVisible() && ! ambient.colour.isVisible() && ambient.lock.isVisible()
               && ambient.slideshow.isVisible() && ambient.field == nullptr,
               "Galeriebild: Taste Partikel sichtbar, Tasten fuer Form und Farbe verborgen, keine Grafikkarte belegt");
        const auto scene = picture();

        // 9. Switching on: old output is discarded, the keys of the picture step aside, the particles blend in.
        render (40, true);
        const double startedAt = juce::Time::getMillisecondCounterHiRes();        // before the click: what the click itself costs counts
        ambient.particles.onClick();
        const double clickMs = juce::Time::getMillisecondCounterHiRes() - startedAt;
        std::vector<float> scratch (4096);
        check (ambient.particlesOn && (bool) proc.apvts.state.getProperty ("ambientParticles") && proc.readScope (scratch.data(), 4096) == 0,
               "Einschalten: im Zustand gemerkt, alter Ausgang verworfen");
        check (ambient.form.isVisible() && ambient.colour.isVisible() && ! ambient.lock.isVisible() && ! ambient.slideshow.isVisible() && ! ambient.motion.isVisible()
               && ambient.gallery.isVisible() && ambient.screen.isVisible() && ambient.studio.isVisible(),
               "Tasten: Form und Farbe sichtbar, Bild halten, Diashow und Bewegung treten zurueck, Galerie, Vollbild und Studio bleiben");
        const bool appeared = spin ([&] { return ambient.particleImage.isValid(); });
        const double firstMs = juce::Time::getMillisecondCounterHiRes() - startedAt;
        const bool blended = spin ([&] { return ambient.particleMix >= 1.0f; });
        check (appeared && blended && clickMs < 20.0 && imagesApart (scene, picture()) > 8.0, "Einschalten: der Klick selbst " + juce::String (clickMs, 1)
               + " ms (unter 20, der Aufbau laeuft in einem eigenen Thread), erstes Partikelbild " + juce::String (juce::roundToInt (firstMs))
               + " ms nach dem Klick, eingeblendet, Abstand zum Galeriebild " + juce::String (imagesApart (scene, picture()), 1) + " (mindestens 8)");
        check (ambient.getComponentAt (ambient.screen.getBounds().getCentre()) == &ambient.screen
               && ambient.getComponentAt (ambient.form.getBounds().getCentre()) == &ambient.form
               && ambient.getComponentAt (ambient.play.getBounds().getCentre()) == &ambient.play, "Tasten liegen ueber dem Partikelbild und nehmen den Klick");

        // 10. The view hears the plugin: sound moves the values, a host that stops lets them fall.
        float heardLoud = 0.0f, heardBass = 0.0f;
        for (int i = 0; i < 30; ++i)
        {
            render (3, i == 0);
            juce::Thread::sleep (30);
            ambient.timerCallback();
            heardLoud = std::max (heardLoud, ambient.heard.level);
            heardBass = std::max (heardBass, ambient.heard.bass);
        }
        const int taken = ambient.picturesTaken;
        spin ([&] { return ambient.heard.level < 0.005f; }, 300);
        check (heardLoud > 0.3f && ambient.heard.level < 0.02f && ambient.picturesTaken > taken,
               "Klang des Plugins kommt an: Pegel bis " + juce::String (heardLoud, 2) + ", Bass bis " + juce::String (heardBass, 2)
               + ", ohne neue Bloecke faellt der Pegel auf " + juce::String (ambient.heard.level, 3) + ", die Bilder laufen weiter");

        // 11. The form key walks through the three forms and is remembered.
        const auto emberPicture = picture();
        ambient.form.onClick();
        const bool second = ambient.particleForm == 1 && (int) proc.apvts.state.getProperty ("ambientForm") == 1 && ambient.form.getButtonText() == "Schleier";
        ambient.form.onClick();
        const bool third = ambient.particleForm == 2 && ambient.form.getButtonText() == "Ferro";
        for (int i = 0; i < 150; ++i) { juce::Thread::sleep (20); ambient.timerCallback(); }
        const double moved = imagesApart (emberPicture, picture());
        ambient.form.onClick();
        check (second && third && ambient.particleForm == 0 && moved > 4.0, "Formtaste: Glut, Schleier, Ferro und wieder Glut, nach drei Sekunden Ferro Abstand zum Glutbild "
               + juce::String (moved, 1) + " (mindestens 4)");

        // 11a. The colour key walks through the five entries and is remembered, also in a saved state. That a colour
        //      mode changes the picture is checked above with the renderer alone (3c).
        {
            const bool first = ambient.particleColour == 0 && ambient.colour.getButtonText() == "Farbe";
            juce::StringArray seen;
            bool stored = true;
            for (int i = 1; i <= particle::numColours; ++i)
            {
                ambient.colour.onClick();
                stored = stored && ambient.particleColour == i % particle::numColours
                         && (int) proc.apvts.state.getProperty ("ambientColour") == ambient.particleColour;
                seen.add (ambient.colour.getButtonText());
            }
            juce::MemoryBlock saved;
            ambient.colour.onClick();
            ambient.colour.onClick();
            ambient.colour.onClick();               // Polarlicht
            proc.getStateInformation (saved);
            ambient.colour.onClick();
            proc.setStateInformation (saved.getData(), (int) saved.getSize());
            ambient.timerCallback();
            const bool loaded = ambient.particleColour == 3 && ambient.colour.getButtonText() == "Polarlicht";
            while (ambient.particleColour != 0) ambient.colour.onClick();
            check (first && stored && loaded && seen.joinIntoString (", ") == juce::String::fromUTF8 ("Röhre, Dämmerung, Polarlicht, Silber, Farbe"),
                   "Farbtaste: " + seen.joinIntoString (", ").replace (juce::String::fromUTF8 ("ö"), "oe").replace (juce::String::fromUTF8 ("ä"), "ae")
                   + ", im Zustand gemerkt und aus dem Zustand geladen");
        }

        // 12. The pointer stirs.
        {
            const juce::MouseEvent move (juce::Desktop::getInstance().getMainMouseSource(), { 480.0f, 200.0f }, juce::ModifierKeys(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                         &ambient, &ambient, juce::Time::getCurrentTime(), { 480.0f, 200.0f }, juce::Time::getCurrentTime(), 1, false);
            ambient.mouseMove (move);
            const float pulled = ambient.pointerPull;
            const bool placed = ambient.pointerX > -1.0f && ambient.pointerX < 1.0f && std::abs (ambient.pointerY - (1.0f - 400.0f / (float) ambient.getHeight())) < 0.01f;
            for (int i = 0; i < 100; ++i) { juce::Thread::sleep (20); ambient.timerCallback(); }
            check (pulled > 0.4f && placed && ambient.pointerPull < 0.5f * pulled, "Mauszeiger ruehrt: Zug " + juce::String (pulled, 2) + ", nach zwei Sekunden "
                   + juce::String (ambient.pointerPull, 2));
        }

        // 13. The gallery stays: picking a picture returns to the picture.
        ambient.gallery.onClick();
        check (ambient.grid && ! ambient.form.isVisible() && ambient.particles.isVisible(), "Galerie oeffnet sich ueber den Partikeln");
        ambient.select (3, true);
        const bool back = ! ambient.particlesOn && ! (bool) proc.apvts.state.getProperty ("ambientParticles") && ! ambient.grid;
        const bool faded = spin ([&] { return ambient.particleMix <= 0.0f && ambient.particleImage.isNull() && ambient.shown == 3; });
        check (back && faded && ambient.lock.isVisible() && ambient.slideshow.isVisible() && ! ambient.form.isVisible(),
               "Bild in der Galerie gewaehlt: Partikel aus, Bild 4 zu sehen, Tasten des Bilds wieder da");

        // 14. Leaving gives the graphics card back, coming back restores the choice.
        ambient.particles.onClick();
        ambient.form.onClick();
        ambient.form.onClick();
        spin ([&] { return ambient.particleImage.isValid(); });
        e->setAmbient (false);
        const bool released = ambient.field == nullptr && ambient.particleImage.isNull();
        e->setAmbient (true);
        check (released && ambient.particlesOn && ambient.particleForm == 2 && ambient.field != nullptr && spin ([&] { return ambient.particleImage.isValid(); }),
               "Studio und zurueck: Grafikkarte freigegeben, danach wieder Partikel in der Form Ferro");

        // 14a. A live capture that succeeded lets the veil stand still once. What counts is the worker's word
        // that the captured sound has become a material, not the click: a capture that found nothing to take
        // shows nothing. Mostly it is taken in the studio while this view is away: coming back in time shows it
        // once, coming back late does not, and neither a project that brings its captures along nor the hold of
        // the reverb is one. What has been shown is noted in the processor: a view that is built anew (a closed
        // and opened editor) does not show it again. Two captures in a row are one standing still.
        {
            auto showVeil = [&] (int formToShow) { proc.apvts.state.setProperty ("ambientForm", formToShow, nullptr); ambient.timerCallback(); };
            // the conductor is read only once the field is ready: until then it belongs to the thread that builds the picture
            auto crystals = [&] { return ambient.field != nullptr && ambient.field->ready() ? (int) ambient.field->conductor().crystalsEver() : -1; };
            auto ticks = [&] (int n) { for (int i = 0; i < n; ++i) { juce::Thread::sleep (10); ambient.timerCallback(); } };
            auto workerSays = [&] (uint32_t count) {         // without a tick of the view: it is away meanwhile
                for (int i = 0; i < 1000 && proc.materials.liveCaptures() != count; ++i) juce::Thread::sleep (10);
                return proc.materials.liveCaptures() == count;
            };
            showVeil (1);
            spin ([&] { return ambient.particleImage.isValid(); });
            const uint32_t first = proc.materials.liveCaptures();
            // nothing to take: the history has just been forgotten
            proc.materials.forgetHistory();
            const bool refused = ! proc.freezeLayer (0);
            ticks (50);
            const bool nothing = refused && proc.materials.liveCaptures() == first && ! ambient.capturePending() && crystals() == 0;
            // a capture that succeeds while the veil is seen
            render (60, true);
            const bool took = proc.freezeLayer (0);
            const bool told = workerSays (first + 1);
            const bool stood = spin ([&] { return crystals() == 1; }, 300);
            ticks (80);
            const bool once = took && told && stood && crystals() == 1 && ! ambient.capturePending()
                           && proc.materials.liveCapturesShown() == first + 1;
            // a second one while the net still stands: it belongs to the same standing still
            render (20, true);
            const bool tookAgain = proc.freezeLayer (0) && workerSays (first + 2);
            ticks (80);
            const bool together = tookAgain && crystals() == 1 && ! ambient.capturePending() && proc.materials.liveCapturesShown() == first + 2;
            // taken in the studio, back in time
            e->setAmbient (false);
            render (20, true);
            const bool tookAway = proc.freezeLayer (0) && workerSays (first + 3);
            const bool waits = ambient.capturePending();
            e->setAmbient (true);
            const bool shownBack = spin ([&] { return crystals() == 1; }, 600);
            ticks (80);
            const bool onceBack = tookAway && waits && shownBack && crystals() == 1 && ! ambient.capturePending();
            // away and back once more, at once: the same capture is fresh by the clock, but it has been shown
            e->setAmbient (false);
            e->setAmbient (true);
            spin ([&] { return ambient.particleImage.isValid() && crystals() >= 0; }, 600);
            ticks (80);
            const bool notAgain = crystals() == 0 && ! ambient.capturePending();
            // a view that is built anew, as with a closed and opened editor, knows it too
            bool newView = false;
            {
                AmbientView other (proc);
                newView = ! other.capturePending();
            }
            // taken in the studio, back too late (for this the view calls a capture stale after 0.3 s, not after 20)
            e->setAmbient (false);
            render (20, true);
            const bool tookLate = proc.freezeLayer (0) && workerSays (first + 4);
            const double freshFor = ambient.captureFreshMs;
            ambient.captureFreshMs = 300.0;
            juce::Thread::sleep (500);
            e->setAmbient (true);
            spin ([&] { return ambient.particleImage.isValid() && crystals() >= 0; }, 600);
            ticks (80);
            const bool expired = tookLate && crystals() == 0 && ! ambient.capturePending() && proc.materials.liveCapturesShown() == proc.materials.liveCaptures();
            ambient.captureFreshMs = freshFor;
            // what a project brings along, and the hold of the reverb
            juce::XmlElement kept ("materials");
            proc.materials.save (kept);
            proc.materials.restore (&kept);
            if (auto* hold = proc.apvts.getParameter ("revFreeze")) hold->setValueNotifyingHost (1.0f);
            render (20, true);
            ticks (100);
            const bool noOthers = proc.materials.liveCaptures() == first + 4 && crystals() == 0 && ! ambient.capturePending();
            if (auto* hold = proc.apvts.getParameter ("revFreeze")) hold->setValueNotifyingHost (0.0f);
            check (nothing && once && together && onceBack && notAgain && newView && expired && noOthers,
                   juce::String ("Live-Aufnahme und Schleier: ohne Material keine Kristallisation (") + (nothing ? "ja" : "NEIN") + "), eine gelungene Aufnahme bei sichtbarem Schleier genau einmal ("
                   + (once ? "ja" : "NEIN") + "), eine zweite waehrend der Kristallisation gehoert zu ihr (" + (together ? "ja" : "NEIN")
                   + "), im Studio aufgenommen und rechtzeitig zurueck genau einmal (" + (onceBack ? "ja" : "NEIN") + "), noch einmal weg und zurueck nicht wieder ("
                   + (notAgain ? "ja" : "NEIN") + "), eine neu gebaute Ansicht kennt sie als gezeigt (" + (newView ? "ja" : "NEIN") + "), zu spaet zurueck gar nicht ("
                   + (expired ? "ja" : "NEIN") + "), ein geladenes Material und das Halten des Halls zaehlen nicht (" + (noOthers ? "ja" : "NEIN") + "), gelungene Aufnahmen laut Arbeiter "
                   + juce::String ((int) (proc.materials.liveCaptures() - first)) + " (4)");
            showVeil (2);
            spin ([&] { return ambient.particleImage.isValid(); });
        }
        // 15. The smallest window: the top row ends before Studio, with and without particles.
        {
            e->setBoundsConstrained ({ 0, 0, 825, FilterlaborEditor::heightFor (825) });
            const bool narrow = ambient.getWidth() == 825;
            auto rowFits = [&] (std::initializer_list<juce::Component*> keys) {
                int right = ambient.getWidth();
                for (auto* key : keys)
                {
                    if (! key->isVisible() || key->getRight() > right) return false;
                    right = key->getX();
                }
                return right >= ambient.studio.getRight() + 4;
            };
            ambient.offered = { false, true, false };
            ambient.resized();
            ambient.controls (true);
            const bool asShipped = ! ambient.form.isVisible() && rowFits ({ &ambient.screen, &ambient.gallery, &ambient.particles, &ambient.colour });
            const int shippedLeft = ambient.colour.getX();
            ambient.offered = { true, true, true };
            ambient.resized();
            ambient.controls (true);
            const bool withParticles = rowFits ({ &ambient.screen, &ambient.gallery, &ambient.particles, &ambient.form, &ambient.colour });
            ambient.particles.onClick();
            const bool withPicture = rowFits ({ &ambient.screen, &ambient.gallery, &ambient.particles, &ambient.slideshow, &ambient.lock, &ambient.motion })
                                     || (! ambient.motion.isVisible() && rowFits ({ &ambient.screen, &ambient.gallery, &ambient.particles, &ambient.slideshow, &ambient.lock }));
            check (narrow && asShipped && withParticles && withPicture, "Fenster 825 breit: obere Tastenreihe ohne Ueberlappung, wie ausgeliefert linke Kante bei "
                   + juce::String (shippedLeft) + ", mit allen Tasten bei " + juce::String (ambient.motion.getX()) + ", Studio endet bei " + juce::String (ambient.studio.getRight()));
        }

        // 16. What the picture costs on the way into the window: copying it into an image.
        {
            std::vector<uint8_t> pixels ((size_t) 2200 * 1656 * 4, 60);
            const double start = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 20; ++i) ambient.adopt (pixels, 2200, 1656);
            const double each = (juce::Time::getMillisecondCounterHiRes() - start) / 20.0;
            check (each < 8.0, "Bild von 3,6 Millionen Punkten uebernehmen: " + juce::String (each, 2) + " ms (unter 8)");
        }

        // 17. Picking the picture that is already chosen also returns to the picture.
        {
            ambient.particles.onClick();
            const bool on = ambient.particlesOn;
            ambient.gallery.onClick();
            ambient.select (ambient.selected, true);
            check (on && ! ambient.particlesOn && ! (bool) proc.apvts.state.getProperty ("ambientParticles") && ! ambient.grid,
                   "Dasselbe Bild noch einmal gewaehlt: Partikel aus");
        }
        // 18. A preset that changes the picture behind the particles does not bring the motion key back, and
        //     switching the particles on stops the slide show.
        {
            ambient.controls (true);
            ambient.slideshow.onClick();
            const bool sliding = ambient.slideshow.getToggleState();
            ambient.particles.onClick();
            const bool stopped = ! ambient.slideshow.getToggleState();
            ambient.select (ambient.selected == 1 ? 2 : 1, false);
            check (sliding && stopped && ambient.particlesOn && ! ambient.motion.isVisible() && ! ambient.lock.isVisible() && ambient.form.isVisible(),
                   "Bildwechsel ohne Zutun des Nutzers (select ohne Handwahl, wie ihn ein Preset ausloest) hinter den Partikeln: Taste Bewegung bleibt verborgen, die Diashow haelt beim Einschalten an");
        }
        // 19. A project loaded while the view is open brings its own choice of particles and form.
        {
            ambient.form.onClick();                 // some form other than the saved one below
            juce::MemoryBlock saved;
            const int savedForm = ambient.particleForm;
            proc.getStateInformation (saved);
            ambient.particles.onClick();
            ambient.form.onClick();
            const bool changed = ! ambient.particlesOn && ambient.particleForm != savedForm;
            proc.setStateInformation (saved.getData(), (int) saved.getSize());
            ambient.timerCallback();
            check (changed && ambient.particlesOn && ambient.particleForm == savedForm && ambient.field != nullptr,
                   "Zustand bei offener Ansicht geladen: Partikel wieder an, Form " + juce::String (ambient.particleForm + 1) + " wie gesichert");
        }
        // 20. A failure in the middle: back to the gallery picture with a message, the next try gets a new field.
        {
            spin ([&] { return ambient.particleImage.isValid() && ambient.particleMix >= 1.0f; });
            ambient.field->injectFailure ("test");
            ambient.timerCallback();
            const bool fell = ! ambient.particlesOn && ! (bool) proc.apvts.state.getProperty ("ambientParticles") && ambient.field == nullptr
                              && ambient.message.contains ("test") && ambient.lock.isVisible();
            // The way back blends over most of a second, and every step of it has to be painted: the renderer is
            // gone by then, so nothing else asks for a repaint.
            struct Counter : juce::CachedComponentImage
            {
                explicit Counter (int& n) : count (n) {}
                void paint (juce::Graphics&) override {}
                bool invalidateAll() override { ++count; return true; }
                bool invalidate (const juce::Rectangle<int>&) override { ++count; return true; }
                void releaseResources() override {}
                int& count;
            };
            int repaints = 0, steps = 0;
            const float mixAtFailure = ambient.particleMix;
            ambient.blend = 1.0f;                   // no change of the gallery picture under way that would repaint anyway
            ambient.previous = {};
            ambient.setCachedComponentImage (new Counter (repaints));
            while (ambient.particleMix > 0.0f && steps < 600)
            {
                juce::Thread::sleep (10);
                ambient.timerCallback();
                ++steps;
            }
            ambient.setCachedComponentImage (nullptr);
            check (mixAtFailure > 0.5f && steps >= 10 && repaints >= steps, "Nach dem Fehler wird das Ausblenden gezeichnet: " + juce::String (steps)
                   + " Schritte bis zum Galeriebild, " + juce::String (repaints) + " Aufforderungen zum Zeichnen (mindestens eine je Schritt)");
            const bool gone = spin ([&] { return ambient.particleMix <= 0.0f && ambient.particleImage.isNull(); });
            ambient.particles.onClick();
            const bool again = spin ([&] { return ambient.particleImage.isValid(); });
            check (fell && gone && again, "Fehler mitten im Betrieb: zurueck zum Galeriebild mit Meldung (" + ambient.message + "), neuer Versuch zeichnet wieder");
        }
        // 21. A picture that is left out does not slow the flow down: the next one covers the whole time.
        {
            spin ([&] { return ambient.particleMix >= 1.0f; });
            // A second call right after the first finds the picture still on its way. Should the graphics card
            // ever be faster than that, the try is repeated: the case has to happen to be tested.
            bool leftOut = false;
            double startedAt = 0.0;
            int tries = 0;
            for (; tries < 30 && ! leftOut; ++tries)
            {
                juce::Thread::sleep (40);
                ambient.timerCallback();            // takes what is there and starts a picture
                startedAt = ambient.lastSubmitted;
                ambient.timerCallback();            // at once again
                leftOut = ambient.lastSubmitted == startedAt;
            }
            juce::Thread::sleep (60);
            ambient.timerCallback();
            const double covered = (ambient.lastSubmitted - startedAt) * 0.001;
            check (leftOut && ambient.lastSubmitted > startedAt && std::abs ((double) ambient.submittedDt - std::min (0.1, covered)) < 0.004,
                   leftOut ? "Ausgelassenes Bild (im " + juce::String (tries) + ". Versuch): das naechste rechnet " + juce::String (ambient.submittedDt * 1000.0f, 1)
                             + " ms weiter, vergangen sind " + juce::String (covered * 1000.0, 1) + " ms"
                           : juce::String ("Ausgelassenes Bild: in 30 Versuchen wurde keines ausgelassen, der Fall ist nicht geprueft"));
        }
        // 22. Without particles the view still empties the output buffer, so the studio view finds nothing old.
        {
            ambient.particles.onClick();
            const bool off = ! ambient.particlesOn;
            render (40, true);
            ambient.timerCallback();
            ambient.timerCallback();
            check (off && proc.readScope (scratch.data(), 4096) == 0, "Ohne Partikel: der Puffer des Ausgangs wird trotzdem geleert");
            spin ([&] { return ambient.particleMix <= 0.0f; });
            ambient.timerCallback();
            check (ambient.field == nullptr, "Nach dem Ausblenden ist die Grafikkarte freigegeben");
        }
        // 23. The whole way of one picture into a window of 2200 x 1656: read back, copy, draw.
        {
            particle::Field field (320000, 1u, true);
            particle::Frame f;
            f.drive = loud;
            f.width = 2200;
            f.height = 1656;
            std::vector<uint8_t> pixels;
            int gotW = 0, gotH = 0;
            juce::Image window (juce::Image::ARGB, 2200, 1656, true);
            std::vector<double> readMs, copyMs, drawMs;
            bool ok = field.renderNow (f, 10);
            for (int i = 0; i < 20 && ok; ++i)
            {
                ok = field.renderNow (f, 0);
                const double a = juce::Time::getMillisecondCounterHiRes();
                ok = ok && field.take (pixels, gotW, gotH);
                const double b = juce::Time::getMillisecondCounterHiRes();
                ambient.adopt (pixels, gotW, gotH);
                const double c = juce::Time::getMillisecondCounterHiRes();
                {
                    juce::Graphics g (window);
                    g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
                    g.drawImage (ambient.particleImage, window.getBounds().toFloat());
                }
                const double d = juce::Time::getMillisecondCounterHiRes();
                readMs.push_back (b - a);
                copyMs.push_back (c - b);
                drawMs.push_back (d - c);
            }
            auto median = [] (std::vector<double>& v) { std::sort (v.begin(), v.end()); return v.empty() ? 0.0 : v[v.size() / 2]; };
            const double read = median (readMs), copy = median (copyMs), draw = median (drawMs);
            check (ok && read + copy + draw < 25.0, "Weg eines Bilds von " + juce::String (gotW) + " mal " + juce::String (gotH) + " ins Fenster (Median aus 20): zuruecklesen "
                   + juce::String (read, 2) + " ms, kopieren " + juce::String (copy, 2) + " ms, in ein Bild von 2200 mal 1656 zeichnen " + juce::String (draw, 2)
                   + " ms, laengstes Zeichnen " + juce::String (drawMs.empty() ? 0.0 : drawMs.back(), 2) + " ms (Summe der Mediane unter 25)");
            ambient.particleImage = {};
        }
        e->setAmbient (false);
        std::printf ("Partikel: %d Fehler\n", fails);
        proc.editorBeingDeleted (ed.get());
        return fails ? 1 : 0;
    }
    if (std::getenv ("FL_WEATHER_TEST"))
    {
        // Living landscape: the weather in the Ambient picture, drawn without the view into 640 x 360 images.
        int fails = 0;
        auto check = [&] (bool ok, const juce::String& text) { std::printf ("%s  %s\n", ok ? "OK   " : "FEHLER", text.toRawUTF8()); if (! ok) ++fails; };
        using ambientMotion::Weather;
        using ambientMotion::Sky;
        constexpr int scenes = AmbientData::namedResourceListSize, w = 640, h = 360;
        std::vector<juce::Image> covers;
        for (int i = 0; i < scenes; ++i)
        {
            int bytes = 0;
            const auto* data = AmbientData::getNamedResource (AmbientData::namedResourceList[i], bytes);
            const auto picture = juce::ImageFileFormat::loadFrom (data, (size_t) bytes);
            juce::Image cover (juce::Image::RGB, w, h, true);
            juce::Graphics g (cover);
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.drawImageWithin (picture, 0, 0, w, h, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
            covers.push_back (picture.isValid() ? cover : juce::Image());
        }
        check (scenes == 26 && std::all_of (covers.begin(), covers.end(), [] (const juce::Image& im) { return im.isValid(); }), "26 eingebaute Bilder geladen");
        auto frame = [&] (int scene, double t, const Sky* sky) {
            auto image = covers[(size_t) scene].createCopy();
            juce::Graphics g (image);
            if (sky) ambientMotion::draw (g, image, image.getBounds(), scene, t, 1.0f, *sky);
            else ambientMotion::draw (g, image, image.getBounds(), scene, t, 1.0f);
            return image;
        };
        auto difference = [&] (const juce::Image& a, const juce::Image& b) {      // mean absolute difference per channel
            const juce::Image::BitmapData da (a, juce::Image::BitmapData::readOnly), db (b, juce::Image::BitmapData::readOnly);
            double sum = 0;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    const auto p = da.getPixelColour (x, y), q = db.getPixelColour (x, y);
                    sum += std::abs (p.getRed() - q.getRed()) + std::abs (p.getGreen() - q.getGreen()) + std::abs (p.getBlue() - q.getBlue());
                }
            return sum / (3.0 * w * h);
        };
        const Weather kinds[] { Weather::none, Weather::storm, Weather::frost, Weather::radio, Weather::water, Weather::ground, Weather::room };
        const char* kindNames[] { "none", "storm", "frost", "radio", "water", "ground", "room" };

        // 1. Calm stays calm: level 0 paints exactly the pixels of the call without a sky.
        int calmScenes = 0;
        for (int scene = 0; scene < scenes; ++scene)
        {
            bool same = true;
            for (double t : { 3.7, 41.2 })
            {
                const auto plain = frame (scene, t, nullptr);
                for (auto kind : kinds)
                {
                    const Sky sky { kind, 0.0f, 12.0 };
                    same &= difference (plain, frame (scene, t, &sky)) == 0.0;
                }
            }
            calmScenes += same ? 1 : 0;
        }
        check (calmScenes == scenes, juce::String (calmScenes) + " von 26 Szenen bei Pegel 0 pixelgleich (alle Arten, Drift 12)");

        // 2. Every kind is visible at level 1.
        double flashAt = 10.0;
        for (int i = 0; i <= 2000; ++i)
            if (ambientMotion::flash (10.0 + i * 0.001) > ambientMotion::flash (flashAt)) flashAt = 10.0 + i * 0.001;
        for (int k = 1; k < 7; ++k)
        {
            int visible = 0;
            double smallest = 1.0e9, largest = 0;
            for (int scene = 0; scene < scenes; ++scene)
            {
                const Sky sky { kinds[k], 1.0f, 4.0 };
                double d = 0;
                if (kinds[k] == Weather::storm)
                    for (int m = 0; m < 40; ++m)
                    {
                        const double t = 10.0 + 2.0 * m / 39.0;
                        d = std::max (d, difference (frame (scene, t, nullptr), frame (scene, t, &sky)));
                    }
                else d = difference (frame (scene, 11.0, nullptr), frame (scene, 11.0, &sky));
                visible += d > 0.5 ? 1 : 0;
                smallest = std::min (smallest, d);
                largest = std::max (largest, d);
            }
            const int needed = kinds[k] == Weather::storm ? 20 : 6;
            check (visible >= needed, juce::String (kindNames[k]) + ": in " + juce::String (visible) + " von 26 Szenen sichtbar (mindestens "
                   + juce::String (needed) + "), Abweichung " + juce::String (smallest, 2) + " bis " + juce::String (largest, 2));
        }

        // 3. No jump with the level.
        for (auto [scene, kind, name] : { std::tuple { 9, Weather::storm, "storm, Szene 9" }, std::tuple { 21, Weather::room, "room, Szene 21" } })
        {
            const Sky none { kind, 0.0f, 3.0 }, full { kind, 1.0f, 3.0 };
            const double whole = difference (frame (scene, flashAt, &none), frame (scene, flashAt, &full));
            double step = 0;
            auto last = frame (scene, flashAt, &none);
            for (int i = 1; i <= 50; ++i)
            {
                const Sky sky { kind, (float) i / 50.0f, 3.0 };
                auto next = frame (scene, flashAt, &sky);
                step = std::max (step, difference (last, next));
                last = next;
            }
            check (whole > 0 && step <= 0.08 * whole, juce::String ("Pegel 0 bis 1 in 50 Schritten (") + name + "): groesster Schritt "
                   + juce::String (100.0 * step / std::max (whole, 1.0e-9), 1) + " % der ganzen Aenderung " + juce::String (whole, 2));
        }

        // 4. No jump with the speed.
        {
            const Sky a { Weather::storm, 0.5f, 5.0 }, b { Weather::storm, 0.5f, 5.033 };
            const double t = flashAt;
            const double shifted = difference (frame (9, t, &a), frame (9, t, &b));
            const double calmFrame = difference (frame (9, t, nullptr), frame (9, t + 0.033, nullptr));
            check (shifted <= 1.5 * calmFrame, "Drift 5,0 auf 5,033: " + juce::String (shifted, 3) + " gegen ruhigen Regen in einem Bild "
                   + juce::String (calmFrame, 3) + " (Faktor " + juce::String (shifted / calmFrame, 2) + ", hoechstens 1,5)");
        }

        // 5. Weather per pot, by name.
        const std::pair<const char*, Weather> expected[] {
            { "hydrophone", Weather::water }, { "geophone", Weather::ground }, { "electromagnetic-field", Weather::radio },
            { "contact-microphone", Weather::ground }, { "abandoned-factory", Weather::room }, { "room-tone", Weather::room },
            { "shortwave-radio", Weather::radio }, { "metal-resonance", Weather::ground }, { "ice-cracking", Weather::frost },
            { "distant-thunder", Weather::storm }, { "bunker-ambience", Weather::room }, { "underwater-resonance", Weather::water } };
        int matched = 0;
        for (auto [folder, weather] : expected)
            for (int c = 0; c < found::numCategories; ++c)
                if (juce::String (found::categories[c].folder) == folder && ambientMotion::weatherFor (c) == weather) ++matched;
        check (matched == 12 && ambientMotion::weatherFor (-1) == Weather::none && ambientMotion::weatherFor (12) == Weather::none,
               juce::String (matched) + " von 12 Toepfen mit dem richtigen Wetter, unbekannter Topf ohne Wetter");

        // 6. Time.
        auto timed = [&] (const Sky* sky) {
            auto image = covers[9].createCopy();
            juce::Graphics g (image);
            const double start = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 200; ++i)
            {
                if (sky) ambientMotion::draw (g, image, image.getBounds(), 9, 10.0 + i * 0.033, 1.0f, *sky);
                else ambientMotion::draw (g, image, image.getBounds(), 9, 10.0 + i * 0.033, 1.0f);
            }
            return (juce::Time::getMillisecondCounterHiRes() - start) / 200.0;
        };
        auto fastest = [&] (const Sky* sky) { timed (sky); return std::min ({ timed (sky), timed (sky), timed (sky) }); };
        const Sky storm { Weather::storm, 1.0f, 4.0 }, frost { Weather::frost, 1.0f, 4.0 };
        const double calmMs = fastest (nullptr), stormMs = fastest (&storm), frostMs = fastest (&frost);
        check (stormMs < 3.0 * calmMs && frostMs < 3.0 * calmMs, "Zeichnen Szene 9 (schnellster von drei Laeufen): ruhig " + juce::String (calmMs, 3)
               + " ms, Sturm " + juce::String (stormMs, 3) + " ms (Faktor " + juce::String (stormMs / calmMs, 2) + "), Frost "
               + juce::String (frostMs, 3) + " ms (Faktor " + juce::String (frostMs / calmMs, 2) + "), hoechstens 3");

        // 7. A change of weather blends: storm to frost at level 0.8 in 30 frames, scene 9, fixed time.
        {
            const Sky old { Weather::storm, 0.8f, 7.0 }, fresh { Weather::frost, 0.8f, 7.0 };
            auto mixed = [&] (float w) { return Sky { Weather::frost, 0.8f * w, 7.0, Weather::storm, 0.8f * (1.0f - w) }; };
            const auto first = mixed (0.0f), lastSky = mixed (1.0f);
            check (difference (frame (9, flashAt, &first), frame (9, flashAt, &old)) == 0.0
                   && difference (frame (9, flashAt, &lastSky), frame (9, flashAt, &fresh)) == 0.0,
                   "Wechsel: bei 0 pixelgleich mit dem alten Wetter allein, bei 1 mit dem neuen allein");
            const double whole = difference (frame (9, flashAt, &old), frame (9, flashAt, &fresh));
            double step = 0;
            auto previous = frame (9, flashAt, &first);
            for (int i = 1; i <= 30; ++i)
            {
                const float x = (float) i / 30.0f;            // the blend as the view runs it, through smoothstep
                const auto sky = mixed (x * x * (3.0f - 2.0f * x));
                auto next = frame (9, flashAt, &sky);
                step = std::max (step, difference (previous, next));
                previous = next;
            }
            check (whole > 0 && step <= 0.08 * whole, "Wechsel Sturm zu Frost in 30 Bildern (Smoothstep wie in der Ansicht): groesster Schritt "
                   + juce::String (100.0 * step / std::max (whole, 1.0e-9), 1) + " % der ganzen Aenderung " + juce::String (whole, 2) + " (hoechstens 8 %)");
        }
        std::printf ("Wetter: %d Fehler\n", fails);
        return fails ? 1 : 0;
    }
    if (std::getenv ("FL_LANGUAGE_TEST"))
    {
        if (ui::language() != ui::Language::english || ui::translate ("Klänge") != "Sounds"
            || ui::format (1240, "Hz") != "1.24 kHz" || ! e->playNote.getTooltip().startsWith ("Play")) return 1;
        // A disabled EQ band reads "Off" in the English menu (the whole entry is one string)
        for (int band = 1; band <= 4; ++band)
            if (ui::translate ("Band " + juce::String (band) + ": Aus") != "Band " + juce::String (band) + ": Off") return 7;

        for (int page = 0; page < 6; ++page)
        {
            e->showTab (page);
            const auto before = proc.apvts.copyState();
            e->languageButton.onClick();
            ui::loadLanguage();
            if (ui::language() != ui::Language::german || ui::translate ("Hall") != "Hall"
                || ui::format (1240, "Hz") != "1,24 kHz" || ! e->playNote.getTooltip().startsWith ("Spielt")) return 2;
            if (page == 1 && ! e->presets.text.startsWith ("Grundeinstellung")) return 3;
            e->languageButton.onClick();
            ui::loadLanguage();
            if (ui::language() != ui::Language::english || e->tab != page
                || ! before.isEquivalentTo (proc.apvts.copyState())) return 4;
            if (page == 1 && ! e->presets.text.startsWith ("Default")) return 5;
        }
        return 0;
    }
    if (std::getenv ("FL_THEME_TEST"))
    {
        // The switch changes only the look: palette, stored preference, own colours of the text fields.
        auto same = [] (const ui::Theme& a, const ui::Theme& b)
        {
            return a.ground == b.ground && a.text == b.text && a.raisedTop == b.raisedTop && a.insetFill == b.insetFill
                && a.chip == b.chip && a.glowGain == b.glowGain;
        };
        if (ui::darkTheme() || ! same (ui::theme, ui::makeTheme (false)) || ui::text.getBrightness() > 0.3f) return 1;
        for (int page = 0; page < 6; ++page)
        {
            e->showTab (page);
            const auto before = proc.apvts.copyState();
            e->themeButton.onClick();
            ui::loadTheme();
            if (! ui::darkTheme() || ! same (ui::theme, ui::makeTheme (true))) return 2;
            if (ui::text.getBrightness() < 0.8f || ui::ground.getBrightness() > 0.25f) return 3;
            if (e->presetName.findColour (juce::TextEditor::textColourId) != ui::text
                || e->browser.query.findColour (juce::TextEditor::backgroundColourId) != ui::ground) return 4;
            e->themeButton.onClick();
            ui::loadTheme();
            if (ui::darkTheme() || ! same (ui::theme, ui::makeTheme (false)) || e->tab != page
                || ! before.isEquivalentTo (proc.apvts.copyState())) return 5;
            if (e->presetName.findColour (juce::TextEditor::textColourId) != ui::text) return 6;
        }
        return 0;
    }
    if (std::getenv ("FL_GERMAN")) e->languageButton.onClick();
    if (std::getenv ("FL_DARK")) e->themeButton.onClick();
    if (const char* midiPath = std::getenv ("FL_MIDI"))
    {
        // own fugue as via the button "MIDI ...": the same path that the file selection takes at the end
        const juce::File file (midiPath);
        if (! file.existsAsFile())
            writeDemoMidi (file);
        e->loadMidi (file);
        const auto info = proc.midiFugueInfo();
        std::printf ("MIDI geladen: \"%s\", Meldung \"%s\" (%s), Auswahl %d, Durchlauf %.2f s, %d Toene aus %d Noten\n", info.name.toRawUTF8(), e->midiMessage.toRawUTF8(),
                     e->midiMessageBad ? "Fehler" : "gut", (int) proc.apvts.getRawParameterValue ("droneFugue")->load(), proc.apvts.getRawParameterValue ("droneFugueCycle")->load(), info.notes, info.sourceNotes);
        if (std::getenv ("FL_MIDI_MESSAGE") == nullptr)
            e->midiMessageTicks = 1;            // otherwise in the picture is the message instead of the current sound
    }
    int bad = 0;
    if (const auto* mode = std::getenv ("FL_LAYER_MODE"))
    {
        set ("genMode3", (float) atoi (mode));
        e->lanes.editLayer (2);
        if (std::getenv ("FL_STEREO"))
        {
            e->lanes.editor->stereo.onClick();
            e->lanes.editor->presets.onChoose (2);
        }
        if (std::getenv ("FL_FREEZE")) e->lanes.editor->freeze.onClick();
    }
    if (std::getenv ("FL_MATRIX")) e->filterButton.onClick();
    if (std::getenv ("FL_MANAGER")) e->presetManage.onClick();
    if (std::getenv ("FL_ATLAS_LAYER")) e->lanes.editLayer (1);
    if (const auto* page = std::getenv ("FL_DRONE_PAGE"))
    {
        e->dronePages.select (atoi (page));
        e->dronePages.onChange (atoi (page));
    }
    if (const auto* page = std::getenv ("FL_SOUNDS"))
    {
        e->tabs.select (3); e->showTab (3);
        e->soundPages.select (atoi (page));
        e->soundPages.onChange (atoi (page));
    }
    ThrowAwayFolder surfaceFolder;
    // Sound surface from 20 s of noise, the page "Fläche" once it is ready
    if (std::getenv ("FL_SURFACE"))
    {
        const auto file = surfaceFolder.folder.getChildFile ("Rauschen.wav");
        writeNoiseWav (file);
        proc.setPadSource (file);
        for (int i = 0; i < 1200 && proc.padSource.state() != PadSource::State::ready && proc.padSource.state() != PadSource::State::failed; ++i)
            juce::Thread::sleep (50);
        set ("morphOn", 1.0f);
        std::printf ("Klangflaeche: Zustand %d, %d Akkordtoene\n", (int) proc.padSource.state(), (int) proc.padSource.notes().size());
        e->tabs.select (3); e->showTab (3);
        e->soundPages.select (3);
        e->soundPages.onChange (3);
    }
    // A journey to "Segelflug" (factory preset 32) for the picture of the page "Wandel"
    if (std::getenv ("FL_EVOLVE"))
    {
        proc.apvts.state.setProperty ("evolveTarget", 32, nullptr);
        e->startOrStopEvolution();
        std::printf ("Reise zu \"%s\": laeuft %d\n", proc.evolutionTargetName().toRawUTF8(), (int) proc.evolutionRunning());
    }
    if (dropTest)
    {
        auto& lib = proc.foundLibrary;
        const auto root = juce::File (dropTest);
        auto drop = [&] (int slot, juce::StringArray paths) {
            const auto pt = e->getLocalPoint (&e->foundNow, juce::Point<int> (80, 20 + slot * 43));
            e->fileDragMove (paths, pt.x, pt.y);
            if (e->foundNow.hover != slot || ! e->isInterestedInFileDrag (paths)) ++bad;
            e->filesDropped (paths, pt.x, pt.y);
        };
        auto wait = [&] (int slot, const char* name) {
            for (int i = 0; i < 250; ++i)
            {
                render (10, false);
                e->timerCallback();
                const auto token = proc.foundMixer.tokenNow[slot].load();
                if (lib.info (token).name == name) return true;
                juce::Thread::sleep (15);
            }
            return false;
        };
        e->tabs.select (3); e->showTab (3);
        auto file = [&] (const char* n) { return root.getChildFile (n).getFullPathName(); };
        drop (0, { file ("Wasser.wav"), file ("Eis.wav"), file ("Wind.wav") });
        if (! wait (0, "Wasser") || ! wait (1, "Eis") || ! wait (2, "Wind")) ++bad;
        auto token = proc.foundMixer.tokenNow[0].load();
        render (450, false);
        if (! token || token != proc.foundMixer.tokenNow[0].load()) ++bad;
        auto old = lib.selection (1).fixed.file;
        drop (1, { file ("Regen.wav") });
        if (! wait (1, "Regen") || ! old.existsAsFile()) ++bad;
        e->foundNow.actions[2].onChoose (5);
        render (30, false);
        if (proc.foundMixer.tokenNow[2].load() != 0 || ! lib.selection (2).empty) ++bad;
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        FilterlaborProcessor copy;
        copy.setStateInformation (state.getData(), (int) state.getSize());
        if (! copy.foundLibrary.selection (2).empty || copy.foundLibrary.selection (1).fixed.file != lib.selection (1).fixed.file) ++bad;
        e->foundNow.actions[2].onChoose (4);
        if (lib.selection (2).empty) ++bad;
        std::printf ("Drop, Schleife, Austausch, Entfernen, Projekt, Zufall: %d Fehler, %s\n", bad, lib.status().toRawUTF8());
    }
    if (browserTest)
    {
        auto& lib = proc.foundLibrary;
        auto wait = [&] {
            for (int i = 0; i < 1500 && lib.busy(); ++i) juce::Thread::sleep (20);
            std::printf ("Freesound: %s\n", lib.status().toRawUTF8());
            return ! lib.busy();
        };
        const auto count = lib.totalCount();
        bool ok = lib.browse (found::ice, "frozen lake ice", 0, true) && wait() && ! lib.results().empty();
        if (ok) ok = lib.results()[0].info.license == "CC0" && lib.selectHit (0, false, 0) && wait();
        render (50, false);
        if (ok) ok = lib.preview.playing() && buf.getMagnitude (0, 512) > 0 && lib.totalCount() == count;
        lib.preview.stop();
        render (10, false);
        if (ok) ok = ! lib.preview.playing() && lib.selectHit (0, true, 0) && wait() && lib.results()[0].file.existsAsFile()
                     && FoundLibrary::creditsFile().existsAsFile();
        if (ok)
        {
            const auto saved = lib.results()[0].file;
            ok = lib.browse (found::metal, "frozen lake ice", 0, true) && wait();
            const auto hits = lib.results();
            ok = ok && std::any_of (hits.begin(), hits.end(), [&] (const auto& h) {
                return h.local && h.file == saved && h.info.category == found::ice;
            });
        }
        if (! ok) ++bad;
        std::printf ("Suche, Vorschau, Stopp, Download und Quellen: %s\n", ok ? "OK" : "FEHLER");
    }
    const bool ensemble = proc.apvts.getRawParameterValue ("droneEnsemble")->load() > 0.5f;
    for (int i = 0; i < (droneTab ? (e->tab == 3 ? 100 : ensemble ? 450 : 180) : 3); ++i)
    {
        if (droneTab) render (ensemble ? (12 + i % 2) : 40, false);
        for (int t = 0; t < 4; ++t) e->timerCallback();
    }
    if (foundFolder != nullptr)
    {
        // Exercise the Sounds tab by clearing nine checkboxes, downloading, waiting and listening.
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        auto raw = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        for (int c : { 1, 2, 3, 4, 5, 6, 8, 10, 11 })
        {
            auto* row = e->foundRows[c];
            row->mouseDown (juce::MouseEvent (source, { 10.0f, 10.0f }, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                               row, row, juce::Time::getCurrentTime(), { 10.0f, 10.0f }, juce::Time::getCurrentTime(), 1, false));
        }
        std::printf ("Haken per Klick entfernt: Maske jetzt %03x, Fundklaenge an: %d\n", proc.foundCategoryMask(), (int) raw ("foundOn"));
        e->timerCallback();
        e->updateFoundState();
        std::printf ("vor dem Laden: %s\n", e->foundHint.toRawUTF8());
        e->foundLoad.onClick();
        juce::String last;
        for (int i = 0; i < 3000 && proc.foundLibrary.busy(); ++i)
        {
            juce::Thread::sleep (100);
            e->updateFoundState();
            if (e->foundStatus != last)
                std::printf ("  %s\n", (last = e->foundStatus).toRawUTF8());
        }
        std::printf ("nach dem Laden: Fundklaenge an: %d\n", (int) raw ("foundOn"));
        for (int i = 0; i < 110; ++i)
        {
            render (20, false);
            juce::Thread::sleep (40);
            for (int t = 0; t < 2; ++t) e->timerCallback();
        }
        e->updateFoundState();
        std::printf ("Hinweis: %s\nStatus: %s\n", e->foundHint.toRawUTF8(), e->foundStatus.toRawUTF8());
    }
    if (std::getenv ("FL_MOUSE") != nullptr)
    {
        // Mouse simulated: Give events directly to the components and read the parameters afterwards
        auto source = juce::Desktop::getInstance().getMainMouseSource();
        auto event = [&] (juce::Component* c, juce::Point<float> at, juce::Point<float> downAt, bool dragged, bool shift = false)
        {
            const int flags = juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0);
            return juce::MouseEvent (source, at, juce::ModifierKeys (flags), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                     c, c, juce::Time::getCurrentTime(), downAt, juce::Time::getCurrentTime(), 1, dragged);
        };
        auto click = [&] (juce::Component* c, juce::Point<float> at) { c->mouseDown (event (c, at, at, false)); c->mouseUp (event (c, at, at, false)); };
        auto raw = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        auto check = [&] (bool ok, const juce::String& text) { std::printf ("%s  %s\n", ok ? "OK   " : "FEHLER", text.toRawUTF8()); if (! ok) ++bad; };

        if (std::getenv ("FL_MATRIX"))
        {
            auto& m = *e->matrix;
            int visited = 0;
            bool ok = m.isVisible() && e->filterButton.isVisible();
            for (int row = 0; row < fmodel::numModels; ++row)
                for (int col = 0; col < 14; ++col)
                {
                    const auto t = m.cell (row, col);
                    const auto at = m.boundsFor (row, col).getCentre();
                    auto* target = m.getComponentAt (at);
                    if (! fmodel::has (t.model, t.type, t.slope)) { ok &= target == &m; continue; }
                    if (! target || target == &m) { ok = false; continue; }
                    click (target, target->getLocalBounds().toFloat().getCentre());
                    ok &= raw ("filterModel") == t.model && raw ("filterType") == t.type && raw ("slope") == t.slope;
                    ++visited;
                }
            check (ok && visited == 58, "Matrix hits all 58 cells and skips unsupported responses");
            e->timerCallback();
            check (! e->bassComp->isEnabled() && ! e->saturation->isEnabled(), "Phaser has no bass compensation or saturation");
            auto* svf = m.getComponentAt (m.boundsFor (3, 1).getCentre());
            if (svf) click (svf, svf->getLocalBounds().toFloat().getCentre());
            click (&m.left, m.left.area().getBottomRight());
            click (&m.right, m.right.area().getTopLeft());
            check (raw ("cutoff") > 15000 && raw ("resonance") == 0 && raw ("drive") == -12 && raw ("saturation") == 1, "Global XY controls both pairs");
            m.right.axes[0].onChoose (6);
            click (&m.right, m.right.area().getBottomRight());
            check (raw ("droneWidth") == 1 && raw ("drive") == -12, "Remap a filter pad to stereo width");
            m.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            check (! m.isVisible(), "Escape closes matrix");
            e->showTab (0);
            e->timerCallback();
            check (! e->bassComp->isEnabled() && e->saturation->isEnabled(), "SVF hides ineffective compensation");
            e->labPresets.onChoose (1);
            e->timerCallback();
            check (raw ("filterModel") == 0 && raw ("filterType") == 0 && e->bassComp->isEnabled(), "Lab Init restores the original ladder");
            return bad ? 1 : 0;
        }
        if (std::getenv ("FL_LAYER_MODE"))
        {
            auto& lane = e->lanes;
            lane.sources[2]->choose (drone::granular);
            auto* pane = lane.editor.get();
            check (pane && lane.sources[2]->current() == drone::granular && raw ("genMode3") == 1, "Granular zeigt den Editor");
            if (! pane) return 1;
            auto& a = pane->first;
            auto& b = pane->second;
            click (&a, a.area().getTopRight());
            click (&b, b.area().getBottomLeft());
            check (raw ("genPosition3") == 1 && raw ("genSize3") == 1 && raw ("genSpread3") == 0
                   && raw ("genDensity3") == 0 && raw ("genSize2") < 1, "XY trifft beide Ecken nur in Schicht 3");
            a.mouseDoubleClick (event (&a, {}, {}, false));
            b.mouseDoubleClick (event (&b, {}, {}, false));
            check (std::abs (raw ("genPosition3") - 0.42f) < 1e-4f && std::abs (raw ("genDensity3") - 0.55f) < 1e-4f,
                   "Doppelklick setzt beide Achsen zurueck");
            lane.sources[2]->choose (drone::choir);
            check (raw ("genMode3") == 0 && (int) raw ("droneSrc3") == drone::choir, "Chor waehlt wieder den alten Parameter");
            lane.sources[2]->choose (drone::granular);
            click (&lane.editor->freeze, lane.editor->freeze.getLocalBounds().toFloat().getCentre());
            dispatchMessages (0.25);
            lane.editor->refresh();
            check (proc.materials.info (2).state == LayerMaterials::State::frozen, "Live Freeze per Mausklick");
            lane.editor->first.axes[0].onChoose (5);
            click (&lane.editor->first, lane.editor->first.area().getTopRight());
            check (raw ("genGrain3_4") == 1 && raw ("genPosition3") < .43f, "XY-Ziel Vorschub wirkt unabhaengig von Position");
            lane.sources[2]->choose (drone::wavetable);
            pane = lane.editor.get();
            click (pane, pane->graph.getTopLeft().translated (16, 50));
            check (raw ("genTable3_0") == 0, "Ziehen in der Wavetable setzt Morph");
            pane->presets.onChoose (3);
            pane->next.onClick();
            check (raw ("genTable3_10") == 62 && raw ("genTable3_4") > .5f && pane->source == drone::wavetable,
                   "Wavetable-Vorlage und Wechsel der Tabelle");
            lane.sources[2]->choose (drone::fm);
            pane = lane.editor.get();
            pane->selector.onChoose (3);
            click (&pane->pages, { pane->pages.getWidth() * .91f, 10 });
            check (pane->bars[26]->isVisible() && ! pane->bars[0]->isVisible() && raw ("genFM3_10") == 2,
                   "FM schaltet auf OP 4 und den ausgewaehlten Algorithmus");
            pane->stereo.onClick();
            pane->presets.onChoose (2);
            click (&pane->first, pane->first.area().getTopRight());
            check (raw ("genPair3") == 1 && raw ("genStereo3_0") == 1 && raw ("genStereo3_1") == 1
                   && raw ("genPair2") == 0 && raw ("genFM3_10") == 2, "Stereo-XY steuert Verstimmung und Phase pro Schicht");
            pane->stereo.onClick();
            check (pane->bars[26]->isVisible() && ! pane->stereoBars[0]->isVisible(), "Zurueck zu FM erhaelt den Operator");
            lane.editLayer (1);
            check (lane.editor->layer == 1 && raw ("genTable2_10") == 0, "Schicht 2 bleibt unveraendert");
            lane.sources[2]->choose (drone::granular);
            check (lane.editor->paired() && lane.editor->first.index[0] == 4 && raw ("genGrain3_4") == 1 && raw ("genTable3_10") == 62
                   && raw ("genFM3_10") == 2 && proc.materials.info (2).state == LayerMaterials::State::frozen,
                   "Modellwechsel erhaelt Regler, Achsenziele, Tabelle, Algorithmus und Freeze");
            set ("genMode3", 4);
            lane.tick();
            check (lane.editor->source == drone::resonator, "Reglerpult folgt der Host-Automation");
            for (int j = 0; j < drone::numSources; ++j)
            {
                lane.sources[2]->choose (j);
                pane = lane.editor.get();
                pane->presets.onChoose (1);
                pane->reset.onClick();
                check (pane->source == j && pane->bars[7]->isVisible() && pane->bars[8]->getWidth() > 0,
                       juce::String (layerui::english[j]) + " zeigt Regler und Stimmung");
            }
            lane.editor->close.onClick();
            lane.tick();
            check (! lane.expanded() && lane.getWidth() < 710, "Zurueck zeigt die Schichtverlaeufe");
            return bad ? 1 : 0;
        }

        for (auto* dial : { e->cutoffDial, e->resDial, e->fA, e->fD, e->fS, e->fR, e->aA, e->aD, e->aS, e->aR, e->fat, e->fatColor, e->revMix })
        {
            const auto start = dial->getLocalBounds().toFloat().getCentre();
            const auto stop = start.translated (0, -16);
            const float before = dial->param.getValue();
            click (dial, start);
            const bool stayed = dial->param.getValue() == before;
            dial->mouseDown (event (dial, start, start, false));
            dial->mouseDrag (event (dial, stop, start, true));
            dial->mouseUp (event (dial, stop, start, true));
            const bool moved = std::abs (dial->param.getValue() - juce::jmin (1.0f, before + 0.1f)) < 0.0001f;
            dial->mouseDoubleClick (event (dial, start, start, false));
            const bool reset = std::abs (dial->param.getValue() - dial->param.getDefaultValue()) < 0.0001f;
            check (stayed && moved && reset, "Drehregler: Klick, Ziehen, Reset " + dial->param.getName (48));
            dial->param.setValueNotifyingHost (before);
        }

        // Shift also switches in the middle of a gesture, but the previous path does not count again.
        {
            auto* dial = e->resDial;
            const auto start = dial->getLocalBounds().toFloat().getCentre();
            const auto first = start.translated (0, -16), second = start.translated (0, -32);
            const float before = raw ("resonance");
            dial->mouseDown (event (dial, start, start, false));
            dial->mouseDrag (event (dial, first, start, true));
            dial->mouseDrag (event (dial, second, start, true, true));
            dial->mouseUp (event (dial, second, start, true, true));
            check (std::abs (raw ("resonance") - before - 0.11f) < 0.0001f, "Shift wechselt ohne Sprung auf ein Zehntel");
            check (std::abs (e->response.resonance - raw ("resonance")) < 0.0001f, "Kurve folgt dem Drehregler");
            juce::MouseWheelDetails wheel {};
            wheel.deltaY = -0.5f;
            dial->mouseWheelMove (event (dial, start, start, false, true), wheel);
            check (std::abs (raw ("resonance") - before - 0.1025f) < 0.0001f, "Shift verfeinert auch das Mausrad");
            set ("resonance", before);
        }
        const float gainBefore = raw ("gain");
        const float h = 0.5f * (float) e->gain->getHeight();
        click (e->gain, { 12.0f, h });
        check (raw ("gain") == gainBefore, "Klick auf den Namen eines Reglers aendert nichts");
        click (e->gain, { (float) e->gain->getWidth() - 6.0f, h });
        check (raw ("gain") == gainBefore, "Klick auf die Zahl eines Reglers aendert nichts");
        const auto track = e->gain->track();
        click (e->gain, { track.getX() + 0.25f * track.getWidth(), h });
        check (raw ("gain") != gainBefore, "Klick auf die Bahn stellt den Regler (Gain jetzt " + juce::String (raw ("gain"), 2) + " dB)");
        e->gain->mouseDoubleClick (event (e->gain, { track.getCentreX(), h }, { track.getCentreX(), h }, false));
        check (raw ("gain") == proc.apvts.getParameter ("gain")->convertFrom0to1 (proc.apvts.getParameter ("gain")->getDefaultValue()), "Doppelklick setzt den Regler zurueck");

        const float cutoffBefore = raw ("cutoff"), resBefore = raw ("resonance");
        const auto plot = e->response.plot();
        const juce::Point<float> far (plot.getX() + 0.15f * plot.getWidth(), plot.getY() + 0.8f * plot.getHeight());
        click (&e->response, far);
        check (raw ("cutoff") == cutoffBefore && raw ("resonance") == resBefore, "Klick in den Frequenzgang ohne Ziehen laesst Cutoff und Resonanz stehen");
        e->response.mouseDown (event (&e->response, far, far, false));
        const juce::Point<float> moved (far.x + plot.getWidth() / 3.0f, far.y - 0.06f * plot.getHeight());
        e->response.mouseDrag (event (&e->response, moved, far, true));
        e->response.mouseUp (event (&e->response, moved, far, true));
        check (std::abs (raw ("cutoff") / cutoffBefore - 10.0f) < 0.05f, "ein Drittel der Breite nach rechts ziehen: Cutoff mal 10 (" + juce::String (cutoffBefore, 0) + " auf " + juce::String (raw ("cutoff"), 0) + " Hz)");
        check (std::abs (raw ("resonance") - (resBefore + 0.1f)) < 0.005f, "6 % der Hoehe nach oben ziehen: Resonanz plus 10 Punkte (" + juce::String (raw ("resonance"), 3) + ")");
        check (std::abs (e->cutoffDial->currentValue() - raw ("cutoff")) < 0.01f
               && std::abs (e->resDial->currentValue() - raw ("resonance")) < 0.0001f, "Drehregler folgen der Filterkurve");
        set ("cutoff", cutoffBefore); set ("resonance", resBefore);

        // The reverb must be visible and arranged before its cells are hit.
        click (&e->tabs, { e->tabs.getWidth() * 0.42f, 12 });
        check (e->tab == 2 && e->revMode->isVisible() && e->revMode->getWidth() > 0, "Hall-Tab per Maus geoeffnet");
        click (e->revMode, e->revMode->cell (3).getCentre());
        check ((int) raw ("revMode") == 3, "Klick auf \"Weite\" stellt die Art des Halls");
        click (e->revFreeze, e->revFreeze->cell (1).getCentre());
        check (raw ("revFreeze") > 0.5f, "Klick auf \"Halten\" haelt den Hall");
        click (e->revFreeze, e->revFreeze->cell (0).getCentre());
        click (e->revMode, e->revMode->cell (1).getCentre());
        set ("revMix", 0.0f);
        e->hallPresets.onChoose (8);
        check (std::abs (raw ("revMix") - 0.4f) < 1.0e-4f && proc.matchingReverbPreset() == 7, "Hall-Preset waehlen bei Mix Aus: Preset geladen, Mix geht auf 40 %");
        set ("revMix", 0.15f);
        e->hallPresets.onChoose (3);
        check (std::abs (raw ("revMix") - 0.15f) < 1.0e-4f, "Hall-Preset waehlen bei Mix 15 %: der Mix bleibt, wie er war");

        // Window aspect ratio, size limits, scaled hit testing and width persistence
        check (e->getWidth() == 1100 && e->getHeight() == 828, "Fenster oeffnet in der Entwurfsgroesse (" + juce::String (e->getWidth()) + " mal " + juce::String (e->getHeight()) + ")");
        e->setBoundsConstrained ({ 0, 0, 1650, 700 });
        const double ratio = (double) e->getWidth() / (double) e->getHeight();
        check (std::abs (ratio - 1100.0 / 828.0) < 0.003 && e->getWidth() > 1100, "aufziehen auf 1650 mal 700: das Seitenverhaeltnis bleibt (" + juce::String (e->getWidth()) + " mal " + juce::String (e->getHeight()) + ")");
        e->setBoundsConstrained ({ 0, 0, 300, 200 });
        check (e->getWidth() == 825 && e->getHeight() == 621, "kleiner als 75 % geht nicht (" + juce::String (e->getWidth()) + " mal " + juce::String (e->getHeight()) + ")");
        e->setBoundsConstrained ({ 0, 0, 5000, 4000 });
        check (e->getWidth() == 2200 && e->getHeight() == 1656, "groesser als 200 % geht nicht (" + juce::String (e->getWidth()) + " mal " + juce::String (e->getHeight()) + ")");
        e->setBoundsConstrained ({ 0, 0, 1650, 1242 });
        e->setVisible (true);       // without this, getComponentAt will not find anything (there is no window here)
        const auto inGain = e->gain->getLocalBounds().toFloat().getCentre();
        const auto inWindow = e->getLocalPoint (e->gain, inGain);
        const auto inCanvas = e->gain->getBounds().toFloat().getCentre();
        check (e->getComponentAt (inWindow.roundToInt()) == e->gain && std::abs (inWindow.x - 1.5f * inCanvas.x) < 1.0f && std::abs (inWindow.y - 1.5f * inCanvas.y) < 1.0f,
               "bei 150 % liegt der Gain-Regler an der skalierten Stelle und wird dort getroffen (" + juce::String (inWindow.x, 0) + ", " + juce::String (inWindow.y, 0) + ")");
        const float gainNow = raw ("gain");
        click (e->gain, { (float) e->gain->getWidth() - 6.0f, h });
        check (raw ("gain") == gainNow, "bei 150 % aendert ein Klick auf die Zahl weiterhin nichts");
        {
            juce::MemoryBlock state; proc.getStateInformation (state);
            FilterlaborProcessor other; other.setStateInformation (state.getData(), (int) state.getSize());
            std::unique_ptr<juce::AudioProcessorEditor> second (other.createEditorAndMakeActive());
            check (second->getWidth() == 1650 && second->getHeight() == 1242, "eine zweite Instanz aus dem Zustand oeffnet in derselben Groesse (" + juce::String (second->getWidth()) + " mal " + juce::String (second->getHeight()) + ")");
            other.editorBeingDeleted (second.get());
        }
        click (&e->tabs, { e->tabs.getWidth() * 0.92f, 12 });
        check (e->tab == 5 && e->smoothView.isVisible() && ! e->response.isVisible(), "Smooth tab");
        auto& focus = e->smoothView;
        const auto centre = focus.node (2);
        focus.mouseDown (event (&focus, centre, centre, false));
        focus.mouseDrag (event (&focus, centre.translated (0, -42), centre, true));
        focus.mouseUp (event (&focus, centre.translated (0, -42), centre, true));
        check (raw ("resFocus3") > 3, "Smooth focus drag");
        e->focusReset.onClick();
        check (raw ("resFocus3") == 0, "Smooth focus reset");
        // Equalizer: grab points, drag, mouse wheel, double click
        {
            e->tabs.mouseDown (event (&e->tabs, { (float) e->tabs.getWidth() * 0.75f, 10.0f }, { (float) e->tabs.getWidth() * 0.75f, 10.0f }, false));
            check (e->tab == 4 && e->eqView.isVisible() && ! e->lanes.isVisible() && e->eqView.getWidth() > 600, "Klick auf den fuenften Tab zeigt den EQ");
            check (! e->response.showSpectrum && e->eqView.getHeight() > e->response.getHeight(), "EQ hat die grosse Anzeige, Spektrum nur einmal");
            click (e->eqOn, e->eqOn->cell (1).getCentre());
            check (raw ("eqOn") > 0.5f, "Klick auf \"An\" schaltet den EQ ein");
            auto& view = e->eqView;
            view.tick();
            const auto plotArea = view.plot();
            const auto start = view.node (1);                   // Band 2: Bell at 500 Hz, 0 dB
            const float freqBefore = raw ("eq2Freq");
            click (&view, start);
            check (raw ("eq2Freq") == freqBefore && std::abs (freqBefore - 500.0f) < 0.01f && raw ("eq2Gain") == 0.0f, "Klick auf einen Punkt ohne Ziehen aendert nichts (" + juce::String (freqBefore, 3) + " Hz)");
            view.mouseDown (event (&view, start, start, false));
            const juce::Point<float> to (start.x + plotArea.getWidth() / 6.0f, start.y - 0.125f * plotArea.getHeight());
            view.mouseDrag (event (&view, to, start, true));
            view.mouseUp (event (&view, to, start, true));
            check (std::abs (raw ("eq2Freq") / 500.0f - std::sqrt (10.0f)) < 0.02f && std::abs (raw ("eq2Gain") - 6.0f) < 0.05f,
                   "Punkt ein Sechstel nach rechts und ein Achtel nach oben: Frequenz mal 3,16 (" + juce::String (raw ("eq2Freq"), 0) + " Hz), Gain +6 dB (" + juce::String (raw ("eq2Gain"), 2) + ")");
            check (view.node (1).getDistanceFrom (to) < 1.5f, "der Punkt sitzt danach unter der Maus");
            juce::MouseWheelDetails wheel;
            wheel.deltaX = 0.0f; wheel.deltaY = 1.0f; wheel.isReversed = false; wheel.isSmooth = false; wheel.isInertial = false;
            const float qBefore = raw ("eq2Q");
            view.mouseWheelMove (event (&view, to, to, false), wheel);
            check (raw ("eq2Q") > qBefore, "Mausrad ueber dem Punkt stellt den Q (" + juce::String (qBefore, 2) + " auf " + juce::String (raw ("eq2Q"), 2) + ")");
            view.mouseDoubleClick (event (&view, to, to, false));
            check (raw ("eq2Gain") == 0.0f && std::abs (raw ("eq2Freq") / 500.0f - std::sqrt (10.0f)) < 0.02f, "Doppelklick setzt den Gain auf 0, die Frequenz bleibt");

            set ("eq1Type", 1.0f);                              // Low Cut has no gain
            e->timerCallback();
            const auto cutNode = view.node (0);
            view.mouseDown (event (&view, cutNode, cutNode, false));
            const juce::Point<float> cutTo (cutNode.x + 30.0f, cutNode.y - 60.0f);
            view.mouseDrag (event (&view, cutTo, cutNode, true));
            view.mouseUp (event (&view, cutTo, cutNode, true));
            check (raw ("eq1Gain") == 0.0f && raw ("eq1Freq") > 120.0f && std::abs (view.node (0).y - cutNode.y) < 0.5f && e->eqGain[0]->getAlpha() < 0.5f && e->eqFreq[0]->getAlpha() == 1.0f,
                   "Low Cut: senkrechtes Ziehen tut nichts, der Gain-Regler tritt zurueck, die Frequenz folgt (" + juce::String (raw ("eq1Freq"), 0) + " Hz)");
            set ("eq1Gain", 5.0f);
            view.mouseDoubleClick (event (&view, view.node (0), view.node (0), false));
            check (! e->eqGain[0]->isVisible() && ! e->eqGain[0]->isEnabled() && raw ("eq1Gain") == 5.0f,
                   "Low Cut: Doppelklick laesst den gespeicherten Gain unangetastet");
            set ("eq1Type", 0.0f);
            e->timerCallback();
            check (! e->eqFreq[0]->isEnabled() && ! e->eqQ[0]->isEnabled() && view.bandAt (view.node (0), 16) < 0, "Band aus: keine verstellbaren Regler oder Griffe");
            set ("eq1Type", 3.0f);
            e->timerCallback();
            check (e->eqGain[0]->isVisible() && e->eqGain[0]->isEnabled() && raw ("eq1Gain") == 5.0f, "Bell: Gain wieder da");

            // EQ presets: select sets the bands and switches on, adjust shows "own setting"
            check (proc.matchingEqPreset() == -1, "verstellte Baender passen zu keinem EQ-Preset");
            set ("eqOn", 0.0f);
            e->eqPresets.onChoose (2);
            check (raw ("eqOn") > 0.5f && proc.matchingEqPreset() == 1, "EQ-Preset waehlen bei EQ aus: Baender gestellt, der EQ geht an");
            e->eqPresets.onChoose (1);
            check (proc.matchingEqPreset() == 0 && std::abs (raw ("eq2Freq") - 500.0f) < 0.01f && (int) raw ("eq1Type") == Equalizer::lowShelf,
                   "EQ-Preset Grundeinstellung stellt die vier Baender zurueck");
            set ("eqOn", 0.0f);
            e->eqPresets.onChoose (1);
            check (raw ("eqOn") < 0.5f, "die Grundeinstellung schaltet den EQ nicht ein");
        }

        // Drag MIDI file to the window
        {
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("filterlabor_preview_midi", "").getChildFile ("Probe.mid");
            writeDemoMidi (file);
            check (e->isInterestedInFileDrag ({ file.getFullPathName() }) && e->isInterestedInFileDrag ({ "/tmp/klang.wav" })
                   && e->isInterestedInFileDrag ({ "/tmp/bild.png" }) && ! e->isInterestedInFileDrag ({ "/tmp/text.txt" }), "MIDI, Audio und Bilder annehmen");
            e->filesDropped ({ "/tmp/klang.wav", file.getFullPathName() }, 10, 10);
            const auto info = proc.midiFugueInfo();
            check (e->tab == 1 && (int) raw ("droneFugue") == bach::userChoice && info.loaded() && info.key == "C-Dur" && ! e->midiMessageBad && e->lanes.isVisible() && e->midiLoad.isVisible(),
                   "MIDI-Datei fallen lassen: Drone-Tab, eigene Fuge gewaehlt, Meldung \"" + e->midiMessage + "\"");
            check (e->droneFugue->items[bach::userChoice] == "MIDI: Probe", "das Dropdown nennt die Datei (\"" + e->droneFugue->items[bach::userChoice] + "\")");
            file.replaceWithText ("kaputt");
            e->filesDropped ({ file.getFullPathName() }, 10, 10);
            check (e->midiMessageBad && e->midiMessage.isNotEmpty() && proc.midiFugueInfo().loaded(), "unlesbare Datei: Meldung \"" + e->midiMessage + "\", die bisherige Fuge bleibt");
            file.getParentDirectory().deleteRecursively();

            // The wheel follows the order of the menu: the custom file has the value 8, but it comes last
            {
                juce::MouseWheelDetails down {}, up {};
                down.deltaY = -0.5f;
                up.deltaY = 0.5f;
                const auto at = e->droneFugue->getLocalBounds().getCentre().toFloat();
                set ("droneFugue", 7.0f);
                e->droneFugue->mouseWheelMove (event (e->droneFugue, at, at, false), down);
                const int afterSeven = (int) raw ("droneFugue");
                set ("droneFugue", (float) (bach::numChoices - 1));
                e->droneFugue->mouseWheelMove (event (e->droneFugue, at, at, false), down);
                const int afterLast = (int) raw ("droneFugue");
                e->droneFugue->mouseWheelMove (event (e->droneFugue, at, at, false), down);
                const int atEnd = (int) raw ("droneFugue");
                e->droneFugue->mouseWheelMove (event (e->droneFugue, at, at, false), up);
                const int back = (int) raw ("droneFugue");
                check (afterSeven == 9 && afterLast == bach::userChoice && atEnd == bach::userChoice && back == bach::numChoices - 1
                       && e->droneFugue->items.size() == bach::numChoices && e->droneFugue->items[9] == "Air, BWV 1068",
                       "Bach: das Mausrad geht von der Passacaglia zur Air, die eigene Datei steht am Ende ("
                       + juce::String (afterSeven) + ", " + juce::String (afterLast) + ", " + juce::String (atEnd) + ", " + juce::String (back) + ")");
            }
            set ("droneFugue", 0.0f);
            e->tabs.select (0);
            e->showTab (0);
        }

        // The last block of the FX preview has a level of about 0.5.
        // With a constant peak, the indicator shall not oscillate between -6 and -7 dB.
        if (fx)
        {
            proc.inPeak.store (0.5f);
            for (int i = 0; i < 160; ++i) e->circuit.updateMeters();
            bool steady = true;
            for (int i = 0; i < 10; ++i)
            {
                const bool changed = e->circuit.updateMeters();
                steady = steady && ! changed && e->circuit.inShownDb == -6;
            }
            check (steady, "Konstanter FX-Eingang bleibt bei -6 dB ohne Neuzeichnen");
        }

        // Circuit: the numbers in Drive and feedback follow the control even without sound (nothing lights up without
        // saturation)
        {
            proc.inPeak.store (0.0f);
            for (auto& level : proc.stageSat) level.store (0.0f);
            for (int i = 0; i < 160; ++i) e->circuit.updateMeters();
            const bool calm = ! e->circuit.updateMeters();
            set ("drive", raw ("drive") < 12.0f ? 18.0f : 3.0f);
            const bool driveSeen = e->circuit.updateMeters();
            set ("resonance", raw ("resonance") < 0.5f ? 0.8f : 0.2f);
            const bool resSeen = e->circuit.updateMeters();
            check (calm && driveSeen && resSeen, juce::String ("Schaltung zeichnet neu, wenn Drive oder Resonance verstellt werden, auch in der Stille (Ruhe ")
                                                    + (calm ? "ja" : "nein") + ", Drive " + (driveSeen ? "ja" : "nein") + ", Resonance " + (resSeen ? "ja" : "nein") + ")");
        }

        auto drag = [&] (ParamBar* b, float fraction) {
            const auto t = b->track(); const float y = 0.5f * (float) b->getHeight();
            const juce::Point<float> at { t.getX() + fraction * t.getWidth(), y };
            b->mouseDown (event (b, at, at, false)); b->mouseDrag (event (b, at, at, true)); b->mouseUp (event (b, at, at, false));
        };

        // Saturation in the Lab and the detailed pages in the Drone tab
        {
            auto reset = [&] (ParamBar* b) { const auto t = b->track(); const juce::Point<float> at { t.getCentreX(), 0.5f * (float) b->getHeight() }; b->mouseDoubleClick (event (b, at, at, false)); };

            e->tabs.select (0);
            e->showTab (0);
            const double peakBefore = e->response.responseDb ((double) raw ("cutoff"));
            set ("resonance", 0.8f);
            const double peakFull = e->response.responseDb ((double) raw ("cutoff"));
            check (e->saturation->isVisible() && raw ("saturation") == 1.0f, "Lab-Tab: Regler Saturation steht auf 100 %");
            drag (e->saturation, 0.0f);
            e->timerCallback();
            check (! e->solver->isVisible(), "Linearer Betrieb: keine wirkungslose Solver-Auswahl");
            const double peakLinear = e->response.responseDb ((double) raw ("cutoff"));
            check (raw ("saturation") == 0.0f && peakLinear < peakFull - 3.0,
                   "Saturation ganz nach links: linear, der Gipfel im Frequenzgang wird flacher (" + juce::String (peakFull, 1) + " auf " + juce::String (peakLinear, 1) + " dB)");
            reset (e->saturation);
            e->timerCallback();
            check (e->solver->isVisible(), "Solver wieder bedienbar, sobald das Filter saettigt");
            check (raw ("saturation") == 1.0f, "Doppelklick stellt Saturation zurueck auf 100 %");
            juce::ignoreUnused (peakBefore);

            e->tabs.select (1);
            e->showTab (1);
            auto page = [&] (int i) { e->dronePages.select (i); e->dronePages.onChange (i); };
            page (0);
            check (e->droneMove->isVisible() && ! e->droneLift->isVisible() && ! e->droneFade->isVisible()
                   && ! e->midiLoad.isVisible() && ! e->solver->isVisible(), "Drone startet mit Bewegungsreglern ohne Klangdetails");
            page (1);
            int last = e->droneLift->getBottom();
            bool placed = e->droneLift->isVisible() && ! e->droneMove->isVisible() && ! e->midiLoad.isVisible();
            for (auto* b : { e->droneSmooth, e->droneAir, e->droneAirLines, e->droneThin, e->droneDetune, e->droneFade })
            {
                placed = placed && b->isVisible() && b->track().getWidth() >= 90.0f && last <= b->getY();
                last = b->getBottom();
            }
            check (placed && last <= e->droneLevel->getY(), "Klang: alle sechs Regler untereinander ohne Ueberlappung");
            check (raw ("droneFade") == drone::follows && raw ("droneAirLines") == drone::follows && raw ("droneThin") == 0.0f && raw ("droneDetune") == 1.0f,
                   "Grundstellung: Schwinden und Glanz folgen, Entflechten aus, Verstimmung 100 %");
            drag (e->droneFade, 0.5f);
            drag (e->droneAirLines, 1.0f);
            drag (e->droneThin, 1.0f);
            drag (e->droneDetune, 0.0f);
            check (std::abs (raw ("droneFade") - 1.45f) < 0.05f && raw ("droneAirLines") == 1.0f && raw ("droneThin") == 1.0f && raw ("droneDetune") == 0.0f,
                   "Ziehen stellt Schwinden (" + juce::String (raw ("droneFade"), 2) + "), Glanz, Entflechten und Verstimmung");
            check (proc.dronePresetChanged() || proc.dronePresetChoice() == 0, "die neuen Regler zaehlen zum Preset (Stern hinter dem Namen)");
            drag (e->droneFade, 0.0f);
            drag (e->droneAirLines, 0.0f);
            check (raw ("droneFade") == drone::follows && raw ("droneAirLines") == drone::follows, "ganz nach links: Schwinden und Glanz folgen wieder");
            drag (e->droneFade, 0.5f);
            reset (e->droneFade); reset (e->droneThin); reset (e->droneDetune);
            check (raw ("droneFade") == drone::follows && raw ("droneThin") == 0.0f && raw ("droneDetune") == 1.0f, "Doppelklick stellt die Regler zurueck");
            e->tabs.select (0);
            e->showTab (0);
        }

        // Sounds tab: the control "Drone follows" and its meter
        {
            auto reset = [&] (ParamBar* b) { const auto t = b->track(); const juce::Point<float> at { t.getCentreX(), 0.5f * (float) b->getHeight() }; b->mouseDoubleClick (event (b, at, at, false)); };
            e->tabs.select (3);
            e->showTab (3);
            auto* b = e->foundResponse;
            const auto meter = e->responseMeterArea;
            check (b->isVisible() && b->getY() >= e->foundReverb->getBottom() && b->track().getWidth() >= 90.0f
                   && ! meter.isEmpty() && meter.getY() >= b->getY() && meter.getBottom() <= b->getBottom() + 4
                   && meter.getX() >= b->getX() && meter.getRight() <= b->getRight(),
                   "Klaenge: Regler Drone folgt sitzt unter dem Hall-Anteil, die Anzeige darunter");
            const bool offAtStart = raw ("foundResponse") == 0.0f && b->textFor (0.0f) == "Aus";
            drag (b, 1.0f);
            const float full = raw ("foundResponse");
            drag (b, 0.5f);
            const float half = raw ("foundResponse");
            check (offAtStart && full == 1.0f && std::abs (half - 0.5f) < 0.03f,
                   "Drone folgt: Grundstellung Aus, Ziehen stellt 100 % und " + juce::String (100.0f * half, 0) + " %");
            proc.responseNow.store (0.6f);
            e->timerCallback();
            const float shown = e->responseShown;
            proc.responseNow.store (0.0f);
            e->timerCallback();
            check (std::abs (shown - 0.6f) < 0.001f && e->responseShown == 0.0f, "Drone folgt: die Anzeige zeigt die Aussteuerung und geht wieder auf null");
            reset (b);
            check (raw ("foundResponse") == 0.0f, "Drone folgt: Doppelklick stellt zurueck auf Aus");
            e->tabs.select (0);
            e->showTab (0);
        }

        {
            const float savedGain = raw ("gain");
            auto& env = e->filterEnvelope;
            const auto peak = env.node (0), movedPeak = peak.translated (15, 0);
            const float attack = raw ("fAttack");
            env.mouseDown (event (&env, peak, peak, false));
            env.mouseDrag (event (&env, movedPeak, peak, true));
            env.mouseUp (event (&env, movedPeak, peak, true));
            check (raw ("fAttack") > attack && env.node (0).getDistanceFrom (movedPeak) < 1.0f && raw ("fAttack") == e->fA->currentValue(),
                   "Attack in der Kurve ziehen bewegt den Drehregler");
            const auto hold = env.node (2), lowered = hold.translated (0, 7);
            const float sustain = raw ("fSustain");
            env.mouseDown (event (&env, hold, hold, false));
            env.mouseDrag (event (&env, lowered, hold, true));
            env.mouseUp (event (&env, lowered, hold, true));
            check (raw ("fSustain") < sustain && env.node (2).getDistanceFrom (lowered) < 1.0f, "Sustain am Punkt nach unten ziehen");
            const auto middle = e->gain->track().getCentre();
            const auto right = middle.translated (0.25f * e->gain->track().getWidth(), 0);
            e->gain->mouseDown (event (e->gain, middle, middle, false, true));
            e->gain->mouseDrag (event (e->gain, right, middle, true, true));
            e->gain->mouseUp (event (e->gain, right, middle, true));
            check (std::abs (raw ("gain") - savedGain - 1.2f) < 0.01f, "Shift am Schieber bleibt relativ und zehnmal feiner");
            set ("gain", savedGain);
            e->labPresets.onChoose (2);
            check (std::abs (raw ("cutoff") - 330) < 0.01f && raw ("gain") == savedGain, "Warmer Bass laesst den Ausgangspegel stehen");
            e->labPresets.onChoose (3);
            check (raw ("osc1Wave") == 2 && raw ("osc2Wave") == 3 && raw ("revMix") == 0.55f, "Glaeserne Welle mit Dreieck, Sinus und Hall");
            e->labPresets.onChoose (4);
            check (raw ("osc2Semi") == 7 && raw ("lfoDepth") == 1.55f, "Puls mit Quinte und LFO");
            e->labReset.onClick();
            check (raw ("lfoDepth") == 0 && raw ("revMix") == 0 && raw ("gain") == savedGain, "Lab zurueckgesetzt");
            e->playDrone.onClick();
            check (raw ("droneOn") == 1.0f && e->tab == 0, "Drone starten ohne Tabwechsel");
            e->playDrone.onClick();
            check (raw ("droneOn") == 0.0f, "Drone stoppen");

            proc.reset();
            set ("inputOn", 0);
            set ("osc1Wave", 3); set ("osc2Wave", 3); set ("osc2Detune", 0);
            set ("cutoff", 18000); set ("resonance", 0);
            e->showTab (4);
            auto advance = [&] (int ticks) {
                for (int i = 0; i < ticks; ++i) { render (3, false); e->timerCallback(); }
            };
            advance (60);
            const auto peakBin = [&] {
                const auto& db = e->spectrum.spectrumDb;
                return (int) (std::max_element (db.begin(), db.end()) - db.begin());
            };
            auto& view = e->eqView;
            const auto before = view.createComponentSnapshot (view.getLocalBounds());
            click (&e->playNote, e->playNote.getLocalBounds().toFloat().getCentre());
            advance (8);
            const auto after = view.createComponentSnapshot (view.getLocalBounds());
            int changed = 0;
            for (int y = 0; y < after.getHeight(); y += 3)
                for (int x = 0; x < after.getWidth(); x += 3)
                    if (before.getPixelAt (x, y) != after.getPixelAt (x, y)) ++changed;
            check (changed > 100 && std::abs (peakBin() - 9) <= 1 && e->playNote.lit,
                   "Live-Spektrum im EQ reagiert ohne Reglerbewegung auf 110 Hz (" + juce::String (changed) + " veraenderte Bildpunkte)");
            advance (80);
            check (! e->playNote.lit && e->spectrum.spectrumDb[(size_t) peakBin()] < -90.0f, "Probe-Note endet und das Spektrum klingt aus");
            e->showTab (0);
            check (e->keyPressed (juce::KeyPress ('A')) && e->noteKey == 'A', "Tastatur spielt im Lab");
            e->focusLost (juce::Component::focusChangedDirectly);
            check (! e->noteKey && ! e->playNote.lit, "Fokuswechsel beendet die Note");
        }

        {
            const int lastTab = e->tab;
            e->showTab (1);
            auto choose = [&] (ChoicePills* c, bool right) {
                click (c, { c->getWidth() * (right ? 0.75f : 0.25f), 12.0f });
                e->timerCallback();
            };
            const float wasHeld = raw ("droneHold");
            choose (e->droneEnsemble, true);
            check (e->droneDensity->isVisible() && e->droneChange->isVisible() && e->droneHold->isVisible()
                   && ! e->droneChange->getBounds().intersects (e->droneHold->getBounds()) && raw ("droneEnsemble") == 1,
                   "Ensemble zeigt Dichte, Wechsel und Halten");
            choose (e->droneHold, true);
            check (! e->droneChange->isEnabled() && raw ("droneHold") == 1, "Halten pausiert Wechsel");
            choose (e->droneHold, false);
            check (e->droneChange->isEnabled() && raw ("droneHold") == 0, "Wandel gibt die Dauer wieder frei");
            choose (e->droneEnsemble, false);
            check (! e->droneDensity->isVisible() && ! e->droneChange->isVisible() && ! e->droneHold->isVisible()
                   && raw ("droneEnsemble") == 0, "Basis blendet Ensemble-Regler aus");
            set ("droneEnsemble", ensemble ? 1.0f : 0.0f);
            set ("droneHold", wasHeld);
            e->sampleLink.onClick();
            check (e->tab == 3 && ! e->response.isVisible() && e->foundNow.isVisible() && e->sampleBars[2][4]->isVisible()
                   && ! e->foundRows[0]->isVisible() && ! e->browser.isVisible(), "Samples führt direkt in den Mixer");
            auto sounds = [&] (int i) {
                click (&e->soundPages, { (i + 0.5f) * e->soundPages.getWidth() / (float) e->soundPages.items.size(), 16.0f });
            };
            sounds (0);
            check (e->foundRows[0]->isVisible() && ! e->sampleBars[0][0]->isVisible() && ! e->browser.isVisible(),
                   "Quellen zeigt nur die Kategorien");
            sounds (1);
            check (e->browser.isVisible() && ! e->foundRows[0]->isVisible() && ! e->sampleBars[0][0]->isVisible(),
                   "Browser ersetzt die Quellenliste, drei laufende Aufnahmen bleiben sichtbar");
            sounds (2);
            drag (e->sampleBars[1][3], 0.3f);
            check (std::abs (raw ("sample2Send") - 0.3f) < 0.01f, "Hall der zweiten Spur per Maus einstellen");
            e->tabs.select (lastTab);
            e->showTab (lastTab);
        }

        // Drone page "Wandel": target, duration, Start and Stop, the locks, Mutate and Undo
        {
            const int lastTab = e->tab;
            auto& state = proc.apvts.state;
            e->tabs.select (1);
            e->showTab (1);
            auto pageAt = [&] (int i) { click (&e->dronePages, { (i + 0.5f) * e->dronePages.getWidth() / 4.0f, 16.0f }); };
            pageAt (3);
            check (e->dronePage == 3 && e->evolveStart.isVisible() && e->mutateRun.isVisible() && e->evolveTarget.isVisible()
                   && ! e->droneMove->isVisible() && ! e->droneLift->isVisible() && ! e->midiLoad.isVisible(),
                   "Wandel: die vierte Seite zeigt Evolution und Mutation");
            const int levelY = e->droneLevel->getY();
            check (e->mutateUndo.getBottom() <= levelY && ! e->mutateRun.getBounds().intersects (e->mutateUndo.getBounds())
                   && ! e->mutateAmount.getBounds().intersects (e->mutateRun.getBounds()) && e->evolveStart.getRight() <= e->droneLevel->getRight(),
                   "Wandel: alles ueber dem Pegel, nichts ueberlappt");
            pageAt (0);
            const bool motion = e->droneMove->isVisible() && ! e->evolveStart.isVisible() && e->droneLevel->getY() == levelY;
            pageAt (1);
            const bool timbre = e->droneLift->isVisible() && ! e->mutateRun.isVisible() && e->droneLevel->getY() == levelY;
            pageAt (2);
            // MIDI & FX is 2 pixels higher than the other pages (218 instead of 216), as before
            const bool details = e->midiLoad.isVisible() && ! e->evolveTarget.isVisible() && std::abs (e->droneLevel->getY() - levelY) <= 2;
            check (motion && timbre && details, "Bewegung, Klang und MIDI & FX gehen weiter, Pegel steht wie bei Bewegung und Klang");
            pageAt (3);

            // Duration, and Start without a target does nothing
            state.removeProperty ("evolveTarget", nullptr);
            state.removeProperty ("evolveTargetUser", nullptr);
            e->timerCallback();
            click (&e->evolveMinutes, { 3.5f * e->evolveMinutes.getWidth() / 5.0f, 12.0f });
            check ((int) state.getProperty ("evolveMinutes") == 40, "Klick auf 40 speichert die Dauer (" + state.getProperty ("evolveMinutes").toString() + ")");
            check (e->evolveTarget.text == "Choose target" && e->evolveStart.getAlpha() < 0.6f, "ohne Ziel: \"Choose target\", Start ist gedimmt");
            click (&e->evolveStart, e->evolveStart.getLocalBounds().toFloat().getCentre());
            check (! proc.evolutionRunning(), "Start ohne Ziel aendert nichts");

            // With a target: Start runs a journey, the button reads Stop, Stop ends it
            state.setProperty ("evolveTarget", 32, nullptr);
            e->timerCallback();
            check (e->evolveTarget.text.startsWith ("Target: ") && e->evolveStart.getAlpha() == 1.0f, "Ziel gesetzt: \"" + e->evolveTarget.text + "\"");
            click (&e->evolveStart, e->evolveStart.getLocalBounds().toFloat().getCentre());
            e->timerCallback();
            check (proc.evolutionRunning() && e->evolveStart.label == "Stop" && e->evolveText.endsWith (" left"),
                   "Start: die Reise laeuft, der Knopf heisst Stop, Restzeit \"" + e->evolveText + "\"");
            click (&e->evolveStart, e->evolveStart.getLocalBounds().toFloat().getCentre());
            e->timerCallback();
            check (! proc.evolutionRunning() && e->evolveStart.label == "Start", "Stop beendet die Reise");
            check (e->evolveText.isEmpty(), "nach Stop steht nicht \"Target reached\" (\"" + e->evolveText + "\")");
            // A target equal to the current sound: Start runs no journey, and nothing counts as reached
            proc.applyDronePreset (32, false);
            click (&e->evolveStart, e->evolveStart.getLocalBounds().toFloat().getCentre());
            e->timerCallback();
            check (! proc.evolutionRunning() && e->evolveText.isEmpty() && e->evolveStart.label == "Start",
                   "Ziel gleich dem Klang: keine Reise, kein \"Target reached\" (\"" + e->evolveText + "\")");

            // Locks: default only Key, every pill toggles its own bit
            state.removeProperty ("mutateLocks", nullptr);
            e->mutateLocks.setMask ((unsigned) mutate::key);
            check (e->mutateLocks.getMask() == (unsigned) mutate::key, "Behalten: in der Grundstellung nur Tonart");
            const unsigned bits[] { mutate::key, mutate::layers, mutate::motion, mutate::filter, mutate::space, mutate::colour };
            bool toggled = true;
            for (int i = 0; i < 6; ++i)
            {
                const unsigned before = e->mutateLocks.getMask();
                click (&e->mutateLocks, e->mutateLocks.cell (i).getCentre());
                toggled = toggled && (unsigned) (int) state.getProperty ("mutateLocks") == (before ^ bits[i]) && e->mutateLocks.getMask() == (before ^ bits[i]);
            }
            check (toggled && e->mutateLocks.getMask() == (63u & ~(unsigned) mutate::key), "jede Pille schaltet ihr eigenes Bit (jetzt " + juce::String ((int) e->mutateLocks.getMask()) + ")");
            for (int i = 0; i < 6; ++i)
                click (&e->mutateLocks, e->mutateLocks.cell (i).getCentre());
            check ((int) state.getProperty ("mutateLocks") == (int) mutate::key, "zurueck auf nur Tonart");

            // Strength, Mutate on the worker thread, Undo
            click (&e->mutateAmount, { 2.5f * e->mutateAmount.getWidth() / 3.0f, 12.0f });
            check ((int) state.getProperty ("mutateAmount") == 2, "Klick auf Stark speichert die Staerke");
            std::vector<std::pair<juce::String, float>> before;
            for (auto* p : proc.getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                    before.push_back ({ withId->paramID, p->getValue() });
            e->timerCallback();
            // The journey started above cleared the undo stack: nothing to undo, the button is disabled and dimmed
            const bool hadUndo = proc.canUndoMutation();
            check (! hadUndo && ! e->mutateUndo.isEnabled() && e->mutateUndo.getAlpha() < 0.6f && ui::translate (e->mutateUndo.label) == "Undo",
                   "\"Undo\" (deutsch Rueckgaengig) ist aus und gedimmt, solange es nichts zurueckzunehmen gibt (Alpha "
                       + juce::String (e->mutateUndo.getAlpha(), 2) + ")");
            click (&e->mutateRun, e->mutateRun.getLocalBounds().toFloat().getCentre());
            e->timerCallback();
            check (proc.mutationBusy() && e->mutateRun.label == "rechnet" && e->mutateRun.getAlpha() < 0.6f, "Mutieren rechnet im Hintergrund, der Knopf ist gedimmt");
            // The result comes back through the message loop: run it until the worker has posted and it is applied
            // (the main run loop of macOS delivers the messages of JUCE, a few milliseconds at a time).
            for (int i = 0; i < 1500 && proc.mutationBusy(); ++i)
                dispatchMessages (0.02);
            e->timerCallback();
            int changedDrone = 0;
            for (const auto& [id, value] : before)
                if (id.startsWith ("drone") && std::abs (proc.apvts.getParameter (id)->getValue() - value) > 1.0e-6f) ++changedDrone;
            check (! proc.mutationBusy() && changedDrone > 0 && proc.canUndoMutation() && e->mutateUndo.isEnabled() && e->mutateUndo.getAlpha() == 1.0f
                       && e->mutateRun.label == "Mutieren",
                   "Mutieren aendert " + juce::String (changedDrone) + " Drone-Parameter, Rueckgaengig wird aktiv (Alpha "
                       + juce::String (e->mutateUndo.getAlpha(), 2) + ")");
            click (&e->mutateUndo, e->mutateUndo.getLocalBounds().toFloat().getCentre());
            int differing = 0;
            for (const auto& [id, value] : before)
                if (std::abs (proc.apvts.getParameter (id)->getValue() - value) > 1.0e-6f) ++differing;
            e->timerCallback();
            check (differing == 0 && proc.canUndoMutation() == hadUndo && ! e->mutateUndo.isEnabled() && e->mutateUndo.getAlpha() < 0.6f,
                   "Rueckgaengig stellt alle Werte wieder her (" + juce::String (differing) + " abweichend) und ist danach wieder aus");
            state.removeProperty ("mutateAmount", nullptr);
            e->mutateAmount.select (1);
            pageAt (0);
            e->tabs.select (lastTab);
            e->showTab (lastTab);
        }

        // Sounds page "Fläche": head line, display, controls, Remove, and the entry in the browser
        {
            const int lastTab = e->tab;
            const auto file = surfaceFolder.folder.getChildFile ("Rauschen.wav");
            writeNoiseWav (file);
            e->tabs.select (3);
            e->showTab (3);
            click (&e->soundPages, { 3.5f * e->soundPages.getWidth() / 4.0f, 16.0f });
            proc.setPadSource ({});
            e->timerCallback();
            check (e->soundPage == 3 && e->surface.isVisible() && e->morphTonal->isVisible() && ! e->browser.isVisible() && ! e->sampleBars[0][0]->isVisible()
                   && ! e->foundRows[0]->isVisible(), "Flaeche: die vierte Seite zeigt die Klangflaeche");
            check (e->surfaceRemove.getAlpha() < 0.6f && e->surfaceName == "no recording chosen" && e->surface.lineCount() == 0,
                   "ohne Aufnahme: Entfernen gedimmt, \"" + e->surfaceName + "\", keine Linien");
            proc.setPadSource (file);
            for (int i = 0; i < 1200 && proc.padSource.state() != PadSource::State::ready && proc.padSource.state() != PadSource::State::failed; ++i)
            {
                juce::Thread::sleep (50);
                e->timerCallback();
            }
            e->timerCallback();
            check (proc.padSource.state() == PadSource::State::ready && e->surfaceName == "Rauschen" && e->surfaceStatus == "ready" && e->surfaceRemove.getAlpha() == 1.0f,
                   "nach dem Rechnen: Kopfzeile \"" + e->surfaceName + " / " + e->surfaceStatus + "\", Entfernen aktiv");
            check (e->surface.lineCount() > 3, "die Anzeige zeichnet " + juce::String (e->surface.lineCount()) + " Linien");
            const float tonalBefore = raw ("morphTonal");
            drag (e->morphTonal, 0.2f);
            check (std::abs (raw ("morphTonal") - 20.0f) < 1.0f && raw ("morphTonal") != tonalBefore, "Ziehen stellt Tonal (" + juce::String (raw ("morphTonal"), 1) + " %)");
            click (e->morphOn, e->morphOn->cell (1).getCentre());
            check (raw ("morphOn") > 0.5f, "Klick auf An schaltet die Flaeche ein");
            click (e->morphOn, e->morphOn->cell (0).getCentre());
            click (&e->surfaceRemove, e->surfaceRemove.getLocalBounds().toFloat().getCentre());
            for (int i = 0; i < 200 && proc.padSource.state() != PadSource::State::empty; ++i)
                juce::Thread::sleep (10);           // the loader thread fades the loop out and reports empty
            e->timerCallback();
            check (proc.padSource.file() == juce::File() && proc.padSource.state() == PadSource::State::empty && e->surfaceRemove.getAlpha() < 0.6f
                   && proc.apvts.state.getProperty ("morphSource").toString().isEmpty(), "Entfernen loescht die Quelle");
            set ("morphTonal", tonalBefore);

            // The row menu of the browser: the new entry, and choosing it sets the source and shows the page
            click (&e->soundPages, { 0.5f * e->soundPages.getWidth() / 4.0f, 16.0f });
            FoundLibrary::Hit hit;
            hit.file = file;
            hit.local = true;
            hit.info.name = "Rauschen";
            e->browser.hits.insert (e->browser.hits.begin(), hit);
            const int savedPage = e->browser.page;
            e->browser.page = 0;
            juce::PopupMenu menu;
            e->browser.actions[0].onBuildMenu (menu);
            bool listed = false;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                listed = listed || (it.getItem().itemID == 6 && it.getItem().text == "As surface");
            check (listed, "das Menue Spur im Browser hat den Eintrag \"As surface\"");
            e->browser.actions[0].onChoose (6);
            check (proc.padSource.file() == file && e->soundPage == 3 && e->surface.isVisible() && e->tab == 3,
                   "Als Klangflaeche setzt die Quelle und zeigt die Seite Flaeche");
            e->browser.hits.erase (e->browser.hits.begin());
            e->browser.page = savedPage;
            proc.setPadSource ({});
            e->timerCallback();
            click (&e->soundPages, { 2.5f * e->soundPages.getWidth() / 4.0f, 16.0f });
            e->tabs.select (lastTab);
            e->showTab (lastTab);
        }
        if (const char* size = std::getenv ("FL_SIZE"))
            e->setBoundsConstrained ({ 0, 0, atoi (size), FilterlaborEditor::heightFor (atoi (size)) });
        std::printf ("Maus nachgestellt: %d Fehler\n", bad);
    }
    if (const char* size = std::getenv ("FL_SIZE"); size != nullptr && std::getenv ("FL_MOUSE") == nullptr)
        ed->setBoundsConstrained ({ 0, 0, atoi (size), FilterlaborEditor::heightFor (atoi (size)) });
    if (const char* view = std::getenv ("FL_AMBIENT"))
    {
        const juce::String mode (view);
        auto expect = [&] (bool ok, const char* text) {
            if (! ok) ++bad;
            std::printf ("%s  %s\n", ok ? "OK" : "FEHLER", text);
        };
        e->ambientButton.onClick();
        auto& ambient = *e->ambient;
        auto wait = [&] (auto ready) {
            for (int i = 0; i < 500 && ! ready(); ++i)
            {
                juce::Thread::sleep (10);
                ambient.timerCallback();
            }
            return ready();
        };
        const int soundId = proc.dronePresetChoice();
        const int expectedImage = soundId >= dronePresets::first ? nocturne::bank[soundId - dronePresets::first].picture
                                                               : soundId - dronePresets::ambientFirst;
        expect (wait ([&] { return ambient.shown == expectedImage; }), "Presetbild");
        if (const char* weather = std::getenv ("FL_WEATHER"))
        {
            // Fixed weather <kind>:<level> at the brightest moment of the sheet lightning between 10 and 12 s
            const auto spec = juce::StringArray::fromTokens (weather, ":", "");
            const juce::StringArray names { "none", "storm", "frost", "radio", "water", "ground", "room" };
            double at = 10.0;
            for (int i = 0; i <= 2000; ++i)
                if (ambientMotion::flash (10.0 + i * 0.001) > ambientMotion::flash (at)) at = 10.0 + i * 0.001;
            ambient.holdWeather ({ (ambientMotion::Weather) juce::jmax (0, names.indexOf (spec[0])), spec[1].getFloatValue(), 6.0 }, at);
            expect (names.contains (spec[0]), "Wetter fuer die Vorschau");
        }
        if (const char* wanted = std::getenv ("FL_PARTICLES"))
        {
            // Particle picture <form>:<loudness>[:<colour>] for a fixed sound, for example FL_PARTICLES=ferro:0.7
            // or FL_PARTICLES=veil:0.6:aurora
            const auto spec = juce::StringArray::fromTokens (wanted, ":", "");
            const juce::StringArray names { "ember", "veil", "ferro" };
            const juce::StringArray colours { "form", "tube", "dusk", "aurora", "silver" };
            if (spec.size() > 2) ambient.setColour (juce::jmax (0, colours.indexOf (spec[2])));
            if (const char* held = std::getenv ("FL_PARTICLE_FIGURE")) ambient.particleFigure = (float) std::atof (held);
            // FL_VEIL_OPENING, FL_VEIL_STRANDS = 0 .. 1: an opening between two folds and threads that span out, held
            if (const char* held = std::getenv ("FL_VEIL_OPENING")) ambient.particleOpening = (float) std::atof (held);
            if (const char* held = std::getenv ("FL_VEIL_STRANDS")) ambient.particleStrands = (float) std::atof (held);
            expect (names.contains (spec[0]) && ambient.holdParticles (names.indexOf (spec[0]), particleSound (spec[1].getFloatValue()), 20.0),
                    "Partikelbild fuer die Vorschau");
        }
        if (mode == "gallery" || mode == "test")
        {
            ambient.gallery.onClick();
            // The gallery opens on the page that holds the scene of the preset (preset 199 is on page 1)
            expect (wait ([&] {
                const int first = ambient.page * 6, last = std::min ((int) ambient.scenes.size(), first + 6);
                for (int i = first; i < last; ++i) if (! ambient.scenes[(size_t) i].thumb.isValid()) return false;
                return last > first;
            }), "Alle Offline-Motive der offenen Galerieseite geladen");
        }
        if (mode == "test")
        {
            expect (ambient.scenes.size() == 26, "26 eingebaute Szenen");
            for (int page = 1; page < 5; ++page)
            {
                ambient.pageTo (page);
                expect (wait ([&] {
                    for (int i = page * 6; i < std::min (26, (int) ambient.scenes.size()) && i < page * 6 + 6; ++i)
                        if (! ambient.scenes[i].thumb.isValid()) return false;
                    return true;
                }), "Weitere Galerieseite geladen");
            }
            expect (! ambient.next.isVisible() && ambient.prev.isVisible(), "Letzte Galerieseite");
            ambient.select (2, true);
            expect (wait ([&] { return ambient.shown == 2; }) && ! ambient.grid, "Galerie wechselt zur Szene");
            ambient.fadeStart -= 4000;
            ambient.timerCallback();
            expect (ambient.previous.isValid() && ambient.blend > 0.45f && ambient.blend < 0.56f, "Halbe Ueberblendung bei vier Sekunden");
            ambient.fadeStart -= 4500;
            ambient.timerCallback();
            expect (ambient.previous.isNull() && ambient.blend == 1, "Nach acht Sekunden altes Bild freigegeben");
            ambient.lock.onClick();
            proc.applyDronePreset (195, false);
            ambient.timerCallback();
            expect (ambient.selected == 2, "Fixierung bei Presetwechsel");
            ambient.lock.onClick();
            expect (wait ([&] { return ambient.shown == 5; }), "Bild folgt dem Klang");
            bool paired = true;
            for (int preset = 196; preset <= dronePresets::ambientLast; ++preset)
            {
                proc.applyDronePreset (preset, false);
                ambient.timerCallback();
                paired &= ambient.selected == preset - dronePresets::ambientFirst;
            }
            expect (paired && wait ([&] { return ambient.shown == 25; }), "20 new Ambient Drones pairings");
            proc.applyDronePreset (195, false);
            expect (wait ([&] { return ambient.shown == 5; }), "Original scene after new presets");
            ambient.slideshow.onClick();
            ambient.selectedAt -= 61000;
            ambient.timerCallback();
            expect (wait ([&] { return ambient.shown == 6; }), "Diashow zeigt weitere Motive");
            ambient.select (25, false);
            expect (wait ([&] { return ambient.shown == 25; }), "Letztes Bild");
            ambient.selectedAt -= 61000;
            ambient.timerCallback();
            expect (wait ([&] { return ambient.shown == 0; }), "Diashow beginnt nach dem letzten Bild wieder vorn");
            ambient.slideshow.onClick();
            ambient.fadeStart -= 9000;
            ambient.timerCallback();
            auto frame = [&] {
                juce::Image image (juce::Image::RGB, 640, 360, true);
                juce::Graphics g (image);
                ambient.drawScene (g, image.getBounds());
                return image;
            };
            auto changed = [&] {
                auto a = frame();
                juce::Thread::sleep (350);
                auto b = frame();
                for (int y = 0; y < 360; ++y)
                    for (int x = 0; x < 640; ++x)
                        if (a.getPixelAt (x,y) != b.getPixelAt (x,y)) return true;
                return false;
            };
            expect (changed(), "Licht bewegt sich");
            ambient.motion.onClick();
            expect (! changed() && ! (bool) proc.apvts.state.getProperty ("ambientMotion"), "Bewegung aus");
            ambient.motion.onClick();
            if (const auto* path = std::getenv ("FL_AMBIENT_TEST"))
            {
                e->setAmbient (false);
                e->filesDropped ({ path }, 4, 4);
                expect (e->ambientActive && wait ([&] { return ambient.shown == 26; })
                        && ! ambient.motion.isVisible() && ambient.folder().getChildFile (juce::File (path).getFileName()).existsAsFile(), "Eigenes Bild in isolierte Galerie kopiert");
            }
            fullScreenKeyChecks (ambient, [&] (bool ok, const juce::String& text) { expect (ok, text.toRawUTF8()); });
            ambient.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            expect (! e->ambientActive && e->canvas.isVisible(), "Escape zurueck ins Studio");
        }
        if (const auto* index = std::getenv ("FL_SCENE"))
        {
            const int i = atoi (index);
            ambient.select (i, true);
            expect (wait ([&] { return ambient.shown == i; }), "Motiv laden");
            ambient.fadeStart -= 9000;
            ambient.timerCallback();
            if (mode == "gallery")
            {
                ambient.gallery.onClick();
                expect (wait ([&] {
                    for (int j = i / 6 * 6; j < std::min ((int) ambient.scenes.size(), i / 6 * 6 + 6); ++j)
                        if (! ambient.scenes[j].thumb.isValid()) return false;
                    return true;
                }), "Vorschaubilder");
            }
        }
        if (mode == "screen")
        {
            e->setAmbientScreen (true);
            juce::Timer::callAfterDelay (1700, [&] {
                expect (ambient.isOnDesktop() && ambient.getPeer() && ambient.getPeer()->isFullScreen(), "Natives Vollbild");
                ambient.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
                expect (! ambient.isOnDesktop() && ambient.getParentComponent() == e, "Escape ins Editorfenster");
                // Straight from the full screen to the studio: the view must come home before it counts as left.
                e->setAmbientScreen (true);
                e->setAmbient (false);
                expect (! ambient.isOnDesktop() && ambient.getParentComponent() == e && ! ambient.isVisible(), "Vollbild direkt ins Studio: Ansicht wieder im Editor");
                e->setAmbient (true);
                expect (! ambient.isOnDesktop() && ambient.getBounds() == e->getLocalBounds() && ! ambient.full, "Danach Ambient im Fenster, nicht im Vollbild");
                juce::Timer::callAfterDelay (350, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
            });
            juce::MessageManager::getInstance()->runDispatchLoop();
        }
    }
    double peak = 0; for (int i = 0; i < 512; ++i) peak = std::max (peak, (double) std::abs (buf.getSample (0, i)));
    std::printf ("letzter Block Spitze %.3f, Spitze am Ausgang %.3f, Pegel des Halls %.4f\n", peak, (double) proc.outPeak.load(), (double) proc.reverbLevel.load());
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.5f);
    juce::File f (argc > 1 ? argv[1] : "/tmp/ui/preview.png"); f.deleteFile();
    juce::FileOutputStream out (f); juce::PNGImageFormat png; png.writeImageToStream (img, out);
    std::printf ("ok %dx%d\n", img.getWidth(), img.getHeight());
    proc.editorBeingDeleted (ed.get());
    return bad == 0 ? 0 : 1;
}
