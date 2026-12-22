#pragma once

// Native browser view. Search and decoding runs in FoundLibrary.
// Only the selected category will be searched. First "Load" writes to the library.
class SampleBrowser final : public juce::Component
{
public:
    void refreshLanguage()
    {
        query.setTextToShowWhenEmpty (ui::translate ("Suchbegriff oder Kategorie verwenden"), ui::muted);
    }

    /** The search field keeps colours of its own: set them again after a change of the theme. */
    void refreshTheme()
    {
        query.setColour (juce::TextEditor::backgroundColourId, ui::ground);
        query.setColour (juce::TextEditor::textColourId, ui::text);
        query.setColour (juce::TextEditor::outlineColourId, ui::line);
        query.setColour (juce::TextEditor::focusedOutlineColourId, ui::amber);
        query.setColour (juce::CaretComponent::caretColourId, ui::text);
        query.applyColourToAllText (ui::text);
        refreshLanguage();
        repaint();
    }

    explicit SampleBrowser (FilterlaborProcessor& processor) : proc (processor), library (proc.foundLibrary)
    {
        addAndMakeVisible (category);
        addAndMakeVisible (origin);
        addAndMakeVisible (query);
        addAndMakeVisible (search);
        addAndMakeVisible (back);
        addAndMakeVisible (forward);

        refreshTheme();
        query.setIndents (9, 8);
        query.setInputRestrictions (120);
        query.onReturnKey = [this] { runSearch(); };
        query.onEscapeKey = [this] { library.preview.stop(); query.giveAwayKeyboardFocus(); };
        search.onClick = [this] { if (library.busy()) library.cancelFetch(); else runSearch(); };
        category.onBuildMenu = [this] (juce::PopupMenu& m) {
            for (int i = 0; i < found::numCategories; ++i)
                m.addItem (i + 1, ui::U (found::categories[i].label), true, i == selectedCategory);
        };
        category.onChoose = [this] (int choice) {
            if (choice < 1 || choice > found::numCategories) return;
            selectedCategory = choice - 1;
            showCategory();
            refresh();
        };
        origin.onChange = [this] (int i) { online = i == 1; favouritesOnly = i == 2; refresh(); };
        back.onClick = [this] { if (page > 0) { --page; update(); } };
        forward.onClick = [this] { if ((page + 1) * pageSize < (int) hits.size()) { ++page; update(); } };
        for (int row = 0; row < pageSize; ++row)
        {
            auto* listen = buttons.add (new TextKnob (ui::U ("Vorhören")));
            auto* save = buttons.add (new TextKnob ("Laden"));
            addChildComponent (listen);
            addChildComponent (save);
            auto& action = actions[row];
            addChildComponent (action);
            action.show ("Spur", false);
            action.onBuildMenu = [this, row] (juce::PopupMenu& m) {
                const auto index = (size_t) (page * pageSize + row);
                if (index >= hits.size()) return;
                chosen = hits[index];
                for (int i = 0; i < 3; ++i)
                    m.addItem (i + 1, ui::translate ("Auf Spur ") + juce::String (i + 1) + ui::translate (" fixieren"), true, target == i);
                m.addItem (6, ui::translate ("Als Klangfläche"));
                juce::PopupMenu granular;
                const char* layers[] = { "Sub", "Grund", "Mitte", "Hoch", "Spitze" };
                for (int i = 0; i < 5; ++i) granular.addItem (7 + i, ui::translate (layers[i]));
                m.addSubMenu (ui::translate (ui::U ("Als Granularquelle")), granular);
                m.addSeparator();
                m.addItem (5, chosen.favourite ? ui::translate ("Aus Favoriten entfernen") : ui::translate ("Als Favorit markieren"));
                m.addSeparator();
                m.addItem (4, ui::translate ("Aus Bibliothek löschen …"));
            };
            action.onChoose = [this] (int id) {
                if (! chosen.file.existsAsFile()) return;
                chosen.info.file = chosen.file;
                if (id == 5)
                {
                    if (library.setFavourite (chosen.file, ! chosen.favourite) && favouritesOnly) refresh();
                }
                else if (id == 4) onTrash (chosen.file);
                else if (id == 6) { if (onSurface) onSurface (chosen.file); }
                else if (id >= 7 && id <= 11) { if (onGranular) onGranular (id - 7, chosen.file); }
                else { onAssign (id - 1, chosen.info); target = -1; repaint(); }
            };
            listen->onClick = [this, row] {
                const int index = page * pageSize + row;
                if (active == index)
                {
                    library.preview.stop();
                    if (library.busy()) library.cancelFetch();
                    active = -1;
                }
                else if (library.selectHit (index, false, license())) active = index;
                update();
            };
            save->onClick = [this, row] { library.selectHit (page * pageSize + row, true, license()); };
        }
        showCategory();
    }

    std::function<void (int, FoundLibrary::Info)> onAssign;
    std::function<void (juce::File)> onTrash;
    std::function<void (int, juce::File)> onGranular;
    std::function<void (juce::File)> onSurface;          // "Als Klangfläche": the file becomes the sound surface
    int folderIndex() const { return selectedCategory; }
    void replace (int slot, int folder)
    {
        target = slot;
        opened = true;
        selectedCategory = folder;
        query.clear();
        online = favouritesOnly = false;
        origin.select (0);
        showCategory();
        refresh();
    }
    void open()
    {
        if (! opened)
        {
            opened = true;
            const auto mask = proc.foundCategoryMask();
            for (int i = 0; i < found::numCategories; ++i)
                if (mask & (1u << i)) { selectedCategory = i; break; }
            showCategory();
            refresh();
        }
        tick();
    }

    void tick()
    {
        if (localSeen != library.localRevision.load())
        {
            localSeen = library.localRevision.load();
            if (! online) refresh();
        }
        const bool busy = library.busy();
        const int version = library.revision();
        if (version != seen && ! stale)
        {
            seen = version;
            hits = library.results();
            update();
        }
        if (active >= 0 && ! busy && ! library.preview.playing()) { active = -1; update(); }
        if (busy != waiting)
        {
            waiting = busy;
            search.setLabel (busy ? "Abbrechen" : "Suchen");
            search.setLit (! busy);
            update();
        }
        if (stale && ! busy) refresh();
    }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop (34);
        origin.setBounds (top.removeFromLeft (285));
        top.removeFromLeft (14);
        category.setBounds (top.removeFromLeft (205));
        auto input = getLocalBounds().withTrimmedTop (48).withHeight (36);
        search.setBounds (input.removeFromRight (110));
        query.setBounds (input.withTrimmedRight (10).reduced (0, 2));
        for (int i = 0; i < pageSize; ++i)
        {
            auto r = line (i).reduced (3, 10);
            buttons[i * 2 + 1]->setBounds (r.removeFromRight (88));
            actions[i].setBounds (buttons[i * 2 + 1]->getBounds().reduced (1, 4));
            buttons[i * 2]->setBounds (r.removeFromRight (100));
        }
        const auto bottom = getLocalBounds().removeFromBottom (36);
        forward.setBounds (bottom.withTrimmedLeft (getWidth() - 88));
        back.setBounds (bottom.withWidth (88));
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (ui::muted);
        g.setFont (ui::font (12.0f));
        g.drawText (target >= 0 ? ui::translate ("Spur ") + juce::String (target + 1) + ui::translate (" ersetzen") : online ? ui::translate ("Zielordner für Downloads") : ui::translate ("Lokaler Ordner"),
                    510, 0, getWidth() - 510, 34, juce::Justification::centredRight);
        if (hits.empty())
        {
            auto text = waiting ? ui::translate ("Suche läuft …") : online && ! searched ? ui::translate ("Suchbegriff eingeben oder direkt nach der gewählten Kategorie suchen.")
                      : favouritesOnly ? ui::translate ("Keine Favoriten gefunden. Unter Lokal → Spur kannst du Aufnahmen markieren.")
                      : ui::translate ("Keine Treffer. Prüfe die Kategorie und den Suchbegriff.");
            g.drawFittedText (text, getLocalBounds().reduced (40, 100), juce::Justification::centred, 2);
            return;
        }
        for (int i = 0; i < pageSize; ++i)
        {
            const int index = page * pageSize + i;
            if (index >= (int) hits.size()) break;
            auto r = line (i).reduced (0, 2);
            g.setColour (active == index ? ui::cyan.withAlpha (0.13f) : ui::ground);
            g.fillRoundedRectangle (r.toFloat(), 13.0f);
            const auto& hit = hits[(size_t) index];
            auto textArea = r.reduced (12, 4).withTrimmedRight (185);
            g.setColour (ui::text);
            g.setFont (ui::font (14.0f, true));
            g.drawText ((hit.favourite ? ui::U ("★  ") : juce::String()) + hit.info.name, textArea.removeFromTop (24), juce::Justification::centredLeft, true);
            auto info = hit.info.author.equalsIgnoreCase ("eigene Datei") ? ui::translate ("eigene Datei") : hit.info.author;
            if (online && hit.local) info = ui::U (found::categories[hit.info.category].label) + ui::U ("   ·   ") + info;
            if (hit.info.license.isNotEmpty()) info += ui::U ("   ·   ") + ui::translate (hit.info.license);
            if ((double) hit.meta["duration"] > 0.0) info += ui::U ("   ·   ") + juce::String (juce::roundToInt ((double) hit.meta["duration"])) + " s";
            g.setColour (ui::muted);
            g.setFont (ui::font (12.0f));
            g.drawText (info, textArea, juce::Justification::centredLeft, true);

        }
        g.drawText (juce::String (page * pageSize + 1) + ui::U (" – ") + juce::String (std::min ((int) hits.size(), (page + 1) * pageSize))
                    + ui::translate (" von ") + juce::String ((int) hits.size()), getLocalBounds().removeFromBottom (36), juce::Justification::centred);
    }

private:
    int license() const
    {
        return proc.apvts.getRawParameterValue ("foundLink")->load() > 0.5f ? 0
            : juce::jlimit (0, 2, (int) proc.apvts.state.getProperty ("foundLicense", 0));
    }
    void showCategory() { category.show (ui::U (found::categories[selectedCategory].label), true); }
    void refresh()
    {
        library.preview.stop();
        stale = true;
        hits.clear();
        active = -1;
        searched = false;
        page = 0;
        update();
        if (library.busy()) return;
        stale = false;
        seen = library.revision();
        if (! online) runSearch();
    }
    void runSearch()
    {
        if (! library.browse (selectedCategory, query.getText(), license(), online, favouritesOnly)) return;
        page = 0;
        active = -1;
        stale = false;
        searched = true;
        hits.clear();
        tick();
    }
    void update()
    {
        for (int i = 0; i < pageSize; ++i)
        {
            const int n = page * pageSize + i;
            const bool exists = n < (int) hits.size();
            buttons[i * 2]->setVisible (exists);
            buttons[i * 2]->setLabel (n == active ? "Stopp" : ui::U ("Vorhören"));
            buttons[i * 2]->setLit (n == active);
            actions[i].setVisible (exists && hits[(size_t) n].local);
            buttons[i * 2 + 1]->setVisible (exists && ! hits[(size_t) n].local);
        }
        back.setVisible (page > 0);
        forward.setVisible ((page + 1) * pageSize < (int) hits.size());
        repaint();
    }
    juce::Rectangle<int> line (int i) const
    {
        const int h = (getHeight() - 136) / pageSize;
        return { 0, 94 + i * h, getWidth(), h };
    }
    static constexpr int pageSize = 6;
    FilterlaborProcessor& proc;
    FoundLibrary& library;
    ActionDrop category;
    TabPills origin { { "Lokal", "Freesound", "Favoriten" } };
    juce::TextEditor query;
    TextKnob search { "Suchen" }, back { ui::U ("Zurück") }, forward { "Weiter" };
    juce::OwnedArray<TextKnob> buttons;
    ActionDrop actions[pageSize];
    FoundLibrary::Hit chosen;
    int target = -1, localSeen = 0;
    std::vector<FoundLibrary::Hit> hits;
    int selectedCategory = 0, page = 0, seen = -1, active = -1;
    bool opened = false, waiting = false, online = false, favouritesOnly = false, stale = false, searched = false;
};
