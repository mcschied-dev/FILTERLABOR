#pragma once
#include "PluginEditor.h"

namespace layerui
{
// The UI owns its immutable preview. No paint callback dereferences the render thread's material.
struct Display
{
    using Area = juce::Rectangle<float>;
    juce::Graphics& g;
    Area r;
    int source, selection, op;
    const LayerMaterials::Preview* preview;
    const drone::LayerMeter& meter;
    std::array<float, maxControls> values {};
    float phase = 0;
    float at (int i) const { return values[i]; }

    template<class F>
    void plot (Area area, juce::Colour ink, float width, F fn)
    {
        juce::Path curve;
        for (int i = 0; i <= 640; ++i)
        {
            const float x = i / 640.0f;
            const auto pt = juce::Point<float> (area.getX() + x * area.getWidth(), area.getCentreY() - fn (x) * area.getHeight() * .46f);
            if (i == 0) curve.startNewSubPath (pt);
            else curve.lineTo (pt);
        }
        g.setColour (ink);
        g.strokePath (curve, juce::PathStrokeType (width, juce::PathStrokeType::curved));
    }
    void paint()
    {
        g.setColour (ui::screen);
        g.fillRoundedRectangle (r, 12);
        r = r.reduced (16, 11);
        g.setColour (ui::grid);
        for (int i = 0; i <= 20; ++i)
        {
            const float x = r.getX() + r.getWidth() * i / 20;
            g.drawLine (x, r.getY(), x, r.getBottom());
            if (i % 5 == 0)
            {
                const float y = r.getY() + r.getHeight() * i / 20;
                g.drawLine (r.getX(), y, r.getRight(), y);
            }
        }
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.toNearestInt().expanded (3));
        if (source == space)
        {
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto accent = ch ? ui::orange : ui::mint;
                const auto shape = [&] (float x) { return .8f * drone::waves::read (x + .5 * ch * at (1)); };
                plot (r, accent, 1.8f, shape);
                g.setColour (accent);
                g.setFont (ui::mono (14));
                g.drawText (ch ? "R" : "L", r, ch ? juce::Justification::topRight : juce::Justification::topLeft);
                g.fillEllipse (r.getX() + r.getWidth() * phase - 5, r.getCentreY() - shape (phase) * .46f * r.getHeight() - 5, 10, 10);
            }
            g.setColour (ui::legend.withAlpha (.48f));
            const float x = r.getX() + r.getWidth() * phase;
            g.drawLine (x, r.getY(), x, r.getBottom());
        }
        else if (source == drone::wavetable) wavetable();
        else if (source == drone::granular) grains();
        else if (source == drone::fm) routing();
        else if (source == drone::pulsar)
            plot (r, ui::mint, 1.8f, [&] (float x)
            {
                const double a = drone::waves::wrap (4 * x) / (.15 + .85 * at (1));
                const double carrier = a * (1 + 5 * at (0));
                const float s = drone::waves::read (carrier + .35 * at (7) * drone::waves::read (2 * carrier));
                return a >= 1 ? 0 : (s + at (4) * (s * s * s - s)) * drone::waves::read (.5 * a);
            });
        else if (source <= drone::swarm)
        {
            for (int pass = -1; pass <= 1; ++pass)
                plot (r, pass ? ui::mint.withAlpha (.3f) : ui::mint, pass ? 1 : 2, [&] (float x)
                {
                    const float t = (float) drone::waves::wrap (3 * x + pass * at (0) * .12);
                    return selection == 1 ? 2 * t - 1 : selection == 2 ? (t < .5f ? 1.f : -1.f)
                         : selection == 3 ? 1 - 4 * std::abs (t - .5f) : drone::waves::read (t);
                });
        }
        else partials();
    }
    void wavetable()
    {
        auto frame = [&] (float morph, bool active)
        {
            const auto area = r.withSize (r.getWidth() - 115, r.getHeight() * .50f)
                               .translated (115 * morph, r.getHeight() * .50f * (1 - morph));
            plot (area, active ? ui::orange : ui::mint.withAlpha (.23f + .3f * (1 - morph)), active ? 2.4f : 1.0f, [&] (float x)
            {
                const float body = drone::waves::read (x);
                const auto warped = drone::waves::warp (x, at (4), at (5));
                return body + at (1) * (drone::waves::lookup (selection, preview ? &preview->data : nullptr, warped, morph) - body);
            });
        };
        for (int i = 18; i >= 0; --i) frame (i / 18.f, false);
        frame (at (0), true);
    }
    void grains()
    {
        const float mid = r.getCentreY(), w = r.getWidth();
        const auto position = [&] (float v) { return r.getX() + w * std::clamp (v, 0.f, 1.f); };
        const float left = position (at (0) - .5f * at (2));
        g.setColour (ui::orange.withAlpha (.12f));
        g.fillRect (left, r.getY(), position (at (0) + .5f * at (2)) - left, r.getHeight());
        if (preview || (selection >= 1 && selection < drone::atlas::first + drone::atlas::count))
        {
            const auto& peaks = preview ? preview->peak
                : selection >= drone::atlas::first ? drone::atlas::library()[(size_t) (selection - drone::atlas::first)].peak
                : drone::grainReels()[(size_t) selection - 1].peak;
            float peak = .001f;
            for (auto v : peaks) peak = std::max (peak, v);
            g.setColour (ui::mint);
            for (int i = 0; i < 512; ++i)
            {
                const float h = std::max (.5f, .43f * r.getHeight() * peaks[i] / peak);
                g.fillRect (position (i / 512.f), mid - h, w / 512.f, 2 * h);
            }
        }
        else
            plot (r, ui::mint, 1.6f, [] (float x) { return .82f * drone::waves::scan (x * 12, x); });
        const int n = meter.source.load (std::memory_order_relaxed) == source ? meter.active.load (std::memory_order_relaxed) : 0;
        for (int i = 0; i < n; ++i)
        {
            const float x = position (meter.values[i].load (std::memory_order_relaxed));
            g.setColour (ui::legend.withAlpha (.55f));
            g.drawLine (x, r.getY(), x, r.getBottom());
            g.fillEllipse (x - 3, r.getBottom() - 7, 6, 6);
        }
        g.setColour (ui::orange);
        const float x = position (at (0));
        g.drawLine (x, r.getY(), x, r.getBottom(), 2.5f);
        g.fillRect (x - 5, r.getY(), 10.f, 5.f);
    }
    void routing()
    {
        using namespace juce;
        const int current = std::max (0, op - 1);
        const int j = opStart + current * opSize;
        auto left = r.removeFromLeft (322);
        // Coordinates in a four-column, three-row diagram. Each pair is modulator -> carrier.
        const int nodes[][4] = { { 7, 4, -1, -1 }, { 10, 7, 4, 1 }, { 7, 4, 9, 6 }, { 7, 0, 3, 6 } };
        const int dest[][4] = { {-1,0,-1,-1}, {-1,0,1,2}, {-1,0,-1,2}, {-1,0,0,0} };
        auto centre = [&] (int i)
        {
            const int k = nodes[selection][i];
            return Point<float> (left.getX() + 42.f + 77.f * (k / 3), left.getCentreY() + 44.f * (k % 3 - 1));
        };
        for (int i = 0; i < 4; ++i)
            if (dest[selection][i] >= 0)
            {
                const auto end = centre (dest[selection][i]);
                const auto start = centre (i);
                auto line = Line<float> (start, end);
                g.setColour (ui::mint);
                g.drawArrow (line.withShortenedEnd (30), 1.5f, 7, 7);
            }
        for (int i = 0; i < 4; ++i)
        {
            if (nodes[selection][i] < 0) continue;
            const auto box = Area (58, 31).withCentre (centre (i));
            g.setColour (i == current ? ui::orange : ui::mint);
            g.fillRoundedRectangle (box, 6);
            g.setColour (ui::screen);
            g.setFont (ui::font (14, true));
            g.drawText ("OP " + String (i + 1), box, Justification::centred);
        }
        r = r.reduced (12, 4);
        g.setColour (ui::orange);
        g.setFont (ui::mono (12));
        const bool inactive = selection == 0 && current >= 2;
        g.drawText ("OP " + String (current + 1) + (inactive ? ui::U ("   /   2 → 1   ·   OFF") : "   /   ADSR"), r.removeFromTop (23), Justification::centredLeft);
        const float a = .001f + .29f * at (j + 1), d = .001f + .29f * at (j + 2), release = .001f + .36f * at (j + 4);
        plot (r, ui::orange, 2, [&] (float t)
        {
            const float env = t < a ? t / a : t < a + d ? 1 + (at (j + 3) - 1) * (t - a) / d
                                                    : at (j + 3) * std::min (1.f, (1 - t) / release);
            return 2 * at (j) * env - 1;
        });
    }
    void partials()
    {
        const bool spec = source == drone::spectralFreeze;
        const bool modal = source == drone::resonator;
        const int live = meter.source.load (std::memory_order_relaxed) == source
                       ? std::min (16, meter.active.load (std::memory_order_relaxed)) : 0;
        const int n = live ? live : modal ? 6 : 16;
        for (int i = 0; i < n; ++i)
        {
            float h = 1.f / std::pow (i + 1.f, 1.2f - .95f * at (0));
            if (modal) h = std::clamp (1 + 5 * at (6) - i, 0.f, 1.f) / (1 + at (5) * i * .5f);
            else if (spec && preview) h = preview->data.spectra[juce::roundToInt (63 * at (0))][i].level;
            if (spec) h *= std::clamp (1 + at (3) * 15 - i, 0.f, 1.f);
            if (live) h = std::clamp (meter.values[i].load (std::memory_order_relaxed), 0.f, 1.f);
            const float y = r.getBottom() - r.getHeight() * .93f * std::sqrt (h);
            const float x = r.getX() + r.getWidth() * (i + .5f) / n;
            const float w = r.getWidth() * .57f / n;
            g.setColour (ui::mint.withAlpha (.65f));
            g.fillRect (x - w / 2, y, w, r.getBottom() - y);
            g.setColour (ui::orange);
            g.fillRect (x - w / 2, y, w, 2.f);
        }
    }
};
}
