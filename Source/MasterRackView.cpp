#include "MasterRackView.h"
#include "PluginEditor.h"
#include <map>

using namespace juce;

namespace
{
String label (const char* en, const char* de)
{
    return ui::U (ui::language() == ui::Language::english ? en : de);
}

class RackPanel final : public Component, private Timer
{
public:
    RackPanel (FilterlaborProcessor& owner, MasterRack& target)
        : app (owner), rack (target), track (&target != app.masterRack.get())
    {
        setSize (770, 582);
        for (auto* button : { &load, &save, &bypass, &chain, &resume, &monitor, &liveStudio })
            addAndMakeVisible (button);
        liveStudio.setBounds (186, 10, 121, 38);
        liveStudio.onClick = [this] { app.studio->showWindow(); };
        if (rack.live)
        {
            addAndMakeVisible (mcp);
            mcp.onClick = [this]
            {
                if (rack.live->active()) { rack.live->stop(); report (Result::ok()); }
                else report (rack.live->start());
            };
        }
        addAndMakeVisible (add);
        add.localiseLabel = false;
        add.onBuildMenu = [this] (PopupMenu& menu) { buildMenu (menu); };
        add.onChoose = [this] (int id) { pick (id); };
        load.onClick = [this] { chooseFile (false); };
        save.onClick = [this] { chooseFile (true); };
        bypass.onClick = [this] { rack.bypassAll = ! rack.bypassAll; sync(); };
        monitor.onClick = [this] { rack.monitorMuted = ! rack.monitorMuted; sync(); };
        chain.onClick = [this]
        {
            report (rack.addBroadcastChain(), label ("Plug-in defaults loaded. Check levels before listening.",
                                                    "Plug-in-Startwerte geladen. Vor dem Abhören Pegel prüfen."));
        };
        resume.onClick = [this]
        {
            report (rack.resumePrevious(), label ("Session restored", "Sitzung wiederhergestellt"));
        };
        trim.setRange (-24, 12, 0.1);
        trim.setDoubleClickReturnValue (true, 0);
        trim.setSliderStyle (Slider::LinearHorizontal);
        trim.setTextBoxStyle (Slider::TextBoxRight, false, 78, 24);
        trim.setTextValueSuffix (" dB");
        trim.onValueChange = [this] { rack.trimDb = (float) trim.getValue(); };
        addAndMakeVisible (trim);
        for (int i = 0; i < MasterRack::capacity; ++i)
        {
            auto& row = rows[i];
            for (auto* button : { &row.power, &row.open, &row.up, &row.down, &row.remove })
                addChildComponent (button);
            row.power.onClick = [this, i] { if (current (i)) rack.bypass (i, ! rack.bypassed (i)); sync(); };
            row.open.onClick = [this, i] { if (current (i)) report (rack.openEditor (i)); };
            row.up.onClick = [this, i] { if (current (i)) rack.move (i, i - 1); sync(); };
            row.down.onClick = [this, i] { if (current (i)) rack.move (i, i + 1); sync(); };
            row.remove.onClick = [this, i] { if (current (i)) rack.remove (i); status.clear(); sync(); };
        }
        sync();
        updateMeters();
        startTimerHz (24);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (ui::ground);
        auto box = [&] (Rectangle<int> r, Colour c)
        {
            g.setColour (c);
            g.fillRoundedRectangle (r.toFloat(), 13.f);
        };
        auto text = [&] (String s, Rectangle<int> area, float h, Colour c, bool bold = false, bool right = false)
        {
            g.setFont (ui::font (h, bold));
            g.setColour (c);
            g.drawText (s, area, right ? Justification::centredRight : Justification::centredLeft);
        };
        text (track ? label ("Track FX", "Spur-FX") : "Master Rack", { 22, 10, 172, 37 }, 24, ui::text, true);
        if (track)
            text (label ("Before track level, pan and reverb", "Vor Spurpegel, Panorama und Hall"),
                  { 260, 503, 480, 39 }, 14, ui::tealText, true, true);
        else if (! resume.isVisible())
            text ("Gain   " + String (app.globalGainDb(), 2) + " dB", { 590, 503, 148, 39 }, 14, ui::tealText, true, true);

        box ({ 18, 56, 346, 91 }, ui::panel);
        text (label ("Input trim", "Eingangspegel"), { 34, 64, 190, 27 }, 15, ui::text, true);
        text (label ("Latency  ", "Latenz  ") + String (rack.latencyMs(), 1) + " ms",
              { 194, 64, 153, 27 }, 13, ui::muted, false, true);

        box ({ 374, 56, 378, 91 }, ui::screen);
        text (label ("Output", "Ausgang"), { 391, 61, 190, 26 }, 14, ui::legend, true);
        text (guardTicks > 0 ? label ("Protection", "Schutz") : "dBFS", { 584, 61, 150, 26 }, 12,
              guardTicks > 0 ? ui::orange : ui::mint, true, true);
        for (int ch = 0; ch < 2; ++ch)
        {
            const int y = 88 + 24 * ch;
            text (ch ? "R" : "L", { 391, y, 18, 21 }, 12, ui::legend);
            const float db = Decibels::gainToDecibels (level[ch], -72.f);
            g.setColour (ui::grid);
            g.fillRoundedRectangle (412.f, y + 6.f, 259.f, 9.f, 4.f);
            g.setColour (db > -1.f ? ui::orange : ui::mint);
            g.fillRoundedRectangle (412.f, y + 6.f, 259 * jlimit (0.f, 1.f, (db + 60) / 60), 9.f, 4.f);
            text (db <= -72 ? ui::U ("−∞") : String (db, 1), { 679, y, 55, 21 }, 13, ui::legend, false, true);
        }
        box ({ 18, top, 734, step * MasterRack::capacity }, ui::panel);
        for (int i = 0; i < MasterRack::capacity; ++i)
        {
            const int y = top + i * step;
            if (i > 0)
            {
                g.setColour (ui::line);
                g.drawHorizontalLine (y, 32, 737);
            }
            if (dragTo == i) box ({ 22, y + 2, 725, step - 4 }, ui::cyan.withAlpha (.16f));
            const bool used = i < rack.size();
            text (String (i + 1).paddedLeft ('0', 2), { 36, y, 30, step }, 14, used ? ui::tealText : ui::muted, true);
            if (! used)
            {
                text (i == rack.size() ? label ("Add a stereo effect below", "Unten einen Stereoeffekt wählen") : ui::U ("—"),
                      { 80, y, 390, step }, 13, ui::muted);
                continue;
            }
            const bool muted = rack.bypassed (i) || rack.bypassAll || rack.fault (i);
            text (rack.name (i), { 135, y, 262, step }, 16, muted ? ui::muted : ui::text, true);
            text (rack.fault (i) ? label ("Fault", "Fehler") : String (rack.latency (i)) + " smp",
                  { 399, y, 85, step }, 12, rack.fault (i) ? ui::orangeText : ui::muted, false, true);
        }
        const bool remote = rack.live && rack.live->active() && rack.live->lastAction.isNotEmpty();
        if (remote)
            text (rack.live->lastAction, { 530, 543, 215, 29 }, 12, ui::tealText, false, true);
        text (status.isNotEmpty() ? status : label ("Drag an effect name to reorder. Double-click to open.",
                                                       "Effektnamen ziehen zum Sortieren. Doppelklick zum Öffnen."),
              { 23, 543, remote ? 504 : 725, 29 }, 13, error ? ui::orangeText : ui::muted);
    }

    void mouseDown (const MouseEvent& e) override
    {
        int i = hit (e);
        if (! current (i)) return;
        if (e.getNumberOfClicks() == 2) report (rack.openEditor (i));
        else dragFrom = i;
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (! current (dragFrom) || ! e.mouseWasDraggedSinceMouseDown()) return;
        dragTo = jlimit (0, rack.size() - 1, (e.y - top) / step);
        repaint();
    }
    void mouseUp (const MouseEvent&) override
    {
        if (current (dragFrom) && dragTo >= 0) rack.move (dragFrom, dragTo);
        dragFrom = dragTo = -1;
        sync();
    }
    void mouseMove (const MouseEvent& e) override
    {
        setMouseCursor (hit (e) >= 0 ? MouseCursor::DraggingHandCursor : MouseCursor::NormalCursor);
    }

private:
    struct Row
    {
        TextKnob power { "" }, open { "" }, up { ui::U ("↑") }, down { ui::U ("↓") }, remove { "" };
    };
    static constexpr int top = 159, step = 42;
    FilterlaborProcessor& app;
    MasterRack& rack;
    const bool track;
    Row rows[MasterRack::capacity];
    TextKnob load { "" }, save { "" }, bypass { "Bypass" }, chain { "FabFilter + Youlean" }, resume { "" };
    TextKnob mcp { "MCP" }, monitor { "" }, liveStudio { "Live Studio" };
    unsigned revision = 0;
    ActionDrop add { ui::cyan };
    Slider trim;
    StringArray choices;
    String status;
    bool error = false;
    int dragFrom = -1, dragTo = -1, guardTicks = 0;
    float level[2] {};
    std::unique_ptr<FileChooser> chooser;
    ui::Language language = ui::language();
    bool dark = ui::darkTheme();

    int hit (const MouseEvent& e) const
    {
        const int row = (e.y - top) / step;
        return e.y >= top && row < rack.size() && e.x >= 130 && e.x < 495 ? row : -1;
    }

    bool current (int i) const { return revision == rack.revision && isPositiveAndBelow (i, rack.size()); }

    void sync()
    {
        if (revision != rack.revision) dragFrom = dragTo = -1;
        revision = rack.revision;
        if (rack.live)
        {
            mcp.setBounds (311, 10, 112, 38);
            mcp.setLit (rack.live->active());
            mcp.setLabel (rack.live->active() ? label ("MCP on", "MCP an") : label ("MCP off", "MCP aus"));
            mcp.setTooltip (label ("Local control for apps running as your macOS user. Click to toggle.",
                                   "Lokale Steuerung über dein macOS-Konto ein- oder ausschalten."));
        }
        language = ui::language();
        dark = ui::darkTheme();
        load.setLabel (label ("Load profile", "Profil laden"));
        save.setLabel (label ("Save as", "Speichern als"));
        save.setTooltip (track ? label ("Save this FX chain", "Diese FX-Kette speichern") : label ("Save the rack and global gain", "Rack und globalen Gain speichern"));
        load.setTooltip (track ? label ("Load an FX chain", "FX-Kette laden") : label ("Recall the rack and saved global gain", "Rack und gespeicherten globalen Gain laden"));
        resume.setLabel (label ("Resume session", "Letzte Sitzung"));
        load.setBounds (439, 10, 108, 38);
        save.setBounds (547, 10, 112, 38);
        bypass.setBounds (661, 10, 92, 38);
        bypass.setLit (rack.bypassAll);
        trim.setColour (Slider::textBoxTextColourId, ui::text);
        trim.setColour (Slider::textBoxOutlineColourId, ui::line);
        trim.setColour (Slider::backgroundColourId, ui::line);
        trim.setColour (Slider::trackColourId, ui::cyan);
        trim.setColour (Slider::thumbColourId, ui::tealText);
        trim.setBounds (29, 94, 319, 37);
        trim.setValue (rack.trimDb, dontSendNotification);
        for (int i = 0; i < MasterRack::capacity; ++i)
        {
            auto& r = rows[i];
            const bool used = i < rack.size();
            for (auto* button : { &r.power, &r.open, &r.up, &r.down, &r.remove }) button->setVisible (used);
            if (! used) continue;
            r.power.setLabel (rack.bypassed (i) ? label ("Off", "Aus") : label ("On", "An"));
            r.power.setLit (! rack.bypassed (i) && ! rack.bypassAll && ! rack.fault (i));
            r.open.setLabel (label ("Open", "Öffnen"));
            r.remove.setLabel (label ("Remove", "Entfernen"));
            const int y = top + i * step + 2;
            r.power.setBounds (65, y, 56, 38);
            r.open.setBounds (501, y, 72, 38);
            r.up.setBounds (578, y, 35, 38);
            r.down.setBounds (614, y, 35, 38);
            r.up.setVisible (i > 0);
            r.down.setVisible (i + 1 < rack.size());
            r.remove.setBounds (651, y, 88, 38);
        }
        add.show (label ("+ Add VST3", "+ VST3 hinzufügen"), true);
        add.setBounds (18, 504, 215, 37);
        add.setVisible (rack.size() < MasterRack::capacity);
        chain.setBounds (241, 503, 173, 39);
        chain.setVisible (! track && rack.size() == 0);
        monitor.setVisible (! track);
        monitor.setBounds (421, 503, 163, 39);
        monitor.setLabel (rack.monitorMuted ? label ("Unmute monitor", "Ton einschalten")
                                            : label ("Mute monitor", "Ton ausschalten"));
        monitor.setLit (rack.monitorMuted);
        monitor.setTooltip (label ("Mute speakers only. Meters stay active.", "Nur Abhöre stummschalten. Pegelanzeigen bleiben aktiv."));
        resume.setBounds (591, 503, 162, 39);
        resume.setVisible (rack.previous != nullptr && rack.size() == 0);
        repaint();
    }

    void timerCallback() override
    {
        if (! isShowing()) return;
        auto& stream = app.studio->broadcast;
        liveStudio.setLit (stream.running() || app.studio->syphon.running() || app.studio->conductor.running());
        liveStudio.setLabel (stream.live() ? "YouTube" : stream.running() ? "REC" : app.studio->syphon.running() ? "Syphon" : "Live Studio");
        if (revision != rack.revision || ui::language() != language || ui::darkTheme() != dark
            || (rack.previous != nullptr && rack.size() == 0) != resume.isVisible()) sync();
        updateMeters();
        repaint();
    }

    void updateMeters()
    {
        for (int c = 0; c < 2; ++c) level[c] = jmax (level[c] * .92f, rack.peaks[c].exchange (0.f));
        if (rack.guard.exchange (false)) guardTicks = 36;
        else if (guardTicks > 0) --guardTicks;
    }

    void report (Result result, String ok = {})
    {
        error = result.failed();
        status = error ? result.getErrorMessage() : ok;
        sync();
    }

    void buildMenu (PopupMenu& menu)
    {
        choices = rack.library.bundles();
        std::map<String, PopupMenu> sections;
        std::sort (choices.begin(), choices.end(), [] (auto& a, auto& b)
        {
            return File (a).getFileName().compareNatural (File (b).getFileName()) < 0;
        });
        PopupMenu favourites;
        for (int i = 0; i < choices.size(); ++i)
        {
            auto name = File (choices[i]).getFileNameWithoutExtension();
            if (name.startsWithIgnoreCase ("FabFilter") || name.startsWithIgnoreCase ("Youlean"))
                favourites.addItem (i + 1, name);
            sections[name.substring (0, 1).toUpperCase()].addItem (i + 1, name);
        }
        if (favourites.getNumItems() > 0) menu.addSubMenu ("FabFilter / Youlean", favourites);
        menu.addSectionHeader (label ("Installed VST3 bundles", "Installierte VST3-Pakete"));
        for (const auto& pair : sections) menu.addSubMenu (pair.first, pair.second);
        if (choices.isEmpty()) menu.addItem (1, label ("No VST3 found", "Keine VST3 gefunden"), false);
    }

    void pick (int id)
    {
        if (! isPositiveAndBelow (id - 1, choices.size())) return;
        auto types = rack.library.inspect (choices[id - 1]);
        auto fx = std::make_shared<std::vector<PluginDescription>>();
        for (auto* type : types) if (! type->isInstrument) fx->push_back (*type);
        if (fx->empty())
        {
            report (Result::fail (types.isEmpty() ? label ("Could not open this VST3.", "VST3 konnte nicht geladen werden.")
                                                  : label ("Instruments need a separate track.", "Instrumente brauchen eine eigene Spur.")));
            return;
        }
        if (fx->size() == 1) { report (rack.add (fx->front())); return; }
        PopupMenu menu;
        for (int i = 0; i < (int) fx->size(); ++i) menu.addItem (i + 1, (*fx)[i].name);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (&add),
                            [self = SafePointer<RackPanel> (this), fx] (int n)
        {
            if (self && n > 0) self->report (self->rack.add ((*fx)[n - 1]));
        });
    }

    void chooseFile (bool saving)
    {
        auto folder = FilterlaborProcessor::userDronePresetFolder().getSiblingFile (track ? "Instrument-FX" : "Master-Profiles");
        if (saving && folder.createDirectory().failed())
        {
            report (Result::fail (label ("Cannot create profile folder", "Profilordner nicht verfügbar")));
            return;
        }
        chooser = std::make_unique<FileChooser> (saving ? label ("Save rack profile", "Rack-Profil speichern")
                                                       : label ("Load rack profile", "Rack-Profil laden"),
                                                saving ? folder.getChildFile (track ? "Track.flfx" : "Master.flrack") : folder, track ? "*.flfx" : "*.flrack");
        auto flags = saving ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                            : FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles;
        chooser->launchAsync (flags, [self = SafePointer<RackPanel> (this), saving] (const FileChooser& fc)
        {
            auto f = fc.getResult();
            if (! self || f == File()) return;
            const String ext = self->track ? "flfx" : "flrack";
            if (saving)
            {
                if (! f.hasFileExtension (ext))
                {
                    f = f.withFileExtension (ext);
                    if (f.exists())
                    {
                        self->report (Result::fail (label ("Select the existing profile to overwrite it.",
                                                           "Zum Überschreiben das vorhandene Profil wählen.")));
                        return;
                    }
                }
                auto profile = self->track ? self->rack.snapshot() : self->app.masterProfile();
                TemporaryFile temp (f);
                const bool ok = ! f.isSymbolicLink() && profile->writeTo (temp.getFile())
                                && (! self->track || temp.getFile().getSize() <= 32 * 1024 * 1024)
                                && temp.overwriteTargetFileWithTemporary();
                self->report (ok ? Result::ok() : Result::fail (label ("Save failed", "Speichern fehlgeschlagen")), f.getFileName());
            }
            else
            {
                auto xml = f.hasFileExtension (ext) && (! self->track || f.getSize() <= 32 * 1024 * 1024)
                         ? parseXML (f) : nullptr;
                self->report (xml ? (self->track ? self->rack.restore (*xml) : self->app.loadMasterProfile (*xml)) : Result::fail (label ("Invalid profile", "Ungültiges Profil")),
                              f.getFileName());
            }
        });
    }
};

class RackWindow final : public DocumentWindow
{
public:
    RackWindow (FilterlaborProcessor& owner, MasterRack& rack, const String& title)
        : DocumentWindow ("Filterlabor  /  " + title, ui::ground, closeButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new RackPanel (owner, rack), true);
        centreWithSize (getWidth(), getHeight());
    }
    void closeButtonPressed() override { setVisible (false); }
};
}

std::unique_ptr<Component> makeMasterPanel (FilterlaborProcessor& app) { return std::make_unique<RackPanel> (app, *app.masterRack); }
std::unique_ptr<DocumentWindow> makeMasterWindow (FilterlaborProcessor& app) { return std::make_unique<RackWindow> (app, *app.masterRack, "Master"); }
std::unique_ptr<DocumentWindow> makeTrackWindow (FilterlaborProcessor& app, MasterRack& rack, const String& title)
{
    return std::make_unique<RackWindow> (app, rack, title);
}
