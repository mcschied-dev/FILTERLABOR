#include "PluginEditor.h"
#include "LiveStudio.h"
#include "MasterRackView.h"
#include "AmbientData.h"
#include "EncoderProtocol.h"
#include <map>

using namespace juce;

namespace
{
String tr (const char* en, const char* de) { return ui::U (ui::language() == ui::Language::english ? en : de); }

class LivePanel final : public Component, private Timer
{
public:
    explicit LivePanel (FilterlaborProcessor& owner) : app (owner), studio (*owner.studio), mix (studio.instruments),
        director (studio.conductor), output (studio.broadcast)
    {
        setSize (840, 600);
        for (int i = 0; i < 4; ++i)
        {
            auto& tab = tabs[i];
            addAndMakeVisible (tab);
            const int pos = i == 2 ? 3 : i == 3 ? 2 : i;
            tab.setBounds (148 + pos * 123, 12, 119, 43);
            tab.onClick = [this, i] { select (i); };
        }
        tabs[0].setLabel ("Conductor");
        tabs[1].setLabel (tr ("Instruments", "Instrumente"));
        tabs[2].setLabel ("Broadcast");
        tabs[3].setLabel (tr ("Sequencer", "Sequenzer"));
        piano = makeSequencerView (mix);
        show (*piano, 3, 0, 66, 840, 534);
        addAndMakeVisible (stopStream);
        stopStream.setBounds (647, 12, 172, 43);
        stopStream.setLit (true);
        stopStream.onClick = [this] { output.stop(); info.clear(); };
        addAndMakeVisible (profiles);
        profiles.setBounds (20, 489, 244, 39);
        profiles.localiseLabel = false;
        profiles.show (tr ("Load live profile", "Live-Profil laden"), true);
        profiles.onBuildMenu = [this] (PopupMenu& m)
        {
            saved = LiveStudio::profiles();
            for (int i = 0; i < saved.size(); ++i) m.addItem (i + 1, saved[i]);
            if (saved.isEmpty()) m.addItem (1, tr ("No profiles yet", "Noch keine Profile"), false);
        };
        profiles.onChoose = [this] (int n)
        {
            if (n > saved.size()) return;
            const auto result = studio.load (saved[n - 1]);
            if (result.wasOk()) { name.setText (saved[n - 1], false); sync(); }
            report (result, tr ("Settings loaded. Start to apply.", "Geladen. Beim nächsten Start aktiv."));
        };
        addAndMakeVisible (name);
        name.setBounds (279, 494, 321, 30);
        name.setInputRestrictions (48);
        for (auto* field : { &name, &key })
        {
            field->setColour (TextEditor::backgroundColourId, ui::screen);
            field->setColour (TextEditor::textColourId, ui::legend);
            field->setColour (TextEditor::outlineColourId, ui::line);
            field->setColour (TextEditor::focusedOutlineColourId, ui::cyan);
            field->setIndents (9, 6);
        }
        name.setTextToShowWhenEmpty (tr ("New profile name", "Neuer Profilname"), ui::legend.withAlpha (.66f));
        addAndMakeVisible (store);
        store.setBounds (613, 489, 207, 39);
        store.setLabel (tr ("Save live profile", "Live-Profil sichern"));
        store.onClick = [this] { report (studio.save (name.getText().trim()), tr ("Profile saved", "Profil gespeichert")); };
        configureDirector();
        configureMixer();
        configureOutput();
        select (0);
        sync();
        startTimerHz (12);
    }

    void select (int tab)
    {
        page = tab;
        armedUntil = 0;
        info.clear();
        for (int i = 0; i < 4; ++i)
        {
            tabs[i].setLit (i == page);
            for (auto* control : controls[i]) control->setVisible (page == i);
        }
        for (auto* c : std::initializer_list<Component*> { &profiles, &store, &name }) c->setVisible (page != 1 && page != 3);
        refresh();
    }
    void paint (Graphics& g) override
    {
        g.fillAll (ui::ground);
        auto box = [&] (Rectangle<int> r, Colour c) { g.setColour (c); g.fillRoundedRectangle (r.toFloat(), 14.f); };
        auto text = [&] (String s, int x, int y, int w, float size, Colour c, bool bold = false)
        {
            g.setFont (ui::font (size, bold));
            g.setColour (c);
            g.drawText (s, x, y, w, 26, Justification::centredLeft);
        };
        text ("Live Studio", 23, 21, 174, 24, ui::text, true);
        if (! stopStream.isVisible())
        {
            const auto state = studio.syphon.running() ? String ("Syphon")
                             : mix.sequencer.playing() ? String ("MIDI  /  ") + String (mix.sequencer.score().bpm) + " BPM"
                             : page == 3 ? String() : director.status();
            text (state, 660, 21, 154, 13, ui::tealText, true);
        }
        if (page == 3) return;
        if (page == 0)
        {
            box ({ 20, 70, 800, 116 }, ui::screen);
            text (tr ("CURRENT PRESET", "AKTUELLES PRESET"), 44, 80, 259, 12, ui::mint, true);
            box ({ 509, 85, 287, 35 }, ui::panel);
            text (app.dronePresetName(), 44, 108, 465, 23, ui::legend, true);
            text (director.status(), 44, 143, 425, 15, ui::mint);
            box ({ 20, 201, 390, 212 }, ui::panel);
            box ({ 425, 201, 395, 212 }, ui::panel);
            text (tr ("Variation", "Bewegung"), 40, 214, 240, 18, ui::text, true);
            text (tr ("Preset changes", "Presetwechsel"), 445, 214, 240, 18, ui::text, true);
            text (tr ("Amount", "Intensität"), 40, 262, 125, 14, ui::text);
            text (tr ("Interval", "Abstand"), 40, 319, 125, 14, ui::text);
            text (tr ("Dwell", "Verweildauer"), 445, 262, 125, 14, ui::text);
            text (tr ("Crossfade", "Überblendung"), 445, 319, 125, 14, ui::text);
            text (tr ("Manual edits take priority.", "Manuelle Eingriffe haben Vorrang."), 40, 371, 348, 13, ui::muted);
            text (tr ("0 s keeps the current preset.", "0 s behält das aktuelle Preset bei."), 445, 371, 350, 13, ui::muted);
            text (tr ("One transition", "Einzelwechsel"), 28, 437, 146, 14, ui::text, true);
        }
        if (page == 1)
        {
            text (tr ("Stereo instruments", "Stereo-Instrumente"), 28, 80, 290, 19, ui::text, true);
            text ("MIDI", 237, 82, 60, 12, ui::tealText, true);
            text (tr ("Level", "Pegel"), 310, 82, 100, 12, ui::tealText, true);
            text (tr ("Pan", "Panorama"), 486, 82, 100, 12, ui::tealText, true);
            text (tr ("Reverb", "Hall"), 654, 82, 100, 12, ui::tealText, true);
            for (int i = 0; i < InstrumentMixer::capacity; ++i)
            {
                const int y = 114 + i * 86;
                box ({ 20, y, 800, 80 }, ui::panel);
                auto* t = mix.at (i);
                text (String (i + 1).paddedLeft ('0', 2), 33, y + 6, 32, 14, ui::tealText, true);
                if (! t) { text (tr ("Empty track", "Freie Spur"), 74, y + 23, 470, 15, ui::muted); continue; }
                text (t->description.name, 65, y + 6, 157, 15, ui::text, true);
                text (t->failed ? tr ("Fault", "Fehler") : String (t->latency.load()) + " smp", 35, y + 44, 99, 12,
                      t->failed ? ui::orangeText : ui::muted);
                const float db = Decibels::gainToDecibels (rows[i].meter, -60.f);
                box ({ 488, y + 57, 250, 5 }, ui::line);
                box ({ 488, y + 57, roundToInt (250 * jlimit (0.f, 1.f, (db + 60) / 60)), 5 }, db > -3 ? ui::amber : ui::cyan);
            }
            text (tr ("MIDI on assigned channels plays the tracks. Test holds C3. Save the instrument bank separately.",
                      "Zugeordnete MIDI-Kanäle spielen die Spuren. Test hält C3. Die Instrumentenbank separat sichern."),
                  28, 509, 789, 14, ui::muted);
        }
        if (page == 2)
        {
            box ({ 20, 70, 378, 253 }, ui::screen);
            if (artwork.isValid())
            {
                Graphics::ScopedSaveState clip (g);
                Path path;
                path.addRoundedRectangle (31, 81, 356, 200, 8);
                g.reduceClipRegion (path);
                g.drawImageWithin (artwork, 31, 81, 356, 200, RectanglePlacement::fillDestination);
            }
            const auto& video = studio.profile.video;
            if (video.particles && ! artwork.isValid())
                text (preview && preview->failed() ? tr ("Metal unavailable", "Metal nicht verfügbar")
                                                   : tr ("Preparing particles…", "Partikel werden geladen…"),
                      56, 165, 295, 15, ui::mint);
            text (video.particles ? tr ("Particles   /   Veil", "Partikel   /   Schleier")
                                 : video.animate ? tr ("Artwork + stereo animation", "Motiv + Stereo-Animation")
                                                 : tr ("Still image", "Standbild"), 39, 288, 344, 14, ui::mint, true);
            box ({ 414, 70, 406, 253 }, ui::panel);
            text ("YouTube   /   RTMPS", 432, 84, 208, 19, ui::text, true);
            text (String (video.height * 16 / 9) + ui::U (" × ") + String (video.height), 686, 84, 116, 14, ui::tealText, true);
            text (tr ("Bitrate", "Bitrate"), 433, 182, 75, 14, ui::text);
            text ("H.264   /   30 fps   /   CBR   /   Rec. 709", 433, 229, 365, 14, ui::text);
            text ("AAC   /   44.1 kHz   /   128 kbps   /   Stereo", 433, 263, 365, 14, ui::muted);
            text (tr ("Stream key", "Stream-Key"), 426, 345, 122, 14, ui::text);
            text (tr ("The protected master feeds the stream even when muted.", "Quelle ist der Master vor der Stummschaltung"),
                  28, 388, 492, 13, ui::muted);
            auto& local = studio.syphon;
            const auto state = local.error() ? tr ("Output failed", "Ausgabefehler")
                : ! local.running() ? tr ("Local video only", "Nur lokales Bild")
                : local.connected() ? tr ("Connected", "Verbunden") : tr ("Waiting for client", "Warte auf Empfänger");
            text (state, 212, 429, 200, 14, local.error() ? ui::orangeText : ui::tealText, true);
            text (output.status(), 425, 461, 389, 13, ui::tealText, true);
        }
        g.setColour (ui::line);
        g.drawHorizontalLine (545, 22, 818);
        if (info.isNotEmpty()) text (info, 24, 557, 792, 14, error ? ui::orangeText : ui::tealText, true);
        else if (page == 1) text (tr ("FX opens the track chain. The bank saves instruments, mixer settings and effects.", "FX öffnet die Effektkette der Spur. Die Bank speichert Instrumente, Mixer und Effekte."), 24, 557, 792, 14, ui::muted);
        else text (tr ("Live profiles save Conductor and Broadcast settings. The stream key stays out of the profile.",
                       "Live-Profile speichern Conductor und Broadcast. Der Stream-Key bleibt außerhalb des Profils."), 24, 557, 792, 14, ui::muted);
    }

private:
    FilterlaborProcessor& app;
    LiveStudio& studio;
    InstrumentMixer& mix;
    Conductor& director;
    Broadcast& output;
    std::unique_ptr<Component> piano;
    std::vector<Component*> controls[4];
    int page = 0, target = 0;
    unsigned revision = 0, mixRevision = 0;
    bool error = false;
    double armedUntil = 0;
    String info;
    StringArray saved, bundles;
    TextKnob tabs[4] { TextKnob (""), TextKnob (""), TextKnob (""), TextKnob ("") };
    TextKnob start { "" }, stop { "Stop" }, cue { "" }, store { "" }, panic { "Panic" }, bankOpen { "" }, bankSave { "" },
        animate { "" }, particles { "" }, record { "" }, syphon { "Syphon Out" }, publish { "YouTube" }, stopStream { "Stop" };
    ActionDrop profiles { ui::cyan }, mode { ui::cyan }, presets { ui::cyan }, add { ui::cyan }, quality { ui::cyan }, art { ui::cyan };
    Slider depth, interval, dwell, fade, bitrate;
    TextEditor name, key;
    Image artwork;
    std::unique_ptr<particle::Field> preview;
    std::vector<uint8_t> pixels;
    std::unique_ptr<FileChooser> chooser;
    struct Row
    {
        TextKnob editor { "Editor" }, note { "Test" }, mute { "M" }, solo { "S" }, effects { "FX" }, remove { ui::U ("×") };
        Slider level, pan, hall;
        ComboBox channel;
        float meter = 0;
    } rows[InstrumentMixer::capacity];

    void show (Component& c, int tab, int x, int y, int w, int h)
    {
        controls[tab].push_back (&c);
        addChildComponent (c);
        c.setBounds (x, y, w, h);
        if (auto* drop = dynamic_cast<ActionDrop*> (&c)) drop->localiseLabel = false;
    }
    void range (Slider& s, int tab, int x, int y, int w, double min, double max, double step, const String& suffix)
    {
        show (s, tab, x, y, w, 34);
        s.setRange (min, max, step);
        s.setSliderStyle (Slider::LinearHorizontal);
        s.setTextBoxStyle (Slider::TextBoxRight, false, w > 250 ? 98 : 72, 26);
        s.setTextValueSuffix (suffix);
        s.setColour (Slider::thumbColourId, ui::cyan);
        s.setColour (Slider::trackColourId, ui::cyan);
        s.setColour (Slider::backgroundColourId, ui::line);
        s.setColour (Slider::textBoxTextColourId, ui::text);
        s.setColour (Slider::textBoxOutlineColourId, ui::line);
    }
    void report (Result result, const String& success = {})
    {
        error = result.failed();
        info = error ? result.getErrorMessage() : success;
        refresh();
    }
    void configureDirector()
    {
        show (start, 0, 509, 129, 158, 39);
        show (stop, 0, 674, 129, 122, 39);
        show (mode, 0, 509, 84, 287, 36);
        show (presets, 0, 172, 429, 404, 40);
        show (cue, 0, 589, 429, 230, 40);
        range (depth, 0, 151, 258, 240, 1, 100, 1, " %");
        range (interval, 0, 151, 315, 240, 10, 600, 1, " s");
        range (dwell, 0, 550, 258, 250, 0, 3600, 60, " s");
        range (fade, 0, 550, 315, 250, 10, 240, 1, " s");
        depth.onValueChange = [this] { studio.profile.direction.depth = (int) depth.getValue(); };
        interval.onValueChange = [this] { studio.profile.direction.interval = (int) interval.getValue(); };
        dwell.onValueChange = [this] { studio.profile.direction.dwell = (int) dwell.getValue(); };
        fade.onValueChange = [this] { studio.profile.direction.fade = (int) fade.getValue(); };
        mode.show (tr ("Choose starting settings", "Startwerte wählen"), true);
        mode.onBuildMenu = [] (PopupMenu& m)
        {
            m.addItem (1, tr ("Subtle / no preset changes", "Dezent / gleiches Preset"));
            m.addItem (2, tr ("Journey / every 10 min", "Reise / alle 10 Min."));
            m.addItem (3, tr ("Deep night / every 30 min", "Tiefe Nacht / alle 30 Min."));
        };
        mode.onChoose = [this] (int i)
        {
            studio.profile.direction = i == 1 ? Direction() : i == 2 ? Direction { 34, 50, 600, 90 } : Direction { 12, 120, 1800, 180 };
            mode.show (i == 1 ? tr ("Subtle", "Dezent") : i == 2 ? tr ("Journey", "Reise") : tr ("Deep night", "Tiefe Nacht"), true);
            sync();
        };
        start.onClick = [this] { report (director.start (studio.profile.direction)); };
        stop.onClick = [this] { director.stop(); report (Result::ok()); };
        target = app.dronePresetChoice() == dronePresets::first ? dronePresets::first + 1 : dronePresets::first;
        presets.show (FilterlaborProcessor::dronePresetNames()[target], true);
        presets.onBuildMenu = [] (PopupMenu& m)
        {
            auto all = FilterlaborProcessor::dronePresetNames();
            for (int i = dronePresets::first; i <= dronePresets::count; ++i) m.addItem (i, all[i]);
        };
        presets.onChoose = [this] (int i) { target = i; presets.show (FilterlaborProcessor::dronePresetNames()[i], true); };
        cue.setLabel (tr ("Crossfade now", "Jetzt überblenden"));
        cue.onClick = [this] { report (director.cue (target, studio.profile.direction.fade)); };
    }
    void configureMixer()
    {
        for (int i = 0; i < InstrumentMixer::capacity; ++i)
        {
            auto& row = rows[i];
            int y = 118 + i * 86;
            range (row.level, 1, 301, y, 170, -60, 0, .1, " dB");
            range (row.pan, 1, 477, y, 160, -100, 100, 1, " %");
            range (row.hall, 1, 645, y, 162, 0, 100, 1, " %");
            row.pan.setDoubleClickReturnValue (true, 0);
            row.hall.setDoubleClickReturnValue (true, 0);
            row.pan.setTooltip (tr ("Left / right balance", "Balance links / rechts"));
            row.hall.setTooltip (tr ("Share of this track in the ambient room", "Anteil der Spur im Ambient-Hall"));
            show (row.channel, 1, 229, y + 3, 65, 29);
            for (int j = 1; j <= 16; ++j) row.channel.addItem (String (j), j);
            show (row.editor, 1, 135, y + 37, 76, 35);
            show (row.note, 1, 215, y + 37, 64, 35);
            show (row.mute, 1, 284, y + 37, 47, 35);
            show (row.solo, 1, 335, y + 37, 47, 35);
            show (row.effects, 1, 387, y + 37, 84, 35);
            show (row.remove, 1, 762, y + 37, 45, 35);
            row.mute.setTooltip (tr ("Mute track", "Spur stummschalten"));
            row.solo.setTooltip (tr ("Solo among instruments", "Solo unter den Instrumenten"));
            row.effects.setTooltip (tr ("Open track effects", "Effektkette öffnen"));
            row.pan.onValueChange = [this, i] { if (auto* t = mix.at (i)) t->pan = (float) (rows[i].pan.getValue() / 100.); };
            row.hall.onValueChange = [this, i] { if (auto* t = mix.at (i)) t->hall = (float) (rows[i].hall.getValue() / 100.); };
            row.solo.onClick = [this, i] { if (auto* t = mix.at (i)) t->solo = ! t->solo; };
            row.effects.onClick = [this, i]
            {
                if (auto* t = mix.at (i))
                {
                    if (! t->fxWindow)
                        t->fxWindow = makeTrackWindow (app, t->effects, "FX " + String (i + 1) + "  /  " + t->description.name);
                    t->fxWindow->setVisible (true);
                    t->fxWindow->toFront (true);
                }
            };
            row.level.onValueChange = [this, i] { if (auto* t = mix.at (i)) t->level = (float) rows[i].level.getValue(); };
            row.channel.onChange = [this, i]
            {
                if (auto* t = mix.at (i))
                {
                    t->channel = jlimit (1, 16, rows[i].channel.getSelectedId());
                    t->panic = true;
                    mix.updateRouting();
                }
            };
            row.editor.onClick = [this, i] { mix.open (i); };
            row.mute.onClick = [this, i] { if (auto* t = mix.at (i)) t->muted = ! t->muted; };
            row.note.onClick = [this, i] { if (auto* t = mix.at (i)) t->heldNote = t->heldNote >= 0 ? -1 : 48; };
            row.remove.onClick = [this, i] { if (mixRevision == mix.revision) mix.remove (i); refresh(); };
            row.remove.setTooltip (tr ("Remove instrument", "Instrument entfernen"));
        }
        show (add, 1, 20, 463, 256, 39);
        show (bankOpen, 1, 288, 463, 179, 39);
        show (bankSave, 1, 473, 463, 195, 39);
        show (panic, 1, 677, 463, 143, 39);
        bankOpen.setLabel (tr ("Load bank", "Bank laden"));
        bankSave.setLabel (tr ("Save bank as", "Bank sichern"));
        add.show (tr ("+ VST3 instrument", "+ VST3-Instrument"), true);
        add.onBuildMenu = [this] (PopupMenu& m)
        {
            bundles = app.masterRack->library.bundles();
            std::map<String, PopupMenu> sections;
            for (int i = 0; i < bundles.size(); ++i)
            {
                auto title = File (bundles[i]).getFileNameWithoutExtension();
                sections[title.substring (0, 1).toUpperCase()].addItem (i + 1, title);
            }
            m.addSectionHeader (tr ("Installed bundles", "Installierte VST3-Pakete"));
            for (const auto& pair : sections) m.addSubMenu (pair.first, pair.second);
            if (bundles.isEmpty()) m.addItem (1, "No VST3", false);
        };
        add.onChoose = [this] (int n)
        {
            if (! isPositiveAndBelow (n - 1, bundles.size())) return;
            auto plugins = app.masterRack->library.inspect (bundles[n - 1]);
            auto list = std::make_shared<std::vector<PluginDescription>>();
            for (auto* p : plugins) if (p->isInstrument) list->push_back (*p);
            if (list->empty()) return report (Result::fail (tr ("No instrument in this bundle.", "Dieses Paket enthält kein Instrument.")));
            if (list->size() == 1) return report (mix.add (list->front()));
            PopupMenu menu;
            for (int i = 0; i < (int) list->size(); ++i) menu.addItem (i + 1, (*list)[i].name);
            menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&add), [self = SafePointer<LivePanel> (this), list] (int id)
            {
                if (self && id > 0) self->report (self->mix.add ((*list)[id - 1]));
            });
        };
        panic.onClick = [this] { mix.panic(); };
        bankOpen.onClick = [this] { choose (false, false); };
        bankSave.onClick = [this] { choose (true, false); };
    }
    void choose (bool saving, bool picture)
    {
        auto folder = LiveStudio::directory().getSiblingFile ("Instrument-Banks");
        if (saving && folder.createDirectory().failed()) return report (Result::fail ("Cannot create folder."));
        auto path = picture ? File::getSpecialLocation (File::userPicturesDirectory)
                            : (saving ? folder.getChildFile ("Instruments.fltracks") : folder);
        chooser = std::make_unique<FileChooser> (picture ? tr ("Choose a picture", "Bild auswählen")
                                                        : tr ("Instrument bank", "Instrumentenbank"), path,
                                                picture ? "*.png;*.jpg;*.jpeg" : "*.fltracks");
        chooser->launchAsync (saving ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                                     : FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
            [self = SafePointer<LivePanel> (this), saving, picture] (const FileChooser& fc)
            {
                auto f = fc.getResult();
                if (! self || f == File()) return;
                if (picture)
                {
                    if (self->output.running() || self->studio.syphon.running()) return;
                    self->studio.profile.video.picture = f.getFullPathName();
                    self->sync();
                    if (! self->artwork.isValid()) self->report (Result::fail ("Cannot open picture."));
                    return;
                }
                if (saving && ! f.hasFileExtension ("fltracks"))
                {
                    f = f.withFileExtension ("fltracks");
                    if (f.exists()) return self->report (Result::fail ("Choose a different filename."));
                }
                self->report (saving ? self->studio.saveTracks (f) : self->studio.loadTracks (f), f.getFileName());
            });
    }
    static String palette (int colour)
    {
        switch (colour)
        {
            case 1: return tr ("Tube", "Röhre");
            case 2: return tr ("Dusk", "Dämmerung");
            case 3: return tr ("Aurora", "Polarlicht");
            case 4: return tr ("Silver", "Silber");
            default: return tr ("Follow Ambient colour", "Farbe aus Ambient");
        }
    }

    // A small local preview only while the Broadcast tab is visible.
    // The encoder owns its full-resolution simulation for the entire take.
    void updatePreview()
    {
        if (page != 2 || ! studio.profile.video.particles) { preview.reset(); return; }
        if (! preview) preview = std::make_unique<particle::Field>();
        if (! preview->ready()) return;
        int w = 0, h = 0;
        if (preview->take (pixels, w, h))
        {
            if (artwork.getWidth() != w || artwork.getHeight() != h)
                artwork = Image (Image::ARGB, w, h, false, SoftwareImageType());
            Image::BitmapData bits (artwork, Image::BitmapData::writeOnly);
            for (int y = 0; y < h; ++y)
                std::memcpy (bits.getLinePointer (y), pixels.data() + (size_t) y * w * 4, (size_t) w * 4);
        }
        auto f = output.particleFrame (studio.profile.video.particleColour);
        f.width = 640;
        f.height = 360;
        f.dt = 1.f / 12;
        preview->submit (f);
    }

    static String qualityLabel (int height, int kbps)
    {
        const auto* q = encoder::qualityFor (height);
        const auto prefix = height == 2160 ? "4K  " : height == 1440 ? "2K  " : "";
        auto rate = String (kbps / 1000., kbps % 1000 ? 1 : 0);
        if (ui::language() != ui::Language::english) rate = rate.replaceCharacter ('.', ',');
        return String (prefix) + String (height) + "p30  /  " + rate + tr (" Mbps", " Mbit/s")
             + (q && kbps == q->recommended ? tr ("  ·  recommended", "  ·  empfohlen") : String());
    }

    void configureOutput()
    {
        quality.setComponentID ("videoQuality");
        bitrate.setComponentID ("videoBitrate");
        show (quality, 2, 433, 121, 366, 37);
        range (bitrate, 2, 507, 178, 292, 3000, 50000, 100, " kbps");
        show (art, 2, 20, 339, 156, 38);
        show (animate, 2, 181, 339, 108, 38);
        show (particles, 2, 294, 339, 104, 38);
        particles.setLabel (tr ("Particles", "Partikel"));
        particles.setTooltip (tr ("Stream the sound-reactive Ambient veil", "Den klangreaktiven Schleier aus Ambient senden"));
        particles.onClick = [this]
        {
            if (output.running() || studio.syphon.running()) return;
            auto& v = studio.profile.video;
            v.particles = ! v.particles;
            info.clear();
            sync();
        };
        show (key, 2, 536, 343, 284, 30);
        show (syphon, 2, 20, 422, 183, 41);
        syphon.setTooltip (tr ("Local video source: Filterlabor Live", "Lokale Videoquelle „Filterlabor Live“"));
        syphon.onClick = [this]
        {
            armedUntil = 0;
            if (studio.syphon.running()) { studio.syphon.stop(); info.clear(); }
            else report (studio.syphon.start (studio.profile.video), "Syphon   /   Filterlabor Live");
            refresh();
        };
        show (record, 2, 420, 422, 190, 41);
        show (publish, 2, 616, 422, 204, 41);
        key.setPasswordCharacter (0x2022);
        key.setInputRestrictions (192);
        key.setTextToShowWhenEmpty (tr ("Only for YouTube", "Nur für YouTube"), ui::legend.withAlpha (.66f));
        key.onTextChange = [this] { armedUntil = 0; };
        art.onBuildMenu = [this] (PopupMenu& menu)
        {
            if (studio.profile.video.particles)
            {
                for (int i = 0; i < particle::numColours; ++i)
                    menu.addItem (i + 1, palette (i), true, i == studio.profile.video.particleColour);
                return;
            }
            menu.addItem (1, tr ("Choose PNG or JPEG", "PNG oder JPEG wählen"));
            menu.addSeparator();
            for (int i = 0; i < AmbientData::namedResourceListSize; ++i)
                menu.addItem (i + 2, String (AmbientData::originalFilenames[i]).upToLastOccurrenceOf (".", false, false));
        };
        art.onChoose = [this] (int n)
        {
            if (output.running() || studio.syphon.running()) return;
            if (studio.profile.video.particles)
            {
                if (isPositiveAndBelow (n - 1, particle::numColours))
                {
                    studio.profile.video.particleColour = n - 1;
                    sync();
                }
                return;
            }
            if (n == 1) return choose (false, true);
            studio.profile.video.art = n - 2;
            studio.profile.video.picture.clear();
            sync();
        };
        animate.onClick = [this] { auto& a = studio.profile.video.animate; a = ! a; sync(); };
        quality.onBuildMenu = [this] (PopupMenu& m)
        {
            const auto& v = studio.profile.video;
            for (const auto& q : encoder::qualities)
                m.addItem (q.height, qualityLabel (q.height, q.recommended), true,
                           v.height == q.height && v.kbps == q.recommended);
            m.addItem (1, qualityLabel (720, 4000), true, v.height == 720 && v.kbps == 4000);
        };
        quality.onChoose = [this] (int n)
        {
            const auto* q = encoder::qualityFor (n == 1 ? 720 : n);
            if (! q || output.running() || studio.syphon.running()) return;
            studio.profile.video.height = q->height;
            studio.profile.video.kbps = n == 1 ? 4000 : q->recommended;
            sync();
        };
        bitrate.onValueChange = [this] { studio.profile.video.kbps = (int) bitrate.getValue(); refreshVideoLabel(); };
        record.setLabel (tr ("Record MP4", "MP4 aufnehmen"));
        record.onClick = [this]
        {
            armedUntil = 0;
            const auto directory = File::getSpecialLocation (File::userMoviesDirectory).getChildFile ("Filterlabor");
            auto file = directory.getNonexistentChildFile ("Filterlabor " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".mp4");
            report (output.start (studio.profile.video, app.getSampleRate(), {}, file), directory.getFullPathName());
        };
        publish.onClick = [this]
        {
            if (output.running()) return;
            if (key.getText().trim().isEmpty()) return report (Result::fail (tr ("Enter your stream key.", "Bitte Stream-Key eingeben.")));
            if (Time::getMillisecondCounterHiRes() >= armedUntil)
            {
                armedUntil = Time::getMillisecondCounterHiRes() + 10000;
                return report (Result::ok(), tr ("Confirm to send audio and video to YouTube. Auto-start may publish immediately.",
                                                "Bestätigen sendet Bild und Ton an YouTube. Bei Autostart kann der Stream sofort öffentlich sein."));
            }
            armedUntil = 0;
            auto result = output.start (studio.profile.video, app.getSampleRate(), key.getText().trim(), {});
            if (result.wasOk()) key.clear();
            report (result);
        };
    }
    void refreshVideoLabel()
    {
        auto& v = studio.profile.video;
        quality.show (qualityLabel (v.height, v.kbps), true);
    }
    void sync()
    {
        auto& v = studio.profile.video;
        const auto d = studio.profile.direction;
        auto put = [] (Slider& s, double value) { s.setValue (value, dontSendNotification); };
        put (depth, d.depth);
        put (interval, d.interval);
        put (dwell, d.dwell);
        put (fade, d.fade);
        if (const auto* q = encoder::qualityFor (v.height))
            bitrate.setRange (q->minimum, q->maximum, 100);
        put (bitrate, v.kbps);
        refreshVideoLabel();
        artwork = v.particles ? Image() : Broadcast::image (v);
        art.setSize (v.particles ? 269 : 156, 38);
        art.show (v.particles ? palette (v.particleColour) : v.picture.isNotEmpty() ? File (v.picture).getFileName()
                  : String (AmbientData::originalFilenames[v.art]).upToLastOccurrenceOf (".", false, false), true);
        particles.setLit (v.particles);
        animate.setLabel (v.animate ? "Animation" : tr ("Still", "Standbild"));
        animate.setLit (v.animate);
        revision = studio.revision;
        armedUntil = 0;
        refresh();
    }
    void refresh()
    {
        animate.setVisible (page == 2 && ! studio.profile.video.particles);
        updatePreview();
        tabs[3].setLit (page == 3 || mix.sequencer.playing());
        start.setLabel (director.running() ? tr ("Apply", "Übernehmen") : "Start");
        start.setLit (director.running());
        if (page == 1)
        {
            int occupied = 0;
            for (int i = 0; i < InstrumentMixer::capacity; ++i)
            {
                auto& row = rows[i];
                auto* t = mix.at (i);
                for (auto* c : std::initializer_list<Component*> { &row.note, &row.level, &row.channel, &row.mute, &row.solo, &row.pan, &row.hall, &row.effects, &row.remove, &row.editor })
                    c->setVisible (t != nullptr);
                if (! t) continue;
                ++occupied;
                if (mixRevision != mix.revision || ! row.level.isMouseButtonDown())
                    row.level.setValue (t->level.load(), dontSendNotification);
                if (mixRevision != mix.revision || ! row.pan.isMouseButtonDown())
                    row.pan.setValue (100. * t->pan.load(), dontSendNotification);
                if (mixRevision != mix.revision || ! row.hall.isMouseButtonDown())
                    row.hall.setValue (100. * t->hall.load(), dontSendNotification);
                row.solo.setLit (t->solo);
                row.effects.setLabel ("FX   " + String (t->effects.size()));
                row.effects.setLit (t->effects.size() && ! t->effects.bypassAll);
                row.channel.setSelectedId (t->channel, dontSendNotification);
                row.note.setLit (t->heldNote >= 0);
                row.mute.setLit (t->muted);
                row.meter = jmax (row.meter * .86f, t->peak.exchange (0.f));
            }
            mixRevision = mix.revision;
            add.setEnabled (occupied < InstrumentMixer::capacity);
        }
        stopStream.setVisible (output.running());
        stopStream.setLabel (String (output.sendingToYouTube() ? "Stop YouTube" : "Stop MP4") + "   " + String (output.seconds()) + " s");
        const bool local = studio.syphon.running();
        const bool video = local || output.running();
        for (auto* c : controls[2])
        {
            const bool encoderControl = c == &key || c == &record || c == &publish || c == &bitrate;
            if (c == &syphon) c->setEnabled (SyphonPort::supported());
            else c->setEnabled (encoderControl ? ! output.running() : ! video);
        }
        syphon.setLit (local);
        syphon.setLabel (local ? "Stop Syphon" : "Syphon Out");
        profiles.setEnabled (! video);
        bool armed = Time::getMillisecondCounterHiRes() < armedUntil;
        publish.setLit (armed);
        publish.setLabel (armed ? tr ("Go live now", "Jetzt live senden") : "YouTube");
        repaint();
    }
    void timerCallback() override
    {
        if (getParentComponent() ? ! isShowing() : ! isVisible()) { preview.reset(); return; }
        if (revision != studio.revision) sync();
        else refresh();
    }
};

class LiveWindow final : public DocumentWindow
{
public:
    explicit LiveWindow (FilterlaborProcessor& app) : DocumentWindow ("Filterlabor  /  Live Studio", ui::ground, closeButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (makeLivePanel (app).release(), true);
        centreWithSize (getWidth(), getHeight());
    }
    void closeButtonPressed() override { setVisible (false); }
};
}

std::unique_ptr<Component> makeLivePanel (FilterlaborProcessor& owner, int page)
{
    auto panel = std::make_unique<LivePanel> (owner);
    panel->select (page);
    return panel;
}
std::unique_ptr<DocumentWindow> makeLiveWindow (FilterlaborProcessor& owner) { return std::make_unique<LiveWindow> (owner); }

void LiveStudio::showWindow()
{
    if (! window) window = makeLiveWindow (owner);
    window->setVisible (true);
    window->toFront (true);
}
