#pragma once
#include "LayerEditor.h"

// The list owns no patch state. Selecting a row never disturbs the sound being edited.
class PresetManager final : public juce::Component, private juce::ListBoxModel
{
public:
    explicit PresetManager (FilterlaborProcessor& processor) : proc (processor)
    {
        setWantsKeyboardFocus (true);
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
        for (auto* b : { &all, &own, &close, &edit, &rename, &remove, &copy })
            addAndMakeVisible (b);
        addAndMakeVisible (rows);
        rows.setModel (this);
        rows.setRowHeight (42);
        rows.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        all.setBounds (416, 162, 85, 40);
        own.setBounds (501, 162, 113, 40);
        close.setBounds (844, 99, 114, 40);
        rows.setBounds (143, 221, 467, 444);
        for (auto* box : { &search, &name })
        {
            addAndMakeVisible (box);
            box->setIndents (11, 8);
            box->setFont (ui::font (15));
            box->onEscapeKey = [this] { dismiss(); };
        }
        search.setBounds (144, 164, 258, 36);
        name.setBounds (651, 359, 302, 38);
        name.setInputRestrictions (48);
        rename.setBounds (647, 405, 151, 42);
        remove.setBounds (799, 405, 158, 42);
        edit.setBounds (647, 270, 310, 47);
        edit.setLit (true);
        copy.setBounds (647, 604, 310, 45);
        close.onClick = [this] { dismiss(); };
        all.onClick = [this] { onlyOwn = false; reload(); };
        own.onClick = [this] { onlyOwn = true; reload(); };
        search.onTextChange = [this] { reload(); };
        search.onReturnKey = edit.onClick = [this] { openSelection(); };
        name.onReturnKey = rename.onClick = [this] { if (confirming) sync(); else renameSelection(); };
        remove.onClick = [this]
        {
            if (const auto* e = selected(); e && ! e->id)
            {
                if (! confirming)
                {
                    confirming = true;
                    rename.setLabel (layerui::local ("Abbrechen", "Cancel"));
                    remove.setLabel (layerui::local ("Ja, löschen", "Delete now"));
                    name.setReadOnly (true);
                    name.setText (e->label, false);
                    message = layerui::local ("In den Papierkorb verschieben?", "Move this preset to the trash?");
                    repaint();
                }
                else if (proc.deleteUserDronePreset (e->label)) { reload(); changed(); }
                else error();
            }
        };
        copy.onClick = [this] { dismiss(); saveAs(); };
    }
    ~PresetManager() override { rows.setModel (nullptr); }

    std::function<void (int, juce::String)> load;
    std::function<void()> changed, saveAs;
    void open()
    {
        using namespace layerui;
        onlyOwn = false;
        search.setText ({}, false);
        for (auto* box : { &search, &name })
        {
            box->setColour (juce::TextEditor::backgroundColourId, ui::ground);
            box->setColour (juce::TextEditor::textColourId, ui::text);
            box->setColour (juce::TextEditor::outlineColourId, ui::muted.withAlpha (.35f));
            box->setColour (juce::TextEditor::focusedOutlineColourId, ui::cyan);
            box->setColour (juce::CaretComponent::caretColourId, ui::text);
        }
        search.setTextToShowWhenEmpty (local ("Name oder Bank suchen", "Search name or bank"), ui::muted);
        close.setLabel (local ("Schließen", "Close"));
        all.setLabel (local ("Alle", "All"));
        own.setLabel (local ("Eigene", "My presets"));
        edit.setLabel (local ("Im Studio bearbeiten", "Edit in Studio"));
        copy.setLabel (local ("Klang speichern unter …", "Save sound as …"));
        reload();
        setVisible (true);
        toFront (isShowing());
        if (isShowing()) rows.grabKeyboardFocus();
    }
private:
    struct Entry { int id; juce::String label, bank; };
    FilterlaborProcessor& proc;
    std::vector<Entry> entries;
    juce::ListBox rows;
    juce::TextEditor search, name;
    TextKnob all { "" }, own { "" }, close { "" }, edit { "" }, rename { "" }, remove { "" }, copy { "" };
    juce::String message;
    bool confirming = false, onlyOwn = false;

    void dismiss() { setVisible (false); changed(); }
    void error() { message = layerui::local ("Datei konnte nicht geändert werden.", "Could not change the file."); repaint(); }
    const Entry* selected() const
    {
        const int i = rows.getSelectedRow();
        return juce::isPositiveAndBelow (i, getNum()) ? &entries[(size_t) i] : nullptr;
    }
    int getNum() const { return (int) entries.size(); }
    int getNumRows() override { return getNum(); }
    bool current (const Entry& e) const
    {
        return e.id ? e.id == proc.dronePresetChoice() : e.label == proc.userDronePreset();
    }
    void reload (const juce::String& focus = {})
    {
        rows.deselectAllRows();
        entries.clear();
        int index = 0;
        const auto text = search.getText().trim();
        auto add = [&] (Entry e)
        {
            if (text.isNotEmpty() && ! e.label.containsIgnoreCase (text) && ! e.bank.containsIgnoreCase (text)) return;
            if (focus.isEmpty() ? current (e) : e.id == 0 && e.label == focus) index = getNum();
            entries.push_back (std::move (e));
        };
        if (! onlyOwn)
            for (const auto& bank : dronePresets::groups)
                for (int i = bank.first; i <= bank.last; ++i)
                    add ({ i, ui::translate (juce::String::fromUTF8 (dronePresets::all[i-1].name)), ui::translate (bank.name) });
        for (const auto& user : proc.userDronePresetNames())
            add ({ 0, user, layerui::local ("Eigene", "User") });
        all.setLit (! onlyOwn);
        own.setLit (onlyOwn);
        rows.updateContent();
        if (! entries.empty()) { rows.selectRow (index); rows.scrollToEnsureRowIsOnscreen (index); }
        sync();
    }
    void sync()
    {
        const auto* e = selected();
        const bool personal = e && ! e->id;
        message.clear();
        confirming = false;
        edit.setVisible (e != nullptr);
        name.setVisible (personal);
        name.setReadOnly (false);
        name.setText (personal ? e->label : juce::String(), false);
        rename.setVisible (personal);
        remove.setVisible (personal);
        rename.setLabel (layerui::local ("Umbenennen", "Rename"));
        remove.setLabel (layerui::local ("Löschen", "Delete"));
        repaint();
    }
    void renameSelection()
    {
        const auto* e = selected();
        if (! e || e->id) return;
        const auto next = name.getText().trim();
        if (next == e->label) return;
        if (next.isEmpty() || proc.legalDronePresetName (next) != next || proc.dronePresetNames().contains (next, true)
            || proc.userDronePresetNames().contains (next, true))
        {
            message = layerui::local ("Name ungültig oder schon vergeben.", "Invalid name or name already in use.");
            repaint();
            return;
        }
        if (! proc.renameUserDronePreset (e->label, next)) { error(); return; }
        search.setText ({}, false);
        reload (next);
        changed();
    }
    void openSelection()
    {
        if (const auto* e = selected())
        {
            if (current (*e)) dismiss();
            else load (e->id, e->id ? juce::String() : e->label);
        }
    }
    void selectedRowsChanged (int) override { sync(); }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { openSelection(); }
    void returnKeyPressed (int) override { openSelection(); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { dismiss(); return true; }
        return false;
    }
    void paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool active) override
    {
        if (! juce::isPositiveAndBelow (i, getNum())) return;
        const auto& e = entries[(size_t) i];
        if (active)
        {
            g.setColour (ui::cyan.withAlpha (.14f));
            g.fillRoundedRectangle (0, 1, (float) w, (float) h-2, 8);
        }
        if (current (e))
        {
            g.setColour (ui::orangeText);
            g.fillEllipse (11.f, h * .5f - 3.5f, 7.f, 7.f);
        }
        g.setFont (ui::font (15, true));
        g.setColour (ui::text);
        g.drawText (e.label, 30, 0, w - 178, h, juce::Justification::centredLeft);
        g.setColour (active ? ui::text : ui::muted);
        g.setFont (ui::font (13));
        g.drawText (e.bank, w - 142, 0, 126, h, juce::Justification::centredRight);
    }
    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        using layerui::local;
        g.fillAll (Colours::black.withAlpha (.56f));
        g.setColour (ui::panel);
        g.fillRoundedRectangle (113, 76, 874, 626, 20);
        g.setColour (ui::ground);
        g.fillRoundedRectangle (138, 216, 477, 454, 13);
        g.setColour (ui::muted.withAlpha (.28f));
        g.drawHorizontalLine (507, 650, 950);
        auto draw = [&] (String s, int y, float size, Colour c, bool bold = false, int x = 651, int w = 301)
        {
            g.setFont (ui::font (size, bold));
            g.setColour (c);
            g.drawText (s, x, y, w, 32, Justification::centredLeft);
        };
        draw (local ("Presets verwalten", "Preset manager"), 102, 24, ui::text, true, 146, 385);
        draw (String (getNum()) + " Presets", 103, 14, ui::muted, false, 650);
        if (const auto* e = selected())
        {
            draw (e->bank, 164, 15, ui::orangeText, true);
            draw (e->label, 203, 21, ui::text, true);
            if (e->id)
            {
                const auto& score = nocturne::bank[(size_t) (e->id - dronePresets::first)];
                draw (String (fmodel::modelName (score.patch.cell.model)) + ui::U ("   ·   ") + String (score.room.decay, 0)
                      + local (" s Hall", " s reverb"), 233, 14, ui::muted);
                draw (local ("Werkspreset", "Factory preset"), 348, 15, ui::text, true);
                g.setColour (ui::muted);
                g.setFont (ui::font (15));
                g.drawFittedText (local ("Bearbeite den Klang im Studio und speichere ihn als eigenes Preset.",
                                         "Edit the sound in Studio and save it as your own preset."),
                                  651, 392, 290, 76, Justification::topLeft, 3);
            }
            else draw (local ("Name", "Name"), 322, 14, ui::muted);
            draw (message, 456, 14, ui::orangeText, true);
        }
        else draw (onlyOwn && search.isEmpty() ? local ("Noch keine eigenen Presets", "No user presets yet")
                                               : local ("Keine Treffer", "No results"), 249, 16, ui::muted, true, 163, 402);
        draw (local ("Aktueller Klang", "Current sound"), 528, 14, ui::muted);
        draw (proc.userDronePreset().isEmpty() ? ui::translate (proc.dronePresetName()) : proc.userDronePreset(), 558, 17, ui::text, true);
    }
};
