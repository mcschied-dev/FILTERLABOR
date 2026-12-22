#pragma once
#include "PluginEditor.h"

namespace layerui
{
inline juce::String local (const char* de, const char* en)
{
    return ui::U (ui::language() == ui::Language::english ? en : de);
}
inline juce::String label (int source, int j)
{
    if (j < 8) return local (models[source].labels[j], models[source].host[j]);
    if (j == tune) return local ("Stimmung", "Tune");
    if (j == pan) return "Pan";
    return hostName (source, j);
}
inline juce::String display (int s, int j, float v)
{
    auto number = [] (float x, int decimals)
    {
        if (decimals == 0) return juce::String (juce::roundToInt (x));
        return juce::String (x, decimals).replaceCharacter ('.', ui::language() == ui::Language::english ? '.' : ',');
    };
    if (j == tune) return number (std::abs (v) < .005f ? 0 : v, 2) + " st";
    if (j == pan) return std::abs (v) < .005f ? "C" : number (std::abs (v) * 100, 0) + (v > 0 ? " R" : " L");
    if (s == space)
    {
        if (j == 0) return number (24 * v, 1) + " ct";
        if (j == 1) return number (180 * v, 0) + ui::U ("°");
        if (j == 2) return number (3 * v, 2) + " oct";
        if (j == 3) return number (drone::pairRate (v), 3) + " Hz";
        if (j == 4) return ui::format (drone::pairCutoff (v), "Hz");
        if (j == 6) return number (6 * v, 1) + " ct";
    }
    if (s == drone::granular)
    {
        if (j == 1) return number (drone::grainMs (v), 0) + " ms";
        if (j == 3) return number (drone::grainsPerSecond (v), 1) + "/s";
        if (j == 4) return number (4 * v - 2, 2) + "x";
        if (j == 5) return number (12 * v, 2) + " st";
    }
    if (s == drone::fm)
    {
        if (j == 0 || j == 5 || j == 6) return number (.5f + 4.5f * v, 2) + "x";
        if (j == 7) return number (.25f + 15.75f * v * v, 2) + " s";
    }
    if (s < drone::granular && j == 7) return number (.04f + 5 * v * v, 2) + " Hz";
    if (s == drone::swarm && j == 4) return number (1 + 6 * v, 1);
    if (s == drone::wavetable && j == 6) return number (1 + 3 * v, 1);
    if (s == drone::resonator && j == 6) return number (1 + 5 * v, 1);
    if (s == drone::pulsar && j == 0) return number (1 + 5 * v, 2) + "x";
    return ui::format (v, "%");
}

inline int currentSource (FilterlaborProcessor& proc, int layer)
{
    const auto n = juce::String (layer + 1);
    const int mode = (int) proc.apvts.getRawParameterValue ("genMode" + n)->load();
    return mode ? drone::granular + mode - 1 : (int) proc.apvts.getRawParameterValue ("droneSrc" + n)->load();
}
inline void set (juce::RangedAudioParameter& p, float v)
{
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.convertTo0to1 (v));
    p.endChangeGesture();
}

// Factory variations affect timbre only. Preserve the layer's tuning, pan, level, material and pad assignments.
struct Variation { float knobs[8]; int selection = 0; };
inline Variation variation (int source, int preset)
{
    if (source == space)
    {
        static constexpr Variation stereo[] {
            { {.12f,.4f,.33f,.08f,.69f,.12f,.13f,.84f} },
            { {.36f,.81f,.46f,.16f,.74f,.26f,.28f,1} },
            { {.08f,1,.6f,.46f,.6f,.79f,.09f,.95f} }
        };
        return stereo[preset];
    }
    if (source < drone::granular)
    {
        static constexpr Variation old[] {
            { {.19f,.6f,.12f,.4f,.25f,.2f,0,.2f}, 3 },
            { {.62f,.22f,.58f,1,.62f,.65f,.2f,.19f}, 1 },
            { {.87f,.1f,.88f,1,.88f,.95f,.6f,.45f}, 2 }
        };
        auto result = old[preset];
        if (source == drone::swarm) result.knobs[4] = preset == 1 ? 1 : preset == 0 ? 1.f / 3 : .7f;
        return result;
    }
    static constexpr Variation variations[6][3] {
        { { {.27f,.2f,.75f,.36f,.55f,.08f,.3f,.36f} }, { {.5f,.82f,.42f,.77f,.53f,.01f,0,.5f} }, { {.74f,.64f,.18f,.61f,.32f,.11f,1,.74f} } },
        { { {.29f,.64f,.17f,.37f,.09f,.52f,.37f,.86f}, 18 }, { {.58f,.8f,.3f,.82f,.28f,.47f,.73f,1}, 42 }, { {.78f,.89f,.52f,.46f,.58f,.72f,.98f,.8f}, 61 } },
        { { {.42f,.42f,.15f,.23f,.08f,.3f,.6f,.58f}, 0 }, { {1.f/3,.34f,.26f,.3f,.13f,.56f,.76f,.38f}, 2 }, { {.11f,.43f,.57f,.69f,.24f,.24f,.15f,.88f}, 1 } },
        { { {.19f,.31f,.15f,.74f,.63f,.45f,.34f,.8f} }, { {.51f,.54f,.28f,.5f,.47f,.15f,.8f,.45f} }, { {.94f,.86f,.36f,.3f,.22f,.03f,1,.65f} } },
        { { {.28f,.67f,.14f,.71f,.2f,.09f,.12f,.06f} }, { {.8f,.16f,.21f,.4f,.9f,.22f,.12f,.3f} }, { {.4f,.36f,.5f,.5f,.58f,.65f,.78f,.49f} } },
        { { {.15f,.84f,.14f,.87f,.05f,0,.14f,.62f} }, { {.56f,.6f,.23f,.71f,.72f,1,.35f,.48f} }, { {.76f,.88f,.43f,.91f,.38f,.46f,.83f,.73f} } }
    };
    return variations[source - drone::granular][preset];
}
}

class LayerPad final : public juce::Component, public ui::TranslatedTooltip
{
public:
    // A global pad shares gesture handling with layer pads, but has its own assignment bank.
    static constexpr int globalFilter = -1;
    LayerPad (FilterlaborProcessor& p, int offset) : LayerPad (p, -1, globalFilter, offset) {}
    LayerPad (FilterlaborProcessor& p, int i, int s, int offset)
        : proc (p), layer (i), source (s), base (offset), accent (base ? ui::orange : ui::mint)
    {
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
        setTooltip (ui::U ("Ziehen bewegt beide Achsen. Doppelklick setzt beide zurück."));
        for (int a = 0; a < 2; ++a)
        {
            auto& menu = axes[a];
            addAndMakeVisible (menu);
            menu.localiseLabel = false;
            menu.onBuildMenu = [this, a] (juce::PopupMenu& m)
            {
                for (int j = 0; j < targetCount(); ++j)
                {
                    if (j == layerui::choice) continue;
                    if (j == layerui::tune || j == layerui::opStart) m.addSeparator();
                    m.addItem (j + 1, targetLabel (j), j != index[1 - a], j == index[a]);
                }
            };
            menu.onChoose = [this, a] (int item)
            {
                proc.apvts.state.setProperty (key (a), item - 1, nullptr);
                refresh();
            };
        }
        refresh();
    }
    ~LayerPad() override { release(); }
    void change (int s) { release(); source = s; refresh(); }

    void refresh()
    {
        if (dragging) return;
        for (int a = 0; a < 2; ++a)
        {
            int j = (int) proc.apvts.state.getProperty (key (a), base + a);
            if (j < 0 || j == layerui::choice || j >= targetCount()) j = base + a;
            if (a == 1 && j == index[0]) j = (j + 1) % 8;
            index[a] = j;
            params[a] = proc.apvts.getParameter (source == globalFilter ? juce::String (globalIds[j]) : layerui::id (layer, source, j));
            axes[a].show (juce::String (a == 0 ? "X    " : "Y    ") + targetLabel (j), true);
        }
        repaint();
    }

    juce::Rectangle<float> area() const
    {
        return getLocalBounds().toFloat().withTrimmedBottom (63).reduced (11);
    }
    void resized() override
    {
        auto row = getLocalBounds().removeFromBottom (60);
        axes[0].setBounds (row.removeFromTop (30));
        axes[1].setBounds (row);
    }
    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        const auto field = area();
        const auto centre = Point<float> (field.getX() + params[0]->getValue() * field.getWidth(),
                                          field.getBottom() - params[1]->getValue() * field.getHeight());
        g.setColour (ui::screen);
        g.fillRoundedRectangle (field.expanded (10), 10);
        g.setColour (ui::grid);
        for (int i = 0; i <= 8; ++i)
        {
            g.drawVerticalLine (roundToInt (field.getX() + field.getWidth() * i / 8), field.getY(), field.getBottom());
            if (i % 2 == 0) g.drawHorizontalLine (roundToInt (field.getY() + field.getHeight() * i / 8), field.getX(), field.getRight());
        }
        g.setColour (accent.withAlpha (.66f));
        g.drawLine (field.getX(), centre.y, field.getRight(), centre.y);
        g.drawLine (centre.x, field.getY(), centre.x, field.getBottom());
        g.setFont (ui::mono (11));
        g.drawText (base ? "XY 2" : "XY 1", field.reduced (3), Justification::topLeft);
        g.setColour (accent.withAlpha (.24f));
        g.fillEllipse (Rectangle<float> (19, 19).withCentre (centre));
        g.setColour (accent);
        g.fillEllipse (Rectangle<float> (9, 9).withCentre (centre));
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! area().expanded (10).contains (e.position) || e.getNumberOfClicks() > 1 || dragging) return;
        dragging = true;
        for (auto* p : params) p->beginChangeGesture();
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const auto r = area();
        params[0]->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (e.position.x - r.getX()) / r.getWidth()));
        params[1]->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (r.getBottom() - e.position.y) / r.getHeight()));
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override { release(); }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        release();
        for (auto* p : params) layerui::set (*p, p->convertFrom0to1 (p->getDefaultValue()));
        repaint();
    }

    juce::String axisName (int a) const { return targetLabel (index[a]); }
    juce::String axisValue (int a) const
    {
        if (source != globalFilter) return params[a]->getCurrentValueAsText();
        static constexpr const char* units[] { "Hz", "%", "dB", "%", "oct", "%", "%", "x" };
        return ui::format (params[a]->convertFrom0to1 (params[a]->getValue()), units[index[a]]);
    }

private:
    static constexpr const char* globalIds[] {
        "cutoff", "resonance", "drive", "saturation", "droneFilterMove", "droneWidth", "droneMove", "droneTempo"
    };
    int targetCount() const { return source == globalFilter ? (int) std::size (globalIds) : layerui::count (source); }
    juce::String targetLabel (int j) const
    {
        if (source != globalFilter) return layerui::label (source, j);
        static constexpr const char* de[] { "Cutoff", "Resonanz", "Drive", "Sättigung", "Filterbewegung", "Breite", "Bewegung", "Tempo" };
        static constexpr const char* en[] { "Cutoff", "Resonance", "Drive", "Saturation", "Filter motion", "Width", "Motion", "Speed" };
        return layerui::local (de[j], en[j]);
    }
    juce::Identifier key (int axis) const
    {
        const auto prefix = source == globalFilter ? juce::String ("genFilter") : layerui::id (layer, source, 0);
        return juce::Identifier (prefix + "Axis" + juce::String (base + axis));
    }
    void release()
    {
        if (dragging) for (auto* p : params) p->endChangeGesture();
        dragging = false;
    }
    FilterlaborProcessor& proc;
    int layer, source, base;
    juce::Colour accent;
    int index[2] {};
    juce::RangedAudioParameter* params[2] {};
    ActionDrop axes[2];
    bool dragging = false;
};

#include "LayerDisplay.h"

class LayerEditor final : public juce::Component, public juce::FileDragAndDropTarget
{
public:
    LayerEditor (FilterlaborProcessor& processor, int i)
        : proc (processor), layer (i), source (layerui::currentSource (proc, i)),
          slot (LayerMaterials::slot ((size_t) i, source)),
          first (proc, i, source, 0), second (proc, i, source, 2),
          pages ({ "FM", "OP 1", "OP 2", "OP 3", "OP 4" })
    {
        for (auto* b : { &close, &reset }) addAndMakeVisible (b);
        addAndMakeVisible (first);
        addAndMakeVisible (second);
        addAndMakeVisible (presets);
        addAndMakeVisible (stereo);
        addChildComponent (enable);
        stereo.onClick = [this]
        {
            spatial = ! spatial;
            first.change (pageSource());
            second.change (pageSource());
            variation = -1;
            resized();
            refresh();
            repaint();
        };
        enable.onClick = [this]
        {
            layerui::set (pairParam(), paired() ? 0 : 1);
            refresh();
        };
        for (int j = 0; j < 8; ++j)
        {
            auto& bar = stereoBars[j];
            bar = std::make_unique<ParamBar> (stereoParam (j), layerui::label (layerui::space, j), "%");
            bar->useDial();
            bar->textFor = [j] (float value) { return layerui::display (layerui::space, j, value); };
            addChildComponent (*bar);
        }
        first.setComponentID ("layerXY1");
        second.setComponentID ("layerXY2");
        freeze.setComponentID ("layerFreeze");
        close.onClick = [this] { setVisible (false); };
        reset.onClick = [this] { apply (-1); };
        presets.onBuildMenu = [this] (juce::PopupMenu& m)
        {
            for (int j = 0; j < 3; ++j) m.addItem (j + 1, layerui::models[pageSource()].presets[j]);
        };
        presets.onChoose = [this] (int item) { apply (item - 1); };
        pages.onChange = [this] (int) { resized(); repaint(); };
        if (source == drone::fm) addAndMakeVisible (pages);
        if (hasChoice())
        {
            addAndMakeVisible (selector);
            selector.localiseLabel = false;
            selector.onBuildMenu = [this] (juce::PopupMenu& m)
            {
                const auto list = layerui::choices (source);
                if (source == drone::wavetable)
                {
                    for (int family = 0; family < 8; ++family)
                    {
                        juce::PopupMenu sub;
                        for (int j = family * 8; j < family * 8 + 8; ++j)
                            sub.addItem (j + 1, list[j], true, j == choice());
                        m.addSubMenu (list[family * 8].dropLastCharacters (3), sub);
                    }
                    m.addSeparator();
                    m.addItem (65, "Import", info.state == LayerMaterials::State::file, choice() == 64);
                }
                else if (source == drone::granular)
                {
                    int j = 0;
                    for (; j < drone::atlas::first; ++j) m.addItem (j + 1, list[j], true, j == choice());
                    m.addSeparator();
                    for (auto family : drone::atlas::families)
                    {
                        juce::PopupMenu sub;
                        for (int i = 0; i < 8; ++i, ++j)
                            sub.addItem (j + 1, list[j] + "   " + juce::String (drone::atlas::sounds[j-drone::atlas::first].seconds)
                                         + " s", true, j == choice());
                        m.addSubMenu (family, sub);
                    }
                }
                else for (int j = 0; j < list.size(); ++j) m.addItem (j + 1, ui::translate (list[j]), true, j == choice());
            };
            selector.onChoose = [this] (int item) { select (item - 1); };
        }
        if (source == drone::wavetable)
        {
            addAndMakeVisible (prev);
            addAndMakeVisible (next);
            prev.onClick = [this] { select ((choice() + 63) % 64); };
            next.onClick = [this] { select ((choice() + 1) % 64); };
        }
        if (usesSample())
        {
            addAndMakeVisible (load);
            addAndMakeVisible (clear);
            if (source != drone::wavetable)
            {
                addAndMakeVisible (freeze);
                addAndMakeVisible (duration);
                duration.onBuildMenu = [this] (juce::PopupMenu& m)
                {
                    for (int seconds : { 1, 2, 5, 10 }) m.addItem (seconds, juce::String (seconds) + " s", true, seconds == length());
                };
                duration.onChoose = [this] (int seconds)
                {
                    proc.apvts.state.setProperty (lengthKey(), seconds, nullptr);
                    refresh();
                };
            }
            freeze.onClick = [this]
            {
                empty = ! proc.freezeLayer ((size_t) layer, length(), source == drone::spectralFreeze);
                refresh();
            };
            freeze.setTooltip (ui::U ("Übernimmt bis zu zehn Sekunden vom Stereoausgang in diese Schicht. Erneut klicken für einen neuen Ausschnitt."));
            clear.onClick = [this] { choose ({}); };
            clear.setTooltip (ui::U ("Verwendet wieder den eingebauten Klang dieser Schicht."));
            load.onClick = [this]
            {
                chooser = std::make_unique<juce::FileChooser> (ui::translate ("Aufnahme auswählen"), juce::File(),
                    source == drone::wavetable ? "*.wav;*.aif;*.aiff" : "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [safe = juce::Component::SafePointer<LayerEditor> (this)] (const juce::FileChooser& f)
                    {
                        if (safe && f.getResult().existsAsFile()) safe->choose (f.getResult());
                    });
            };
        }
        for (int j = 0; j < layerui::count (source); ++j)
        {
            if (j == layerui::choice) continue;
            auto& bar = bars[j];
            bar = std::make_unique<ParamBar> (param (j), layerui::label (source, j), "%", 84);
            if (j != layerui::tune && j != layerui::pan) bar->useDial();
            bar->textFor = [s = source, j] (float value) { return layerui::display (s, j, value); };
            addAndMakeVisible (*bar);
        }
        refresh();
    }
    ~LayerEditor() override { releaseGraph(); }
    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (usesSample() && ! spatial && graph.contains (e.position) ? juce::MouseCursor::LeftRightResizeCursor
                                                                                 : juce::MouseCursor::NormalCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (spatial || ! usesSample() || ! graph.contains (e.position) || scrubbing) return;
        scrubbing = true;
        param (0).beginChangeGesture();
        mouseDrag (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (scrubbing) param (0).setValueNotifyingHost (juce::jlimit (0.f, 1.f, (e.position.x - graph.getX() - 16) / (graph.getWidth() - 32)));
    }
    void mouseUp (const juce::MouseEvent&) override { releaseGraph(); }
    void releaseGraph()
    {
        if (scrubbing) param (0).endChangeGesture();
        scrubbing = false;
    }
    bool sourceChanged() const { return source != layerui::currentSource (proc, layer); }
    bool isInterestedInFileDrag (const juce::StringArray& files) override
    {
        return ! spatial && usesSample() && files.size() == 1 && juce::File (files[0]).hasFileExtension (
                source == drone::wavetable ? "wav;aif;aiff" : "wav;aif;aiff;flac;ogg;mp3");
    }
    void filesDropped (const juce::StringArray& files, int, int) override
    {
        if (isInterestedInFileDrag (files)) choose (juce::File (files[0]));
    }

    void refresh()
    {
        first.refresh();
        second.refresh();
        stereo.setLit (paired() && ! spatial);
        stereo.setLabel (spatial ? layerui::local ("Synthese", "Synth") : "Stereo");
        enable.setLabel (paired() ? layerui::local ("Paar an", "Pair on") : layerui::local ("Paar aus", "Pair off"));
        enable.setLit (paired());
        if (usesSample())
        {
            info = proc.materials.info (slot);
            freeze.setLit (info.state == LayerMaterials::State::frozen);
            duration.show (juce::String (length()) + " s", true);
            clear.setEnabled (info.state != LayerMaterials::State::internal);
        }
        if (hasChoice())
        {
            const int j = choice();
            const auto title = source == drone::wavetable ? layerui::tableName (j) : ui::translate (layerui::choices (source)[j]);
            const bool external = source == drone::granular && (info.state == LayerMaterials::State::file || info.state == LayerMaterials::State::frozen);
            selector.setEnabled (! external);
            selector.show (external ? juce::String ("Audio") : title, true);
        }
        if (source == drone::fm)
        {
            const bool two = choice() == 0;
            for (int j : { 5, 6 }) bars[j]->setAlpha (two ? .42f : 1.f);
            for (int j = layerui::opStart + 2 * layerui::opSize; j < layerui::maxControls; ++j)
                bars[j]->setAlpha (two ? .42f : 1.f);
        }
        if (variation >= 0)
        {
            const auto v = layerui::variation (pageSource(), variation);
            if ((! spatial && hasChoice() && v.selection != choice()) || (spatial && ! paired())) variation = -1;
            for (int j = 0; j < 8; ++j)
                if (std::abs ((spatial ? stereoParam (j) : param (j)).getValue() - v.knobs[j]) > .0001f) variation = -1;
        }
        presets.show (variation < 0 ? layerui::local ("Klangvorlagen", "Sound presets") :
                       juce::String (layerui::models[pageSource()].presets[variation]), variation >= 0);
        repaint (graph.toNearestInt().expanded (1));
        repaint (statusArea);
    }

    void resized() override
    {
        auto body = getLocalBounds().reduced (18, 12);
        auto top = body.removeFromTop (38);
        close.setBounds (top.removeFromRight (90));
        top.removeFromRight (12);
        reset.setBounds (top.removeFromRight (72));
        top.removeFromRight (6);
        presets.setBounds (top.removeFromRight (182));
        stereo.setBounds (top.removeFromRight (90));
        title = top;
        enable.setVisible (spatial);
        pages.setVisible (! spatial && source == drone::fm);
        selector.setVisible (! spatial && hasChoice());
        for (auto* b : { &prev, &next }) b->setVisible (! spatial && source == drone::wavetable);
        for (auto* b : { &load, &clear }) b->setVisible (! spatial && usesSample());
        freeze.setVisible (! spatial && usesSample() && source != drone::wavetable);
        duration.setVisible (freeze.isVisible());
        body.removeFromTop (9);
        graph = body.removeFromTop (174).toFloat();
        body.removeFromTop (7);
        auto row = body.removeFromTop (37);
        if (source == drone::wavetable)
        {
            prev.setBounds (row.removeFromLeft (37));
            selector.setBounds (row.removeFromLeft (172));
            next.setBounds (row.removeFromLeft (37));
            row.removeFromLeft (10);
        }
        else if (hasChoice())
        {
            selector.setBounds (row.removeFromLeft (source == drone::granular ? 140 : 211));
            row.removeFromLeft (16);
            if (source == drone::fm) pages.setBounds (row);
        }
        if (usesSample())
        {
            if (source != drone::wavetable)
            {
                freeze.setBounds (row.removeFromLeft (124));
                duration.setBounds (row.removeFromLeft (78));
                row.removeFromLeft (10);
            }
            load.setBounds (row.removeFromLeft (88));
            clear.setBounds (row.removeFromLeft (79));
            row.removeFromLeft (12);
        }
        if (spatial)
        {
            row = getLocalBounds().reduced (18, 0).withY (240).withHeight (37);
            enable.setBounds (row.removeFromLeft (122));
            row.removeFromLeft (14);
        }
        statusArea = row;
        body.removeFromTop (17);
        auto pads = body.removeFromRight (224);
        first.setBounds (pads.removeFromTop ((pads.getHeight() - 13) / 2));
        second.setBounds (pads.withTrimmedTop (13));
        body.removeFromRight (19);
        bars[layerui::pan]->setBounds (body.removeFromBottom (37));
        bars[layerui::tune]->setBounds (body.removeFromBottom (37));
        body.removeFromBottom (14);
        const int page = spatial ? 0 : pages.current();
        for (int j = 0; j < layerui::count (source); ++j)
        {
            if (j == layerui::tune || j == layerui::pan || ! bars[j]) continue;
            const int pos = page == 0 ? j : j - layerui::opStart - (page - 1) * layerui::opSize;
            const bool show = pos >= 0 && pos < (page ? 5 : 8);
            bars[j]->setVisible (! spatial && show);
            if (j < 8) stereoBars[j]->setVisible (spatial);
            if (! show) continue;
            const int cols = page ? 3 : 4;
            const int w = body.getWidth() / cols, h = body.getHeight() / 2;
            (spatial ? stereoBars[j] : bars[j])->setBounds (body.getX() + (pos % cols) * w + (page && pos >= 3 ? w / 2 : 0),
                                body.getY() + (pos / cols) * h + 4, w, h - 10);
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (ui::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 15);
        auto head = title;
        g.setColour (ui::tealText);
        g.setFont (ui::mono (14));
        g.drawText ("0" + juce::String (layer + 1) + "  " + ui::translate (layerui::layers[layer]).toUpperCase(),
                    head.removeFromLeft (97), juce::Justification::centredLeft);
        g.setColour (ui::text);
        g.setFont (ui::font (20, true));
        g.drawText (spatial ? "Stereo" : layerui::local (layerui::names[source], layerui::english[source]), head, juce::Justification::centredLeft);
        g.setFont (ui::font (13));
        g.setColour (ui::muted);
        g.drawText (status(), statusArea, juce::Justification::centredLeft);
        g.setColour (ui::line);
        g.drawHorizontalLine (286, 18, (float) getWidth() - 18);
        g.drawHorizontalLine (bars[layerui::tune]->getY() - 6, 18, (float) bars[layerui::tune]->getRight());
        int selected = hasChoice() ? choice() : 0;
        if (source <= drone::swarm && selected == 0)
            selected = 1 + (int) proc.apvts.getRawParameterValue ("droneWave")->load();
        layerui::Display display { g, graph, pageSource(), selected, pages.current(), info.preview.get(), proc.drone.layerMeters[layer] };
        for (int j = 0; j < layerui::count (source); ++j)
            if (bars[j]) display.values[j] = bars[j]->currentValue();
        if (spatial)
        {
            display.phase = proc.drone.stereoPhase[layer].load (std::memory_order_relaxed);
            for (int j = 0; j < 8; ++j) display.values[j] = stereoBars[j]->currentValue();
        }
        display.paint();
    }

private:
    juce::RangedAudioParameter& param (int j) const
    {
        return *proc.apvts.getParameter (layerui::id (layer, source, j));
    }
    int pageSource() const { return spatial ? layerui::space : source; }
    juce::RangedAudioParameter& pairParam() const { return *proc.apvts.getParameter ("genPair" + juce::String (layer + 1)); }
    juce::RangedAudioParameter& stereoParam (int j) const { return *proc.apvts.getParameter (layerui::id (layer, layerui::space, j)); }
    bool paired() const { return pairParam().getValue() > .5f; }
    bool hasChoice() const { return layerui::count (source) > layerui::choice; }
    int choice() const { auto& p = param (layerui::choice); return juce::roundToInt (p.convertFrom0to1 (p.getValue())); }
    void select (int item) { layerui::set (param (layerui::choice), (float) item); refresh(); }
    juce::Identifier lengthKey() const { return juce::Identifier (layerui::id (layer, source, 0) + "Seconds"); }
    int length() const { return juce::jlimit (1, 10, (int) proc.apvts.state.getProperty (lengthKey(), 10)); }
    bool usesSample() const { return source == drone::granular || source == drone::spectralFreeze || source == drone::wavetable; }
    void choose (const juce::File& file)
    {
        empty = false;
        proc.materials.load (slot, file);
        if (source == drone::wavetable) select (file == juce::File() ? 0 : 64);
        refresh();
    }
    void apply (int item)
    {
        variation = item;
        const auto v = layerui::variation (pageSource(), std::max (0, item));
        if (spatial)
        {
            for (int j = 0; j < 8; ++j)
                layerui::set (stereoParam (j), item < 0 ? layerui::initial (layerui::space, j) : v.knobs[j]);
            layerui::set (pairParam(), item < 0 ? 0 : 1);
            refresh();
            return;
        }
        for (int j = 0; j < layerui::count (source); ++j)
        {
            if (item >= 0 && (j == layerui::tune || j == layerui::pan)) continue;
            float target = layerui::initial (source, j);
            if (item >= 0)
            {
                if (j < 8) target = v.knobs[j];
                if (j == layerui::choice) target = (float) v.selection;
                if (j >= layerui::opStart)
                {
                    const int op = (j - layerui::opStart) / layerui::opSize;
                    const float shape[] = { op ? .78f : 1.f, item == 2 ? .72f : .012f, .8f, op ? .19f : .61f, .69f };
                    target = shape[(j - layerui::opStart) % layerui::opSize];
                }
            }
            layerui::set (param (j), target);
        }
        refresh();
    }
    juce::String status() const
    {
        using layerui::local;
        using State = LayerMaterials::State;
        if (spatial)
            return paired() ? local ("Links und rechts · eigene Stimme, Filter und Pegel", "Left and right · separate voices, filters and levels")
                            : local ("Paar einschalten oder eine Klangvorlage wählen", "Enable the pair or select a sound preset");
        if (source == drone::fm) return {};
        if (source == drone::resonator) return local ("Resonanzmoden", "Resonant modes");
        if (source == drone::pulsar) return local ("Pulsform", "Pulse shape");
        if (source <= drone::swarm) return local ("Wellenform", "Waveform");
        if (! usesSample()) return local ("Teiltonverteilung", "Partial distribution");
        if (empty) return ui::translate ("Kein Ton im Puffer · Drone starten");
        if (info.state == State::loading) return ui::translate ("Analyse läuft");
        if (source == drone::wavetable)
        {
            if (choice() != 64) return local ("64 Tabellen · WAV hier ablegen", "64 tables · drop WAV here");
            if (info.state == State::failed || ! info.preview) return local ("Importfehler · Harmonic 01", "Import failed · Harmonic 01");
            return juce::String ((int) info.preview->data.cycles.size()) + ui::U (" ×  ") + info.name;
        }
        if (info.state == State::failed) return ui::translate ("Dateifehler · interner Klang");
        if (source == drone::granular && info.state == State::internal)
        {
            const int index = choice() - drone::atlas::first;
            if (juce::isPositiveAndBelow (index, drone::atlas::count))
                return juce::String (drone::atlas::families[index / 8]) + ui::U (" · ")
                    + juce::String (drone::atlas::sounds[index].seconds) + " s";
            return local ("Datei hier ablegen", "Drop audio here");
        }
        if (info.state == State::internal) return ui::translate ("Interner Klang · Datei hier ablegen");
        return (info.state == State::frozen ? "Live Freeze" : info.name) + ui::U (" · ") + ui::format ((float) info.seconds, "s");
    }

    FilterlaborProcessor& proc;
    const int layer, source;
    const size_t slot;
    LayerMaterials::Info info { LayerMaterials::State::internal, {}, 0 };
    bool empty = false, spatial = false, scrubbing = false;
    TextKnob stereo { "Stereo" }, enable { "Stereo" };
    std::array<std::unique_ptr<ParamBar>, 8> stereoBars;
    int variation = -1;
    LayerPad first, second;
    TabPills pages;
    std::array<std::unique_ptr<ParamBar>, layerui::maxControls> bars;
    TextKnob close { ui::U ("Zurück") }, reset { "Reset" }, load { ui::U ("Datei …") }, freeze { "Live Freeze" },
             clear { "Intern" }, prev { ui::U ("‹") }, next { ui::U ("›") };
    ActionDrop presets { ui::cyan }, selector { ui::cyan }, duration;
    juce::Rectangle<int> title, statusArea;
    juce::Rectangle<float> graph;
    std::unique_ptr<juce::FileChooser> chooser;
};
