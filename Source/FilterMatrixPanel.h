#pragma once
#include "LayerEditor.h"

// All controls here edit the same parameters as the main graph and the DAW.
class FilterMatrixPanel final : public juce::Component
{
public:
    explicit FilterMatrixPanel (FilterlaborProcessor& processor)
        : proc (processor), left (proc, 0), right (proc, 2)
    {
        setWantsKeyboardFocus (true);
        addAndMakeVisible (close);
        close.onClick = [this] { setVisible (false); };
        close.setBounds (898, 68, 97, 40);
        addAndMakeVisible (left);
        addAndMakeVisible (right);
        left.setBounds (108, 458, 295, 286);
        right.setBounds (697, 458, 295, 286);
        for (int row = 0; row < fmodel::numModels; ++row)
            for (int col = 0; col < 14; ++col)
            {
                const auto c = cell (row, col);
                if (! fmodel::has (c.model, c.type, c.slope)) continue;
                auto label = juce::String (fmodel::displayResponse (c));
                if (! fmodel::phaseRow (c.model)) label = label.fromFirstOccurrenceOf (" ", false, false);
                auto* b = buttons.add (new TextKnob (label));
                b->setBounds (boundsFor (row, col));
                b->setTooltip (juce::String (fmodel::modelName (c.model)) + "  " + fmodel::displayResponse (c));
                b->onClick = [this, c]
                {
                    layerui::set (*proc.apvts.getParameter ("filterModel"), (float) c.model);
                    layerui::set (*proc.apvts.getParameter ("filterType"), (float) c.type);
                    layerui::set (*proc.apvts.getParameter ("slope"), (float) c.slope);
                    refresh();
                };
                addAndMakeVisible (b);
            }
    }

    void refresh()
    {
        const auto c = proc.currentFilter();
        int i = 0;
        for (int row = 0; row < fmodel::numModels; ++row)
            for (int col = 0; col < 14; ++col)
            {
                const auto t = cell (row, col);
                if (fmodel::has (t.model, t.type, t.slope))
                    buttons[i++]->setLit (t.model == c.model && t.type == c.type && t.slope == c.slope);
            }
        left.refresh();
        right.refresh();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key != juce::KeyPress::escapeKey) return false;
        setVisible (false);
        return true;
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! card.contains (e.getPosition())) setVisible (false);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace juce;
        g.fillAll (Colours::black.withAlpha (.54f));
        g.setColour (ui::panel);
        g.fillRoundedRectangle (card.toFloat(), 18);
        g.setFont (ui::font (21, true));
        g.setColour (ui::text);
        g.drawText (layerui::local ("Filtermatrix", "Filter matrix"), 111, 67, 405, 42, Justification::centredLeft);
        const auto c = proc.currentFilter();
        g.setColour (ui::orangeText);
        g.setFont (ui::font (17, true));
        g.drawText (String (fmodel::modelName (c.model)) + ui::U ("  ·  ") + fmodel::displayResponse (c),
                    466, 68, 412, 40, Justification::centredRight);
        g.setColour (ui::muted);
        g.setFont (ui::mono (13));
        g.drawText (layerui::local ("dB / Oktave", "dB / octave"), 112, 110, 148, 29, Justification::centredLeft);
        for (int col = 0; col < 14; col += 4)
        {
            static const char* const types[] { "LP", "BP", "HP", "NOTCH" };
            const auto group = boundsFor (0, col).getUnion (boundsFor (0, jmin (col + 3, 13)));
            g.drawText (types[col / 4], group.getX(), 110, group.getWidth(), 29, Justification::centred);
        }
        g.setFont (ui::font (16, true));
        for (int row = 0; row < fmodel::numModels; ++row)
        {
            const int model = cell (row, 0).model;
            g.setColour (model == c.model ? ui::orangeText : ui::text);
            g.drawText (fmodel::modelName (model), 112, boundsFor (row, 0).getY(), 148, 34, Justification::centredLeft);
            if (fmodel::phaseRow (model))
            {
                g.setColour (ui::muted);
                const auto label = model == fmodel::allpass ? layerui::local ("Stufen · Phasenverschiebung", "Stages · phase shift")
                                                             : layerui::local ("Stufen · 2, 3, 4 oder 6 Kerben", "Stages · 2, 3, 4 or 6 notches");
                g.drawText (label, 484, boundsFor (row, 0).getY(), 500, 34, Justification::centredLeft);
                continue;
            }
            for (int col = 0; col < 14; ++col)
            {
                const auto t = cell (row, col);
                if (fmodel::has (t.model, t.type, t.slope)) continue;
                g.setColour (ui::muted.withAlpha (.4f));
                g.fillEllipse (Rectangle<float> (4, 4).withCentre (boundsFor (row, col).toFloat().getCentre()));
            }
        }
        g.setColour (ui::muted.withAlpha (.3f));
        g.drawHorizontalLine (444, 111.f, 989.f);
        for (int i = 0; i < 4; ++i)
        {
            const auto& pad = i < 2 ? left : right;
            const int a = i % 2, y = 462 + 64 * i + (i >= 2 ? 16 : 0);
            g.setFont (ui::mono (13));
            g.setColour (ui::muted);
            g.drawText (String (i < 2 ? "1" : "2") + (a ? "Y" : "X"), 431, y, 35, 29, Justification::centredLeft);
            g.setFont (ui::font (16, true));
            g.setColour (ui::text);
            g.drawText (pad.axisName (a), 472, y, 196, 29, Justification::centredLeft);
            g.setFont (ui::mono (19));
            g.drawText (pad.axisValue (a), 472, y + 28, 196, 25, Justification::centredLeft);
        }
    }

private:
    static fmodel::Cell cell (int row, int col)
    {
        static constexpr int models[] { fmodel::linear, fmodel::ladder, fmodel::otaCascade, fmodel::stateVariable,
                                          fmodel::diodeLadder, fmodel::lowPassGate, fmodel::allpass, fmodel::phaser };
        static_assert (std::size (models) == fmodel::numModels);
        return { models[row], fmodel::phaseRow (models[row]) && col < 4 ? fmodel::poles : col / 4, col < 12 ? col % 4 : col == 12 ? 1 : 3 };
    }
    static juce::Rectangle<int> boundsFor (int row, int col)
    {
        return { 266 + 50 * col + 10 * (col / 4), 141 + 36 * row + (row >= 6 ? 4 : 0), 50, 34 };
    }

    FilterlaborProcessor& proc;
    LayerPad left, right;
    TextKnob close { ui::U ("Zurück") };
    juce::OwnedArray<TextKnob> buttons;
    const juce::Rectangle<int> card { 82, 49, 936, 714 };
};
