#include "PluginEditor.h"
#if JUCE_PLUGINHOST_VST3
 #include "MasterRackView.h"
#endif
#include "LayerEditor.h"
#include "FilterMatrixPanel.h"
#include "PresetManager.h"
#include "SpectralPad.h"
#include <complex>

using juce::Colour;
using juce::Graphics;
using juce::Justification;
using juce::Rectangle;
using juce::String;

//==============================================================================
juce::Font ui::font (float height, bool bold)
{
    // Avenir Next ships with macOS. Emphasis is Medium instead of bold, only titles get Demi Bold: the interface
    // reads lighter. The face runs smaller than the default at the same height, hence the factor.
    static const bool fine = juce::Font::findAllTypefaceNames().contains ("Avenir Next");
    if (! fine)
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    return juce::Font (juce::FontOptions ("Avenir Next", bold ? (height >= 15.0f ? "Demi Bold" : "Medium") : "Regular", height * 1.08f));
}

juce::Font ui::mono (float height)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height, juce::Font::plain));
}

String ui::format (float value, const String& unit)
{
    if (unit == "%")
        return String (juce::roundToInt (value * 100.0f)) + " %";

    if (unit == "Hz" && std::abs (value) >= 1000.0f)
        return String (value / 1000.0f, 2).replaceCharacter ('.', ui::language() == ui::Language::english ? '.' : ',') + " kHz";

    const float a = std::abs (value);
    if (unit == "s" && a < 1.0f)
        return String (juce::roundToInt (value * 1000.0f)) + " ms";

    const int decimals = unit == "st" ? 0 : (a < 10.0f ? 2 : (a < 100.0f ? 1 : 0));
    const String number = decimals == 0 ? String (juce::roundToInt (value)) : String (value, decimals).replaceCharacter ('.', ui::language() == ui::Language::english ? '.' : ',');
    return number + (unit.isEmpty() ? String() : " " + unit);
}

// Design by Codex (docs/codex-oberflaeche-2026-12-20.md): flat panels, shallow recesses, satin plastic and aluminium.
// Runs once before main for the first theme: only literals here, no other global of this file.
ui::Theme ui::makeTheme (bool dark)
{
    const auto c = [dark] (juce::uint32 light, juce::uint32 night)
    {
        return Colour (dark ? night : light);
    };

    Theme t {};

    // Base materials and text
    t.ground       = c (0xffe0e6e2, 0xff1f2523);
    t.panel        = c (0xffe6ebe7, 0xff272e2b);
    t.line         = c (0xff98a69f, 0xff5b6a63);
    t.text         = c (0xff151e1a, 0xffe6eeea);
    t.muted        = c (0xff46544e, 0xff9dada5);
    t.tealText     = c (0xff006d64, 0xff70deca);
    t.orangeText   = c (0xffa43e05, 0xffff9055);
    t.onAccent     = c (0xff151e1a, 0xff291809);
    t.chip         = c (0xffffe0ca, 0xff3d2518);
    t.chipText     = c (0xff291809, 0xffff9055);

    // Satin plastic
    t.raisedTop    = c (0xfff5f7f4, 0xff3a4440);
    t.raisedBottom = c (0xffdce3de, 0xff2b3330);
    t.edgeTop      = c (0xc0ffffff, 0x34ffffff);
    t.edgeBottom   = c (0x5530473c, 0x75060908);

    // Reflections and contact shadows
    t.glow         = Colour (0xffffffff);
    t.shade        = c (0xff293a32, 0xff000000);
    t.glowGain     = dark ? 0.075f : 0.34f;
    t.shadeGain    = dark ? 0.46f : 0.24f;

    // Shallow recesses
    t.insetFill    = c (0x0e24362e, 0x19000000);
    t.insetShade   = c (0x43263b30, 0x66000000);
    t.insetLight   = c (0xb0ffffff, 0x1affffff);

    // Machined channels
    t.meterTop     = c (0xffb3c0b9, 0xff171e1b);
    t.meterBottom  = c (0xffcbd6cf, 0xff222a26);
    t.groove       = c (0xffb7c4bd, 0xff1b2220);
    t.grooveEdge   = c (0xb0ffffff, 0x30ffffff);

    // Satin aluminium
    t.metalTop     = c (0xfff6f8f6, 0xff75827e);
    t.metalBottom  = c (0xffbac6bf, 0xff414c49);

    // Smoked glass
    t.screenLight  = c (0xff293e36, 0xff1a2823);
    t.screenEdge   = c (0xff111e19, 0xff0e1815);

    // Rotary control accent
    t.knobAccent = c (0xffff7639, 0xffff7639);

    return t;
}

static juce::RangedAudioParameter& parameter (FilterlaborProcessor& p, const char* id)
{
    auto* param = p.apvts.getParameter (id);
    jassert (param != nullptr);
    return *param;
}

// Soft light from top left. The contours scale together with the editor.
namespace
{
void roundedClip (Graphics& g, Rectangle<float> r, float radius)
{
    juce::Path clip;
    clip.addRoundedRectangle (r, radius);
    g.reduceClipRegion (clip);
}

float hair (Graphics& g)
{
    const float s = g.getInternalContext().getPhysicalPixelScaleFactor();

    return juce::jlimit (0.75f, 1.15f,
                         0.9f / juce::jmax (0.01f, s));
}

juce::ColourGradient vertical (Rectangle<float> r,
                               Colour top, Colour bottom)
{
    return { top, r.getTopLeft(),
             bottom, r.getBottomLeft(), false };
}

void lip (Graphics& g, Rectangle<float> r, float radius,
          Colour top, Colour bottom)
{
    const float w = hair (g);

    if (r.getWidth() <= w || r.getHeight() <= w)
        return;

    auto edge = vertical (r, top, bottom);

    edge.addColour (0.44, top.withAlpha (0.0f));
    edge.addColour (0.56, bottom.withAlpha (0.0f));

    g.setGradientFill (edge);

    g.drawRoundedRectangle (r.reduced (w * 0.5f),
                            juce::jmax (0.0f, radius - w * 0.5f), w);
}

void faceplate (Graphics& g, Rectangle<float> r, float radius)
{
    const auto& t = ui::theme;

    g.setColour (t.panel);
    g.fillRoundedRectangle (r, radius);

    lip (g, r, radius,
         t.edgeTop.withMultipliedAlpha (0.48f),
         t.edgeBottom.withMultipliedAlpha (0.42f));
}

void raised (Graphics& g, Rectangle<float> r,
             float radius, float lift)
{
    if (r.isEmpty())
        return;

    const auto& t = ui::theme;

    const float h = juce::jlimit (0.0f, 1.4f, 0.42f * lift);

    // Short contact shadow
    g.setColour (t.shade.withAlpha (t.shadeGain));
    g.fillRoundedRectangle (r.translated (0.22f * h, h), radius);

    // Moulded surface
    g.setGradientFill (vertical (r, t.raisedTop, t.raisedBottom));
    g.fillRoundedRectangle (r, radius);

    // Directional bevel
    lip (g, r, radius, t.edgeTop, t.edgeBottom);
}

void inset (Graphics& g, Rectangle<float> r, float radius)
{
    if (r.isEmpty())
        return;

    const auto& t = ui::theme;

    // Preserve the local substrate colour
    g.setColour (t.insetFill);
    g.fillRoundedRectangle (r, radius);

    // Shallow upper shadow and lower reflection
    lip (g, r, radius, t.insetShade, t.insetLight);
}

void illuminated (Graphics& g, Rectangle<float> r)
{
    if (r.isEmpty())
        return;

    const auto& t = ui::theme;

    const float radius = 0.5f * juce::jmin (r.getWidth(),
                                             r.getHeight());

    auto light = vertical (
        r,
        ui::amber.interpolatedWith (t.glow, 0.23f),
        ui::amber.darker (0.12f));

    light.addColour (0.22, ui::amber);
    light.addColour (0.72, ui::amber);

    g.setGradientFill (light);
    g.fillRoundedRectangle (r, radius);

    // Thin controls need no extra rim
    if (r.getHeight() > 8.0f)
        lip (g, r, radius,
             t.glow.withAlpha (0.36f),
             ui::ink.withAlpha (0.23f));
}

void displayBackground (Graphics& g, Rectangle<float> r,
                        float radius = 16.0f)
{
    if (r.isEmpty())
        return;

    const auto& t = ui::theme;

    const auto p = r.getRelativePoint (0.28f, 0.08f);

    // Dark substrate
    g.setGradientFill (juce::ColourGradient (
        t.screenLight, p,
        t.screenEdge, p.translated (0.80f * r.getWidth(), 0),
        true));

    g.fillRoundedRectangle (r, radius);

    // Broad reflection from above
    auto reflection = vertical (
        r,
        t.glow.withAlpha (0.033f),
        t.glow.withAlpha (0.0f));

    reflection.addColour (0.32, t.glow.withAlpha (0.0f));

    g.setGradientFill (reflection);
    g.fillRoundedRectangle (r, radius);

    // Glass edge
    lip (g, r, radius,
         t.shade.withAlpha (0.58f),
         t.glow.withAlpha (0.13f));
}

void channelBed (Graphics& g, Rectangle<float> r)
{
    const auto& t = ui::theme;
    const float radius = 0.5f * r.getHeight();

    g.setGradientFill (vertical (r, t.meterTop, t.meterBottom));
    g.fillRoundedRectangle (r, radius);

    lip (g, r, radius, t.insetShade, t.insetLight);
}

void meter (Graphics& g, Rectangle<float> r, float fraction)
{
    if (r.isEmpty())
        return;

    channelBed (g, r);

    const float n = juce::jlimit (0.0f, 1.0f, fraction);

    if (n <= 0.005f)
        return;

    juce::Graphics::ScopedSaveState save (g);

    roundedClip (g, r, r.getHeight() * 0.5f);

    illuminated (g, r.withWidth (n * r.getWidth()));
}

void metalCap (Graphics& g, Rectangle<float> r, bool pressed)
{
    const auto& t = ui::theme;

    // Contact shadow
    g.setColour (t.shade.withAlpha (t.shadeGain));
    g.fillEllipse (r.translated (0.15f, pressed ? 0.45f : 1.0f));

    // Machined bevel
    auto bevel = vertical (
        r,
        t.glow.interpolatedWith (t.metalTop, 0.45f),
        t.metalBottom.interpolatedWith (t.shade, 0.57f));

    bevel.addColour (
        0.5,
        t.metalBottom.interpolatedWith (t.shade, 0.36f));

    g.setGradientFill (bevel);
    g.fillEllipse (r);

    // Satin face
    juce::ColourGradient face (
        t.metalTop, r.getRelativePoint (0.18f, 0.0f),
        t.metalBottom, r.getRelativePoint (0.82f, 1.0f),
        false);

    face.addColour (
        0.30,
        t.metalTop.interpolatedWith (t.glow, t.glowGain));

    g.setGradientFill (face);
    g.fillEllipse (r.reduced (hair (g)));
}

void pillLabel (Graphics& g, Rectangle<float> r, bool on)
{
    if (on)
        illuminated (g, r);

    g.setColour (on ? ui::theme.onAccent : ui::text);
}
}

//==============================================================================
ParamBar::ParamBar (juce::RangedAudioParameter& p, String labelText, String unitText, int labelW)
    : param (p), label (std::move (labelText)), unit (std::move (unitText)), labelWidth (labelW),
      attach (p, [this] (float v)
      {
          value = v;
          repaint();
          if (onValueChange) onValueChange();
      })
{
    attach.sendInitialUpdate();
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

Rectangle<float> ParamBar::track() const
{
    auto r = getLocalBounds().toFloat();
    r.removeFromLeft ((float) labelWidth);
    r.removeFromRight ((float) valueWidth);
    return r.withSizeKeepingCentre (juce::jmax (10.0f, r.getWidth() - 16.0f), 6.0f);
}

// Rotary knobs after a design by Codex (docs/codex-drehknoepfe-2026-12-20.md): dark grip ring, satin aluminium cap,
// short light pointer on the grip, the scale outside on the panel, the value arc in its own groove.
namespace ui
{
namespace
{
using PointF = juce::Point<float>;

constexpr float sweep = 0.75f * juce::MathConstants<float>::pi;
constexpr float turn = juce::MathConstants<float>::twoPi;

struct Dial
{
    PointF c;
    float r, pixel;
    bool small;

    PointF at (float a, float f) const
    {
        return c.translated (
            r * f * std::sin (a),
            -r * f * std::cos (a));
    }

    Rectangle<float> circle (float f) const
    {
        return Rectangle<float> (2 * r * f, 2 * r * f)
            .withCentre (c);
    }

    void arc (Graphics& g, float end, Colour colour,
              float dy = 0) const
    {
        if (end <= -sweep)
            return;

        const float radius = 0.805f * r;

        const float w = juce::jmax (
            1.35f * pixel,
            juce::jmin (3.1f, 0.084f * r));

        juce::Path p;

        p.addCentredArc (
            c.x, c.y + dy,
            radius, radius,
            0, -sweep, end, true);

        g.setColour (colour);

        g.strokePath (
            p,
            juce::PathStrokeType (
                w,
                juce::PathStrokeType::curved,
                juce::PathStrokeType::rounded));
    }
};

void brushedCap (Graphics& g, Dial d)
{
    Graphics::ScopedSaveState save (g);

    const auto& t = theme;
    const auto face = d.circle (0.413f);

    const auto low = t.metalBottom.interpolatedWith (
        t.screenEdge, 0.24f);

    const auto high = t.metalTop.interpolatedWith (
        t.glow, 0.50f);

    const auto mid = low.interpolatedWith (high, 0.46f);

    // Opaque substrate
    g.setColour (mid);
    g.fillEllipse (face);

    juce::Path clip;
    clip.addEllipse (face);

    if (! g.reduceClipRegion (clip))
        return;

    // Overlap opaque wedges. Keep both highlights fixed in panel space.
    const int count = d.small
                    ? 64
                    : (d.r / d.pixel > 65 ? 256 : 128);

    const float step = turn / float (count);

    juce::Path wedge;

    for (int i = 0; i < count; ++i)
    {
        const float a = float (i) * step;

        const float x = std::cos (a + 0.47f);
        const float q = x * x;

        const float shine = 0.11f
                          + 0.33f * q
                          + 0.45f * q * q * q * q
                          + 0.09f * x;

        wedge.clear();

        wedge.startNewSubPath (d.c);
        wedge.lineTo (d.at (a - 1.5f * step, 0.46f));
        wedge.lineTo (d.at (a + 0.5f * step, 0.46f));
        wedge.closeSubPath();

        g.setColour (low.interpolatedWith (high, shine));
        g.fillPath (wedge);
    }

    // Soften the centre and darken the outer edge.
    juce::ColourGradient wash (
        mid, d.c,
        t.screenEdge.withAlpha (0.23f),
        d.at (0, 0.413f),
        true);

    wash.addColour (0.28, mid.withAlpha (0.05f));
    wash.addColour (0.84, mid.withAlpha (0.0f));

    g.setGradientFill (wash);
    g.fillEllipse (face);

    // Subtle circular machining marks
    if (! d.small && d.r / d.pixel >= 42.0f)
    {
        g.setColour (t.glow.withAlpha (0.085f));

        for (float f : { 0.18f, 0.26f, 0.315f, 0.367f })
            g.drawEllipse (d.circle (f), 0.8f * d.pixel);
    }
}

void knobBase (Graphics& g, Dial d)
{
    const auto& t = theme;

    const float fine = juce::jmax (0.75f, 0.90f * d.pixel);

    // Recessed value track
    if (! d.small)
        d.arc (g, sweep, t.grooveEdge, 0.55f * fine);

    d.arc (g, sweep, t.groove);

    // Printed scale
    const int steps = d.small ? 6 : 12;

    juce::Path ticks;

    for (int i = 0; i <= steps; ++i)
    {
        const float a = sweep
                      * (2.0f * float (i) / float (steps) - 1.0f);

        ticks.startNewSubPath (d.at (a, 0.90f));

        ticks.lineTo (
            d.at (a, i % 3 == 0 ? 0.99f : 0.962f));
    }

    g.setColour (t.muted);
    g.strokePath (ticks, juce::PathStrokeType (fine));

    // Soft contact shadows
    const auto shadow = [&] (
        float size, float shift, float alpha)
    {
        const auto box = d.circle (size)
            .translated (0.42f * shift, shift);

        const auto dark = t.shade.withAlpha (
            alpha * t.shadeGain);

        juce::ColourGradient fade (
            dark, box.getCentre(),
            dark.withAlpha (0.0f),
            box.getRelativePoint (0.5f, 0.0f),
            true);

        fade.addColour (0.84, dark);

        g.setGradientFill (fade);
        g.fillEllipse (box);
    };

    shadow (0.722f, 0.037f * d.r, 0.62f);
    shadow (0.697f, 0.025f * d.r, 0.98f);

    // Directional material layers
    const auto disc = [&] (
        float f, Colour top, Colour bottom)
    {
        g.setGradientFill (
            juce::ColourGradient (
                top, d.at (-0.47f, f),
                bottom, d.at (-0.47f, -f),
                false));

        g.fillEllipse (d.circle (f));
    };

    const auto dark = t.screenEdge;
    const auto rim = dark.interpolatedWith (t.glow, 0.36f);

    // Outer bevel
    disc (0.68f, rim, dark);

    // Satin grip
    disc (0.644f,
          dark.interpolatedWith (t.glow, 0.17f),
          dark);

    // Recess around the cap
    disc (0.471f, dark, rim);

    // Raised aluminium bevel
    disc (0.444f, t.metalTop, t.metalBottom);

    brushedCap (g, d);
}
}

void knob (Graphics& g,
           Rectangle<float> area,
           float angle,
           bool hover,
           bool dragging,
           Colour accent,
           KnobCache* cache = nullptr)
{
    Graphics::ScopedSaveState save (g);

    const float size = juce::jmin (
        area.getWidth(), area.getHeight());

    if (size <= 0)
        return;

    const float scale = g.getInternalContext()
        .getPhysicalPixelScaleFactor();

    const int px = juce::jmax (
        1, int (std::ceil (size * scale)));

    const Dial d {
        area.getCentre(),
        size * 0.5f,
        size / float (px),
        size <= 54.0f || px < 48
    };

    // Static material layers
    if (cache == nullptr || g.getInternalContext().isVectorDevice())
    {
        knobBase (g, d);
    }
    else
    {
        if (cache->panelKey != theme.panel)
        {
            *cache = KnobCache {};
            cache->panelKey = theme.panel;
        }

        KnobCache::Entry* entry = nullptr;

        for (auto& e : cache->entries)
        {
            if (e.diameter == size && e.pixels == px)
            {
                entry = &e;
                break;
            }
        }

        if (entry == nullptr)
        {
            entry = &cache->entries[
                cache->next++ % cache->entries.size()];

            *entry = {
                size,
                px,
                juce::Image (juce::Image::ARGB, px, px, true)
            };

            Graphics layer (entry->image);

            layer.addTransform (
                juce::AffineTransform::scale (
                    float (px) / size));

            knobBase (
                layer,
                { { d.r, d.r }, d.r, d.pixel, d.small });
        }

        g.setOpacity (1.0f);
        g.drawImage (entry->image, d.circle (1.0f));
    }

    // Active value track
    angle = juce::jlimit (-sweep, sweep, angle);
    d.arc (g, angle, accent);

    // Rotating grip detail
    if (! d.small)
    {
        juce::Path grip;

        for (int i = 0; i < 24; ++i)
        {
            const float a = angle
                          + (float (i) + 0.5f)
                          * turn / 24.0f;

            grip.startNewSubPath (d.at (a, 0.553f));
            grip.lineTo (d.at (a, 0.637f));
        }

        g.setColour (theme.glow.withAlpha (0.15f));

        g.strokePath (
            grip,
            juce::PathStrokeType (
                juce::jmax (0.68f, d.pixel)));
    }

    // Interaction feedback
    if (hover || dragging)
    {
        g.setColour (
            accent.withAlpha (dragging ? 0.85f : 0.42f));

        g.drawEllipse (
            d.circle (0.665f),
            juce::jmax (0.8f, d.pixel));
    }

    // Contrasting position marker
    const float width = juce::jmax (
        1.45f * d.pixel,
        juce::jmin (2.1f, 0.061f * d.r));

    const juce::Line<float> mark (
        d.at (angle, 0.445f),
        d.at (angle, 0.675f));

    g.setColour (theme.screenEdge);
    g.drawLine (mark, width + 0.95f * d.pixel);

    g.setColour (theme.glow);
    g.drawLine (mark, width);
}
}

void ParamBar::paintDial (Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const bool large = area.getHeight() >= 120.0f;

    const float r = juce::jmin (
        area.getWidth() * 0.41f,
        0.5f * (area.getHeight() - 42.0f));

    const float n = juce::jlimit (
        0.0f, 1.0f, param.convertTo0to1 (value));

    const auto disc = Rectangle<float> (2 * r, 2 * r)
        .withCentre (area.getCentre());

    ui::knob (
        g,
        disc,
        ui::sweep * (2.0f * n - 1.0f),
        isMouseOver(),
        dragging,
        ui::theme.knobAccent,
        &knobCache.get());

    g.setColour (
        dragging || isMouseOver()
            ? ui::orangeText
            : ui::text);

    g.setFont (
        ui::font (large ? 15.5f : 13.0f, true));

    g.drawText (
        ui::translate (label),
        area.withHeight (17),
        Justification::centred);

    g.drawText (
        ui::translate (
            textFor ? textFor (value)
                    : ui::format (value, unit)),
        area.withTop (area.getBottom() - 17),
        Justification::centred);
}

void ParamBar::paint (Graphics& g)
{
    if (rotary)
    {
        paintDial (g);
        return;
    }
    auto r = getLocalBounds().toFloat();
    const auto t = track();
    g.setColour (ui::text);
    g.setFont (ui::font (13.5f));
    g.drawText (ui::translate (labelFor ? labelFor (value) : label), r.withWidth ((float) labelWidth), Justification::centredLeft, true);

    const float n = juce::jlimit (
        0.0f, 1.0f, param.convertTo0to1 (value));

    const float thumbX = t.getX() + n * t.getWidth();

    const auto bed = t.expanded (5.0f, 0.0f);

    channelBed (g, bed);

    const auto& range = param.getNormalisableRange();

    if (range.start < 0 && range.end > 0 && ! textFor)
    {
        const float zero = t.getX()
                         + t.getWidth() * param.convertTo0to1 (0.0f);

        illuminated (
            g,
            t.reduced (0.0f, 1.0f)
             .withLeft (juce::jmin (zero, thumbX))
             .withRight (juce::jmax (zero, thumbX)));

        g.setColour (ui::muted);

        g.drawLine (zero, t.getY() - 2.0f,
                    zero, t.getBottom() + 2.0f,
                    hair (g));
    }
    else if (n > 0.0f)
    {
        illuminated (
            g,
            bed.reduced (1.0f).withRight (thumbX + 4.0f));
    }

    const float d = dragging ? 15.0f : 13.0f;

    const auto thumb = Rectangle<float> (d, d)
        .withCentre ({ thumbX, t.getCentreY() });

    metalCap (g, thumb, dragging);
    g.setColour (dragging ? ui::orangeText : ui::text);
    g.setFont (ui::font (13.0f, true));
    g.drawText (ui::translate (textFor ? textFor (value) : ui::format (value, unit)), r.removeFromRight ((float) valueWidth - 3.0f), Justification::centredRight, false);
}

void ParamBar::setFromX (float x)
{
    const auto t = track();
    const float n = juce::jlimit (0.0f, 1.0f, (x - t.getX()) / t.getWidth());
    attach.setValueAsPartOfGesture (param.getNormalisableRange().snapToLegalValue (param.convertFrom0to1 (n)));
}

void ParamBar::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    if (rotary)
    {
        if (e.getNumberOfClicks() > 1 || ! e.mods.isLeftButtonDown()) return;
        lastPosition = e.position.y;
        dragPosition = param.convertTo0to1 (value);
        dragging = true;
        attach.beginGesture();
        repaint();
        return;
    }
    // Apply only on the train: a click on name or number must not adjust the value
    const auto t = track();
    if (e.position.x < t.getX() - 10.0f || e.position.x > t.getRight() + 10.0f)
        return;

    dragging = true;
    attach.beginGesture();
    lastPosition = e.position.x;
    if (! e.mods.isShiftDown()) setFromX (e.position.x);
    dragPosition = param.convertTo0to1 (value);
    repaint();
}

void ParamBar::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging) return;
    const float here = rotary ? e.position.y : e.position.x;
    const float delta = rotary ? (lastPosition - here) / 160.0f : (here - lastPosition) / track().getWidth();
    lastPosition = here;
    dragPosition = juce::jlimit (0.0f, 1.0f, dragPosition + delta * (e.mods.isShiftDown() ? 0.1f : 1.0f));
    attach.setValueAsPartOfGesture (param.getNormalisableRange().snapToLegalValue (param.convertFrom0to1 (dragPosition)));
}

void ParamBar::mouseUp (const juce::MouseEvent&)
{
    if (dragging)
        attach.endGesture();
    dragging = false;
    repaint();
}

void ParamBar::mouseDoubleClick (const juce::MouseEvent&)
{
    if (! isEnabled()) return;
    attach.setValueAsCompleteGesture (param.convertFrom0to1 (param.getDefaultValue()));
}

void ParamBar::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! isEnabled() || dragging || wheel.deltaY == 0.0f) return;
    const float step = e.mods.isShiftDown() ? 0.015f : 0.15f;
    const float n = juce::jlimit (0.0f, 1.0f, param.convertTo0to1 (value) + wheel.deltaY * step);
    attach.setValueAsCompleteGesture (param.getNormalisableRange().snapToLegalValue (param.convertFrom0to1 (n)));
}

//==============================================================================
ChoicePills::ChoicePills (juce::RangedAudioParameter& p, juce::StringArray names, float textHeight)
    : items (std::move (names)), fontSize (textHeight),
      attach (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
{
    attach.sendInitialUpdate();
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

Rectangle<float> ChoicePills::cell (int i) const
{
    const float w = (float) getWidth() / (float) items.size();
    return { (float) i * w, 0, w, (float) getHeight() };
}

void ChoicePills::paint (Graphics& g)
{
    const float slim = ui::slimFor ((float) getHeight());
    const auto body = getLocalBounds().toFloat().reduced (0.0f, slim);
    inset (g, body, body.getHeight() * 0.5f);
    g.setFont (ui::font (fontSize + 1.0f, true));
    for (int i = 0; i < items.size(); ++i)
    {
        const auto c = cell (i).reduced (2.5f, 3.0f + slim);
        const bool on = i == index;
        pillLabel (g, c, on);
        if (showWaveform && c.getWidth() >= 58.0f)
        {
            const float x = c.getX() + 6.0f, y = c.getCentreY();
            juce::Path symbol;
            if (i == 0)
            {
                symbol.startNewSubPath (x, y + 4);
                symbol.lineTo (x + 12, y - 4);
                symbol.lineTo (x + 12, y + 4);
            }
            else if (i == 1)
            {
                symbol.startNewSubPath (x, y + 4);
                symbol.lineTo (x, y - 4);
                symbol.lineTo (x + 6, y - 4);
                symbol.lineTo (x + 6, y + 4);
                symbol.lineTo (x + 12, y + 4);
            }
            else if (i == 2)
            {
                symbol.startNewSubPath (x, y + 4);
                symbol.lineTo (x + 6, y - 4);
                symbol.lineTo (x + 12, y + 4);
            }
            else
            {
                symbol.startNewSubPath (x, y);
                symbol.cubicTo (x + 4, y - 13, x + 8, y + 13, x + 12, y);
            }
            g.strokePath (symbol, juce::PathStrokeType (1.35f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.drawText (ui::translate (items[i]), c.withTrimmedLeft (18), Justification::centred, false);
        }
        else
            g.drawText (ui::translate (items[i]), c, Justification::centred, false);
    }
}

void ChoicePills::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < items.size(); ++i)
        if (cell (i).contains (e.position))
        {
            attach.setValueAsCompleteGesture ((float) i);
            return;
        }
}

//==============================================================================
// Common Appearance and Behavior of the Dropdowns

static void styleDropMenu (juce::LookAndFeel_V4& look, Colour accent)
{
    look.setColour (juce::PopupMenu::backgroundColourId, ui::panel);
    look.setColour (juce::PopupMenu::textColourId, ui::text);
    look.setColour (juce::PopupMenu::highlightedBackgroundColourId, accent);
    look.setColour (juce::PopupMenu::highlightedTextColourId, ui::ink);
    look.setColour (juce::PopupMenu::headerTextColourId, ui::muted);
}

static void paintDropBox (Graphics& g, Rectangle<float> r,
                          const String& text, bool marked,
                          Colour accent)
{
    r = r.reduced (0.0f, ui::slimFor (r.getHeight()));

    inset (g, r, r.getHeight() * 0.5f);

    // Small indicator lens
    const Rectangle<float> dot (
        r.getX() + 9.0f,
        r.getCentreY() - 2.5f,
        5.0f, 5.0f);

    const auto base = marked ? accent : ui::line;

    auto lens = vertical (
        dot,
        base.interpolatedWith (ui::theme.glow, 0.32f),
        base.darker (0.12f));

    lens.addColour (0.42, base);

    g.setGradientFill (lens);
    g.fillEllipse (dot);

    g.setColour (ui::text);
    g.setFont (ui::font (12.5f, true));

    g.drawText (
        text,
        r.withTrimmedLeft (18.0f).withTrimmedRight (26.0f),
        Justification::centredLeft,
        true);

    juce::Path arrow;

    const auto a = Rectangle<float> (9.0f, 5.0f)
        .withCentre ({ r.getRight() - 15.0f, r.getCentreY() });

    arrow.startNewSubPath (a.getTopLeft());
    arrow.lineTo (a.getCentreX(), a.getBottom());
    arrow.lineTo (a.getTopRight());

    g.setColour (ui::muted);

    g.strokePath (
        arrow,
        juce::PathStrokeType (
            1.6f,
            juce::PathStrokeType::curved,
            juce::PathStrokeType::rounded));
}

/** Unfolds the menu under the drop-down. selected gets the ID of the selected entry (from 1). */
static void openDropMenu (juce::Component& owner, juce::LookAndFeel_V4& look, juce::PopupMenu menu, std::function<void (int)> chosen)
{
    menu.setLookAndFeel (&look);
    // The menu hangs on the scaled interface of the editor to make it bigger and smaller with the window
    juce::Component* parent = owner.getTopLevelComponent();
    for (auto* p = owner.getParentComponent(); p != nullptr; p = p->getParentComponent())
        if (p->getComponentID() == "canvas")
        {
            parent = p;
            break;
        }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&owner)
                                                  .withParentComponent (parent)
                                                  .withDeletionCheck (owner)
                                                  .withMinimumWidth (owner.getWidth())
                                                  .withStandardItemHeight (26),
                        [safe = juce::Component::SafePointer<juce::Component> (&owner), chosen = std::move (chosen)] (int result)
                        {
                            if (safe != nullptr && result > 0)
                                chosen (result);
                        });
}

//==============================================================================
ChoiceDrop::ChoiceDrop (juce::RangedAudioParameter& p, juce::StringArray names, Colour accentColour)
    : items (std::move (names)), colour (accentColour),
      attach (p, [this] (float v) { index = juce::roundToInt (v); repaint(); })
{
    for (int i = 0; i < items.size(); ++i)
        order.push_back (i);
    styleDropMenu (menuLook, colour);
    attach.sendInitialUpdate();
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ChoiceDrop::extend (juce::RangedAudioParameter& p, std::function<void()> onExtended)
{
    baseCount = items.size() - (p.getNumSteps() - 1);
    onExtension = std::move (onExtended);
    extension = std::make_unique<juce::ParameterAttachment> (p, [this] (float value) { extra = juce::roundToInt (value); repaint(); });
    extension->sendInitialUpdate();
}

void ChoiceDrop::choose (int choice)
{
    if (extension && choice >= baseCount)
    {
        extension->setValueAsCompleteGesture ((float) (choice - baseCount + 1));
        onExtension();
        return;
    }
    attach.setValueAsCompleteGesture ((float) choice);
    if (extension) { extension->setValueAsCompleteGesture (0); onExtension(); }
}

void ChoiceDrop::paint (Graphics& g)
{
    paintDropBox (g, getLocalBounds().toFloat(), ui::translate (items[juce::jlimit (0, items.size() - 1, current())]), current() > 0, colour);
}

void ChoiceDrop::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    for (int i : order)
        menu.addItem (i + 1, ui::translate (items[i]), true, i == current());
    styleDropMenu (menuLook, colour);       // colours of the theme of now
    openDropMenu (*this, menuLook, std::move (menu), [this] (int id) { choose (id - 1); });
}

void ChoiceDrop::setOrder (std::vector<int> valuesInMenuOrder)
{
    // Only a complete reordering of the values is accepted, otherwise an entry could no longer be reached
    auto sorted = valuesInMenuOrder;
    std::sort (sorted.begin(), sorted.end());
    bool complete = (int) sorted.size() == items.size();
    for (int i = 0; complete && i < (int) sorted.size(); ++i)
        complete = sorted[(size_t) i] == i;
    if (complete)
        order = std::move (valuesInMenuOrder);
}

void ChoiceDrop::setItem (int i, const String& text)
{
    if (i >= 0 && i < items.size() && items[i] != text)
    {
        items.set (i, text);
        repaint();
    }
}

void ChoiceDrop::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY == 0.0f)
        return;

    // The wheel walks through the entries as the menu shows them
    const int place = (int) (std::find (order.begin(), order.end(), current()) - order.begin());
    const int next = order[(size_t) juce::jlimit (0, (int) order.size() - 1, place + (wheel.deltaY < 0.0f ? 1 : -1))];
    if (next != current()) choose (next);
}

//==============================================================================
ActionDrop::ActionDrop (Colour accentColour) : colour (accentColour)
{
    styleDropMenu (menuLook, colour);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void ActionDrop::show (const String& newText, bool isMarked)
{
    if (newText != text || isMarked != marked)
    {
        text = newText;
        marked = isMarked;
        repaint();
    }
}

void ActionDrop::paint (Graphics& g)
{
    paintDropBox (g, getLocalBounds().toFloat(), localiseLabel ? ui::translate (text) : text, marked, colour);
}

void ActionDrop::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    if (onBuildMenu)
        onBuildMenu (menu);
    styleDropMenu (menuLook, colour);
    openDropMenu (*this, menuLook, std::move (menu), [this] (int id) { if (onChoose) onChoose (id); });
}

//==============================================================================
TextKnob::TextKnob (String labelText) : label (std::move (labelText))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void TextKnob::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const auto body = r.reduced (3.0f, 4.0f + ui::slimFor (r.getHeight() - 8.0f));
    const float radius = body.getHeight() * 0.5f;
    if (lit && down)
    {
        g.setColour (ui::amber);
        g.fillRoundedRectangle (body, radius);

        lip (g, body, radius,
             ui::theme.insetShade,
             ui::theme.insetLight);
    }
    else if (lit)
    {
        illuminated (g, body);
    }
    else if (down)
    {
        inset (g, body, radius);
    }
    else
    {
        raised (g, body, radius, 2.4f);
    }

    g.setColour (lit ? ui::theme.onAccent
                     : down ? ui::orangeText : ui::text);
    if (icon == Icon::sun)
    {
        const auto c = r.getCentre();
        g.fillEllipse (Rectangle<float> (8.6f, 8.6f).withCentre (c));
        for (int i = 0; i < 8; ++i)
        {
            const float a = (float) i * juce::MathConstants<float>::pi * 0.25f;
            g.drawLine ({ c.getPointOnCircumference (6.8f, a), c.getPointOnCircumference (9.4f, a) }, 1.5f);
        }
        return;
    }
    if (icon == Icon::moon)
    {
        // Crescent: a disc without the part that a second, shifted disc covers
        const auto c = r.getCentre().translated (-1.0f, 0.5f);
        juce::Graphics::ScopedSaveState save (g);
        juce::Path disc, rest;
        disc.addEllipse (Rectangle<float> (14.0f, 14.0f).withCentre (c));
        g.reduceClipRegion (disc);
        rest.addRectangle (r);
        rest.addEllipse (Rectangle<float> (12.0f, 12.0f).withCentre (c.translated (4.2f, -3.2f)));
        rest.setUsingNonZeroWinding (false);
        g.fillPath (rest);
        return;
    }
    g.setFont (ui::font (13.0f, true));
    g.drawText (ui::translate (label), r, Justification::centred, false);
}

void TextKnob::mouseDown (const juce::MouseEvent&)
{
    down = true;
    repaint();
}

void TextKnob::mouseUp (const juce::MouseEvent& e)
{
    const bool inside = down && getLocalBounds().contains (e.getPosition());
    down = false;
    repaint();
    if (inside && onClick)
        onClick();
}

//==============================================================================
TabPills::TabPills (juce::StringArray names) : items (std::move (names))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void TabPills::paint (Graphics& g)
{
    const float slim = ui::slimFor ((float) getHeight());

    const auto body = getLocalBounds().toFloat()
        .reduced (0.0f, slim);

    inset (g, body, body.getHeight() * 0.5f);

    const float w = (float) getWidth() / (float) items.size();

    g.setFont (ui::font (fontSize, true));

    for (int i = 0; i < items.size(); ++i)
    {
        const auto c = Rectangle<float> (
            (float) i * w,
            0.0f,
            w,
            (float) getHeight())
            .reduced (2.5f, 3.0f + slim);

        pillLabel (g, c, i == selected);

        g.drawText (
            ui::translate (items[i]),
            c,
            Justification::centred,
            false);
    }
}

void TabPills::mouseDown (const juce::MouseEvent& e)
{
    const int i = juce::jlimit (0, items.size() - 1, (int) (e.position.x / (float) getWidth() * (float) items.size()));
    if (i != selected)
    {
        select (i);
        if (onChange)
            onChange (i);
    }
}

//==============================================================================
TogglePills::TogglePills (juce::StringArray names, int numRows) : items (std::move (names)), rows (juce::jmax (1, numRows))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

Rectangle<float> TogglePills::cell (int i) const
{
    const int perRow = (items.size() + rows - 1) / rows;
    const float w = (float) getWidth() / (float) perRow, h = (float) getHeight() / (float) rows;
    return { (float) (i % perRow) * w, (float) (i / perRow) * h, w, h };
}

void TogglePills::paint (Graphics& g)
{
    const float rowH = (float) getHeight() / (float) rows;
    const float slim = ui::slimFor (rowH);
    for (int r = 0; r < rows; ++r)
    {
        const auto body = Rectangle<float> (0.0f, (float) r * rowH, (float) getWidth(), rowH).reduced (0.0f, slim + 1.0f);
        inset (g, body, body.getHeight() * 0.5f);
    }
    g.setFont (ui::font (12.5f, true));
    for (int i = 0; i < items.size(); ++i)
    {
        const auto c = cell (i).reduced (2.5f, 3.0f + slim);
        pillLabel (g, c, (mask >> i) & 1u);
        g.drawText (ui::translate (items[i]), c, Justification::centred, false);
    }
}

void TogglePills::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < items.size(); ++i)
        if (cell (i).contains (e.position))
        {
            setMask (mask ^ (1u << i));
            if (onChange)
                onChange (mask);
            return;
        }
}

//==============================================================================
SurfaceView::SurfaceView (FilterlaborProcessor& p) : proc (p)
{
    setTooltip (ui::U ("Skizze der Tonhöhen, keine Messung: Orange sind die Akkordtöne, Türkis ihre Obertöne. Tonal hebt die Linien aus dem Rauschband."));
}

float SurfaceView::xOf (double hz, Rectangle<float> plot) const
{
    return plot.getX() + plot.getWidth() * (float) (std::log (hz / lowHz) / std::log (highHz / lowHz));
}

void SurfaceView::tick()
{
    const int stateNow = (int) proc.padSource.state();
    // A failed file shows only its message (drawn by the page), no lines left over from the loop before
    const bool silent = stateNow == (int) PadSource::State::empty || stateNow == (int) PadSource::State::failed;
    const auto notesNow = silent ? std::vector<double>() : proc.padSource.notes();
    const float widthNow = proc.apvts.getRawParameterValue ("morphWidth")->load();
    const float tonalNow = proc.apvts.getRawParameterValue ("morphTonal")->load();
    const bool playingNow = proc.padPlayer.loaded() && proc.apvts.getRawParameterValue ("morphOn")->load() > 0.5f;
    const float positionNow = playingNow ? proc.padPlayer.position() : -1.0f;

    bool changed = stateNow != state || notesNow != notes || std::abs (widthNow - widthCents) > 0.2f
                   || std::abs (tonalNow - tonal) > 0.3f || playingNow != playing;
    // The marker moves by one design pixel in about 0.06 s of a 40 s loop: draw it only when it moved visibly.
    if (playingNow && std::abs (positionNow - position) * (float) getWidth() >= 1.0f)
        changed = true;
    if (! changed)
        return;

    if (notesNow != notes)
    {
        notes = notesNow;
        lines.clear();
        for (double hz : pad::partials (notes, highHz))
        {
            // The harmonic number of the line: the lowest order of any chord tone that lands on it within 5 cents
            Line line { hz, 0 };
            for (double n : notes)
            {
                const int h = juce::roundToInt (hz / n);
                if (h >= 1 && std::abs (1200.0 * std::log2 (hz / ((double) h * n))) < 5.0 && (line.harmonic == 0 || h < line.harmonic))
                    line.harmonic = h;
            }
            if (line.harmonic == 0) line.harmonic = 2;
            if (hz >= lowHz) lines.push_back (line);
        }
    }
    state = stateNow;
    widthCents = widthNow;
    tonal = tonalNow;
    playing = playingNow;
    position = positionNow;
    repaint();
}

void SurfaceView::paint (Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    displayBackground (g, area, 13);
    juce::Graphics::ScopedSaveState save (g);
    roundedClip (g, area, 13);
    const auto plot = area.reduced (10.0f, 0.0f).withTrimmedTop (14.0f).withTrimmedBottom (26.0f);

    // Axis: decades and their steps, labels at 100 Hz, 1 kHz and 10 kHz
    g.setColour (ui::grid);
    for (int base : { 10, 100, 1000, 10000 })
        for (int k = 1; k < 10; ++k)
            if (const double hz = (double) (base * k); hz > lowHz && hz < highHz)
                g.fillRect (xOf (hz, plot), plot.getY(), k == 1 ? 1.0f : 0.7f, plot.getHeight());
    g.setFont (ui::font (12.0f, true));
    g.setColour (ui::legend);
    for (const auto& mark : { std::pair<double, const char*> { 100.0, "100 Hz" }, { 1000.0, "1 kHz" }, { 10000.0, "10 kHz" } })
        g.drawText (mark.second, Rectangle<float> (xOf (mark.first, plot) - 30.0f, plot.getBottom() + 5.0f, 60.0f, 14.0f), Justification::centred, false);

    if (state == (int) PadSource::State::empty || state == (int) PadSource::State::failed || lines.empty())
        return;

    const float tonalShare = juce::jlimit (0.0f, 1.0f, tonal / 100.0f);

    // The stretched recording: a faint band over the whole range, gone at 100 % tonal
    if (tonalShare < 1.0f)
    {
        const auto band = plot.withTrimmedTop (plot.getHeight() * 0.72f);
        g.setGradientFill (juce::ColourGradient (ui::mint.withAlpha (0.0f), 0.0f, band.getY(),
                                                 ui::mint.withAlpha (0.30f * (1.0f - tonalShare)), 0.0f, band.getBottom(), false));
        g.fillRect (band);
    }

    // The lines: as wide as the width in cents, at least a hairline
    if (tonalShare > 0.0f)
    {
        const float pixelsPerCent = plot.getWidth() / (float) (1200.0 * std::log2 (highHz / lowHz));
        const float w = juce::jmax (hair (g), widthCents * pixelsPerCent);
        for (const auto& line : lines)
        {
            const bool chord = line.harmonic == 1;
            const float height = chord ? 0.86f : 0.62f * std::pow ((float) line.harmonic, -0.32f);
            const float x = xOf (line.hz, plot);
            const auto r = Rectangle<float> (x - 0.5f * w, plot.getBottom() - height * plot.getHeight(), w, height * plot.getHeight());
            g.setColour ((chord ? ui::orange : ui::mint).withAlpha ((chord ? 0.95f : 0.75f) * tonalShare));
            g.fillRect (r);
        }
    }

    // Where the loop plays now
    if (playing && position >= 0.0f)
    {
        const float x = plot.getX() + juce::jlimit (0.0f, 1.0f, position) * plot.getWidth();
        g.setColour (ui::legend.withAlpha (0.85f));
        g.fillRoundedRectangle (Rectangle<float> (x - 3.0f, area.getBottom() - 6.0f, 6.0f, 3.0f), 1.5f);
    }
}

//==============================================================================
ResponseView::ResponseView (FilterlaborProcessor& p, const OutputSpectrum& fft)
    : spectrum (fft), proc (p),
      cutoffParam (parameter (p, "cutoff")), resParam (parameter (p, "resonance")), satParam (parameter (p, "saturation")),
      cutoffAttach (cutoffParam, [this] (float v) { cutoff = v; repaint(); }),
      resAttach (resParam, [this] (float v) { resonance = v; repaint(); }),
      satAttach (satParam, [this] (float v) { saturation = v; repaint(); })
{
    cutoffAttach.sendInitialUpdate();
    resAttach.sendInitialUpdate();
    satAttach.sendInitialUpdate();
}

Rectangle<float> ResponseView::plot() const
{
    return getLocalBounds().toFloat().withTrimmedTop (34.0f);
}

float ResponseView::freqToX (double hz) const
{
    const auto p = plot();
    return p.getX() + p.getWidth() * (float) (std::log10 (hz / 20.0) / 3.0);
}

double ResponseView::xToFreq (float x) const
{
    const auto p = plot();
    return 20.0 * std::pow (1000.0, (double) ((x - p.getX()) / p.getWidth()));
}

float ResponseView::dbToY (double db) const
{
    const auto p = plot();
    return juce::jlimit (p.getY() + 4.0f, p.getBottom(), p.getY() + p.getHeight() * (float) ((24.0 - db) / 72.0));
}

// Small-signal curve of the active cell. Use the same input compensation as the audio path.
double ResponseView::responseDb (double hz) const
{
    const auto displayCell = proc.currentFilter();
    const double displayRate = (proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0) * (1 << FilterlaborProcessor::oversamplingStages);
    const double displayRes = fmodel::curveResonance (displayCell, resonance, saturation);
    const double displayGain = fmodel::inputGain (displayCell, displayRes, saturation, proc.apvts.getRawParameterValue ("bassComp")->load());
    const double mag = displayGain * fmodel::magnitude (displayCell, hz, cutoff, displayRes, saturation, displayRate);
    return 20.0 * std::log10 (juce::jmax (1.0e-6, mag));
}

OutputSpectrum::OutputSpectrum()
    : fftData ((size_t) fftSize * 2, 0.0f), fftRight ((size_t) fftSize * 2, 0.0f), spectrumDb ((size_t) fftSize / 2, -120.0f),
      recentRight ((size_t) fftSize, 0.0f), incomingRight ((size_t) FilterlaborProcessor::scopeSize, 0.0f),
      recent ((size_t) fftSize, 0.0f), incoming ((size_t) FilterlaborProcessor::scopeSize, 0.0f)
{
}

void OutputSpectrum::update (FilterlaborProcessor& proc)
{
    // pick up new samples and place them in your own ring, build the window for the FFT from them
    const int fresh = proc.readScope (incoming.data(), incomingRight.data(), (int) incoming.size());
    if (fresh == 0)
    {
        // Bridging short pauses between host blocks, keep the host at work, letting the last image fade out instead
        // of permanently freezing it.
        if (idleTicks >= 42 || ++idleTicks <= 3) return;
        std::fill (recent.begin(), recent.end(), 0.0f);
        std::fill (recentRight.begin(), recentRight.end(), 0.0f);
    }
    else
        idleTicks = 0;
    for (int i = 0; i < fresh; ++i)
    {
        recent[(size_t) recentPos] = incoming[(size_t) i];
        recentRight[(size_t) recentPos] = incomingRight[(size_t) i];
        recentPos = (recentPos + 1) & (fftSize - 1);
    }
    // transform both channels individually and average the power: a signal only on the right or in phase opposition
    // does not come out of the picture (for the same channels, the same results as before with left alone)
    for (int ch = 0; ch < 2; ++ch)
    {
        auto& data = ch == 0 ? fftData : fftRight;
        const auto& source = ch == 0 ? recent : recentRight;
        for (int i = 0; i < fftSize; ++i)
            data[(size_t) i] = source[(size_t) ((recentPos + i) & (fftSize - 1))];
        std::fill (data.begin() + fftSize, data.end(), 0.0f);
        window.multiplyWithWindowingTable (data.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (data.data());
    }

    // One-sided amplitude spectrum: the window of JUCE is already normalized to mean 1, a sine with full drive is
    // thus 0 dB
    const float norm = 2.0f / (float) fftSize;
    for (size_t i = 0; i < spectrumDb.size(); ++i)
    {
        const float both = std::sqrt (0.5f * (fftData[i] * fftData[i] + fftRight[i] * fftRight[i]));
        const float db = juce::Decibels::gainToDecibels (both * norm, -120.0f);
        spectrumDb[i] = juce::jmax (db, spectrumDb[i] - 2.5f);     // faster rise, soft fall
    }

    // Connect deep FFT bins individually, taking the maximum in heights per column so that narrow peaks between two
    // pixels are preserved.
    const double binHz = (proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0) / fftSize;
    trace.clear();
    float x = 0.0f, peak = -120.0f;
    bool started = false;
    for (size_t i = 1; i < spectrumDb.size(); ++i)
    {
        const double hz = (double) i * binHz;
        if (hz + binHz < 20.0) continue;
        const float next = (float) (std::log10 (hz / 20.0) / 3.0);
        if (! started)
        {
            trace.startNewSubPath (0.0f, yForDb (spectrumDb[i]));
            x = juce::jmax (0.0f, next);
            started = true;
        }
        else if (next - x >= 1.0f / 680.0f)
        {
            trace.lineTo (x, yForDb (peak));
            x = next;
            peak = -120.0f;
        }
        peak = juce::jmax (peak, spectrumDb[i]);
        if (hz >= 20000.0) break;
    }
    if (started) trace.lineTo (x, yForDb (peak));
}

void OutputSpectrum::draw (Graphics& g, Rectangle<float> p) const
{
    if (trace.isEmpty()) return;
    const auto scale = juce::AffineTransform::scale (p.getWidth(), p.getHeight()).translated (p.getX(), p.getY());
    auto fill = trace;
    fill.lineTo (trace.getCurrentPosition().x, 1.0f);
    fill.lineTo (0.0f, 1.0f);
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (ui::mint.withAlpha (0.49f), 0, p.getY(),
                                             ui::mint.withAlpha (0.025f), 0, p.getBottom(), false));
    g.fillPath (fill, scale);
    g.setColour (ui::mint.withAlpha (0.83f));
    g.strokePath (trace, juce::PathStrokeType (1.1f, juce::PathStrokeType::curved), scale);
}

void ResponseView::paint (Graphics& g)
{
    const auto p = plot();

    // Heading
    auto head = getLocalBounds().toFloat().withHeight (26.0f);
    g.setColour (ui::text);
    g.setFont (ui::font (17.0f, true));
    g.drawText (showSpectrum ? ui::translate ("Frequenzgang") : ui::translate ("Filter A · Frequenzgang"), head, Justification::centredLeft, false);

    displayBackground (g, p);
    g.saveState();
    roundedClip (g, p, 16);
    if (showSpectrum) spectrum.draw (g, p);
    g.setColour (ui::grid);
    for (int i = 1; i < 10; ++i)
        g.fillRect (0.0f, p.getY() + p.getHeight() * (float) i * 0.1f, p.getWidth(), 0.7f);
    for (int base : { 10, 100, 1000, 10000 })
        for (int k = 2; k < 10 && base * k < 20000; ++k)
            g.fillRect (freqToX (base * k), p.getY(), 0.7f, p.getHeight());
    g.setFont (ui::font (12.0f, true));
    for (const auto& mark : { std::pair<double, const char*> { 100.0, "100 Hz" }, { 1000.0, "1 kHz" }, { 10000.0, "10 kHz" } })
    {
        const float x = freqToX (mark.first);
        g.setColour (ui::grid);
        g.fillRect (x, p.getY(), 1.0f, p.getHeight());
        g.setColour (ui::legend);
        g.drawText (mark.second, Rectangle<float> (x - 30.0f, p.getBottom() - 22.0f, 60.0f, 14.0f), Justification::centred, false);
    }
    const float zeroY = dbToY (0.0);
    g.setColour (Colour (0x60ffffff));
    for (float x = p.getX(); x < p.getRight(); x += 8.0f)
        g.fillRect (x, zeroY, 3.0f, 1.0f);
    g.setColour (ui::legend);
    g.drawText ("0 dB", Rectangle<float> (p.getX() + 6.0f, zeroY - 16.0f, 40.0f, 14.0f), Justification::centred, false);

    // Filter curve
    juce::Path curve;
    curve.startNewSubPath (p.getX(), dbToY (responseDb (xToFreq (p.getX()))));
    for (float x = p.getX() + 2.0f; x <= p.getRight() + 0.5f; x += 2.0f)
        curve.lineTo (x, dbToY (responseDb (xToFreq (x))));
    g.setColour (ui::orange.withAlpha (0.045f));
    g.strokePath (curve, juce::PathStrokeType (12.0f));
    g.setColour (ui::orange.withAlpha (0.08f));
    g.strokePath (curve, juce::PathStrokeType (8.0f));
    g.setColour (ui::orange);
    g.strokePath (curve, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Drone: the cutoff moves around the control position, the mark shows where it stands.
    // In the effect version, the same applies to the input, even when the drone is switched off.
    const bool droneRuns = proc.apvts.getRawParameterValue ("droneOn")->load() > 0.5f;
    const bool inputRuns = proc.isEffect() && proc.apvts.getRawParameterValue ("inputOn")->load() > 0.5f;
    if (droneRuns || inputRuns)
    {
        const float live = proc.drone.cutoffNow.load (std::memory_order_relaxed);
        if (live > 20.0f)
        {
            const float x = freqToX ((double) juce::jlimit (20.0f, 20000.0f, live));
            g.setColour (ui::mint.withAlpha (0.8f));
            for (float y = p.getY() + 6.0f; y < p.getBottom(); y += 7.0f)
                g.fillRect (x, y, 1.5f, 4.0f);
            g.setFont (ui::font (12.0f, true));
            const bool left = x + 116 > p.getRight();
            g.drawText ((droneRuns ? "Drone " : "Filter ") + ui::format (live, "Hz"),
                        Rectangle<float> (left ? x - 116 : x + 6, p.getY() + 6, 110, 14),
                        left ? Justification::centredRight : Justification::centredLeft, false);
        }
    }

    // Grip on the summit
    const juce::Point<float> handle (freqToX ((double) cutoff), dbToY (responseDb ((double) cutoff)));
    g.setColour (ui::orange.withAlpha (0.35f));
    g.fillRect (handle.x, handle.y, 1.0f, p.getBottom() - handle.y);
    g.setColour (ui::orange.withAlpha (dragging ? 0.32f : 0.18f));
    g.fillEllipse (Rectangle<float> (34.0f, 34.0f).withCentre (handle));
    g.setColour (ui::screen);
    g.fillEllipse (Rectangle<float> (15.0f, 15.0f).withCentre (handle));
    g.setColour (ui::orange);
    g.drawEllipse (Rectangle<float> (15.0f, 15.0f).withCentre (handle), 2.5f);

    g.restoreState();
}

void ResponseView::setFromMouse (const juce::MouseEvent& e)
{
    // relative to the point of gripping: a click without movement leaves both values as they are
    const auto p = plot();
    const float dx = (e.position.x - grabPoint.x) / p.getWidth();
    const float dy = (e.position.y - grabPoint.y) / p.getHeight();

    cutoffAttach.setValueAsPartOfGesture (juce::jlimit (20.0f, 20000.0f, grabCutoff * std::pow (1000.0f, dx)));
    resAttach.setValueAsPartOfGesture (juce::jlimit (0.0f, 1.0f, grabResonance - dy / 0.6f));
}

void ResponseView::mouseDown (const juce::MouseEvent& e)
{
    if (! plot().contains (e.position))
        return;

    dragging = true;
    grabPoint = e.position;
    grabCutoff = cutoff;
    grabResonance = resonance;
    cutoffAttach.beginGesture();
    resAttach.beginGesture();
    repaint();
}

void ResponseView::mouseDrag (const juce::MouseEvent& e)    { if (dragging) setFromMouse (e); }

void ResponseView::mouseUp (const juce::MouseEvent&)
{
    if (dragging)
    {
        cutoffAttach.endGesture();
        resAttach.endGesture();
    }
    dragging = false;
    repaint();
}

void ResponseView::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (plot().contains (e.position) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

//==============================================================================
EnvelopeView::EnvelopeView (FilterlaborProcessor& p, const char* prefix, Colour c) : colour (c)
{
    size_t i = 0;
    for (auto suffix : { "Attack", "Decay", "Sustain", "Release" })
        params[i++] = &parameter (p, (String (prefix) + suffix).toRawUTF8());
}

juce::Point<float> EnvelopeView::node (int stage) const
{
    // Time axes as in the rotary controls. The duration of the holding phase determines the key.
    const auto r = getLocalBounds().toFloat().reduced (9, 8);
    const float sustain = 1.0f - params[2]->getValue();
    const float v = params[(size_t) stage]->getValue();
    switch (stage)
    {
        case 0: return r.getRelativePoint (0.03f + 0.21f * v, 0.0f);
        case 1: return r.getRelativePoint (0.29f + 0.21f * v, sustain);
        case 2: return r.getRelativePoint (0.65f, sustain);
        default: return r.getRelativePoint (0.79f + 0.21f * v, 1.0f);
    }
}

int EnvelopeView::nearest (float x) const
{
    for (int i = 0; i < 3; ++i)
        if (x < (node (i).x + node (i + 1).x) * 0.5f) return i;
    return 3;
}

void EnvelopeView::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (nearest (e.position.x) == 2 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::LeftRightResizeCursor);
}

void EnvelopeView::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isLeftButtonDown() || e.getNumberOfClicks() > 1) return;
    grabbed = nearest (e.position.x);
    auto& p = *params[(size_t) grabbed];
    startValue = p.getValue();
    p.beginChangeGesture();
    repaint();
}

void EnvelopeView::mouseDrag (const juce::MouseEvent& e)
{
    if (grabbed < 0) return;
    const auto r = getLocalBounds().toFloat().reduced (9, 8);
    const float delta = grabbed == 2 ? -(float) e.getDistanceFromDragStartY() / r.getHeight()
                                     : (float) e.getDistanceFromDragStartX() / (0.21f * r.getWidth());
    params[(size_t) grabbed]->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, startValue + delta));
}

void EnvelopeView::mouseUp (const juce::MouseEvent&)
{
    if (grabbed >= 0) params[(size_t) grabbed]->endChangeGesture();
    grabbed = -1;
    repaint();
}

void EnvelopeView::mouseDoubleClick (const juce::MouseEvent& e)
{
    auto& p = *params[(size_t) nearest (e.position.x)];
    p.beginChangeGesture();
    p.setValueNotifyingHost (p.getDefaultValue());
    p.endChangeGesture();
}

void EnvelopeView::paint (Graphics& g)
{
    displayBackground (g, getLocalBounds().toFloat(), 13);
    const auto r = getLocalBounds().toFloat().reduced (9, 8);
    juce::Path line;
    line.startNewSubPath (r.getBottomLeft());
    for (int i = 0; i < 4; ++i)
    {
        const auto pt = node (i);
        line.lineTo (pt);
        g.setColour (colour.withAlpha (0.25f));
        g.drawVerticalLine (juce::roundToInt (pt.x), r.getY(), r.getBottom());
        g.setColour (colour);
        const float d = i == grabbed ? 10.0f : 6.5f;
        g.fillEllipse (Rectangle<float> (d, d).withCentre (pt));
    }
    g.strokePath (line, juce::PathStrokeType (1.7f));
    line.closeSubPath();
    g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.34f), 0, r.getY(), colour.withAlpha (0.02f), 0, r.getBottom(), false));
    g.fillPath (line);
}

//==============================================================================
CircuitView::CircuitView (FilterlaborProcessor& p)
    : proc (p),
      slopeAttach (parameter (p, "slope"), [this] (float) { repaint(); })
{
    slopeAttach.sendInitialUpdate();
}

CircuitView::Layout CircuitView::layout() const
{
    auto r = getLocalBounds().toFloat().reduced (6, 0).withTrimmedTop (34.0f).withHeight (78);
    const float small = 60.0f, mid = 75.0f, gap = 10.0f;
    const float big = (r.getWidth() - 2 * small - mid - 6 * gap) * 0.25f;

    Layout l;
    float x = r.getX();
    l.in = { x, r.getY(), small, r.getHeight() };       x += small + gap;
    l.drive = { x, r.getY(), mid, r.getHeight() };      x += mid + gap;
    for (auto& s : l.stage)
    {
        s = { x, r.getY(), big, r.getHeight() };
        x += big + gap;
    }
    l.out = { x, r.getY(), small, r.getHeight() };
    return l;
}

bool CircuitView::updateMeters()
{
    const auto cell = proc.currentFilter();
    bool changed = cell.model != shownCell.model || cell.type != shownCell.type || cell.slope != shownCell.slope;
    shownCell = cell;
    for (size_t i = 0; i < 4; ++i)
    {
        const float target = proc.stageSat[i].load (std::memory_order_relaxed);
        const float next = target > glow[i] ? target : glow[i] + 0.25f * (target - glow[i]);
        changed = changed || std::abs (next - glow[i]) > 0.002f;
        glow[i] = next;
    }

    // Drive and feedback stand as a number in the circuit: even without sound (no saturation) follow
    const float res   = proc.apvts.getRawParameterValue ("resonance")->load();
    const float drive = proc.apvts.getRawParameterValue ("drive")->load();
    if (res != shownRes || drive != shownDrive)
    {
        shownRes = res;
        shownDrive = drive;
        changed = true;
    }

    // Effect version: tip at the input (falling slowly), in whole dB, so not to redraw every little thing
    if (proc.isEffect())
    {
        const float peak = proc.inPeak.load (std::memory_order_relaxed);
        // When dropping, never fall below the current level, otherwise the display commutes.
        inShown = juce::jmax (peak, inShown * 0.93f);
        const int dbNow = inShown > 1.0e-4f ? juce::roundToInt (juce::Decibels::gainToDecibels (inShown)) : -100;
        if (dbNow != inShownDb)
        {
            inShownDb = dbNow;
            changed = true;
        }
    }

    if (changed)
        repaint();
    return changed;
}

void CircuitView::paint (Graphics& g)
{
    const auto l = layout();
    const float res   = proc.apvts.getRawParameterValue ("resonance")->load();
    const float drive = proc.apvts.getRawParameterValue ("drive")->load();

    auto head = getLocalBounds().toFloat().withHeight (26.0f);
    g.setColour (ui::text);
    g.setFont (ui::font (17.0f, true));
    const auto cell = proc.currentFilter();
    if (cell.type != fmodel::lowPass || cell.model >= fmodel::stateVariable)
    {
        // Only a cascade low pass is a simple tap. Show actual response choices for other cells.
        g.drawText (fmodel::modelName (cell.model), head, Justification::centredLeft);
        g.setColour (ui::muted);
        g.setFont (ui::font (13));
        g.drawText (ui::translate ("Resonanz") + "  " + ui::format (res, "%"), head, Justification::centredRight);
        auto draw = [&] (Rectangle<float> r, const String& title, const String& value, bool selected)
        {
            raised (g, r, 17, 5);
            if (selected)
            {
                g.setColour (ui::amber);
                g.drawRoundedRectangle (r, 17, 1.75f);
            }
            g.setColour (selected ? ui::orangeText : ui::text);
            g.setFont (ui::font (14, true));
            g.drawText (title, r.withTrimmedBottom (19), Justification::centred);
            g.setColour (ui::muted);
            g.setFont (ui::font (12.5f));
            g.drawText (value, r.withTrimmedTop (22), Justification::centred);
        };
        draw (l.in, "IN", proc.isEffect() ? (inShownDb > -80 ? String (inShownDb) + " dB" : ui::translate ("still")) : String(), false);
        draw (l.drive, "Drive", ui::format (drive, "dB"), false);
        draw (l.out, "OUT", "", false);
        for (int i = 0; i < 4; ++i)
        {
            if (! fmodel::has (cell.model, cell.type, i)) continue;
            const auto r = l.stage[(size_t) i];
            draw (r, fmodel::displayResponse ({ cell.model, cell.type, i }),
                  fmodel::phaseRow (cell.model) ? layerui::local ("Stufen", "Stages") : layerui::local ("dB / Okt.", "dB / oct"),
                  i == cell.slope);
        }
        if (fmodel::usesSaturation (cell.model))
        {
            auto bar = l.stage[0].getUnion (l.stage[3]).translated (0, 99).withHeight (8);
            meter (g, bar, *std::max_element (glow.begin(), glow.end()));
        }
        return;
    }
    g.drawText (ui::translate ("Schaltung"), head, Justification::centredLeft, false);
    g.setColour (ui::muted);
    g.setFont (ui::font (13.0f));
    g.drawText (ui::translate ("Stufe anklicken, um den Abgriff zu wählen"),
                head.withTrimmedLeft (102.0f), Justification::centredLeft, false);

    // Compounds
    const float midY = l.in.getCentreY();
    g.setColour (ui::line);
    g.fillRect (l.in.getRight(), midY - 1.0f, l.out.getX() - l.in.getRight(), 2.0f);

    // feedback: from the output of the fourth stage back before the first
    const float tapX = 0.5f * (l.stage[3].getRight() + l.out.getX());
    const float retX = 0.5f * (l.drive.getRight() + l.stage[0].getX());
    const float railY = l.in.getBottom() + 25.0f;
    juce::Path rail;
    rail.startNewSubPath (tapX, midY);
    rail.lineTo (tapX, railY - 10.0f);
    rail.quadraticTo (tapX, railY, tapX - 10.0f, railY);
    rail.lineTo (retX + 10.0f, railY);
    rail.quadraticTo (retX, railY, retX, railY - 10.0f);
    rail.lineTo (retX, midY);
    g.setColour (ui::amber);
    g.strokePath (rail, juce::PathStrokeType (2.0f));
    g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre ({ tapX, midY }));
    g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre ({ retX, midY }));

    const auto chipText = ui::translate ("Rückkopplung ") + ui::format (res, "%");
    auto chip = Rectangle<float> (150.0f, 26.0f).withCentre ({ 0.5f * (tapX + retX), railY });
    g.setColour (ui::theme.chip);
    g.fillRoundedRectangle (chip, 13.0f);
    g.setColour (ui::amber);
    g.drawRoundedRectangle (chip, 13.0f, 1.0f);
    g.setColour (ui::theme.chipText);
    g.setFont (ui::font (13.0f, true));
    g.drawText (chipText, chip, Justification::centred, false);

    auto box = [&g] (Rectangle<float> r, const String& title, const String& sub = {})
    {
        raised (g, r, 17, 5);
        g.setColour (ui::text);
        g.setFont (ui::font (14.0f, true));
        g.drawText (title, sub.isEmpty() ? r : r.withTrimmedBottom (19), Justification::centred, false);
        g.setColour (ui::muted);
        g.setFont (ui::font (12.5f));
        g.drawText (sub, r.withTrimmedTop (22), Justification::centred, false);
    };
    box (l.in, "IN", proc.isEffect() ? (inShownDb > -80 ? String (inShownDb) + " dB" : ui::translate ("still")) : String());
    box (l.drive, "Drive", ui::format (drive, "dB"));
    box (l.out, "OUT");

    for (int i = 0; i < 4; ++i)
    {
        const auto r = l.stage[(size_t) i];
        const float sat = juce::jlimit (0.0f, 1.0f, glow[(size_t) i]);
        const bool tap = i == cell.slope;
        raised (g, r, 17, 5);
        if (tap)
        {
            g.setColour (ui::amber);
            g.drawRoundedRectangle (r, 17, 1.75f);
        }
        auto inner = r.reduced (5, 6);
        g.setColour (ui::text);
        g.setFont (ui::font (14.0f, true));
        g.drawText (ui::translate ("Stufe ") + String (i + 1), inner.removeFromTop (17), Justification::centred, false);
        g.setColour (tap ? ui::orangeText : ui::muted);
        g.setFont (ui::font (12.5f, tap));
        g.drawText (String (6 * (i + 1)) + " dB" + (tap ? ui::translate (" Abgriff") : ""), inner.removeFromTop (17), Justification::centred, false);
        inner.removeFromTop (5);
        meter (g, inner.removeFromTop (7).reduced (6, 0), sat);
        g.setColour (ui::muted);
        g.setFont (ui::font (11.5f));
        g.drawText (ui::translate ("Sättigung ") + String (juce::roundToInt (100 * sat)) + " %",
                    inner, Justification::centredBottom, false);
    }
}

void CircuitView::mouseDown (const juce::MouseEvent& e)
{
    const auto l = layout();
    const auto cell = proc.currentFilter();
    for (int i = 0; i < 4; ++i)
        if (fmodel::has (cell.model, cell.type, i) && l.stage[(size_t) i].contains (e.position))
            slopeAttach.setValueAsCompleteGesture ((float) i);
}

//==============================================================================
DroneLanes::DroneLanes (FilterlaborProcessor& p) : proc (p)
{
    static const char* ids[] = { "droneL1", "droneL2", "droneL3", "droneL4", "droneL5" };
    for (auto* id : ids)
        addAndMakeVisible (levels.add (new ParamBar (parameter (p, id), {}, "%", 0)));

    static const char* sourceIds[] = { "droneSrc1", "droneSrc2", "droneSrc3", "droneSrc4", "droneSrc5" };
    const juce::StringArray sourceNames { "Klassisch", "Schwarm", ui::U ("Obertöne"), "Atem", "Chor", "Klangschale",
                                          "Granular", "Wavetable", "FM", "Resonator", "Pulsar", "Spectral Freeze" };
    for (int i = 0; i < 5; ++i)
    {
        auto* menu = sources.add (new ChoiceDrop (parameter (p, sourceIds[i]), sourceNames, ui::cyan));
        menu->extend (*p.apvts.getParameter ("genMode" + String (i + 1)), [this, i] { editLayer (i); });
        addAndMakeVisible (menu);
        auto* button = edit.add (new TextKnob ("Edit"));
        button->onClick = [this, i] { editLayer (i); };
        addAndMakeVisible (button);
    }
    addChildComponent (master.add (new ParamBar (parameter (p, "cutoff"), "Cutoff", "Hz", 76)));
    addChildComponent (master.add (new ParamBar (parameter (p, "resonance"), "Resonanz", "%", 76)));
    addChildComponent (master.add (new ParamBar (parameter (p, "droneLevel"), "Drone", "dB", 76)));
}

DroneLanes::~DroneLanes() = default;

void DroneLanes::refreshLanguage()
{
    if (editor) editLayer (editing);
}

void DroneLanes::editLayer (int i)
{
    editing = i;
    editor = std::make_unique<LayerEditor> (proc, i);
    addAndMakeVisible (*editor);
    if (onLayout) onLayout();
    resized();
    repaint();
}

void DroneLanes::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < 5; ++i)
        if (lane (i).contains (e.getPosition())) { editLayer (i); return; }
}

Rectangle<int> DroneLanes::lane (int i) const
{
    if (expanded()) return { 16, 51 + 106 * i, 274, 94 };
    const int h = getHeight() / 5;
    return { 0, i * h, getWidth(), h - 6 };
}

void DroneLanes::resized()
{
    for (int i = 0; i < levels.size(); ++i)
    {
        const auto r = lane (i);
        edit[i]->setLit (editing == i && expanded());
        if (expanded())
        {
            levels[i]->setBounds (r.getX() + 5, r.getY() + 57, 264, 31);
            sources[i]->setBounds (r.getX() + 6, r.getY() + 24, 200, 33);
            edit[i]->setBounds (r.getX() + 210, r.getY() + 24, 58, 33);
        }
        else
        {
            levels[i]->setBounds (r.withTrimmedLeft (128).withWidth (210).withHeight (28));
            edit[i]->setBounds (r.getX() + 284, r.getBottom() - 30, 55, 33);
            sources[i]->setBounds (r.withWidth (280).withTrimmedTop (r.getHeight() - 26).reduced (0, 1));
        }
    }
    for (int i = 0; i < master.size(); ++i)
    {
        master[i]->setVisible (expanded());
        master[i]->setBounds (20, 615 + 34 * i, 266, 30);
    }
    if (editor) editor->setBounds (getLocalBounds().withTrimmedLeft (320));
}

void DroneLanes::tick()
{
    if (editor)
    {
        if (! editor->isVisible())
        {
            editor.reset();
            editing = -1;
            if (onLayout) onLayout();
            resized();
        }
        else if (editor->sourceChanged()) editLayer (editing);
        else editor->refresh();
    }
    if (++divider < 4) return;
    divider = 0;

    for (size_t i = 0; i < 5; ++i)
    {
        history[i][(size_t) head] = proc.drone.layerNow[i].load (std::memory_order_relaxed);
        shown[i] = proc.drone.intervalNow[i].load (std::memory_order_relaxed);
    }
    head = (head + 1) % historySize;
    filled = juce::jmin (filled + 1, (int) historySize);
    repaint();
}

void DroneLanes::paint (Graphics& g)
{
    const bool ensemble = parameter (proc, "droneEnsemble").getValue() > 0.5f;
    const int root = 24 + 12 * (int) proc.apvts.getRawParameterValue ("droneOct")->load()
                        + (int) proc.apvts.getRawParameterValue ("droneRoot")->load();
    const int latest = (head + historySize - 1) % historySize;
    if (expanded())
    {
        g.fillAll (ui::ground);
        g.setColour (ui::panel);
        g.fillRoundedRectangle (0, 0, 306, (float) getHeight(), 15);
        g.setColour (ui::text);
        g.setFont (ui::font (16, true));
        g.drawText (ui::translate ("Schichten"), 21, 7, 265, 36, Justification::centredLeft);
        g.drawText ("Master", 21, 581, 265, 30, Justification::centredLeft);
        for (int i = 0; i < 5; ++i)
        {
            auto r = lane (i).toFloat();
            const auto ink = i == editing ? ui::tealText : ui::muted;
            g.setColour (i == editing ? ui::cyan.withAlpha (.11f) : ui::ground.withAlpha (.58f));
            g.fillRoundedRectangle (r, 9);
            g.setColour (i == editing ? ui::cyan : ui::line);
            g.drawRoundedRectangle (r, 9, 1);
            auto top = r.reduced (10, 3).withHeight (21);
            g.setFont (ui::mono (12));
            g.setColour (ink);
            g.drawText ("0" + String (i + 1), top.removeFromLeft (26), Justification::centredLeft);
            g.setFont (ui::font (14, true));
            g.setColour (ui::text);
            g.drawText (ui::translate (layerui::layers[i]), top.removeFromLeft (98), Justification::centredLeft);
            g.setColour (ink);
            g.setFont (ui::mono (12));
            g.drawText (juce::MidiMessage::getMidiNoteName (root + shown[i], true, true, 4), top.removeFromRight (45), Justification::centredRight);
            auto rail = top.withSizeKeepingCentre (89, 4);
            g.setColour (ui::line);
            g.fillRoundedRectangle (rail, 2);
            g.setColour (ui::cyan);
            g.fillRoundedRectangle (rail.withWidth (rail.getWidth() * juce::jlimit (0.0f, 1.0f, history[i][latest])), 2);
        }
        return;
    }
    int lead = -1;
    if (ensemble)
        for (int i = 2; i < 5; ++i)
            if (history[i][latest] > (lead < 0 ? 0.01f : history[lead][latest]))
                lead = i;

    // The fifth layer was called "air" until 14.12.2026: since there is the control "air", it is called "top"
    static const char* names[] = { "Sub", "Grund", "Mitte", "Hoch", "Spitze" };
    for (int i = 0; i < 5; ++i)
    {
        auto r = lane (i).toFloat();

        const auto colour = lead == i ? ui::orange : ui::mint;
        g.setColour (lead == i ? ui::orangeText : ui::text);
        g.setFont (ui::font (13.0f, true));
        const auto top = r.withHeight (28.0f);
        g.drawText (ui::translate (names[i]), top.withWidth (60.0f), Justification::centredLeft, false);

        const int st = shown[(size_t) i];
        g.setColour (ui::muted);
        g.setFont (ui::mono (11.5f));
        const auto pitch = ensemble ? (history[i][latest] > 0.001f ? juce::MidiMessage::getMidiNoteName (root + st, true, true, 4) : ui::U ("–"))
                                    : (st > 0 ? "+" : "") + String (st) + " st";
        g.drawText (pitch, top.withTrimmedLeft (60.0f).withWidth (62.0f), Justification::centredLeft, false);

        // Course of the last seconds
        const auto trace = r.withTrimmedLeft (350.0f);
        displayBackground (g, trace, 12);

        if (filled > 1)
        {
            juce::Path path;
            const auto area = trace.reduced (6.0f, 5.0f);
            const int count = ensemble ? historySize : 180;
            const int first = juce::jmax (0, filled - count);
            for (int n = first; n < filled; ++n)
            {
                const float v = history[(size_t) i][(size_t) ((head - filled + n + historySize * 2) % historySize)];
                const float x = area.getRight() - area.getWidth() * (float) (filled - 1 - n) / (float) (count - 1);
                const float y = area.getBottom() - area.getHeight() * juce::jlimit (0.0f, 1.0f, v);
                if (n == first)
                    path.startNewSubPath (x, y);
                else
                    path.lineTo (x, y);
            }
            if (ensemble)
            {
                auto fill = path;
                fill.lineTo (area.getRight(), area.getBottom());
                fill.lineTo (path.getBounds().getX(), area.getBottom());
                fill.closeSubPath();
                g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.46f), 0, area.getY(),
                                                         colour.withAlpha (0.03f), 0, area.getBottom(), false));
                g.fillPath (fill);
            }
            g.setColour (colour.withAlpha (0.85f));
            g.strokePath (path, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            const auto end = path.getCurrentPosition();
            g.setColour (colour);
            g.fillEllipse (Rectangle<float> (7.0f, 7.0f).withCentre (end));
        }
    }
}

//==============================================================================
ReverbView::ReverbView (FilterlaborProcessor& p) : proc (p) {}

void ReverbView::tick()
{
    const auto now = proc.currentReverbParams();
    const float target = proc.reverbLevel.load (std::memory_order_relaxed);
    const float next = target > level ? target : level + 0.2f * (target - level);

    const bool changed = first || now.mix != shown.mix || now.mode != shown.mode || now.decay != shown.decay || now.size != shown.size
                      || now.dampHz != shown.dampHz || now.lowCutHz != shown.lowCutHz || now.freeze != shown.freeze
                      || now.shimmer != shown.shimmer || now.pitch != shown.pitch || now.preDelayMs != shown.preDelayMs;
    if (changed || std::abs (next - level) > 0.002f)
    {
        first = false;
        shown = now;
        level = next;
        repaint();
    }
}

void ReverbView::paint (Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    auto meterRow = area.removeFromBottom (22.0f);
    const auto p = area.withTrimmedBottom (6.0f);

    displayBackground (g, p);
    g.saveState();
    roundedClip (g, p, 16);

    // Axes: frequency 20 Hz to 20 kHz, reverberation time 0.1 to 100 s, both logarithmic
    auto xOf = [p] (double hz)      { return p.getX() + p.getWidth() * (float) (std::log10 (hz / 20.0) / 3.0); };
    auto yOf = [p] (double seconds) { return p.getBottom() - p.getHeight() * (float) juce::jlimit (0.0, 1.0, std::log10 (juce::jmax (0.1, seconds) / 0.1) / 3.0); };

    const std::pair<double, const char*> hzMarks[] = { { 100.0, "100 Hz" }, { 1000.0, "1 kHz" }, { 10000.0, "10 kHz" } };
    const std::pair<double, const char*> timeMarks[] = { { 1.0, "1 s" }, { 10.0, "10 s" }, { 100.0, "100 s" } };
    g.setColour (ui::grid);
    for (const auto& mark : hzMarks)
        g.fillRect (xOf (mark.first), p.getY(), 1.0f, p.getHeight());
    for (const auto& mark : timeMarks)
        g.fillRect (p.getX(), yOf (mark.first), p.getWidth(), 1.0f);

    // Curve: same calculation as in the reverb itself (strengthening and damping per circulation)
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const bool active = shown.mix > 0.0f;
    juce::Path curve;
    bool started = false;
    for (float x = p.getX(); x <= p.getRight() + 0.5f; x += 3.0f)
    {
        const double hz = 20.0 * std::pow (1000.0, (double) ((x - p.getX()) / p.getWidth()));
        const float y = yOf (juce::jmin (100.0, Reverb::decayAt (shown, juce::jmin (hz, 0.45 * rate), rate)));
        if (! started)
            curve.startNewSubPath (x, y);
        else
            curve.lineTo (x, y);
        started = true;
    }
    juce::Path fill (curve);
    fill.lineTo (p.getRight(), p.getBottom());
    fill.lineTo (p.getX(), p.getBottom());
    fill.closeSubPath();
    g.saveState();
    g.reduceClipRegion (p.toNearestInt());
    g.setColour (ui::mint.withAlpha (active ? 0.12f : 0.05f));
    g.fillPath (fill);
    g.setColour (ui::mint.withAlpha (active ? 1.0f : 0.4f));
    g.strokePath (curve, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.restoreState();

    g.setColour (ui::legend);
    g.setFont (ui::font (12.0f));
    for (const auto& mark : hzMarks)
        g.drawText (mark.second, Rectangle<float> (xOf (mark.first) + 5.0f, p.getBottom() - 18.0f, 60.0f, 14.0f), Justification::centredLeft, false);
    for (const auto& mark : timeMarks)
        g.drawText (mark.second, Rectangle<float> (p.getX() + 6.0f, yOf (mark.first) + 2.0f, 50.0f, 14.0f), Justification::centredLeft, false);

    g.setColour (active ? ui::legend : ui::legend.withAlpha (0.82f));
    g.setFont (ui::mono (12.0f));
    static const char* intervals[] = { "+12", "+7", "+19", "-12" };
    String info = shown.freeze ? ui::translate ("Halten: der Hall steht") : ui::translate ("Nachhallzeit ") + ui::format (shown.decay, "s");
    if (shown.shimmer > 0.0f && ! shown.freeze)
        info << "   Shimmer " << intervals[juce::jlimit (0, 3, shown.pitch)] << " st, " << ui::format (shown.shimmer, "%");
    if (! active)
        info = ui::translate ("Hall-Mix aus · unten rechts aufdrehen oder oben ein Preset wählen");
    g.drawText (info, p.reduced (10.0f, 6.0f).withHeight (16.0f), Justification::centredRight, false);
    g.restoreState();

    // reverb level
    g.setColour (ui::muted);
    g.setFont (ui::font (11.0f));
    g.drawText (ui::translate ("Pegel des Halls"), meterRow.removeFromLeft (100.0f), Justification::centredLeft, false);
    const auto barArea = meterRow.withSizeKeepingCentre (meterRow.getWidth(), 6.0f);
    const float db = juce::Decibels::gainToDecibels (level, -60.0f);
    meter (g, barArea, (db + 60.0f) / 60.0f);
}

//==============================================================================
static const char* const eqTypeNames[Equalizer::numTypes] = { "Aus", "Low Cut", "Low Shelf", "Bell", "Notch", "Band Pass", "High Shelf", "High Cut" };

static void setRealValue (juce::RangedAudioParameter& p, float real)
{
    p.setValueNotifyingHost (p.convertTo0to1 (p.getNormalisableRange().snapToLegalValue (real)));
}

SmoothView::SmoothView (FilterlaborProcessor& owner, const OutputSpectrum& source)
    : proc (owner), spectrum (source)
{
    for (size_t i = 0; i < focus.size(); ++i)
        focus[i] = &parameter (proc, FilterlaborProcessor::focusIds[i]);
}

float SmoothView::xFor (float hz) const
{
    return getWidth() * std::log10 (hz / 20.0f) / 3.0f;
}

juce::Point<float> SmoothView::node (int i) const
{
    auto& p = *focus[(size_t) i];
    return { xFor (ResonanceControl::anchors[(size_t) i]),
             getHeight() * (0.32f - p.convertFrom0to1 (p.getValue()) * 0.016f) };
}

int SmoothView::hit (juce::Point<float> pos) const
{
    for (int i = 0; i < (int) focus.size(); ++i)
        if (node (i).getDistanceFrom (pos) < 18.0f) return i;
    return -1;
}

void SmoothView::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (hit (e.position) >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
}

void SmoothView::mouseDown (const juce::MouseEvent& e)
{
    grabbed = hit (e.position);
    if (grabbed < 0) return;
    auto& p = *focus[(size_t) grabbed];
    start = p.convertFrom0to1 (p.getValue());
    p.beginChangeGesture();
}

void SmoothView::mouseDrag (const juce::MouseEvent& e)
{
    if (grabbed < 0) return;
    setRealValue (*focus[(size_t) grabbed], start - e.getDistanceFromDragStartY() / (0.016f * getHeight()));
    repaint();
}

void SmoothView::mouseUp (const juce::MouseEvent&)
{
    if (grabbed >= 0) focus[(size_t) grabbed]->endChangeGesture();
    grabbed = -1;
    repaint();
}

void SmoothView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = hit (e.position);
    if (i < 0) return;
    auto& p = *focus[(size_t) i];
    p.beginChangeGesture();
    setRealValue (p, 0);
    p.endChangeGesture();
    repaint();
}

void SmoothView::paint (Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    displayBackground (g, area);
    roundedClip (g, area, 16);
    const float h = area.getHeight(), w = area.getWidth(), split = h * 0.61f;
    const auto blue = Colour (0xffa4caff);
    const auto cuts = proc.liveCuts();
    const float rate = (float) proc.getSampleRate();
    const bool active = parameter (proc, "resEnabled").getValue() > 0.5f && parameter (proc, "resSoften").getValue() > 0;
    spectrum.draw (g, area.withHeight (split));
    g.setColour (ui::grid);
    for (float f : { 50, 100, 200, 500, 1000, 2000, 5000, 10000 })
        g.drawVerticalLine ((int) xFor (f), 0, h);
    const float top = split + 44, step = (h - top - 20) / 14;
    g.setFont (ui::mono (12));
    for (int db : { 0, 3, 6, 9, 12 })
    {
        const float y = top + db * step;
        g.setColour (ui::grid);
        g.drawHorizontalLine ((int) y, 0, w);
        g.setColour (ui::legend);
        g.drawText (String (-db) + " dB", Rectangle<float> (10, y + 3, 56, 14), Justification::centredLeft);
    }
    ResonanceControl::Settings shape;
    for (size_t i = 0; i < focus.size(); ++i)
        shape.focus[i] = focus[i]->convertFrom0to1 (focus[i]->getValue());
    juce::Path sensitivity, reduction;
    for (int x = 0; x <= getWidth(); ++x)
    {
        const float hz = 20 * std::pow (1000.0f, x / w);
        const float y = h * (0.32f - 0.016f * shape.sensitivityDb (hz));
        const float db = (float) Equalizer::magnitudeDb (cuts, hz, rate > 0 ? rate : 48000);
        if (x == 0) { sensitivity.startNewSubPath (0, y); reduction.startNewSubPath (0, top); }
        else { sensitivity.lineTo ((float) x, y); reduction.lineTo ((float) x, top - db * step); }
    }
    g.setColour (ui::amber);
    g.strokePath (sensitivity, juce::PathStrokeType (2.0f));
    g.setColour (blue);
    g.strokePath (reduction, juce::PathStrokeType (2.0f));
    reduction.lineTo (w, top);
    reduction.closeSubPath();
    g.setColour (blue.withAlpha (0.32f));
    g.fillPath (reduction);
    for (int i = 0; i < (int) focus.size(); ++i)
    {
        const auto centre = node (i);
        g.setColour (ui::screen);
        g.fillEllipse (Rectangle<float> (24, 24).withCentre (centre));
        g.setColour (ui::amber);
        g.drawEllipse (Rectangle<float> (20, 20).withCentre (centre), 2);
        g.fillEllipse (Rectangle<float> (7, 7).withCentre (centre));
        g.setFont (ui::font (13, true));
        const float db = shape.focus[(size_t) i];
        if (i == grabbed || std::abs (db) >= 0.05f)
            g.drawText ((db > 0 ? "+" : "") + ui::format (db, "dB"),
                        Rectangle<float> (84, 18).withCentre (centre.translated (0, -25)), Justification::centred);
        g.setColour (ui::legend);
        g.drawText (ui::format (ResonanceControl::anchors[(size_t) i], "Hz"),
                    Rectangle<float> (86, 20).withCentre ({ centre.x, split - 13 }), Justification::centred);
    }
    g.setFont (ui::font (14, true));
    g.setColour (ui::amber);
    g.drawText (ui::translate ("Empfindlichkeit"), 15, 10, 240, 22, Justification::centredLeft);
    g.setColour (ui::mint);
    g.drawText (ui::translate ("●  Live-Ausgang"), getWidth()-180, 10, 164, 22, Justification::centredRight);
    g.setColour (ui::line);
    g.drawHorizontalLine ((int) split, 0, w);
    g.setColour (blue);
    g.drawText (ui::translate ("Dämpfung"), 15, (int) split+10, 160, 22, Justification::centredLeft);
    String status = active ? ui::format (0, "dB") : ui::translate ("Aus");
    if (active && cuts.on)
    {
        const auto& b = *std::min_element (cuts.bands.begin(), cuts.bands.end(),
            [] (const EqBand& a, const EqBand& other) { return a.gainDb < other.gainDb; });
        if (b.gainDb < -0.005f) status = ui::format (b.freq, "Hz") + "    " + ui::format (b.gainDb, "dB");
    }
    g.drawText (status, getWidth()-260, (int) split+10, 244, 22, Justification::centredRight);
}

EqView::EqView (FilterlaborProcessor& p, const OutputSpectrum& fft) : spectrum (fft), proc (p)
{
    for (int b = 0; b < Equalizer::numBands; ++b)
    {
        const String n (b + 1);
        freqParam[(size_t) b] = &parameter (p, ("eq" + n + "Freq").toRawUTF8());
        gainParam[(size_t) b] = &parameter (p, ("eq" + n + "Gain").toRawUTF8());
        qParam[(size_t) b]    = &parameter (p, ("eq" + n + "Q").toRawUTF8());
    }
}

Rectangle<float> EqView::plot() const       { return getLocalBounds().toFloat(); }

float EqView::xOf (double hz) const
{
    const auto p = plot();
    return p.getX() + p.getWidth() * (float) (std::log10 (juce::jlimit (20.0, 20000.0, hz) / 20.0) / 3.0);
}

double EqView::hzOf (float x) const
{
    const auto p = plot();
    return 20.0 * std::pow (1000.0, (double) juce::jlimit (0.0f, 1.0f, (x - p.getX()) / p.getWidth()));
}

float EqView::yOf (double db) const
{
    const auto p = plot();
    return p.getCentreY() - 0.5f * p.getHeight() * (float) (juce::jlimit (-1.25 * rangeDb, 1.25 * rangeDb, db) / rangeDb);
}

double EqView::dbOf (float y) const
{
    const auto p = plot();
    return rangeDb * (double) ((p.getCentreY() - y) / (0.5f * p.getHeight()));
}

juce::Point<float> EqView::node (int band) const
{
    const auto& b = shown.bands[(size_t) band];
    return { xOf (b.freq), yOf (Equalizer::hasGain (b.type) ? (double) b.gainDb : 0.0) };
}

int EqView::bandAt (juce::Point<float> at, float radius) const
{
    int best = -1;
    float bestDistance = radius;
    for (int b = 0; b < Equalizer::numBands; ++b)
    {
        if (shown.bands[(size_t) b].type == Equalizer::off) continue;
        const float d = node (b).getDistanceFrom (at);
        if (d <= bestDistance)
        {
            bestDistance = d;
            best = b;
        }
    }
    return best;
}

void EqView::tick()
{
    shown = proc.currentEqParams();
    repaint();  // the spectrum moves even with unchanged bands
}

void EqView::mouseDown (const juce::MouseEvent& e)
{
    tick();
    grabbed = bandAt (e.position, 16.0f);
    if (grabbed < 0)
        return;

    // grabbed relative: a click without movement does not change anything
    const auto& band = shown.bands[(size_t) grabbed];
    grabPoint = e.position;
    grabFreq = band.freq;
    grabGain = band.gainDb;
    grabHasGain = Equalizer::hasGain (band.type);
    freqParam[(size_t) grabbed]->beginChangeGesture();
    if (grabHasGain)
        gainParam[(size_t) grabbed]->beginChangeGesture();
    repaint();
}

void EqView::mouseDrag (const juce::MouseEvent& e)
{
    if (grabbed < 0)
        return;

    setRealValue (*freqParam[(size_t) grabbed], (float) hzOf (xOf (grabFreq) + e.position.x - grabPoint.x));
    if (grabHasGain)
        setRealValue (*gainParam[(size_t) grabbed], (float) juce::jlimit (-18.0, 18.0, dbOf (yOf (grabGain) + e.position.y - grabPoint.y)));
    tick();
}

void EqView::mouseUp (const juce::MouseEvent&)
{
    if (grabbed < 0)
        return;

    freqParam[(size_t) grabbed]->endChangeGesture();
    if (grabHasGain)
        gainParam[(size_t) grabbed]->endChangeGesture();
    grabbed = -1;
    repaint();
}

void EqView::mouseMove (const juce::MouseEvent& e)
{
    const int now = bandAt (e.position, 16.0f);
    if (now != hover)
    {
        hover = now;
        setMouseCursor (hover >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void EqView::mouseExit (const juce::MouseEvent&)
{
    if (hover >= 0)
    {
        hover = -1;
        repaint();
    }
}

void EqView::mouseDoubleClick (const juce::MouseEvent& e)
{
    tick();
    const int band = bandAt (e.position, 16.0f);
    if (band < 0 || ! Equalizer::hasGain (shown.bands[(size_t) band].type))
        return;

    auto& gain = *gainParam[(size_t) band];
    gain.beginChangeGesture();
    gain.setValueNotifyingHost (gain.getDefaultValue());
    gain.endChangeGesture();
    tick();
}

void EqView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    tick();
    const int band = bandAt (e.position, 30.0f);
    if (band < 0 || wheel.deltaY == 0.0f)
        return;

    auto& q = *qParam[(size_t) band];
    q.beginChangeGesture();
    q.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, q.getValue() + wheel.deltaY * 0.15f));
    q.endChangeGesture();
    tick();
}

void EqView::paint (Graphics& g)
{
    const auto p = plot();
    displayBackground (g, p);
    juce::Graphics::ScopedSaveState displayState (g);
    roundedClip (g, p, 16);
    spectrum.draw (g, p);
    g.setFont (ui::font (11.5f, true));
    g.setColour (ui::mint);
    for (int db : { 0, -24, -48, -72 })
    {
        const float y = p.getY() + p.getHeight() * OutputSpectrum::yForDb ((float) db);
        g.drawText (String (db) + " dBFS", Rectangle<float> (p.getRight() - 66, y - 7, 57, 14), Justification::centredRight);
    }

    const std::pair<double, const char*> hzMarks[] = { { 100.0, "100 Hz" }, { 1000.0, "1 kHz" }, { 10000.0, "10 kHz" } };
    const std::pair<double, const char*> dbMarks[] = { { 12.0, "+12 dB" }, { 0.0, "0 dB" }, { -12.0, "-12 dB" } };
    for (const auto& mark : hzMarks)
    {
        g.setColour (ui::grid);
        g.fillRect (xOf (mark.first), p.getY(), 1.0f, p.getHeight());
    }
    for (const auto& mark : dbMarks)
    {
        g.setColour (mark.first == 0.0 ? ui::line : ui::grid);
        g.fillRect (p.getX(), yOf (mark.first), p.getWidth(), 1.0f);
    }

    // Curves from the same calculation as in the equalizer. If it's off, the curve is pale: so it sounds.
    const double rate = proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0;
    const bool active = shown.on;
    auto curveOf = [&] (const EqParams& params)
    {
        juce::Path path;
        bool started = false;
        for (float x = p.getX(); x <= p.getRight() + 0.5f; x += 2.0f)
        {
            const float y = yOf (Equalizer::magnitudeDb (params, hzOf (x), rate));
            if (! started)
                path.startNewSubPath (x, y);
            else
                path.lineTo (x, y);
            started = true;
        }
        return path;
    };

    for (size_t b = 0; b < shown.bands.size(); ++b)
        if (shown.bands[b].type != Equalizer::off)
        {
            EqParams one;
            one.on = true;
            one.bands[b] = shown.bands[b];
            g.setColour (ui::orange.withAlpha (active ? 0.32f : 0.14f));
            g.strokePath (curveOf (one), juce::PathStrokeType (1.0f));
        }

    EqParams all = shown;
    all.on = true;
    const auto curve = curveOf (all);
    juce::Path fill (curve);
    fill.lineTo (p.getRight(), yOf (0.0));
    fill.lineTo (p.getX(), yOf (0.0));
    fill.closeSubPath();
    g.setColour (ui::orange.withAlpha (active ? 0.12f : 0.04f));
    g.fillPath (fill);
    g.setColour (ui::orange.withAlpha (active ? 1.0f : 0.4f));
    g.strokePath (curve, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const auto cuts = proc.liveCuts();
    if (cuts.on && std::any_of (cuts.bands.begin(), cuts.bands.end(),
                                [] (const EqBand& b) { return b.gainDb <= -0.05f; }))
    {
        g.setColour (juce::Colour (0xffa4caff));
        g.strokePath (curveOf (cuts), juce::PathStrokeType (2.0f));
        const auto& deepest = *std::min_element (cuts.bands.begin(), cuts.bands.end(),
            [] (const EqBand& a, const EqBand& b) { return a.gainDb < b.gainDb; });
        g.setFont (ui::font (12.0f, true));
        g.drawText (ui::translate ("Dämpfung") + "  " + ui::format (deepest.freq, "Hz")
                    + "   " + String (deepest.gainDb, 1) + " dB",
                    p.reduced (12, 8).removeFromTop (18), Justification::centredLeft);
    }


    g.setColour (ui::legend);
    g.setFont (ui::font (12.0f));
    for (const auto& mark : hzMarks)
        g.drawText (mark.second, Rectangle<float> (xOf (mark.first) + 5.0f, p.getBottom() - 18.0f, 60.0f, 14.0f), Justification::centredLeft, false);
    g.setColour (ui::orange);
    for (const auto& mark : dbMarks)
        g.drawText (mark.second, Rectangle<float> (p.getX() + 6.0f, yOf (mark.first) + 2.0f, 50.0f, 14.0f), Justification::centredLeft, false);

    // Only effective band types have a grip.
    for (int b = 0; b < Equalizer::numBands; ++b)
    {
        if (shown.bands[(size_t) b].type == Equalizer::off) continue;
        const float r = (b == grabbed || b == hover) ? 11.5f : 9.5f;
        const auto dot = Rectangle<float> (2 * r, 2 * r).withCentre (node (b));
        g.setColour (ui::screen);
        g.fillEllipse (dot.expanded (1.3f));
        g.setColour (active ? ui::orange : ui::orange.interpolatedWith (ui::screen, 0.35f));
        g.fillEllipse (dot);
        g.setColour (ui::ink);
        g.setFont (ui::font (11.5f, true));
        g.drawText (String (b + 1), dot, Justification::centred, false);
    }

    // upper right: the band under the mouse, otherwise whether the EQ is running
    String info;
    const int band = grabbed >= 0 ? grabbed : hover;
    if (band >= 0)
    {
        const auto& b = shown.bands[(size_t) band];
        const int type = juce::jlimit (0, (int) Equalizer::numTypes - 1, b.type);
        info << "Band " << (band + 1) << ": " << ui::translate (eqTypeNames[type]) << "   " << ui::format (b.freq, "Hz");
        if (Equalizer::hasGain (type))
            info << "   " << (b.gainDb > 0.0f ? "+" : "") << ui::format (b.gainDb, "dB");
        info << "   Q " << ui::format (b.q, "");
    }
    else if (! active)
    {
        info = ui::translate ("EQ ist aus");
    }
    g.setColour (active || band >= 0 ? ui::legend : ui::legend.withAlpha (0.82f));
    g.setFont (ui::mono (12.0f));
    g.drawText (info, p.reduced (10.0f, 6.0f).withTrimmedRight (64).withHeight (16.0f), Justification::centredRight, false);
}

//==============================================================================
CheckRow::CheckRow (juce::RangedAudioParameter& p, String labelText, String detailText)
    : label (std::move (labelText)), detail (std::move (detailText)),
      attach (p, [this] (float v) { on = v > 0.5f; repaint(); })
{
    attach.sendInitialUpdate();
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void CheckRow::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.0f, 2.0f);
    const auto box = Rectangle<float> (r.getX() + 2.0f, r.getCentreY() - 8.0f, 16.0f, 16.0f);
    g.setColour (on ? ui::amber : ui::ground);
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (on ? ui::amber : ui::line);
    g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);
    if (on)
    {
        juce::Path tick;
        tick.startNewSubPath (box.getX() + 4.0f, box.getCentreY());
        tick.lineTo (box.getX() + 7.0f, box.getBottom() - 4.5f);
        tick.lineTo (box.getRight() - 3.5f, box.getY() + 4.5f);
        g.setColour (ui::ink);
        g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    auto textArea = r.withTrimmedLeft (28.0f);
    const auto countArea = textArea.removeFromRight (files >= 0 ? 72.0f : 46.0f);
    g.setColour (on ? ui::text : ui::muted);
    g.setFont (ui::font (12.5f, true));
    g.drawText (ui::translate (label), textArea.withHeight (textArea.getHeight() * 0.5f + 1.0f), Justification::bottomLeft, false);
    g.setColour (ui::muted.withAlpha (on ? 1.0f : 0.6f));
    g.setFont (ui::font (11.0f));
    g.drawText (ui::translate (detail), textArea.withTrimmedTop (textArea.getHeight() * 0.5f + 1.0f), Justification::topLeft, true);

    // Number of files in the folder of this category
    g.setFont (ui::mono (11.0f));
    g.setColour (count > 0 ? (on ? ui::tealText : ui::muted) : ui::muted.withAlpha (0.6f));
    const auto summary = files >= 0 ? String (count) + " / " + String (files)
                                    : count > 0 ? String (count) : ui::translate ("leer");
    g.drawFittedText (summary, countArea.toNearestInt(), Justification::centredRight, 1);
}

void CheckRow::mouseDown (const juce::MouseEvent&)
{
    attach.setValueAsCompleteGesture (on ? 0.0f : 1.0f);
}

//==============================================================================
FoundNow::FoundNow (FilterlaborProcessor& p) : proc (p)
{
    for (auto& action : actions)
    {
        addAndMakeVisible (action);
        action.show ("Zufall", false);
        action.setTooltip (ui::U ("Fixieren, ersetzen, importieren oder entfernen. Audiodateien direkt auf die Spur ziehen."));
    }
}

void FoundNow::resized()
{
    for (int i = 0; i < 3; ++i)
        actions[i].setBounds (getWidth() - 112, (2 * i + 1) * getHeight() / 6 - 14, 108, 28);
}

void FoundNow::tick()
{
    bool changed = false;
    for (int i = 0; i < found::Mixer::numSlots; ++i)
    {
        auto& line = lines[(size_t) i];
        const int token = proc.foundMixer.tokenNow[(size_t) i].load (std::memory_order_relaxed);
        const float progress = proc.foundMixer.progressNow[(size_t) i].load (std::memory_order_relaxed);
        const float envelope = proc.foundMixer.envelopeNow[(size_t) i].load (std::memory_order_relaxed);
        const int command = proc.foundMixer.commands[i].load();
        if (token != line.token || command != line.command)
        {
            line.command = command;
            actions[i].show (command > 0 ? "Fixiert" : command == -1 ? "Leer" : "Zufall", command > 0);
            line.token = token;
            line.info = command > 0 ? proc.foundLibrary.selection (i).fixed
                                  : token > 0 ? proc.foundLibrary.info (token) : FoundLibrary::Info();
            changed = true;
        }
        if (std::abs (progress - line.progress) > 0.002f || std::abs (envelope - line.envelope) > 0.01f)
        {
            line.progress = progress;
            line.envelope = envelope;
            changed = true;
        }
    }
    if (changed)
        repaint();
}

void FoundNow::paint (Graphics& g)
{
    const float rowH = (float) getHeight() / (float) found::Mixer::numSlots;
    for (int i = 0; i < found::Mixer::numSlots; ++i)
    {
        const auto& line = lines[(size_t) i];
        auto r = Rectangle<float> (0.0f, (float) i * rowH, (float) getWidth(), rowH).reduced (0.0f, 3.0f);
        g.setColour (ui::ground);
        g.fillRoundedRectangle (r, 6.0f);

        if (hover == i)
        {
            g.setColour (ui::amber);
            g.drawRoundedRectangle (r.reduced (1), 6, 2);
        }
        r.removeFromRight (118);
        if (line.command == -1 || (line.token <= 0 && line.command <= 0))
        {
            g.setColour (ui::muted.withAlpha (0.6f));
            g.setFont (ui::font (11.5f));
            g.drawText (ui::translate ("Spur ") + String (i + 1) + ui::translate ("   ·   Audiodatei hier ablegen"), r.reduced (12.0f, 0.0f), Justification::centredLeft, false);
            continue;
        }

        // Progress as a flat, its brightness follows the envelope curve (in and out)
        g.setColour (ui::cyan.withAlpha (0.06f + 0.16f * line.envelope));
        g.fillRoundedRectangle (r.withWidth (juce::jmax (6.0f, r.getWidth() * juce::jlimit (0.0f, 1.0f, line.progress))), 6.0f);

        auto textArea = r.reduced (12.0f, 0.0f);
        const String topf = line.info.category >= 0 ? String (found::categories[line.info.category].label) : String();
        g.setColour (ui::tealText);
        g.setFont (ui::font (11.0f, true));
        g.drawText (String (i + 1) + "    " + topf, textArea.removeFromLeft (136.0f), Justification::centredLeft, true);
        String credit = line.info.author.equalsIgnoreCase ("eigene Datei") ? ui::translate ("eigene Datei") : line.info.author;
        if (line.info.license.isNotEmpty())
            credit << ", " << ui::translate (line.info.license);
        g.setColour (ui::muted);
        g.setFont (ui::font (11.0f));
        g.drawText (credit, textArea.removeFromRight (125.0f), Justification::centredRight, true);
        g.setColour (ui::text);
        g.setFont (ui::font (12.0f));
        g.drawText (line.info.name, textArea.reduced (6.0f, 0.0f), Justification::centredLeft, true);
    }
}

//==============================================================================
ParamBar& FilterlaborEditor::bar (const char* id, const char* label, const char* unit, int labelW)
{
    auto* b = new ParamBar (parameter (proc, id), ui::U (label), unit, labelW);
    controls.add (b);
    addAndMakeVisible (b);
    return *b;
}

ChoicePills& FilterlaborEditor::pills (const char* id, juce::StringArray names, float textHeight)
{
    auto* p = new ChoicePills (parameter (proc, id), std::move (names), textHeight);
    controls.add (p);
    addAndMakeVisible (p);
    return *p;
}

ChoiceDrop& FilterlaborEditor::drop (const char* id, juce::StringArray names, Colour c)
{
    auto* d = new ChoiceDrop (parameter (proc, id), std::move (names), c);
    controls.add (d);
    addAndMakeVisible (d);
    return *d;
}

namespace
{
// IDs of the drone preset menus. Leave room for future factory banks.
enum { manageId = 900, firstUserId = 1000 };

// Lab presets include Fat, Colour and Reverb mix. Keep output gain, FX input, room settings, drone and EQ unchanged.
constexpr const char* labNames[] { "Init", "Warmer Bass", "Gläserne Welle", "Puls" };
struct LabSetting
{
    const char* id;
    std::array<float, 3> values;
};
constexpr LabSetting labSettings[] {
    { "filterModel", { 0, 0, 0 } }, { "filterType", { 0, 0, 0 } },
    { "cutoff", { 330, 3700, 560 } }, { "resonance", { 0.42f, 0.56f, 0.78f } },
    { "drive", { 18, 14, 14 } }, { "saturation", { 1, 1, 1 } }, { "slope", { 3, 3, 3 } },
    { "bassComp", { 0.5f, 0.5f, 0.5f } }, { "keyTrack", { 0.5f, 0.5f, 0.5f } },
    { "envAmount", { 2, 1.5f, 1.5f } }, { "fAttack", { 0.003f, 0.003f, 0.003f } },
    { "fDecay", { 0.35f, 0.35f, 0.35f } }, { "fSustain", { 0.6f, 0.6f, 0.6f } },
    { "fRelease", { 0.3f, 0.3f, 0.3f } }, { "aAttack", { 0.003f, 0.2f, 0.003f } },
    { "aDecay", { 0.25f, 0.25f, 0.25f } }, { "aSustain", { 0.48f, 0.8f, 0.8f } },
    { "aRelease", { 0.25f, 1.3f, 0.25f } }, { "osc1Wave", { 0, 2, 0 } },
    { "osc2Wave", { 0, 3, 1 } }, { "osc2Semi", { 0, 12, 7 } }, { "osc2Detune", { 7, 12, 7 } },
    { "oscMix", { 0.5f, 0.5f, 0.5f } }, { "subLevel", { 0.65f, 0, 0 } }, { "noiseLevel", { 0, 0, 0 } },
    { "lfoRate", { 2, 2, 3 } }, { "lfoDepth", { 0, 0, 1.55f } },
    { "fat", { 0.55f, 0.55f, 0.55f } }, { "fatColor", { 0.3f, 0.3f, 0.3f } },
    { "revMix", { 0, 0.55f, 0.19f } }
};

float labValue (const juce::RangedAudioParameter& p, const LabSetting& setting, int index)
{
    return index == 0 ? p.getDefaultValue() : p.convertTo0to1 (setting.values[(size_t) index - 1]);
}

int matchingLabPreset (FilterlaborProcessor& proc)
{
    for (int i = 0; i < (int) std::size (labNames); ++i)
    {
        const auto matches = [&] (const LabSetting& setting)
        {
            auto& p = parameter (proc, setting.id);
            return std::abs (p.getValue() - labValue (p, setting, i)) < 0.00001f;
        };
        if (std::all_of (std::begin (labSettings), std::end (labSettings), matches)) return i;
    }
    return -1;
}
}

void FilterlaborEditor::updateLabPreset()
{
    const int i = matchingLabPreset (proc);
    labPresets.show (i >= 0 ? ui::translate (labNames[i]) : ui::translate ("Eigener Klang"), i > 0);
}

// Factory groups and own presets. choice and user mark the current entry. Without the default setting (the target
// of a journey) no entry is marked while nothing is chosen.
void FilterlaborEditor::fillPresetMenu (juce::PopupMenu& menu, int choice, const juce::String& user, bool withDefault,
                                        juce::StringArray& users)
{
    const auto factory = FilterlaborProcessor::dronePresetNames();
    const bool factoryChosen = user.isEmpty() && (withDefault || choice > 0);

    menu.addSectionHeader (ui::translate ("Werkspresets"));
    for (const auto& group : dronePresets::groups)
    {
        juce::PopupMenu inner;
        for (int i = group.first; i <= group.last && i < factory.size(); ++i)
            inner.addItem (i + 1, ui::translate (factory[i]), true, factoryChosen && choice == i);
        menu.addSubMenu (ui::translate (group.name), inner, true, nullptr, factoryChosen && choice >= group.first && choice <= group.last);
    }

    if (withDefault)
        menu.addItem (1, ui::translate (factory[0]), true, factoryChosen && choice == 0);
    menu.addSectionHeader (ui::translate ("Eigene Presets"));
    users = FilterlaborProcessor::userDronePresetNames();
    for (int i = 0; i < users.size(); ++i)
        menu.addItem (firstUserId + i, users[i], true, users[i] == user);
    if (users.isEmpty())
        menu.addItem (firstUserId - 1, ui::translate ("noch keine, anlegen mit \"Speichern\""), false, false);
}

FilterlaborEditor::FilterlaborEditor (FilterlaborProcessor& p)
    : AudioProcessorEditor (p), proc (p), response (p, spectrum), circuit (p), lanes (p), reverbView (p), foundNow (p), eqView (p, spectrum),
      filterEnvelope (p, "f", ui::orange), ampEnvelope (p, "a", ui::mint)
{
    ui::loadLanguage();
    addAndMakeVisible (languageButton);
    languageButton.onClick = [this]
    {
        const auto next = ui::language() == ui::Language::english ? ui::Language::german : ui::Language::english;
        const bool saved = ui::saveLanguage (next);
        refreshLanguage();
        if (! saved)
            languageButton.setTooltip (next == ui::Language::english ? "Language could not be saved."
                                                                     : "Sprache konnte nicht gespeichert werden.");
    };
    ui::loadTheme();
    addAndMakeVisible (themeButton);
    themeButton.setTooltip (ui::U ("Farbschema: hell oder dunkel"));
    themeButton.onClick = [this]
    {
        const bool saved = ui::saveTheme (! ui::darkTheme());
        refreshTheme();
        themeButton.setTooltip (saved ? ui::U ("Farbschema: hell oder dunkel")
                                      : ui::U ("Farbschema konnte nicht gespeichert werden."));
    };
    presets.localiseLabel = false;
   #if JUCE_PLUGINHOST_VST3
    if (proc.masterRack)
    {
        addAndMakeVisible (masterButton);
        masterButton.setTooltip ("VST3 Master Rack");
        masterButton.onClick = [this]
        {
            if (! masterWindow) masterWindow = makeMasterWindow (proc);
            masterWindow->setVisible (true);
            masterWindow->toFront (true);
        };
    }
   #endif
    addAndMakeVisible (ambientButton);
    ambientButton.setTooltip (ui::U ("Ambient-Modus mit Galerie und Vollbild öffnen"));
    ambientButton.onClick = [this] { setAmbient (true); };
    addAndMakeVisible (playDrone);
    addAndMakeVisible (playNote);
    addAndMakeVisible (labPresets);
    addAndMakeVisible (labReset);
    playDrone.onClick = [this]
    {
        auto& on = parameter (proc, "droneOn");
        on.beginChangeGesture();
        on.setValueNotifyingHost (on.getValue() > 0.5f ? 0.0f : 1.0f);
        on.endChangeGesture();
    };
    playNote.onClick = [this]
    {
        noteKey = 0;
        noteTicks = 21; // 700 ms
        playNote.setLit (true);
        proc.previewNote (45);
    };
    labPresets.onBuildMenu = [this] (juce::PopupMenu& menu)
    {
        const int match = matchingLabPreset (proc);
        for (int i = 0; i < (int) std::size (labNames); ++i)
            menu.addItem (i + 1, ui::translate (labNames[i]), true, i == match);
    };
    labPresets.onChoose = [this] (int id)
    {
        if (id < 1 || id > (int) std::size (labNames)) return;
        for (const auto& setting : labSettings)
        {
            auto& param = parameter (proc, setting.id);
            const float target = labValue (param, setting, id - 1);
            if (param.getValue() == target) continue;
            param.beginChangeGesture();
            param.setValueNotifyingHost (target);
            param.endChangeGesture();
        }
        updateLabPreset();
    };
    labReset.onClick = [this] { stopPreview(); labPresets.onChoose (1); };
    addAndMakeVisible (presets);
    addAndMakeVisible (presetReset);
    addAndMakeVisible (presetSave);
    addChildComponent (presetName);

    addAndMakeVisible (presetUp);
    addAndMakeVisible (presetDown);
    addAndMakeVisible (presetManage);
    presetUp.onClick = [this] { stepPreset (-1); };
    presetDown.onClick = [this] { stepPreset (1); };
    presetManage.onClick = [this] { openPresetManager(); };
    manager = std::make_unique<PresetManager> (proc);
    addChildComponent (*manager);
    manager->setBounds (0, 0, designW, designH);
    manager->setAlwaysOnTop (true);
    manager->load = [this] (int id, const String& user) { loadPreset (id, user); };
    manager->saveAs = [this] { beginPresetNaming (true); };
    manager->changed = [this]
    {
        updatePresetState();
        if (! manager->isVisible() && isShowing()) grabKeyboardFocus();
    };
    presets.onBuildMenu = [this] (juce::PopupMenu& menu)
    {
        menu.addItem (manageId, layerui::local ("Presets verwalten …", "Manage presets …"));
        menu.addSeparator();
        fillPresetMenu (menu, proc.dronePresetChoice(), proc.userDronePreset(), true, menuUserPresets);
    };
    presets.onChoose = [this] (int id)
    {
        if (id == manageId) openPresetManager();
        else if (id >= firstUserId && id - firstUserId < menuUserPresets.size())
            loadPreset (0, menuUserPresets[id - firstUserId]);
        else if (id > 0 && id <= dronePresets::count + 1) loadPreset (id - 1, {});
    };
    presetReset.onClick = [this]
    {
        if (namingPreset)
            endPresetNaming (false);
        else
            proc.reapplyDronePreset();
        updatePresetState();
    };
    presetSave.onClick = [this]
    {
        if (namingPreset)
            endPresetNaming (true);
        else if (proc.userDronePreset().isNotEmpty() && proc.dronePresetChanged())
        {
            if (proc.saveUserDronePreset (proc.userDronePreset())) updatePresetState();
            else beginPresetNaming();
        }
        else beginPresetNaming (true);
    };

    presetName.setMultiLine (false);
    presetName.setFont (ui::font (12.5f, true));
    presetName.setIndents (10, 6);
    presetName.setInputRestrictions (48);
    presetName.setColour (juce::TextEditor::backgroundColourId, ui::ground);
    presetName.setColour (juce::TextEditor::textColourId, ui::text);
    presetName.setColour (juce::TextEditor::highlightColourId, ui::cyan.withAlpha (0.35f));
    presetName.setColour (juce::TextEditor::outlineColourId, ui::cyan);
    presetName.setColour (juce::TextEditor::focusedOutlineColourId, ui::cyan);
    presetName.setColour (juce::CaretComponent::caretColourId, ui::cyan);
    presetName.onReturnKey = [this] { endPresetNaming (true); };
    presetName.onEscapeKey = [this] { endPresetNaming (false); };

    addAndMakeVisible (response);
    addAndMakeVisible (circuit);
    addAndMakeVisible (lanes);
    addAndMakeVisible (filterButton);
    filterButton.setTooltip (ui::U ("Filtermatrix und XY-Pads öffnen"));
    matrix = std::make_unique<FilterMatrixPanel> (proc);
    addChildComponent (*matrix);
    matrix->setBounds (0, 0, designW, designH);
    matrix->setAlwaysOnTop (true);
    filterButton.onClick = [this]
    {
        matrix->refresh();
        matrix->setVisible (true);
        matrix->toFront (isShowing());
    };
    lanes.onLayout = [this] { layout(); canvas.repaint(); };
    addAndMakeVisible (reverbView);
    addAndMakeVisible (hallPresets);
    addAndMakeVisible (eqPresets);
    addAndMakeVisible (tabs);

    const juce::StringArray waves { "Saw", "Square", "Tri", "Sine" };

    // --- Lab ---
    cutoffDial = &bar ("cutoff", "Cutoff", "Hz");
    resDial = &bar ("resonance", "Resonance", "%");
    drive     = &bar ("drive", "Drive", "dB");
    // Saturation of the ladder: 100% is the transistor characteristic, 0% is linear (then without mixed tones)
    saturation = &bar ("saturation", "Saturation", "%");
    saturation->textFor = [] (float s) { return s <= 0.0f ? String ("linear") : ui::format (s, "%"); };
    bassComp  = &bar ("bassComp", "Bass-Komp.", "%");
    keyTrack  = &bar ("keyTrack", "Keytracking", "%");
    envAmount = &bar ("envAmount", "Env Amount", "oct");
    if (proc.isEffect())
    {
        inputOn    = &pills ("inputOn", { "Aus", "An" });
        inputLevel = &bar ("inputLevel", "", "dB", 0);
    }

    osc1Wave   = &pills ("osc1Wave", waves);
    osc2Wave   = &pills ("osc2Wave", waves);
    osc1Wave->showWaveform = osc2Wave->showWaveform = true;
    osc2Semi   = &bar ("osc2Semi", "Osc 2 Halbton", "st");
    osc2Detune = &bar ("osc2Detune", "Osc 2 Detune", "ct");
    oscMix     = &bar ("oscMix", "Mix 1 / 2", "%");
    subLevel   = &bar ("subLevel", "Sub", "%");
    noiseLevel = &bar ("noiseLevel", "Noise", "%");

    lfoRate  = &bar ("lfoRate", "Rate", "Hz");
    lfoDepth = &bar ("lfoDepth", "Tiefe", "oct");

    fA = &bar ("fAttack", "Attack", "s", 22);
    fD = &bar ("fDecay", "Decay", "s", 22);
    fS = &bar ("fSustain", "Sustain", "%", 22);
    fR = &bar ("fRelease", "Release", "s", 22);
    aA = &bar ("aAttack", "Attack", "s", 22);
    aD = &bar ("aDecay", "Decay", "s", 22);
    aS = &bar ("aSustain", "Sustain", "%", 22);
    aR = &bar ("aRelease", "Release", "s", 22);

    addAndMakeVisible (filterEnvelope);
    addAndMakeVisible (ampEnvelope);
    labOnly = { &filterEnvelope, &ampEnvelope, &labPresets, &labReset, &circuit, drive, saturation, bassComp, keyTrack, envAmount, osc1Wave, osc2Wave, osc2Semi, osc2Detune, oscMix,
                subLevel, noiseLevel, lfoRate, lfoDepth, fA, fD, fS, fR, aA, aD, aS, aR };
    if (inputOn != nullptr)
    {
        labOnly.push_back (inputOn);
        labOnly.push_back (inputLevel);
    }

    // --- Drone ---
    addAndMakeVisible (dronePages);
    addAndMakeVisible (sampleLink);
    dronePage = parameter (proc, "droneFugue").getValue() > 0.0f ? 2 : 0;
    dronePages.select (dronePage);
    dronePages.onChange = [this] (int page)
    {
        dronePage = page;
        layout();
        if (page == 3) updateChangePage (true);
        canvas.repaint();
    };
    sampleLink.onClick = [this] {
        soundPage = 2;
        soundPages.select (soundPage);
        tabs.select (3);
        showTab (3);
    };
    droneEnsemble = &pills ("droneEnsemble", { "Basis", "Ensemble" });
    droneHold = &pills ("droneHold", { "Wandel", "Halten" });
    droneDensity = &bar ("droneDensity", "Dichte", "%", 52);
    droneChange = &bar ("droneChange", "Wechsel", "s", 64);
    droneDensity->valueWidth = 52;
    droneChange->valueWidth = 54;
    droneChange->textFor = [] (float v) { return String (juce::roundToInt (v)) + " s"; };
    droneEnsemble->setTooltip (ui::U ("Im Ensemble lösen sich die oberen Stimmen über einem gemeinsamen Grundton ab."));
    droneDensity->setTooltip (ui::U ("Wie stark sich Hoch und Spitze überlappen. Links bleibt mehr Platz für die tiefen Stimmen."));
    droneChange->setTooltip (ui::U ("Mittlere Dauer eines Wechsels. Die einzelnen Übergänge dauern unterschiedlich lang."));
    droneHold->setTooltip (ui::U ("Halten stoppt den Wechsel der Stimmen. Schwebung, Klangfarbe und eine laufende Fuge bewegen sich weiter."));
    droneRoot = &pills ("droneRoot", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 11.0f);
    droneOct  = &pills ("droneOct", { "1", "2", "3" });
    droneMood = &drop ("droneMood", { "Grund", "Quinte", "Moll", "Dur", "Sus2", "Sus4", "Dunkel",
                                      "Moll 7", "Dur maj7", "Dominant 7", "Vermindert", "Dur add9" }, ui::cyan);
    droneWave = &pills ("droneWave", waves);

    juce::StringArray fugueNames { "Aus" };
    std::vector<int> fugueOrder { 0 };
    for (int choice = 1; choice < bach::numChoices; ++choice)
        if (const auto* f = bach::fugue (choice))
        {
            fugueNames.add (ui::U (f->name));
            fugueOrder.push_back (choice);
        }
        else
            fugueNames.add (ui::U ("Eigene MIDI-Datei"));       // Entry bach::userChoice, shows the name of the file after loading
    fugueOrder.push_back (bach::userChoice);                    // the value sits in the middle, the menu shows it last
    droneFugue      = &drop ("droneFugue", fugueNames, ui::cyan);
    droneFugue->setOrder (std::move (fugueOrder));
    addAndMakeVisible (midiLoad);
    midiLoad.onClick = [this]
    {
        static juce::File lastFolder = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        midiChooser = std::make_unique<juce::FileChooser> (ui::translate ("MIDI-Datei für die eigene Fuge wählen"), lastFolder, "*.mid;*.midi");
        midiChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& chooser)
                                  {
                                      const auto file = chooser.getResult();
                                      if (file.existsAsFile())
                                      {
                                          lastFolder = file.getParentDirectory();
                                          loadMidi (file);
                                      }
                                  });
    };
    refreshMidiInfo (true);
    droneFugueMode  = &pills ("droneFugueMode", { "Akkorde", "Melodie", "Beides" });
    droneFugueCycle = &bar ("droneFugueCycle", "Durchlauf", "s");

    droneMove       = &bar ("droneMove", "Bewegung", "%");
    droneTempo      = &bar ("droneTempo", "Tempo", "x");
    droneBeat       = &bar ("droneBeat", "Schwebung", "%");
    droneDrift      = &bar ("droneDrift", "Drift", "ct");
    droneFilterMove = &bar ("droneFilterMove", "Filterbewegung", "oct");
    droneWidth      = &bar ("droneWidth", "Breite", "%");
    droneNoise      = &bar ("droneNoise", "Rauschen", "%");
    droneNoiseColor = &bar ("droneNoiseColor", "Rauschfarbe", "Hz");
    droneLevel      = &bar ("droneLevel", "Pegel", "dB");

    // binaural beat: the name shows the band, below 0.5 Hz it is off
    droneBinaural      = &bar ("droneBinaural", "Binaural", "Hz");
    droneBinauralLevel = &bar ("droneBinauralLevel", "Binaural-Pegel", "dB");
    droneBinaural->labelFor = [] (float hz) { return hz < 0.5f ? String ("Binaural") : "Binaural " + String (DroneEngine::binauralBand (hz)); };
    droneBinaural->textFor  = [] (float hz) { return hz < 0.5f ? String ("Aus") : ui::format (hz, "Hz"); };

    // Lighter and more airy: position of upper layers, smoothness, air
    droneLift   = &pills ("droneLift", { "0", "+1", "+2" });
    droneSmooth = &bar ("droneSmooth", "Glätte", "%");
    droneAir    = &bar ("droneAir", "Luft", "%");

    // generator decoupled: shine (lines of air), disentanglement, detuning, dwindling.
    // Shining and dwindling stand on the left stop on "follows" (the air, the beat): so it was before the renovation.
    droneAirLines = &bar ("droneAirLines", "Glanz", "%");
    droneThin     = &bar ("droneThin", "Entflechten", "%");
    droneDetune   = &bar ("droneDetune", "Verstimmung", "%");
    droneFade     = &bar ("droneFade", "Schwinden", "%");
    droneAirLines->textFor = [] (float v) { return drone::isFollowing (v) ? String ("folgt") : ui::format (juce::jmax (0.0f, v), "%"); };
    droneFade->textFor     = [] (float v) { return drone::isFollowing (v) ? String ("folgt") : ui::format (juce::jmax (0.0f, v), "%"); };
    droneThin->textFor     = [] (float v) { return v <= 0.0f ? String ("Aus") : ui::format (v, "%"); };

    // Page "Wandel": the target of a journey is chosen from the preset menu, choosing loads nothing
    for (auto* c : std::initializer_list<juce::Component*> { &evolveTarget, &evolveMinutes, &evolveStart, &mutateLocks, &mutateAmount, &mutateRun, &mutateUndo })
        addChildComponent (*c);
    evolveTarget.localiseLabel = false;
    evolveTarget.onBuildMenu = [this] (juce::PopupMenu& menu)
    {
        fillPresetMenu (menu, (int) proc.apvts.state.getProperty ("evolveTarget", 0),
                        proc.apvts.state.getProperty ("evolveTargetUser", "").toString(), false, targetUserPresets);
    };
    evolveTarget.onChoose = [this] (int id)
    {
        auto& state = proc.apvts.state;
        if (id >= firstUserId && id - firstUserId < targetUserPresets.size())
        {
            state.setProperty ("evolveTarget", 0, nullptr);
            state.setProperty ("evolveTargetUser", targetUserPresets[id - firstUserId], nullptr);
        }
        else if (id > 1 && id <= dronePresets::count + 1)
        {
            state.setProperty ("evolveTarget", id - 1, nullptr);
            state.setProperty ("evolveTargetUser", "", nullptr);
        }
        else
            return;
        evolveReached = false;
        updateChangePage();
    };
    evolveMinutes.fontSize = 12.5f;
    evolveMinutes.onChange = [this] (int i) { proc.apvts.state.setProperty ("evolveMinutes", evolveMinuteChoices[i], nullptr); };
    evolveStart.setTooltip (ui::U ("Der Klang wandert in der gewählten Zeit zum Ziel-Preset: erst der Raum, dann Schichten, Bewegung, Harmonie, zuletzt das Filter."));
    evolveStart.onClick = [this] { startOrStopEvolution(); };
    mutateLocks.onChange = [this] (unsigned mask) { proc.apvts.state.setProperty ("mutateLocks", (int) mask, nullptr); };
    mutateAmount.fontSize = 12.5f;
    mutateAmount.onChange = [this] (int i) { proc.apvts.state.setProperty ("mutateAmount", i, nullptr); };
    mutateRun.setTooltip (ui::U ("Erzeugt einen verwandten Klang. Behalten schützt vor zufälligen Änderungen. Danach versucht Filterlabor, die Pegel anzugleichen, das kann auch geschützte Schichtpegel verändern."));
    mutateRun.onClick = [this]
    {
        if (proc.mutationBusy()) return;
        const int amount = juce::jlimit (0, 2, (int) proc.apvts.state.getProperty ("mutateAmount", 1));
        proc.mutate (mutateAmounts[amount], (unsigned) (int) proc.apvts.state.getProperty ("mutateLocks", (int) mutate::key));
        updateChangePage();
    };
    mutateUndo.onClick = [this]
    {
        if (! proc.canUndoMutation() || proc.mutationBusy()) return;
        proc.undoMutation();
        updateChangePage();
    };

    droneOnly = { &lanes, droneLift, droneSmooth, droneAir, droneAirLines, droneThin, droneDetune, droneFade, &presets, &presetUp, &presetDown, &presetManage, &presetReset, &presetSave, &midiLoad, droneRoot, droneOct, droneMood, droneWave, droneFugue, droneFugueMode, droneFugueCycle,
                  droneMove, droneTempo, droneBeat, droneDrift, droneFilterMove, droneWidth, droneNoise, droneNoiseColor, droneLevel,
                  droneBinaural, droneBinauralLevel, droneEnsemble, droneDensity, droneChange, droneHold, &dronePages, &sampleLink,
                  &evolveTarget, &evolveMinutes, &evolveStart, &mutateLocks, &mutateAmount, &mutateRun, &mutateUndo };

    // --- reverb ---
    revMode      = &pills ("revMode", { "Raum", "Halle", "Platte", "Weite" });
    revDecay     = &bar ("revDecay", "Nachhallzeit", "s");
    revSize      = &bar ("revSize", "Größe", "x");
    revPreDelay  = &bar ("revPreDelay", "Vorverzögerung", "ms");
    revDiffusion = &bar ("revDiffusion", "Diffusion", "%");
    revDamp      = &bar ("revDamp", "Höhen bis", "Hz");
    revLowCut    = &bar ("revLowCut", "Tiefen ab", "Hz");
    revMod       = &bar ("revMod", "Modulation", "%");
    revWidth     = &bar ("revWidth", "Breite", "%");
    revShimmer   = &bar ("revShimmer", "Shimmer", "%");
    revPitch     = &pills ("revPitch", { "+12 st", "+7 st", "+19 st", "-12 st" });
    revFreeze    = &pills ("revFreeze", { "Aus", "Halten" });
    revDamp->textFor = [] (float hz) { return hz >= 19000.0f ? String ("offen") : ui::format (hz, "Hz"); };

    hallOnly = { &reverbView, &hallPresets, revMode, revDecay, revSize, revPreDelay, revDiffusion, revDamp, revLowCut, revMod, revWidth,
                 revShimmer, revPitch, revFreeze };

    hallPresets.onBuildMenu = [this] (juce::PopupMenu& menu)
    {
        const auto names = FilterlaborProcessor::reverbPresetNames();
        const int match = proc.matchingReverbPreset();
        for (int i = 0; i < names.size(); ++i)
            menu.addItem (i + 1, ui::translate (names[i]), true, i == match);
    };
    hallPresets.onChoose = [this] (int id)
    {
        proc.applyReverbPreset (id - 1);
        // If you choose a reverb preset, you want to hear it: if the mix is off, it goes to 40%
        if (auto* mix = proc.apvts.getParameter ("revMix"); mix != nullptr && mix->getValue() <= 0.0f)
        {
            mix->beginChangeGesture();
            mix->setValueNotifyingHost (mix->convertTo0to1 (0.4f));
            mix->endChangeGesture();
        }
        updateHallPreset();
    };

    // - Found sounds --
    proc.foundLibrary.start();                          // Read folders, even if the host is not playing yet
    foundOn      = &pills ("foundOn", { "Aus", "An" });
    foundLink    = &pills ("foundLink", { "Frei", "Mit Drone" });
    foundLink->setTooltip (ui::U ("Mit Drone spielt die CC0-Auswahl gemeinsam mit der Drone. Frei spielt unabhängig aus allen angehakten Ordnern."));
    addAndMakeVisible (soundPages);
    addChildComponent (browser);
    soundPages.onChange = [this] (int page) {
        if (page != 1) proc.foundLibrary.preview.stop();
        soundPage = page;
        layout();
        updateFoundState();
        if (page == 3) updateSurfaceState();
        canvas.repaint();
    };
    for (int i = 0; i < 3; ++i)
    {
        auto& ch = sampleBars[i];
        const auto& id = FilterlaborProcessor::stripIds[i];
        ch = { &bar (id[0], "Pegel", "dB", 50), &bar (id[1], "Low Cut", "Hz", 66), &bar (id[2], "High Cut", "Hz", 66),
               &bar (id[3], "Hall", "%", 50), &bar (id[4], "Zufall", "%", 50) };
        for (auto* b : ch) b->valueWidth = 68;
        ch[0]->textFor = [] (float v) { return v <= -60 ? String ("Aus") : ui::format (v, "dB"); };
        ch[1]->textFor = [] (float v) { return v <= 0 ? String ("Aus") : ui::format (v, "Hz"); };
        ch[2]->textFor = [] (float v) { return v >= 20000 ? String ("Aus") : ui::format (v, "Hz"); };
        ch[1]->setTooltip (ui::U ("Hochpass. Senkt Frequenzen unterhalb dieser Grenze ab."));
        ch[2]->setTooltip (ui::U ("Tiefpass. Senkt Frequenzen oberhalb dieser Grenze ab."));
        ch[3]->setTooltip (ui::U ("Anteil am gemeinsamen Hall der Aufnahmen. Bei 0 % bleibt die Spur trocken."));
        ch[4]->setTooltip (ui::U ("Pro neuer Aufnahme variieren Pegel, Höhen und Hall. Ganz links bleiben die eingestellten Werte fest."));
    }
    foundLevel   = &bar ("foundLevel", "Pegel", "dB");
    foundDensity = &bar ("foundDensity", "Dichte", "%");
    foundTone    = &bar ("foundTone", "Farbe", "Hz");
    foundReverb  = &bar ("foundReverb", "Hall-Anteil", "%");
    foundReverb->textFor = [] (float mix) { return mix <= 0.0f ? String ("trocken") : ui::format (mix, "%"); };
    foundResponse = &bar ("foundResponse", "Drone folgt", "%");
    foundResponse->textFor = [] (float amount) { return amount <= 0.0f ? String ("Aus") : ui::format (amount, "%"); };
    foundResponse->setTooltip (ui::U ("Ereignisse in den Aufnahmen heben die oberen Schichten des Drones und öffnen das Filter. Ganz links bleibt der Drone unberührt."));
    for (int c = 0; c < found::numCategories; ++c)
    {
        const String id = "foundCat" + String (c + 1);
        auto* row = foundRows.add (new CheckRow (parameter (proc, id.toRawUTF8()), ui::U (found::categories[c].label), ui::U (found::categories[c].character)));
        addAndMakeVisible (row);
    }
    addAndMakeVisible (foundNow);
    browser.onAssign = [this] (int i, FoundLibrary::Info info) {
        proc.foundLibrary.preview.stop();
        proc.foundLibrary.assign (i, info);
        enableSamples();
    };
    browser.onTrash = [this] (juce::File f) { confirmTrash (f); };
    for (int i = 0; i < 3; ++i)
    {
        foundNow.actions[i].onBuildMenu = [this, i] (juce::PopupMenu& menu) {
            const auto state = proc.foundLibrary.selection (i);
            const bool fixed = state.fixed.category >= 0;
            menuToken = proc.foundMixer.tokenNow[i].load();
            menuSound = fixed ? state.fixed : proc.foundLibrary.info (menuToken);
            menu.addItem (1, fixed ? ui::translate ("Fixierung lösen") : ui::translate ("Fixieren"), ! state.empty && menuSound.category >= 0);
            menu.addItem (2, ui::translate ("Ersetzen aus Bibliothek …"));
            menu.addItem (3, ui::translate ("Datei importieren …"));
            menu.addItem (4, state.empty ? ui::translate ("Zufall aktivieren") : ui::translate ("Weiter zum nächsten Klang"));
            menu.addItem (5, ui::translate ("Von Spur entfernen"), ! state.empty);
            menu.addSeparator();
            menu.addItem (6, ui::translate ("Aus Bibliothek löschen …"), ! state.empty && menuSound.category >= 0);
        };
        foundNow.actions[i].onChoose = [this, i] (int id) {
            auto& lib = proc.foundLibrary;
            if (id == 1 && lib.selection (i).fixed.category < 0)
                lib.assign (i, menuSound, menuToken);
            else if (id == 2)
            {
                browser.replace (i, slotCategory (i));
                soundPages.select (1);
                soundPages.onChange (1);
            }
            else if (id == 3)
            {
                sampleChooser = std::make_unique<juce::FileChooser> (ui::translate ("Aufnahme importieren"), juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3");
                sampleChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [this, i] (const juce::FileChooser& f) { if (f.getResult().existsAsFile()) importSound (i, f.getResult()); });
            }
            else if (id == 6) confirmTrash (menuSound.file);
            else lib.automatic (i, id == 5);
            proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
            foundNow.tick();
            canvas.repaint();
        };
    }
    addAndMakeVisible (foundLicense);
    addAndMakeVisible (foundLoad);
    addAndMakeVisible (foundTarget);
    foundTarget.setTooltip (ui::U ("Ziel pro Ordner für Zufallsdownloads. Einzelne Aufnahmen kannst du immer laden."));
    foundTarget.onBuildMenu = [this] (juce::PopupMenu& m) {
        const int current = proc.apvts.state.getProperty ("foundBatchTarget", FoundLibrary::defaultTarget);
        m.addSectionHeader (ui::translate ("Zufallsauswahl je Ordner"));
        for (int n : { 50, 100, 250, 500, 0 })
            m.addItem (n + 1, n ? ui::translate ("Bis ") + juce::String (n) : ui::translate ("Ohne Limit"), true, n == current);
    };
    foundTarget.onChoose = [this] (int id) {
        proc.apvts.state.setProperty ("foundBatchTarget", id - 1, nullptr);
        proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
        updateFoundState();
    };
    addAndMakeVisible (foundOpen);
    addAndMakeVisible (foundEmpty);
    foundEmpty.onClick = [this]
    {
        if (proc.foundLibrary.busy()) return;
        const auto files = FoundLibrary::downloads();
        if (files.empty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Filterlabor",
                ui::translate ("Keine Freesound-Downloads vorhanden."), "OK", this);
            return;
        }
        auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
            .withTitle (ui::translate ("Alle Downloads leeren"))
            .withMessage (String ((int) files.size()) + ui::translate (" Freesound-Downloads aus allen Ordnern in den Papierkorb verschieben? Auch Favoriten und fixierte Downloads sind betroffen. Anderen Projekten können diese Dateien fehlen. Eigene Importe bleiben erhalten."))
            .withButton (ui::translate ("Abbrechen"), 0).withButton (ui::translate ("In den Papierkorb"), 1).withAssociatedComponent (this);
        trashDialog = juce::AlertWindow::showScopedAsync (options,
            [safe = Component::SafePointer<FilterlaborEditor> (this), files] (int result) {
                if (! safe || result != 1) return;
                if (! safe->proc.foundLibrary.emptyDownloads (files))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Filterlabor",
                        ui::translate ("Datei fehlt, ist geschützt oder die Bibliothek ist gerade beschäftigt."), "OK", safe);
                else safe->proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
            });
    };
    foundLicense.select (juce::jlimit (0, 2, (int) proc.apvts.state.getProperty ("foundLicense", 0)));
    foundLicense.onChange = [this] (int choice)
    {
        proc.apvts.state.setProperty ("foundLicense", choice, nullptr);
        foundLicense.select (choice);
    };
    foundLoad.onClick = [this]
    {
        if (proc.foundLibrary.busy())
        {
            proc.foundLibrary.cancelFetch();
            return;
        }
        if (proc.foundLibrary.fetch (proc.foundCategoryMask(), parameter (proc, "foundLink").getValue() > 0.5f ? 0
                                     : juce::jlimit (0, 2, (int) proc.apvts.state.getProperty ("foundLicense", 0)),
                                     3, proc.apvts.state.getProperty ("foundBatchTarget", FoundLibrary::defaultTarget)))
        {
            // Who invites, wants to hear: Turn on Found Sounds
            if (auto* on = proc.apvts.getParameter ("foundOn"); on != nullptr && on->getValue() < 0.5f)
            {
                on->beginChangeGesture();
                on->setValueNotifyingHost (1.0f);
                on->endChangeGesture();
            }
        }
        updateFoundState();
    };
    foundOpen.onClick = []
    {
        FoundLibrary::folder().createDirectory();
        FoundLibrary::folder().revealToUser();
    };

    // Page "Fläche": a recording rendered into a loop in the key of the drone
    addChildComponent (surface);
    addChildComponent (surfaceRemove);
    morphOn      = &pills ("morphOn", { "Aus", "An" });
    morphLevel   = &bar ("morphLevel", "Pegel", "dB", 70);
    morphTonal   = &bar ("morphTonal", "Tonal", "%", 70);
    morphStretch = &bar ("morphStretch", "Dehnung", "x", 70);
    morphWidth   = &bar ("morphWidth", "Breite", "ct", 70);
    for (auto* b : { morphLevel, morphTonal, morphStretch, morphWidth })
        b->valueWidth = 68;
    morphTonal->textFor = [] (float v) { return ui::format (v / 100.0f, "%"); };    // the parameter counts 0 to 100
    morphTonal->setTooltip (ui::U ("Bei 0 % bleibt die spektrale Form der gedehnten Aufnahme. Bei 100 % sammelt sich der Klang in Bändern um die Akkordtöne und ihre Obertöne."));
    morphStretch->setTooltip (ui::U ("Wie viel langsamer die Aufnahme durch die Schleife läuft."));
    morphWidth->setTooltip (ui::U ("Breite jeder Linie in Cent."));
    surfaceRemove.onClick = [this]
    {
        if (proc.padSource.file() == juce::File()) return;
        proc.setPadSource ({});
        updateSurfaceState();
    };
    browser.onGranular = [this] (int i, juce::File file)
    {
        proc.foundLibrary.preview.stop();
        proc.materials.load ((size_t) i, file);
        auto& mode = *proc.apvts.getParameter ("genMode" + String (i + 1));
        mode.beginChangeGesture();
        mode.setValueNotifyingHost (mode.convertTo0to1 (1));
        mode.endChangeGesture();
        tabs.select (1);
        showTab (1);
        lanes.editLayer (i);
    };
    browser.onSurface = [this] (juce::File file)
    {
        proc.foundLibrary.preview.stop();
        proc.setPadSource (file);
        showSurfacePage();
    };

    foundOnly = { &foundNow, &foundLicense, &foundLoad, &foundTarget, &foundOpen, &foundEmpty, foundOn, foundLink, foundLevel, foundDensity, foundTone, foundReverb, foundResponse, &soundPages, &browser,
                  &surface, &surfaceRemove, morphOn, morphLevel, morphTonal, morphStretch, morphWidth };
    for (const auto& ch : sampleBars) for (auto* control : ch) foundOnly.push_back (control);
    for (auto* row : foundRows)
        foundOnly.push_back (row);

    // --- Equalizer ---
    addAndMakeVisible (eqView);
    eqOn = &pills ("eqOn", { "Aus", "An" });
    resSoften = &bar ("resSoften", "Resonanzdämpfung", "%", 144);
    resThreshold = &bar ("resThreshold", "Schwelle", "dB", 88);
    resSmooth = &bar ("resSmooth", "Glättung", "%", 84);
    resSoften->setTooltip (ui::U ("0 % ist aus. Über 50 % stärkere Dämpfung bis 12 dB pro Spitze, auch bei ausgeschaltetem EQ."));
    resThreshold->setTooltip (ui::U ("Abstand zum lokalen Spektrum. Kleinere Werte erfassen mehr Spitzen."));
    resSmooth->setTooltip (ui::U ("Höhere Werte glätten die Erkennung über längere Zeit."));
    eqOnly = { &eqView, eqOn, &eqPresets, resSoften, resThreshold, resSmooth };
    addAndMakeVisible (smoothView);
    addAndMakeVisible (focusReset);
    focusReset.onClick = [this]
    {
        for (auto id : FilterlaborProcessor::focusIds)
        {
            auto& param = parameter (proc, id);
            param.beginChangeGesture();
            setRealValue (param, 0);
            param.endChangeGesture();
        }
        smoothView.repaint();
    };
    smoothMode = &pills ("resMode", { "Soft", "Hard" });
    smoothEnabled = &pills ("resEnabled", { "Aus", "An" });
    smoothLimit = &bar ("resLimit", "Max. Cut", "dB", 82);
    smoothOnly = { &smoothView, &focusReset, smoothMode, smoothLimit };
    smoothDials = { &bar ("resSoften", "Soften", "%"), &bar ("resThreshold", "Schwelle", "dB"),
                    &bar ("resDetail", "Detail", "%"), &bar ("resSmooth", "Glättung", "%"),
                    &bar ("resAttack", "Attack", "s"), &bar ("resRelease", "Release", "s") };
    for (auto* dial : smoothDials) { dial->useDial(); smoothOnly.push_back (dial); }
    smoothDials[2]->setTooltip (ui::U ("Höhere Werte dämpfen schmalere Frequenzbereiche."));
    smoothDials[3]->setTooltip (ui::U ("Höhere Werte glätten die Erkennung über längere Zeit."));
    smoothMode->setTooltip (ui::U ("Soft reagiert auf lokale Spitzen. Hard berücksichtigt auch den Eingangspegel."));

    eqPresets.onBuildMenu = [this] (juce::PopupMenu& menu)
    {
        const auto names = FilterlaborProcessor::eqPresetNames();
        const int match = proc.matchingEqPreset();
        for (int i = 0; i < names.size(); ++i)
            menu.addItem (i + 1, ui::translate (names[i]), true, i == match);
    };
    eqPresets.onChoose = [this] (int id)
    {
        proc.applyEqPreset (id - 1);
        // If you choose a curve, you want to hear it: the EQ goes on. The default setting (everything at 0 dB) leaves
        // the switch.
        if (auto* on = proc.apvts.getParameter ("eqOn"); on != nullptr && id > 1 && on->getValue() < 0.5f)
        {
            on->beginChangeGesture();
            on->setValueNotifyingHost (1.0f);
            on->endChangeGesture();
        }
        eqPresetShown = -2;
        updateEqState();
    };
    for (int b = 0; b < Equalizer::numBands; ++b)
    {
        const String n (b + 1);
        juce::StringArray types;
        for (const char* name : eqTypeNames)
            types.add ("Band " + n + ": " + name);
        eqType[(size_t) b] = &drop (("eq" + n + "Type").toRawUTF8(), types, ui::cyan);
        eqFreq[(size_t) b] = &bar (("eq" + n + "Freq").toRawUTF8(), "Frequenz", "Hz");
        eqGain[(size_t) b] = &bar (("eq" + n + "Gain").toRawUTF8(), "Gain", "dB");
        eqQ[(size_t) b]    = &bar (("eq" + n + "Q").toRawUTF8(), "Q", "");
        for (juce::Component* c : { (juce::Component*) eqType[(size_t) b], (juce::Component*) eqFreq[(size_t) b],
                                    (juce::Component*) eqGain[(size_t) b], (juce::Component*) eqQ[(size_t) b] })
            eqOnly.push_back (c);
    }

    // --- in all views ---
    solver   = &pills ("solver", { "Fast", "Fine", "Precise" });
    fat      = &bar ("fat", "Fett", "%");
    fatColor = &bar ("fatColor", "Farbe", "%");
    revMix   = &bar ("revMix", "Hall-Mix", "%");
    gain     = &bar ("gain", "Gain", "dB");
    for (auto* b : { cutoffDial, resDial, fA, fD, fS, fR, aA, aD, aS, aR, fat, fatColor, revMix })
        b->useDial();
    solver->setVisible (tab == 0 && fmodel::usesSaturation (proc.currentFilter().model) && saturation->currentValue() > 0.0f);
    for (auto* b : { fA, fD, fS, fR })
        b->onValueChange = [this] { filterEnvelope.repaint(); };
    for (auto* b : { aA, aD, aS, aR })
        b->onValueChange = [this] { ampEnvelope.repaint(); };
    revMix->textFor = [] (float mix) { return mix <= 0.0f ? String ("Aus") : ui::format (mix, "%"); };

    // Help where the effect depends on a second setting.
    playDrone.setTooltip (ui::U ("Den Dauerton starten oder stoppen. Im Tab Drone stellst du seinen Klang ein."));
    playNote.setTooltip (ui::U ("Spielt eine kurze Note mit den aktuellen Lab-Einstellungen."));
    labPresets.setTooltip (ui::U ("Lab-Klang wählen. Fett, Farbe und Hall-Mix wechseln mit. Gain bleibt gleich."));
    labReset.setTooltip (ui::U ("Stellt den Lab-Klang einschließlich Fett, Farbe und Hall-Mix auf Init."));
    presets.setTooltip (ui::U ("Ein Drone-Preset startet den Drone und stellt auch Filter, Hall und EQ ein."));
    eqPresets.setTooltip (ui::U ("Eine Kurve wählen und den EQ einschalten."));
    hallPresets.setTooltip (ui::U ("Raum wählen. Wenn der Hall-Mix aus ist, startet er bei 40 %."));
    solver->setTooltip (ui::U ("Fast, Fine und Precise berechnen das Filter in einem, zwei oder drei Durchläufen. Mehr Durchläufe erhöhen die Genauigkeit und die CPU-Last."));
    saturation->setTooltip (ui::U ("Bei 0 % arbeitet das Filter linear. Dann genügt immer ein Durchlauf."));
    circuit.setTooltip (ui::U ("Stufe anklicken, um die Filtersteilheit zu wählen. Die Balken zeigen die Sättigung pro Stufe."));
    for (auto* env : { &filterEnvelope, &ampEnvelope })
        env->setTooltip (ui::U ("Punkte für Attack, Decay und Release waagerecht ziehen, Sustain senkrecht. Änderungen hörst du ab der nächsten Note."));
    envAmount->setTooltip (ui::U ("Wie weit die Filter-Hüllkurve den Cutoff bewegt. Negative Werte senken ihn."));
    lfoRate->setTooltip (ui::U ("Erhöhe die Tiefe, um die Bewegung des Cutoffs zu hören."));
    fat->setTooltip (ui::U ("Komprimiert den Klang nach dem Filter und erhöht die Sättigung."));
    fatColor->setTooltip (ui::U ("Betont die Höhen vor der Sättigung. Wirkt erst, wenn Fett aufgedreht ist."));
    droneNoiseColor->setTooltip (ui::U ("Stellt die Mittenfrequenz des Rauschens ein. Wirkt nur bei aufgedrehtem Rauschen."));
    droneAirLines->setTooltip (ui::U ("Weich gefiltertes Stereorauschen zum Grundton. 0 % ist aus. Ganz links folgt Glanz der Luft."));
    droneFade->setTooltip (ui::U ("Ganz links folgt das Schwinden der Schwebung."));
    droneBinauralLevel->setTooltip (ui::U ("Pegel des Sinuspaars. Wirkt ab 0,5 Hz binauraler Schwebung."));
    revPitch->setTooltip (ui::U ("Das Intervall wirkt bei aufgedrehtem Shimmer und ausgeschaltetem Halten."));
    revMix->setTooltip (ui::U ("Hallanteil für Instrument, Drone und FX-Eingang. Fundklänge haben ihren eigenen Hallanteil."));

    tab = juce::jlimit (0, 5, (int) proc.apvts.state.getProperty ("uiTab", 0));
    tabs.select (tab);
    tabs.onChange = [this] (int t)
    {
        showTab (t);
        if (t <= 1 && getPeer() != nullptr) grabKeyboardFocus();
    };

    juce::Component::addAndMakeVisible (canvas);
    canvas.setBounds (0, 0, designW, designH);
    refreshTheme();
    refreshLanguage();
    refreshFilter();
    showTab (tab);

    // Retractable at the bottom right corner and through the host, with fixed aspect ratio.
    // The width is in the state of the plugin and applies again the next time it opens.
    // (First read: already setting the boundaries changes the size and writes back the width.)
    const int width = juce::jlimit (minW, maxW, (int) proc.apvts.state.getProperty ("uiWidth", designW));
    setResizable (true, true);
    setResizeLimits (minW, heightFor (minW), maxW, heightFor (maxW));
    getConstrainer()->setFixedAspectRatio ((double) designW / (double) designH);
    setSize (width, heightFor (width));
    updatePresetState();
    updateHallPreset();
    if ((bool) proc.apvts.state.getProperty ("ambientView", proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone))
        setAmbient (true);
    startTimerHz (30);
}

FilterlaborEditor::~FilterlaborEditor()
{
   #if JUCE_PLUGINHOST_VST3
    masterWindow.reset();
    if (proc.studio)
    {
        proc.studio->window.reset();
        proc.studio->instruments.closeEditors();
    }
    if (proc.masterRack) proc.masterRack->closeEditors();
   #endif
    ambient.reset();
    proc.foundLibrary.preview.stop();
    stopTimer();
    stopPreview();
}

void FilterlaborEditor::stopPreview()
{
    if (noteKey == 0 && noteTicks == 0) return;
    noteKey = noteTicks = 0;
    playNote.setLit (false);
    proc.previewNote (0);
}

bool FilterlaborEditor::keyPressed (const juce::KeyPress& key)
{
    if (ambientActive || manager->isVisible() || matrix->isVisible()) return false;
    if (tab == 1 && ! namingPreset && (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey))
    {
        if (dynamic_cast<juce::TextEditor*> (Component::getCurrentlyFocusedComponent())) return false;
        stepPreset (key == juce::KeyPress::upKey ? -1 : 1);
        return true;
    }
    if (namingPreset || key.getModifiers().isAnyModifierKeyDown()) return false;
    if (key == juce::KeyPress::escapeKey && (noteKey || noteTicks))
    {
        stopPreview();
        return true;
    }
    if (tab != 0) return false;
    const int i = String ("ASDFGHJK").indexOfChar ((juce::juce_wchar) key.getKeyCode());
    if (i < 0) return false;
    if (noteKey != key.getKeyCode())
    {
        constexpr int notes[] { 45, 47, 49, 50, 52, 54, 56, 57 };
        noteKey = key.getKeyCode();
        noteTicks = 0;
        playNote.setLit (true);
        proc.previewNote (notes[i]);
    }
    return true;
}

bool FilterlaborEditor::keyStateChanged (bool isDown)
{
    if (isDown || ! noteKey || juce::KeyPress::isKeyCurrentlyDown (noteKey)) return false;
    stopPreview();
    return true;
}

void FilterlaborEditor::focusLost (FocusChangeType)
{
    stopPreview();
}

void FilterlaborEditor::showTab (int newTab)
{
    if (newTab != 3) proc.foundLibrary.preview.stop();
    stopPreview();
    tab = newTab;
    setWantsKeyboardFocus (tab <= 1);
    if (tab == 0) updateLabPreset();
    if (tab == 1) updatePresetState();
    if (tab == 2) updateHallPreset();
    proc.apvts.state.setProperty ("uiTab", tab, nullptr);

    for (auto* c : labOnly)   c->setVisible (tab == 0);
    for (auto* c : droneOnly) c->setVisible (tab == 1);
    for (auto* c : hallOnly)  c->setVisible (tab == 2);
    for (auto* c : foundOnly) c->setVisible (tab == 3);
    for (auto* c : eqOnly)    c->setVisible (tab == 4);
    for (auto* c : smoothOnly) c->setVisible (tab == 5);
    smoothEnabled->setVisible (tab == 5 || tab == 4);
    endPresetNaming (false);
    if (tab == 3)
    { foundNow.tick(); updateFoundState(); }
    if (tab == 3 && soundPage == 3) updateSurfaceState();
    if (tab == 1 && dronePage == 3) updateChangePage (true);
    if (tab == 4)
    {
        eqTypeShown.fill (-1);
        eqView.tick();
        updateEqState();
    }

    layout();
    repaint();
}

void FilterlaborEditor::refreshLanguage()
{
    displayedLanguage = ui::language();
    const bool english = displayedLanguage == ui::Language::english;
    languageButton.setLabel (english ? "EN" : "DE");
    languageButton.setTooltip (english ? "Language: English / Deutsch" : "Sprache: Deutsch / English");
    presetUp.setTooltip (layerui::local ("Vorheriges Preset ↑", "Previous preset ↑"));
    presetDown.setTooltip (layerui::local ("Nächstes Preset ↓", "Next preset ↓"));
    presetManage.setTooltip (layerui::local ("Presets verwalten", "Manage presets"));
    presetName.setTextToShowWhenEmpty (ui::translate ("Name des Presets"), ui::muted);
    browser.refreshLanguage();
    if (lanes.expanded()) lanes.refreshLanguage();
    if (tab == 0) updateLabPreset();
    if (tab == 1) updatePresetState();
    if (tab == 2) updateHallPreset();
    if (tab == 3) updateFoundState();
    if (tab == 4) { eqPresetShown = -2; updateEqState(); }
    repaint();
    if (ambient) ambient->repaint();
}

// Parts built before this call (members, an editor of another instance) may still carry the other theme:
// everything that keeps colours of its own gets them again here.
void FilterlaborEditor::refreshTheme()
{
    displayedDark = ui::darkTheme();
    ui::applyTheme (displayedDark);
    themeButton.setIcon (displayedDark ? TextKnob::Icon::moon : TextKnob::Icon::sun);
    presetName.setColour (juce::TextEditor::backgroundColourId, ui::ground);
    presetName.setColour (juce::TextEditor::textColourId, ui::text);
    presetName.applyColourToAllText (ui::text);
    presetName.setTextToShowWhenEmpty (ui::translate ("Name des Presets"), ui::muted);
    browser.refreshTheme();
    repaint();
}

void FilterlaborEditor::refreshFilter()
{
    const auto c = proc.currentFilter();
    filterButton.setLabel (String (fmodel::modelName (c.model)) + ui::U (" · ") + fmodel::displayResponse (c) + ui::U ("  ▾"));
    if (matrix->isVisible()) matrix->refresh();
    bassComp->setEnabled (fmodel::usesBassCompensation (c.model, c.type));
    saturation->setEnabled (fmodel::usesSaturation (c.model));
    bassComp->setAlpha (bassComp->isEnabled() ? 1.f : .45f);
    saturation->setAlpha (saturation->isEnabled() ? 1.f : .45f);
}

void FilterlaborEditor::timerCallback()
{
    if (displayedDark != ui::darkTheme()) refreshTheme();
    if (displayedLanguage != ui::language()) refreshLanguage();
    if (proc.foundLibrary.importReady.exchange (false)) enableSamples();
   #if JUCE_PLUGINHOST_VST3
    if (proc.masterRack && proc.masterRack->monitorMuted && ! masterWindow && isShowing())
        masterButton.onClick();
   #endif
    if (ambientActive) return;
   #if JUCE_PLUGINHOST_VST3
    if (proc.masterRack)
    {
        const auto& stream = proc.studio->broadcast;
        masterButton.setLit (stream.running() || (proc.masterRack->size() > 0 && ! proc.masterRack->bypassAll));
        masterButton.setLabel (stream.running() ? stream.indicator() : "Master");
    }
   #endif
    if (noteTicks == 1) stopPreview();
    else if (noteTicks > 0) --noteTicks;
    if (noteKey && ! juce::KeyPress::isKeyCurrentlyDown (noteKey)) stopPreview();
    const bool running = parameter (proc, "droneOn").getValue() > 0.5f;
    playDrone.setLit (running);
    playDrone.setLabel (running ? ui::U ("■  Drone") : ui::U ("▶  Drone"));
    solver->setVisible (tab == 0 && fmodel::usesSaturation (proc.currentFilter().model) && saturation->currentValue() > 0.0f);
    fatColor->setAlpha (fat->currentValue() > 0.0f ? 1.0f : 0.54f);

    spectrum.update (proc);
    refreshFilter();
    response.repaint();

    if (tab == 5) smoothView.repaint();
    else if (tab == 0)
    {
        circuit.updateMeters();
        if (++presetTick >= 6)
        {
            presetTick = 0;
            updateLabPreset();
        }
        const bool envActive = envAmount->currentValue() != 0;
        filterEnvelope.setAlpha (envActive ? 1.0f : 0.54f);
        for (auto* dial : { fA, fD, fS, fR })
            dial->setAlpha (envActive ? 1.0f : 0.54f);
        const float mix = oscMix->currentValue();
        osc1Wave->setAlpha (mix == 1.0f ? 0.54f : 1.0f);
        osc2Wave->setAlpha (mix == 0.0f ? 0.54f : 1.0f);
        osc2Semi->setAlpha (osc2Wave->getAlpha());
        osc2Detune->setAlpha (osc2Wave->getAlpha());
        lfoRate->setAlpha (lfoDepth->currentValue() > 0.0f ? 1.0f : 0.54f);
        if (inputLevel != nullptr)
            inputLevel->setAlpha (parameter (proc, "inputOn").getValue() > 0.5f ? 1.0f : 0.54f);
    }
    else if (tab == 2)
    {
        reverbView.tick();
        const bool frozen = parameter (proc, "revFreeze").getValue() > 0.5f;
        for (auto* control : { revShimmer, revMod, revDecay, revPreDelay })
            control->setAlpha (frozen ? 0.54f : 1.0f);
        revPitch->setAlpha (! frozen && revShimmer->currentValue() > 0 ? 1.0f : 0.54f);
        if (++presetTick >= 6)
        {
            presetTick = 0;
            updateHallPreset();
        }
    }
    else if (tab == 3)
    {
        foundNow.tick();
        if (soundPage == 1) browser.tick();
        if (soundPage == 3) updateSurfaceState();
        if (++presetTick >= 6)
        {
            presetTick = 0;
            updateFoundState();
        }
    }
    else if (tab == 4)
    {
        eqView.tick();
        updateEqState();
    }
    else
    {
        if (ensembleShown != (parameter (proc, "droneEnsemble").getValue() > 0.5f))
        {
            layout();
            canvas.repaint();
        }
        lanes.tick();
        if (ensembleShown)
        {
            const bool moving = parameter (proc, "droneHold").getValue() < 0.5f;
            droneChange->setEnabled (moving);
            droneChange->setAlpha (moving ? 1.0f : 0.48f);
        }
        if (presetTick == 0)
        {
            bool usesWave = false;
            for (int i = 1; i <= 5 && ! usesWave; ++i)
            {
                const auto n = String (i);
                usesWave = proc.apvts.getRawParameterValue ("genMode" + n)->load() == 0
                           && proc.apvts.getRawParameterValue ("droneSrc" + n)->load() <= (float) drone::swarm
                           && proc.apvts.getRawParameterValue ("droneL" + n)->load() > 0;
            }
            droneWave->setAlpha (usesWave ? 1.0f : 0.54f);
        }
        droneNoiseColor->setAlpha (droneNoise->currentValue() > 0 ? 1.0f : 0.54f);
        if (dronePage == 3) updateChangePage();
        updateFugueState();
        updateBinauralState();
        if (++presetTick >= 6)
        {
            presetTick = 0;
            updatePresetState();
            const bool linked = parameter (proc, "foundLink").getValue() > 0.5f;
            const bool on = parameter (proc, "foundOn").getValue() > 0.5f;
            sampleLink.setLabel (on ? (linked ? ui::U ("Samples · mit Drone   ›") : ui::U ("Samples · frei   ›"))
                                    : ui::U ("Samples · aus   ›"));
            refreshMidiInfo();          // the host can load a state with a different fugue at any time
        }
    }

    if (tab == 3)
    {
        const float drive = proc.responseNow.load (std::memory_order_relaxed);
        if (std::abs (drive - responseShown) > 0.004f || (drive == 0.0f && responseShown != 0.0f))
        {
            responseShown = drive;
            canvas.repaint (responseMeterArea);
        }
    }

    const float target = proc.fatActivity.load (std::memory_order_relaxed);
    const float next = target > fatShown ? target : fatShown + 0.25f * (target - fatShown);
    if (std::abs (next - fatShown) > 0.003f)
    {
        fatShown = next;
        canvas.repaint (fatMeterArea);
    }

    // peak at the exit (falling slowly), and whether the protection is just intervening
    const float peak = proc.takeOutPeak();          // Highest peak since last image, not just the last block
    const float shownNext = peak > outShown ? peak : outShown * 0.93f;
    const int holdNext = proc.takeOutGuard() ? 30 : juce::jmax (0, guardHold - 1);
    if (std::abs (shownNext - outShown) > 1.0e-4f || (holdNext > 0) != (guardHold > 0))
        canvas.repaint (outMeterArea);
    outShown = shownNext;
    guardHold = holdNext;
}

void FilterlaborEditor::updateFoundState()
{
    auto& lib = proc.foundLibrary;
    const bool linked = parameter (proc, "foundLink").getValue() > 0.5f;
    if (tab == 3 && linkedShown != linked)
    {
        layout();
        canvas.repaint();
    }
    if (soundPage == 2)
        for (int i = 0; i < 3; ++i)
        {
            const int token = proc.foundMixer.tokenNow[i].load();
            if (mixerTokens[i] == token) continue;
            mixerTokens[i] = token;
            canvas.repaint (soundContent.withTrimmedTop (146 * i).withHeight (34));
        }
    foundLicense.select (linked ? 0 : juce::jlimit (0, 2, (int) proc.apvts.state.getProperty ("foundLicense", 0)));
    int total = 0, usable = 0, checked = 0;
    for (int c = 0; c < found::numCategories; ++c)
    {
        const int n = lib.count (c, linked);
        foundRows[c]->setCount (n, linked ? lib.count (c) : -1);
        total += n;
        if (foundRows[c]->isOn())
        {
            ++checked;
            usable += n;
        }
    }

    // First say why there was nothing to hear, otherwise what is in the folder
    String hint;
    const bool on = proc.apvts.getRawParameterValue ("foundOn")->load() > 0.5f;
    int fixed = 0, empty = 0;
    for (auto& command : proc.foundMixer.commands)
    {
        fixed += command.load() > 0;
        empty += command.load() == -1;
    }
    if (empty == 3) hint = ui::translate ("Alle Spuren leer. Ziehe eine Datei auf eine Spur.");
    else if (fixed > 0)
        hint = ! on ? ui::translate ("Fundklänge sind aus.") : linked && parameter (proc, "droneOn").getValue() < 0.5f
            ? ui::translate ("Starte die Drone für die fixierten Aufnahmen.") : String (fixed) + ui::translate (" von 3 Spuren fixiert");
    else if (total == 0)
        hint = ui::translate ("Noch keine Klänge im Ordner. Quellen auswählen und Klänge laden.");
    else if (checked == 0)
        hint = ui::translate ("Keine Quelle ausgewählt.");
    else if (usable == 0)
        hint = ui::translate ("Die gewählten Quellen sind leer. Bitte Klänge laden.");
    else if (! on)
        hint = ui::translate ("Fundklänge sind aus. ") + String (usable) + ui::translate (" Klänge liegen bereit.");
    else if (linked && parameter (proc, "droneOn").getValue() < 0.5f)
        hint = ui::translate ("Starte die Drone, um die Aufnahmen zu hören.");
    else
        hint = String (usable) + (linked ? ui::translate (" CC0-Aufnahmen · mit Drone gekoppelt") : ui::translate (" Aufnahmen ausgewählt · freie Wiedergabe"));

    const auto status = lib.status();
    const int batchTarget = proc.apvts.state.getProperty ("foundBatchTarget", FoundLibrary::defaultTarget);
    foundTarget.show (batchTarget > 0 ? ui::translate ("Bis ") + juce::String (batchTarget) : ui::translate ("Ohne Limit"), false);
    foundEmpty.setEnabled (! lib.busy());
    foundLoad.setLabel (lib.busy() ? ui::translate ("Abbrechen") : ui::translate ("Zufallsauswahl laden"));
    if (hint != foundHint || status != foundStatus)
    {
        foundHint = hint;
        foundStatus = status;
        canvas.repaint (foundTextArea);
    }
}

// Drone page "Wandel": target, button texts, dimming and the progress of a journey. Repaints only what changed.
void FilterlaborEditor::updateChangePage (bool recheck)
{
    const auto& state = proc.apvts.state;
    const int choice = juce::jlimit (0, dronePresets::count, (int) state.getProperty ("evolveTarget", 0));
    const auto user = state.getProperty ("evolveTargetUser", "").toString();
    const bool hasTarget = user.isNotEmpty() || choice > 0;
    const bool running = proc.evolutionRunning();

    // Stored choices (the host may load another state), with the defaults 10 minutes, only Key kept, Medium
    {
        const int minutes = (int) state.getProperty ("evolveMinutes", 10);
        int nearest = 0;
        for (int i = 1; i < (int) std::size (evolveMinuteChoices); ++i)
            if (std::abs (evolveMinuteChoices[i] - minutes) < std::abs (evolveMinuteChoices[nearest] - minutes)) nearest = i;
        if (evolveMinutes.current() != nearest) evolveMinutes.select (nearest);
        mutateLocks.setMask ((unsigned) (int) state.getProperty ("mutateLocks", (int) mutate::key) & 63u);
        const int amount = juce::jlimit (0, 2, (int) state.getProperty ("mutateAmount", 1));
        if (mutateAmount.current() != amount) mutateAmount.select (amount);
    }

    // The name of the target: built only when the target or the language changed
    const auto key = user + "|" + String (choice) + "|" + String ((int) ui::language());
    if (key != evolveTargetKey)
    {
        evolveTargetKey = key;
        const auto name = user.isNotEmpty() ? user : choice > 0 ? ui::translate (FilterlaborProcessor::dronePresetNames()[choice]) : String();
        evolveTarget.show (hasTarget ? ui::translate ("Ziel: ") + name : ui::translate ("Ziel wählen"), hasTarget);
    }

    // A journey that really ran to its end has reached its target when the target is the selection without star. A
    // target that merely equals the current sound (nothing ran, or the journey had nothing to move) is not "reached".
    if (running)
        evolveReached = false;
    else if ((evolveWasRunning || recheck) && hasTarget)
        evolveReached = proc.evolutionCompleted()
                        && (user.isNotEmpty() ? proc.userDronePreset() == user
                                              : proc.userDronePreset().isEmpty() && proc.dronePresetChoice() == choice)
                        && ! proc.dronePresetChanged();
    evolveWasRunning = running;

    evolveStart.setLabel (running ? "Stop" : "Start");
    evolveStart.setEnabled (running || hasTarget);
    evolveStart.setAlpha (running || hasTarget ? 1.0f : 0.48f);

    const float progress = running ? juce::jlimit (0.0f, 1.0f, proc.evolutionProgress()) : 0.0f;
    String text;
    if (running)
    {
        const int seconds = juce::jmax (0, (int) std::ceil (proc.evolutionSecondsLeft()));
        const auto time = String (seconds / 60) + ":" + String (seconds % 60).paddedLeft ('0', 2);
        text = ui::translate ("noch %1").replace ("%1", time);
    }
    else if (evolveReached)
        text = ui::translate ("Ziel erreicht");
    if (std::abs (progress - evolveShown) > 0.001f || text != evolveText)
    {
        evolveShown = progress;
        evolveText = text;
        canvas.repaint (evolveMeterArea.getUnion (evolveTextArea));
    }

    const bool busy = proc.mutationBusy();
    mutateRun.setLabel (busy ? "rechnet" : "Mutieren");
    mutateRun.setEnabled (! busy);
    mutateRun.setAlpha (busy ? 0.48f : 1.0f);
    const bool undo = proc.canUndoMutation() && ! busy;
    mutateUndo.setEnabled (undo);
    mutateUndo.setAlpha (undo ? 1.0f : 0.48f);
}

void FilterlaborEditor::startOrStopEvolution()
{
    if (proc.evolutionRunning())
    {
        proc.stopEvolution();
        evolveReached = false;
    }
    else
    {
        const auto& state = proc.apvts.state;
        const int choice = juce::jlimit (0, dronePresets::count, (int) state.getProperty ("evolveTarget", 0));
        const auto user = state.getProperty ("evolveTargetUser", "").toString();
        const double minutes = juce::jlimit (1, 60, (int) state.getProperty ("evolveMinutes", 10));
        bool started = false;
        if (user.isNotEmpty()) started = proc.startEvolutionToUser (user, minutes);
        else if (choice > 0)   started = proc.startEvolution (choice, minutes);
        else return;           // without a target the button does nothing
        // A sound that already equals the target needs no journey: nothing ran, so nothing is "reached" either
        evolveReached = started && proc.evolutionCompleted();
        evolveWasRunning = proc.evolutionRunning();
    }
    updateChangePage();
}

// Sounds page "Fläche": head line, dimming of Remove and the display
void FilterlaborEditor::updateSurfaceState()
{
    using State = PadSource::State;
    const auto stateNow = proc.padSource.state();
    const bool none = stateNow == State::empty || proc.padSource.file() == juce::File();
    const auto name = none ? ui::translate ("keine Aufnahme gewählt") : proc.padSource.name();
    const auto status = none ? ui::translate ("Im Browser unter Spur: Als Klangfläche")
                      : stateNow == State::rendering ? ui::translate ("wird gerechnet")
                      : stateNow == State::ready ? ui::translate ("bereit")
                      : ui::translate ("Datei nicht lesbar");
    surfaceRemove.setEnabled (! none);
    surfaceRemove.setAlpha (none ? 0.48f : 1.0f);
    if (name != surfaceName || status != surfaceStatus || (int) stateNow != surfaceStateShown)
    {
        surfaceName = name;
        surfaceStatus = status;
        surfaceStateShown = (int) stateNow;
        canvas.repaint (surfaceHeadArea.getUnion (surfaceCaptionArea));
    }
    surface.tick();
}

void FilterlaborEditor::showSurfacePage()
{
    soundPage = 3;
    soundPages.select (soundPage);
    if (tab != 3)
    {
        tabs.select (3);
        showTab (3);
    }
    else
    {
        layout();
        updateFoundState();
        canvas.repaint();
    }
    updateSurfaceState();
}

void FilterlaborEditor::updateEqState()
{
    // displays the preset that matches the bands (as in the reverb), otherwise "Own setting"
    if (const int match = proc.matchingEqPreset(); match != eqPresetShown)
    {
        eqPresetShown = match;
        eqPresets.show (ui::U ("EQ · ") + (match == 0 ? ui::translate ("Grundeinstellung") : match > 0 ? ui::translate (FilterlaborProcessor::eqPresetNames()[match]) : ui::translate ("Eigene Kurve")), match > 0);
    }

    // Only offer regulators that evaluate this type of filter.
    for (size_t b = 0; b < eqType.size(); ++b)
    {
        const String id = "eq" + String ((int) b + 1) + "Type";
        const int type = (int) proc.apvts.getRawParameterValue (id)->load();
        if (type == eqTypeShown[b])
            continue;

        eqTypeShown[b] = type;
        const bool live = type != Equalizer::off;
        eqFreq[b]->setAlpha (live ? 1.0f : 0.4f);
        eqQ[b]->setAlpha (live ? 1.0f : 0.4f);
        const bool hasGain = Equalizer::hasGain (type);
        eqGain[b]->setAlpha (hasGain ? 1.0f : 0.4f);
        eqGain[b]->setEnabled (hasGain);
        eqGain[b]->setVisible (hasGain);
        eqFreq[b]->setEnabled (live);
        eqQ[b]->setEnabled (live);
    }
}

/**
    Read a MIDI file as its own fugue, and the message (key and scope, or the reason for failure) is next to
    "Bach piece" for a few seconds.
*/
void FilterlaborEditor::loadMidi (const juce::File& file)
{
    dronePage = 2;
    dronePages.select (dronePage);
    layout();
    canvas.repaint();
    String message;
    midiMessageBad = ! proc.loadMidiFugue (file, message);
    midiMessage = message;
    midiMessageTicks = 240;
    refreshMidiInfo (true);
    updatePresetState();
    canvas.repaint (fugueInfoArea);
}

void FilterlaborEditor::refreshMidiInfo (bool force)
{
    const auto info = proc.midiFugueInfo();
    if (force || info.name != midiInfo.name || info.notes != midiInfo.notes)
    {
        midiInfo = info;
        droneFugue->setItem (bach::userChoice, info.loaded() ? "MIDI: " + info.name : String ("Eigene MIDI-Datei"));
        canvas.repaint (fugueInfoArea);
    }
}

bool FilterlaborEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& path : files)
        if (juce::File (path).hasFileExtension ("mid;midi;wav;aif;aiff;flac;ogg;mp3;png;jpeg;jpg"))
            return true;
    return false;
}

void FilterlaborEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    for (const auto& path : files)
        if (juce::File (path).hasFileExtension ("png;jpeg;jpg"))
        {
            setAmbient (true);
            ambient->filesDropped (files, x, y);
            return;
        }
    if (ambientActive) setAmbient (false);
    int slot = dropSlot (x, y);
    fileDragExit (files);
    // In the case of mixed selection, a MIDI fugue has priority as before.
    for (const auto& path : files)
        if (juce::File (path).hasFileExtension ("mid;midi"))
        {
            // The message is in the drone tab, so switch there
            if (tab != 1)
            {
                tabs.select (1);
                showTab (1);
            }
            loadMidi (juce::File (path));
            return;
        }
    if (slot < 0)
    {
        slot = 0;
        for (int i = 0; i < 3; ++i)
            if (proc.foundLibrary.selection (i).empty) { slot = i; break; }
    }
    int count = 0;
    for (const auto& path : files)
        if (juce::File (path).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3") && count < 3)
        {
            if (tab != 3) { tabs.select (3); showTab (3); }
            importSound ((slot + count++) % 3, juce::File (path));
        }

}

void FilterlaborEditor::updateHallPreset()
{
    const int match = proc.matchingReverbPreset();
    hallPresets.show (ui::translate ("Hall · ") + (match == 0 ? ui::translate ("Grundeinstellung") : match > 0 ? ui::translate (FilterlaborProcessor::reverbPresetNames()[match]) : ui::translate ("Eigener Raum")), match > 0);
}

void FilterlaborEditor::updateBinauralState()
{
    const float hz = proc.apvts.getRawParameterValue ("droneBinaural")->load();
    const int root = 24 + 12 * (int) proc.apvts.getRawParameterValue ("droneOct")->load() + (int) proc.apvts.getRawParameterValue ("droneRoot")->load();

    if (hz != binauralShown || root != binauralRootShown)
    {
        if ((hz >= 0.5f) != (binauralShown >= 0.5f) || binauralShown < 0.0f)
            droneBinauralLevel->setAlpha (hz >= 0.5f ? 1.0f : 0.4f);

        binauralShown = hz;
        binauralRootShown = root;
        canvas.repaint (laneCaptionArea);
    }

    // Unmask: how low is just lowered, in half dB (stands above the layers)
    const float thin = proc.apvts.getRawParameterValue ("droneThin")->load() > 0.0f
                           ? 0.5f * (float) juce::roundToInt (2.0f * proc.drone.thinDepthNow.load (std::memory_order_relaxed)) : -1.0f;
    if (thin != thinShown)
    {
        thinShown = thin;
        canvas.repaint (laneCaptionArea);
    }
}

void FilterlaborEditor::openPresetManager()
{
    if (ambientActive) setAmbient (false);
    if (tab != 1) { tabs.select (1); showTab (1); }
    endPresetNaming (false);
    manager->open();
}

void FilterlaborEditor::stepPreset (int delta)
{
    if (namingPreset || manager->isVisible()) return;
    const auto users = proc.userDronePresetNames();
    const auto name = proc.userDronePreset();
    const int total = nocturne::count + users.size();
    int index = proc.dronePresetChoice() - dronePresets::first;
    if (name.isNotEmpty() && users.contains (name)) index = nocturne::count + users.indexOf (name);
    if (index < 0) index = delta > 0 ? -1 : 0;
    index = (index + delta + total) % total;
    if (index < nocturne::count) loadPreset (dronePresets::first + index, {});
    else loadPreset (0, users[index - nocturne::count]);
}

void FilterlaborEditor::loadPreset (int choice, const String& name)
{
    auto apply = [self = Component::SafePointer<FilterlaborEditor> (this), choice, name] (int result)
    {
        if (! self || result != 1) return;
        if (name.isEmpty()) self->proc.applyDronePreset (choice, choice > 0);
        else if (! self->proc.applyUserDronePreset (name, true))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Filterlabor",
                layerui::local ("Preset konnte nicht geladen werden.", "Could not load preset."), "OK", self.getComponent());
            return;
        }
        self->manager->setVisible (false);
        self->updatePresetState();
        if (! self->ambientActive && self->isShowing()) self->grabKeyboardFocus();
    };
    if (! proc.dronePresetChanged()) { apply (1); return; }
    using layerui::local;
    presetDialog = juce::AlertWindow::showScopedAsync (juce::MessageBoxOptions().withAssociatedComponent (ambientActive ? static_cast<Component*> (ambient.get()) : this)
        .withTitle (local ("Preset wechseln?", "Switch presets?"))
        .withMessage (local ("Ungespeicherte Änderungen gehen verloren.", "Unsaved changes will be lost."))
        .withButton (local ("Abbrechen", "Cancel"), 0).withButton (local ("Verwerfen", "Discard"), 1), apply);
}

void FilterlaborEditor::updatePresetState()
{
    // Star = adjusted since loading
    const auto userName = proc.userDronePreset();
    const bool dirty = proc.dronePresetChanged();
    presetSave.setLit (dirty && ! namingPreset);
    if (! namingPreset)
        presetSave.setLabel (! dirty || userName.isEmpty() ? layerui::local ("Speichern …", "Save as …") : layerui::local ("Speichern", "Save"));
    presets.show ((userName.isEmpty() ? ui::translate (proc.dronePresetName()) : userName) + (dirty ? " *" : ""),
                  proc.userDronePreset().isNotEmpty() || proc.dronePresetChoice() > 0);
}

/** "Save": instead of selecting, a field appears for the name Enter or OK backup, Esc or abandon. */
void FilterlaborEditor::beginPresetNaming (bool copy)
{
    namingPreset = true;
    presetName.setColour (juce::TextEditor::outlineColourId, ui::cyan);
    presetName.setColour (juce::TextEditor::focusedOutlineColourId, ui::cyan);
    const auto current = proc.userDronePreset();
    auto suggestion = current.isNotEmpty() ? current : ui::translate (proc.dronePresetName());
    if (copy && (current.isNotEmpty() || proc.dronePresetChoice() > 0))
        suggestion = suggestion.substring (0, 39) + layerui::local (" Kopie", " Copy");
    else if (current.isEmpty()) suggestion = ui::translate ("Mein Drone");
    const auto users = proc.userDronePresetNames();
    const auto base = suggestion;
    if (copy)
        for (int i = 2; users.contains (suggestion, true); ++i) suggestion = base.substring (0, 42) + " " + String (i);
    presetName.setText (suggestion, false);
    presetUp.setVisible (false);
    presetDown.setVisible (false);
    presetManage.setVisible (false);
    presetSave.setLit (false);
    presets.setVisible (false);
    presetName.setVisible (true);
    if (isShowing()) presetName.grabKeyboardFocus();
    presetName.selectAll();
    presetSave.setLabel ("OK");
    presetReset.setLabel (ui::translate ("Abbruch"));
    if (lanes.expanded()) layout();
}

void FilterlaborEditor::endPresetNaming (bool save)
{
    if (! namingPreset)
        return;

    namingPreset = false;
    if (save)
    {
        // Keep user preset names distinct from factory presets.
        auto name = presetName.getText().trim();
        if (FilterlaborProcessor::dronePresetNames().contains (name, true))
            name << ui::translate (" (eigen)");
        if (name != FilterlaborProcessor::legalDronePresetName (name) || proc.userDronePresetNames().contains (name, true)
            || ! proc.saveUserDronePreset (name))
        {
            // empty name or file could not be written: field remains open, red border
            namingPreset = true;
            presetName.setColour (juce::TextEditor::outlineColourId, Colour (0xffFF6B5E));
            presetName.setColour (juce::TextEditor::focusedOutlineColourId, Colour (0xffFF6B5E));
            presetName.repaint();
            return;
        }
    }

    presetName.setVisible (false);
    presets.setVisible (tab == 1);
    presetUp.setVisible (tab == 1);
    presetDown.setVisible (tab == 1);
    presetManage.setVisible (tab == 1);
    presetSave.setLabel ("Speichern");
    presetReset.setLabel ("Reset");
    if (lanes.expanded()) layout();
    if (tab == 1 && isShowing()) grabKeyboardFocus();
    updatePresetState();
}

void FilterlaborEditor::updateFugueState()
{
    const int fugue = (int) proc.apvts.getRawParameterValue ("droneFugue")->load();
    const int mode  = (int) proc.apvts.getRawParameterValue ("droneFugueMode")->load();
    const int note  = proc.drone.fugueNoteNow.load (std::memory_order_relaxed);

    if (fugue != fugueShown || mode != fugueModeShown)
    {
        if (ensembleShown) canvas.repaint (laneCaptionArea);
        // which does nothing at the moment, recedes: the mood as soon as the fugue delivers the chords
        const bool active = fugue > 0;
        droneMood->setAlpha (active && mode != bach::melodyOnly ? 0.4f : 1.0f);
        droneFugueMode->setAlpha (active ? 1.0f : 0.4f);
        droneFugueCycle->setAlpha (active ? 1.0f : 0.4f);
    }

    if (midiMessageTicks > 0 && --midiMessageTicks == 0)
        canvas.repaint (fugueInfoArea);

    if (fugue != fugueShown || mode != fugueModeShown || note != fugueNoteShown)
    {
        fugueShown = fugue;
        fugueModeShown = mode;
        fugueNoteShown = note;
        canvas.repaint (fugueInfoArea);
    }
}

void FilterlaborEditor::resized()
{
    if (ambient && ! ambient->isOnDesktop()) ambient->setBounds (getLocalBounds());
    // The interface retains its design size and is scaled into the window.
    // If the aspect ratio does not fit (a host that passes the default), it sits centrally.
    const float scale = juce::jmin ((float) getWidth() / (float) designW, (float) getHeight() / (float) designH);
    if (scale <= 0.0f)
        return;

    canvas.setTransform (juce::AffineTransform::scale (scale)
                             .translated (0.5f * ((float) getWidth() - scale * (float) designW),
                                          0.5f * ((float) getHeight() - scale * (float) designH)));
    proc.apvts.state.setProperty ("uiWidth", getWidth(), nullptr);
}

void FilterlaborEditor::layout()
{
    panels.clear();
    captions.clear();

    const int pad = 14, gap = 14, top = 80, rowH = 26, titleH = 34;
    const int leftX = 16, leftW = 704, bottom = designH - (tab == 0 ? 48 : 16);
    const int rightX = leftX + leftW + gap, rightW = designW - 16 - rightX;
    auto addPanel = [this] (Rectangle<int> r, const char* title) { panels.push_back ({ r, ui::U (title) }); return r; };

    // Heading
    tabs.setBounds (186, 22, 318, 34);
    playDrone.setBounds (507, 20, 70, 38);
    playNote.setBounds (578, 20, 58, 38);
    ambientButton.setBounds (638, 20, 70, 38);
    const Rectangle<int> selection = tab == 0 ? Rectangle<int> (712, 22, 130, 34) : Rectangle<int> (712, 22, 283, 34);
    presets.setBounds (selection.withWidth (184));
    presetUp.setBounds (898, 22, 32, 34);
    presetDown.setBounds (930, 22, 32, 34);
    presetManage.setBounds (962, 22, 34, 34);
    presetName.setBounds (selection);
    labPresets.setBounds (selection);
    hallPresets.setBounds (selection);
    eqPresets.setBounds (selection);
    focusReset.setBounds (selection.withWidth (154));
    smoothMode->setBounds (selection.withTrimmedLeft (158));
    foundEmpty.setBounds (selection.withWidth (174));
    foundOpen.setBounds (selection.withTrimmedLeft (177));
    labReset.setBounds (14, 786, 134, 38);
    solver->setBounds (845, 22, 150, 34);
    themeButton.setBounds (998, 20, 36, 38);
    languageButton.setBounds (1036, 20, 38, 38);
    solver->setVisible (tab == 0 && fmodel::usesSaturation (proc.currentFilter().model) && saturation->currentValue() > 0.0f);

    // In the case of sound sources, the frequency response makes room for the ongoing recordings.
    // In the EQ, its curve is at the top, filter A below it.
    ensembleShown = tab == 1 && parameter (proc, "droneEnsemble").getValue() > 0.5f;
    const int responseH = tab == 4 ? 244 : tab == 1 ? 270 : 300;
    response.showSpectrum = tab != 4;
    response.setVisible (tab != 3 && tab != 5);
    filterButton.setVisible (response.isVisible());
    cutoffDial->setVisible (tab != 3 && tab != 5);
    resDial->setVisible (tab != 3 && tab != 5);
    if (tab != 3 && tab != 5)
    {
        auto display = addPanel ({ leftX, tab == 4 ? bottom - responseH : top, leftW, responseH }, "").reduced (pad, 10);
        auto knobs = display.removeFromRight (114);
        cutoffDial->setBounds (knobs.removeFromTop (knobs.getHeight() / 2).reduced (0, 2));
        resDial->setBounds (knobs.reduced (0, 2));
        response.setBounds (display.withTrimmedRight (12));
        filterButton.setBounds (response.getRight() - 230, response.getY() - 5, 230, 35);
    }

    const int fatH = 164;
    auto fatPanel = addPanel ({ rightX, bottom - fatH, rightW, fatH }, "Ausgang");
    auto out = fatPanel.reduced (pad, 0).withTrimmedTop (titleH).withTrimmedBottom (8);
    fatMeterArea = Rectangle<int> (out.getRight() - 124, fatPanel.getY() + 8, 124, 18);
    outMeterArea = Rectangle<int> (out.getRight() - 124 - 118, fatPanel.getY() + 8, 112, 18);
    auto gainRow = out.removeFromBottom (rowH);
   #if JUCE_PLUGINHOST_VST3
    if (proc.masterRack)
        masterButton.setBounds (gainRow.removeFromRight (74).expanded (0, 5));
   #endif
    gain->setBounds (gainRow);
    const int dialWidth = out.getWidth() / 3;
    for (auto* b : { fat, fatColor, revMix })
        b->setBounds (out.removeFromLeft (dialWidth));

    const int lowerY = top + responseH + gap;

    if (tab == 0)
    {
        circuit.setBounds (addPanel ({ leftX, lowerY, leftW, 174 }, "").reduced (pad, 10));

        const int envY = lowerY + 174 + gap, envW = (leftW - gap) / 2, envH = bottom - envY;
        auto layEnv = [&] (Rectangle<int> r, ParamBar* a, ParamBar* d, ParamBar* s, ParamBar* rel)
        {
            auto inner = r.reduced (pad, 0).withTrimmedTop (titleH);
            inner.removeFromBottom (8);
            auto knobsRow = inner.removeFromBottom (101);
            const int width = knobsRow.getWidth() / 4;
            for (auto* b : { a, d, s, rel })
                b->setBounds (knobsRow.removeFromLeft (width));
            return inner.withTrimmedBottom (6);
        };
        filterEnvelope.setBounds (layEnv (addPanel ({ leftX, envY, envW, envH }, "Filter-Hüllkurve"), fA, fD, fS, fR));
        ampEnvelope.setBounds (layEnv (addPanel ({ leftX + envW + gap, envY, envW, envH }, "Amp-Hüllkurve"), aA, aD, aS, aR));

        int y = top;
        auto stack = [&] (const char* title, int contentH)
        {
            auto r = addPanel ({ rightX, y, rightW, titleH + contentH + 8 }, title);
            y = r.getBottom() + gap;
            return r.reduced (pad, 0).withTrimmedTop (titleH).withHeight (contentH);
        };

        const int labRow = inputOn != nullptr ? 23 : 25;
        auto f = stack ("Filter A", (inputOn != nullptr ? 6 : 5) * labRow);
        if (inputOn != nullptr)
        {
            // Effect mount: the input running through the filter
            auto row = f.removeFromTop (labRow);
            captions.push_back ({ row.removeFromLeft (64), "Eingang" });
            inputOn->setBounds (row.removeFromLeft (96).withSizeKeepingCentre (96, 22));
            row.removeFromLeft (10);
            inputLevel->setBounds (row);
        }
        for (auto* b : { drive, saturation, bassComp, keyTrack, envAmount })
            b->setBounds (f.removeFromTop (labRow));

        auto o = stack ("Oszillatoren", 2 * 34 + 5 * labRow);
        for (auto item : { std::pair<ChoicePills*, const char*> { osc1Wave, "Osc 1" }, { osc2Wave, "Osc 2" } })
        {
            auto row = o.removeFromTop (34).withTrimmedBottom (4);
            captions.push_back ({ row.removeFromLeft (52), item.second });
            item.first->setBounds (row);
        }
        for (auto* b : { osc2Semi, osc2Detune, oscMix, subLevel, noiseLevel })
            b->setBounds (o.removeFromTop (labRow));

        auto lf = stack ("LFO auf Cutoff", 2 * labRow);
        lfoRate->setBounds (lf.removeFromTop (labRow));
        lfoDepth->setBounds (lf.removeFromTop (labRow));
    }
    else if (tab == 3)
    {
        auto playing = addPanel ({ leftX, top, leftW, 174 }, "Aufnahmen");
        captions.push_back ({ playing.withTrimmedLeft (150).withHeight (34), ui::U ("Dateien auf Spuren ziehen · Spuren rechts verwalten") });
        foundNow.setBounds (playing.reduced (pad, 0).withTrimmedTop (titleH).withTrimmedBottom (10));
        auto lower = addPanel ({ leftX, playing.getBottom() + gap, leftW, bottom - playing.getBottom() - gap }, "");
        auto body = lower.reduced (pad, 12);
        soundPages.setBounds (body.removeFromTop (34).withWidth (420));
        foundNowCaption = body.withY (soundPages.getY()).withHeight (34).withTrimmedLeft (430);
        body.removeFromTop (14);
        soundContent = body;
        browser.setBounds (body);
        browser.setVisible (soundPage == 1);
        if (soundPage == 1) browser.open();
        const int colW = (body.getWidth() - 24) / 2;
        for (int c = 0; c < found::numCategories; ++c)
        {
            foundRows[c]->setVisible (soundPage == 0);
            foundRows[c]->setBounds (body.getX() + (c / 6) * (colW + 24), body.getY() + (c % 6) * 67, colW, 64);
        }
        for (int i = 0; i < 3; ++i)
        {
            auto track = body.withTrimmedTop (146 * i).withHeight (134).reduced (14, 0);
            track.removeFromTop (33);
            const int w = (track.getWidth() - 26) / 2;
            for (int k = 0; k < 5; ++k)
            {
                auto* control = sampleBars[i][k];
                control->setVisible (soundPage == 2);
                control->setBounds (track.getX() + ((k == 1 || k == 2) ? w + 26 : 0),
                                    track.getY() + (k == 0 || k == 1 ? 0 : k == 4 ? 62 : 31), w, 28);
            }
        }

        // Page "Fläche": head line with switch and Remove, the tones, four controls, one line of text
        const bool surfacePage = soundPage == 3;
        for (auto* c : std::initializer_list<juce::Component*> { &surface, &surfaceRemove, morphOn, morphLevel, morphTonal, morphStretch, morphWidth })
            c->setVisible (surfacePage);
        surfaceHeadArea = surfaceCaptionArea = surfaceNoteArea = {};
        if (surfacePage)
        {
            auto s = body;
            auto head = s.removeFromTop (54);
            auto buttons = head.withHeight (34);
            surfaceRemove.setBounds (buttons.removeFromRight (112));
            buttons.removeFromRight (10);
            morphOn->setBounds (buttons.removeFromRight (122).withSizeKeepingCentre (122, 30));
            surfaceHeadArea = head.withTrimmedRight (254);
            s.removeFromTop (8);
            surfaceCaptionArea = s.removeFromTop (20);
            surface.setBounds (s.removeFromTop (200));
            s.removeFromTop (16);
            const int w = (s.getWidth() - 26) / 2;
            const auto first = s.removeFromTop (28);
            s.removeFromTop (6);
            const auto second = s.removeFromTop (28);
            morphLevel->setBounds (first.withWidth (w));
            morphTonal->setBounds (first.withTrimmedLeft (w + 26));
            morphStretch->setBounds (second.withWidth (w));
            morphWidth->setBounds (second.withTrimmedLeft (w + 26));
            s.removeFromTop (14);
            surfaceNoteArea = s.removeFromTop (20);
        }

        const auto panel = addPanel ({ rightX, top, rightW, bottom - fatH - gap - top }, "Fundklänge");
        auto f = panel.reduced (pad, 0).withTrimmedTop (titleH + 10);
        auto switches = f.removeFromTop (37);
        foundOn->setBounds (switches.removeFromLeft (122));
        foundLink->setBounds (switches.withTrimmedLeft (12));
        f.removeFromTop (13);
        for (auto* b : { foundLevel, foundDensity, foundTone, foundReverb, foundResponse })
            b->setBounds (f.removeFromTop (36));
        // under the last control, as wide as its track: what the drone gets from the recordings right now
        responseMeterArea = foundResponse->getBounds().withTrimmedLeft (foundResponse->fixedWidth() - foundResponse->valueWidth + 8)
                                                      .withTrimmedRight (foundResponse->valueWidth + 8)
                                                      .withY (foundResponse->getBottom() - 5).withHeight (3);
        f.removeFromTop (12);
        linkedShown = parameter (proc, "foundLink").getValue() > 0.5f;
        foundLicense.setVisible (soundPage < 2 && ! linkedShown);
        foundLoad.setVisible (soundPage == 0);
        foundTarget.setVisible (soundPage == 0);
        if (soundPage < 2)
        {
            if (linkedShown)
                captions.push_back ({ f.removeFromTop (24), ui::U ("Zufall mit Drone verwendet nur CC0.") });
            else
            {
                captions.push_back ({ f.removeFromTop (22), ui::U ("Lizenz für neue Freesound-Aufnahmen") });
                foundLicense.setBounds (f.removeFromTop (32));
            }
            f.removeFromTop (12);
            if (soundPage == 0)
            {
                auto buttons = f.removeFromTop (38);
                foundTarget.setBounds (buttons.removeFromRight (110).reduced (0, 3));
                foundLoad.setBounds (buttons.withTrimmedRight (8));
            }
        }
        f.removeFromTop (12);
        foundTextArea = f;
    }
    else if (tab == 5)
    {
        auto plot = addPanel ({ leftX, top, leftW, bottom - top }, "Smooth");
        smoothView.setBounds (plot.reduced (pad, 0).withTrimmedTop (42).withTrimmedBottom (14));
        auto params = addPanel ({ rightX, top, rightW, bottom - fatH - gap - top }, "Resonanzdämpfung");
        smoothEnabled->setBounds (params.getRight() - pad - 110, top + 6, 110, 26);
        auto body = params.reduced (pad, 0).withTrimmedTop (43).withTrimmedBottom (11);
        smoothLimit->setBounds (body.removeFromBottom (31));
        for (int i = 0; i < 6; ++i)
            smoothDials[(size_t) i]->setBounds (body.getX() + i % 2 * body.getWidth() / 2,
                body.getY() + i / 2 * body.getHeight() / 3, body.getWidth() / 2, body.getHeight() / 3 - 10);
    }
    else if (tab == 4)
    {
        auto graph = addPanel ({ leftX, top, leftW, bottom - responseH - gap - top }, "Equalizer")
                          .reduced (pad, 0).withTrimmedTop (titleH + 3).withTrimmedBottom (8);
        auto controlsRow = graph.removeFromBottom (28);
        resThreshold->setBounds (controlsRow.removeFromLeft (controlsRow.getWidth() / 2 - 12));
        resSmooth->setBounds (controlsRow.withTrimmedLeft (24));
        auto depthRow = graph.removeFromBottom (28);
        smoothEnabled->setBounds (depthRow.removeFromRight (110));
        resSoften->setBounds (depthRow.withTrimmedRight (15));
        eqView.setBounds (graph.withTrimmedBottom (6));
        const auto eqPanel = addPanel ({ rightX, top, rightW, bottom - fatH - gap - top }, "EQ-Bänder");
        eqOn->setBounds (eqPanel.getRight() - pad - 112, eqPanel.getY() + 6, 112, 26);
        auto q = eqPanel.reduced (pad, 0).withTrimmedTop (titleH + 8);
        for (size_t b = 0; b < eqType.size(); ++b)
        {
            eqType[b]->setBounds (q.removeFromTop (30));
            q.removeFromTop (2);
            for (auto* control : { eqFreq[b], eqGain[b], eqQ[b] })
                control->setBounds (q.removeFromTop (26));
            q.removeFromTop (10);
        }
        eqTextArea = q;
    }
    else if (tab == 2)
    {
        reverbView.setBounds (addPanel ({ leftX, lowerY, leftW, bottom - lowerY }, "Nachhallzeit nach Frequenz")
                                  .reduced (pad, 0).withTrimmedTop (titleH + 2).withTrimmedBottom (10));

        const auto hallPanel = addPanel ({ rightX, top, rightW, bottom - fatH - gap - top }, "Hall");
        auto h = hallPanel.reduced (pad, 0).withTrimmedTop (titleH);
        auto captioned = [this] (juce::Component* c, const char* caption, Rectangle<int> area)
        {
            captions.push_back ({ area.removeFromTop (18), ui::U (caption) });
            c->setBounds (area.removeFromTop (28));
        };
        captioned (revMode, "Raumtyp", h.removeFromTop (58));
        for (auto* b : { revDecay, revSize, revPreDelay, revDiffusion, revDamp, revLowCut, revMod, revWidth })
            b->setBounds (h.removeFromTop (31));
        h.removeFromTop (14);
        captioned (revFreeze, "Halten friert den aktuellen Hall ein", h.removeFromTop (60));
        revShimmer->setBounds (h.removeFromTop (31));
        captioned (revPitch, "Shimmer-Intervall pro Umlauf", h.removeFromTop (55));
    }
    else
    {
        auto lanePanel = addPanel ({ leftX, lowerY, leftW, bottom - lowerY }, "Schichten");
        auto heading = lanePanel.reduced (pad, 0).withHeight (titleH);
        droneEnsemble->setBounds (heading.removeFromRight (170).withSizeKeepingCentre (170, 29));
        laneCaptionArea = heading.withTrimmedLeft (96).withTrimmedRight (8);
        droneDensity->setVisible (ensembleShown);
        droneChange->setVisible (ensembleShown);
        droneHold->setVisible (ensembleShown);
        auto content = lanePanel.reduced (pad, 0).withTrimmedTop (titleH);
        if (ensembleShown)
        {
            auto row = content.removeFromTop (34).withHeight (29);
            droneHold->setBounds (row.removeFromRight (170));
            row.removeFromRight (19);
            droneDensity->setBounds (row.removeFromLeft (228));
            row.removeFromLeft (18);
            droneChange->setBounds (row);
        }
        if (lanes.expanded())
        {
            lanes.setBounds (leftX, top, designW - 2 * leftX, bottom - top);
            lanes.toFront (false);
            filterButton.setBounds (leftX + 88, top + 579, 202, 35);
            filterButton.toFront (false);
        }
        else lanes.setBounds (content.withTrimmedTop (5).withTrimmedBottom (8));

        const auto dronePanel = addPanel ({ rightX, top, rightW, bottom - fatH - gap - top }, "Drone-Generator");
        presetReset.setBounds (dronePanel.getRight() - pad - 154, dronePanel.getY() + 2, 68, 34);
        presetSave.setBounds (dronePanel.getRight() - pad - 84, dronePanel.getY() + 2, 84, 34);
        if (lanes.expanded())
        {
            presetSave.setBounds (leftX + 198, top + 8, 92, 34);
            presetSave.toFront (false);
            if (namingPreset)
            {
                presetReset.setBounds (leftX + 112, top + 8, 84, 34);
                presetReset.toFront (false);
            }
        }
        auto d = dronePanel.reduced (pad, 0).withTrimmedTop (titleH);

        // Labelling, including the control
        auto captioned = [this] (juce::Component* c, const char* caption, Rectangle<int> area)
        {
            captions.push_back ({ area.removeFromTop (18), ui::U (caption) });
            c->setBounds (area.removeFromTop (28));
        };
        captioned (droneRoot, "Grundton", d.removeFromTop (48));
        {
            auto r = d.removeFromTop (48);
            captioned (droneOct, "Oktave", r.removeFromLeft ((r.getWidth() - gap) / 3));
            r.removeFromLeft (gap);
            captioned (droneWave, "Welle (Klassisch, Schwarm)", r);
        }
        captioned (droneMood, "Stimmung", d.removeFromTop (48));
        d.removeFromTop (10);
        dronePages.setBounds (d.removeFromTop (32));
        d.removeFromTop (12);
        const bool movement = dronePage == 0, timbre = dronePage == 1, details = dronePage == 2;
        for (auto* b : { droneMove, droneTempo, droneBeat, droneDrift, droneFilterMove, droneWidth })
        {
            b->setVisible (movement);
            if (movement) b->setBounds (d.removeFromTop (36));
        }
        droneLift->setVisible (timbre);
        if (timbre)
        {
            auto row = d.removeFromTop (30);
            captions.push_back ({ row.removeFromLeft (108), ui::U ("Lage oben") });
            droneLift->setBounds (row.withHeight (27));
        }
        for (auto* b : { droneSmooth, droneAir, droneAirLines, droneThin, droneDetune, droneFade })
        {
            b->setVisible (timbre);
            if (timbre) b->setBounds (d.removeFromTop (31));
        }
        for (auto* b : { droneFugueCycle, droneNoise, droneNoiseColor, droneBinaural, droneBinauralLevel })
            b->setVisible (details);
        midiLoad.setVisible (details);
        droneFugue->setVisible (details);
        droneFugueMode->setVisible (details);
        fugueInfoArea = {};
        if (details)
        {
            auto r = d.removeFromTop (48);
            fugueInfoArea = r.withHeight (18).withTrimmedLeft (80);
            captions.push_back ({ r.removeFromTop (18), ui::U ("Bach-Stück") });
            auto row = r.removeFromTop (28);
            midiLoad.setBounds (row.removeFromRight (72));
            droneFugue->setBounds (row.withTrimmedRight (6));
            droneFugueMode->setBounds (d.removeFromTop (26));
            d.removeFromTop (4);
            for (auto* b : { droneFugueCycle, droneNoise, droneNoiseColor, droneBinaural, droneBinauralLevel })
                b->setBounds (d.removeFromTop (28));
        }

        // Page "Wandel": as high as the other pages (216), so Level and Samples stay where they are
        const bool change = dronePage == 3;
        for (auto* c : std::initializer_list<juce::Component*> { &evolveTarget, &evolveMinutes, &evolveStart, &mutateLocks, &mutateAmount, &mutateRun, &mutateUndo })
            c->setVisible (change);
        evolveMeterArea = evolveTextArea = evolveHelpArea = {};
        if (change)
        {
            auto block = d.removeFromTop (216);
            captions.push_back ({ block.removeFromTop (18), ui::U ("Evolution") });
            evolveTarget.setBounds (block.removeFromTop (28));
            block.removeFromTop (3);
            auto row = block.removeFromTop (28);
            captions.push_back ({ row.removeFromLeft (58), ui::U ("Minuten") });
            evolveStart.setBounds (row.removeFromRight (92));
            row.removeFromRight (8);
            evolveMinutes.setBounds (row.withSizeKeepingCentre (row.getWidth(), 26));
            block.removeFromTop (3);
            auto progress = block.removeFromTop (14);
            evolveTextArea = progress.removeFromRight (92);
            evolveMeterArea = progress.withTrimmedLeft (58).withTrimmedRight (8).withSizeKeepingCentre (progress.getWidth() - 66, 3);
            evolveHelpArea = block.removeFromTop (14);
            block.removeFromTop (8);

            captions.push_back ({ block.removeFromTop (18), ui::U ("Mutation") });
            auto locks = block.removeFromTop (50);
            captions.push_back ({ locks.removeFromLeft (66).withHeight (25), ui::U ("Behalten") });
            mutateLocks.setBounds (locks);
            block.removeFromTop (4);
            auto actions = block.removeFromTop (28);
            mutateAmount.setBounds (actions.removeFromLeft (156).withSizeKeepingCentre (156, 26));
            actions.removeFromLeft (4);
            mutateRun.setBounds (actions.removeFromLeft (86));
            actions.removeFromLeft (4);
            mutateUndo.setBounds (actions);
        }
        d.removeFromTop (6);
        droneLevel->setBounds (d.removeFromTop (34));
        d.removeFromTop (8);
        sampleLink.setBounds (d.removeFromTop (39));
    }
}

void FilterlaborEditor::paint (Graphics& g)
{
    g.fillAll (ui::ground);         // only visible if the window does not have the aspect ratio of the interface
}

void FilterlaborEditor::paintCanvas (Graphics& g)
{
    g.fillAll (ui::ground);

    // Heading
    if (g.clipRegionIntersects ({ 0, 0, designW, 80 }))
    {
        faceplate (g, { 16, 12, designW - 32, 54 }, 25);
        for (int i = 0; i < 4; ++i)
        {
            g.setColour (i == 3 ? ui::tealText : ui::amber);
            g.fillRoundedRectangle (32.0f + 5.0f * i, 25.0f + 3.0f * i, 3.5f, 19.0f, 1.75f);
        }
        g.setColour (ui::text);
        g.setFont (ui::font (18.0f, true).withExtraKerningFactor (0.03f));
        g.drawText ("FILTERLABOR", Rectangle<int> (59, 12, 118, 54), Justification::centredLeft, false);
        if (proc.isEffect())
        {
            g.setColour (ui::orangeText);
            g.setFont (ui::font (12.0f, true));
            g.drawText ("FX", Rectangle<int> (164, 12, 20, 54), Justification::centredLeft, false);
        }
        g.setColour (ui::muted);
        g.setFont (ui::font (13.5f));
        if (tab == 0 && ! solver->isVisible())
            g.drawText (ui::translate ("Linear · 1 Durchlauf"), solver->getBounds(), Justification::centred, false);
    }

    for (const auto& p : panels)
    {
        if (! g.clipRegionIntersects (p.area.expanded (18))) continue;
        faceplate (g, p.area.toFloat(), 24);
        if (p.title.isNotEmpty())
        {
            g.setColour (ui::text);
            g.setFont (ui::font (17.0f, true).withExtraKerningFactor (-0.02f));
            g.drawText (ui::translate (p.title), p.area.reduced (14, 0).withHeight (35), Justification::centredLeft, false);
        }
    }

    if (tab == 0)
    {
        g.setColour (ui::muted);
        g.setFont (ui::font (13.0f));
        g.drawText (ui::translate ("Noten spielen mit A S D F G H J K      ·      Umschalt für Feineinstellung      ·      Doppelklick für Standardwert"),
                    Rectangle<int> (160, 786, 885, 38), Justification::centredLeft);
    }

    // Point at the exit, amber-colored as long as protection intervenes
    {
        g.setColour (guardHold > 0 ? ui::orangeText : ui::muted);
        g.setFont (ui::font (12.0f));
        const String peakText = outShown > 0.001f ? ui::format (juce::Decibels::gainToDecibels (outShown), "dB") : ui::U ("–∞ dB");
        g.drawText ((guardHold > 0 ? ui::translate ("Schutz ") : ui::translate ("Spitze ")) + peakText, outMeterArea, Justification::centredRight, false);
    }

    if (tab == 3)
        meter (g, responseMeterArea.toFloat(), responseShown);

    // Indication of how severely the Fat stage is just limited
    {
        auto m = fatMeterArea.toFloat();
        const auto barArea = m.removeFromRight (50.0f).withSizeKeepingCentre (50.0f, 6.0f);
        g.setColour (ui::muted);
        g.setFont (ui::font (11.0f));
        g.drawText (ui::translate ("Begrenzer"), m.withTrimmedRight (8.0f), Justification::centredRight, false);
        meter (g, barArea, fatShown);
    }

    g.setColour (ui::muted);
    g.setFont (ui::font (12.5f));
    for (const auto& c : captions)
        g.drawText (ui::translate (c.second), c.first, Justification::centredLeft, false);

    if (tab == 3)
    {
        g.setColour (ui::muted);
        g.setFont (ui::font (12.5f));
        const bool linked = parameter (proc, "foundLink").getValue() > 0.5f;
        const auto note = soundPage == 0 ? (linked ? ui::translate ("CC0-Auswahl / Dateien") : ui::translate ("Dateien pro Quelle"))
                        : soundPage == 1 ? ui::translate ("15 s Vorschau")
                        : soundPage == 2 ? ui::translate ("Pro Spur und Aufnahme")
                        : ui::translate ("Schleife ") + String ((int) PadSource::loopSeconds) + " s";
        g.drawText (note, foundNowCaption, Justification::centredRight, true);
        if (soundPage == 2)
            for (int i = 0; i < 3; ++i)
            {
                auto r = soundContent.withTrimmedTop (146 * i).withHeight (134);
                g.setColour (ui::line.withAlpha (0.50f));
                g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 14, 1);
                const auto token = proc.foundMixer.tokenNow[i].load();
                const auto choice = proc.foundLibrary.selection (i);
                const auto info = choice.fixed.category >= 0 ? choice.fixed : proc.foundLibrary.info (token);
                g.setColour (ui::tealText);
                g.setFont (ui::font (14.0f, true));
                auto name = ui::translate ("Spur ") + String (i + 1);
                int category = info.category;
                const auto mask = found::channelMask (proc.foundCategoryMask(), linked, i);
                if (choice.empty) category = -1;
                else if (category < 0 && linked && std::has_single_bit (mask))
                    category = std::countr_zero (mask);
                if (category >= 0) name += ui::U ("   ·   ") + ui::U (found::categories[category].label);
                g.drawText (name, r.reduced (14, 0).withHeight (33), Justification::centredLeft);
            }
        auto t = foundTextArea;
        g.setColour (ui::text);
        g.setFont (ui::font (13.5f, true));
        g.drawFittedText (foundHint, t.removeFromTop (36), Justification::topLeft, 2);
        g.setColour (ui::tealText);
        g.setFont (ui::font (12.5f));
        if (foundStatus.isNotEmpty())
            g.drawFittedText (foundStatus, t.removeFromTop (42), Justification::topLeft, 3);
        g.setColour (ui::muted);
        auto help = soundPage == 0 ? ui::translate ("Die Haken bestimmen, aus welchen Ordnern Filterlabor die Aufnahmen wählt. Die Zufallsauswahl lädt bis zu drei neue OGG-Dateien je Quelle.")
                  : soundPage == 1 ? ui::translate ("Laden speichert die Freesound-Vorschau als OGG. Wähle danach unter Spur, wo sie spielen soll. Manuell fixierte Dateien spielen unabhängig von der CC0-Auswahl.")
                  : soundPage == 3 ? ui::translate ("Die Fläche rechnet aus einer Aufnahme eine nahtlose Schleife in den Tönen des Drones. Bei Tonal 0 % bleibt die spektrale Form der gedehnten Aufnahme, bei 100 % sammelt sich der Klang in Bändern um die Akkordtöne und ihre Obertöne. Dehnung macht die Aufnahme langsamer, Breite ist die Breite der Bänder.")
                  : ui::translate ("Low Cut senkt den Bass ab, High Cut die Höhen. Hall schickt die Spur in den gemeinsamen Hall.\n\nZufall variiert Pegel, Höhen und Hall bei jedem neuen Ausschnitt. Die Regler bleiben auf ihrer Spur.");
        g.drawFittedText (help, t, Justification::topLeft, 12, 1.0f);

        if (soundPage == 3)
        {
            auto head = surfaceHeadArea;
            g.setColour (ui::tealText);
            g.setFont (ui::font (14.0f, true));
            g.drawText (surfaceName, head.removeFromTop (34), Justification::centredLeft, true);
            const bool failed = surfaceStateShown == (int) PadSource::State::failed;
            g.setColour (failed ? ui::orangeText : ui::muted);
            g.setFont (ui::font (12.5f));
            g.drawText (surfaceStatus, head, Justification::centredLeft, true);
            g.setColour (ui::muted);
            g.drawText (surfaceStateShown == (int) PadSource::State::rendering ? ui::translate ("wird gerechnet") : ui::translate ("Töne der Fläche"),
                        surfaceCaptionArea, Justification::centredLeft, false);
            g.setFont (ui::font (12.0f));
            g.drawText (ui::translate ("Läuft wie der Drone durch Filter, Fett und Hall und folgt Grundton und Stimmung."),
                        surfaceNoteArea, Justification::centredLeft, true);
        }
    }

    // Drone page "Wandel": progress of a journey, remaining time, one line of help
    if (tab == 1 && dronePage == 3)
    {
        if (evolveShown > 0.0f || proc.evolutionRunning())
            meter (g, evolveMeterArea.toFloat(), evolveShown);
        g.setColour (ui::tealText);
        g.setFont (ui::font (11.5f, true));
        g.drawText (evolveText, evolveTextArea, Justification::centred, false);
        g.setColour (ui::muted);
        g.setFont (ui::font (11.5f));
        g.drawText (ui::translate ("Die Belegung der Spuren bleibt, wie sie ist."), evolveHelpArea, Justification::centredLeft, true);
    }

    // above the layers: explanation, or in binaural beat the two frequencies
    if (tab == 1)
    {
        if (binauralShown >= 0.5f)
        {
            const double carrier = DroneEngine::binauralCarrierHz (binauralRootShown);
            g.setColour (ui::tealText);
            auto hertz = [] (double f) { return String (f, 1).replaceCharacter ('.', ui::language() == ui::Language::english ? '.' : ',') + " Hz"; };
            g.drawText (ui::translate ("Kopfhörer · L ") + hertz (carrier - 0.5 * binauralShown)
                            + "   R " + hertz (carrier + 0.5 * binauralShown)
                            + ui::U ("   ·   ") + ui::format (binauralShown, "Hz") + " (" + DroneEngine::binauralBand (binauralShown) + ")",
                        laneCaptionArea, Justification::centredLeft, false);
            g.setColour (ui::muted);
        }
        else if (ensembleShown)
        {
            g.drawText (fugueShown > 0 ? ui::translate ("Fuge gibt die Töne vor · Orange zeigt die führende Stimme")
                                       : ui::translate ("Orange zeigt die stärkste der drei oberen Stimmen"),
                        laneCaptionArea, Justification::centredLeft, false);
        }
        else if (thinShown >= 0.0f)
        {
            g.drawText (thinShown > 0.0f ? ui::translate ("Entflechten: senkt reibende Teiltöne gerade um bis zu ") + ui::format (thinShown, "dB") + ui::translate (" ab.")
                                         : ui::translate ("Entflechten: gerade reibt nichts, was sich absenken ließe."),
                        laneCaptionArea, Justification::centredLeft, false);
        }
        else
        {
            g.drawText (ui::translate ("Pegel, Tongenerator und Verlauf je Schicht"), laneCaptionArea, Justification::centredLeft, false);
        }
    }

    // Show the current fugue note or a temporary MIDI import message.
    if (tab == 1)
    {
        const bool own = fugueShown == bach::userChoice;
        const auto* f = bach::fugue (fugueShown);
        const int count = own ? midiInfo.notes : (f != nullptr ? f->numNotes : 0);
        if (midiMessageTicks > 0)
        {
            g.setColour (midiMessageBad ? ui::orangeText : ui::tealText);
            g.setFont (ui::font (11.5f));
            g.drawText (midiMessage, fugueInfoArea, Justification::centredRight, true);
        }
        else if (own && count == 0)
        {
            g.setColour (ui::orangeText);
            g.setFont (ui::font (11.5f));
            g.drawText (ui::translate ("keine MIDI-Datei geladen: \"MIDI ...\" drücken"), fugueInfoArea, Justification::centredRight, true);
        }
        else if (count > 0)
        {
            g.setColour (fugueNoteShown > 0 ? ui::tealText : ui::muted);
            g.setFont (ui::mono (11.5f));
            g.drawText (fugueNoteShown > 0 ? ui::translate ("Ton ") + String (fugueNoteShown) + ui::translate (" von ") + String (count) : ui::translate ("Drone starten"),
                        fugueInfoArea, Justification::centredRight, false);
        }
    }

    if (tab == 5)
    {
        g.setColour (ui::muted);
        g.setFont (ui::font (13.0f));
        g.drawText (ui::translate ("Punkte nach oben ziehen für mehr Dämpfung · Doppelklick für Reset"),
                    smoothView.getBounds().translated (0, -42).withHeight (37).withTrimmedLeft (90),
                    Justification::centredRight, true);
    }
    if (tab == 4)
    {
        for (size_t i = 0; i < eqGain.size(); ++i)
            if (! eqGain[i]->isVisible())
            {
                g.setColour (ui::muted);
                g.setFont (ui::font (12.5f));
                const int type = eqTypeShown[i];
                const auto hint = type == Equalizer::off ? ui::translate ("Filtertyp wählen, um das Band zu aktivieren")
                                 : type == Equalizer::notch ? ui::translate ("Q bestimmt die Breite der Kerbe")
                                 : type == Equalizer::bandPass ? ui::translate ("Q bestimmt die Breite des Durchlassbands")
                                 : ui::translate ("Flankensteilheit · 12 dB pro Oktave");
                g.drawText (hint, eqGain[i]->getBounds(), Justification::centredLeft);
            }
        auto key = eqView.getBounds().translated (0, -37).withHeight (37).withTrimmedLeft (102);
        g.setFont (ui::font (12.5f));
        g.setColour (ui::muted);
        g.drawText (ui::translate ("Punkte ziehen für Frequenz und Gain · Mausrad für Q"), key, Justification::centredLeft);
        g.setFont (ui::font (12.5f, true));
        const auto outputKey = key.removeFromRight (126);
        g.setColour (ui::orangeText);
        g.drawText (ui::translate ("●  EQ-Kurve"), key, Justification::centredRight);
        g.setColour (ui::tealText);
        g.drawText (ui::translate ("●  Live-Ausgang"), outputKey, Justification::centredRight);
        g.setColour (ui::muted);
        g.setFont (ui::font (11.5f));
        g.drawFittedText (ui::translate ("Der EQ wirkt nach dem Hall. Das Spektrum zeigt den Ausgang nach Gain und Schutz."),
                          eqTextArea, Justification::topLeft, 3, 1.0f);
    }
}

int FilterlaborEditor::dropSlot (int x, int y)
{
    if (tab != 3) return -1;
    auto pt = foundNow.getLocalPoint (this, juce::Point<int> (x, y));
    if (foundNow.getLocalBounds().contains (pt))
        return 3 * pt.y / foundNow.getHeight();
    pt = canvas.getLocalPoint (this, juce::Point<int> (x, y));
    if (soundPage == 2 && soundContent.contains (pt))
        return juce::jmin (2, (pt.y - soundContent.getY()) / 146);
    return -1;
}

void FilterlaborEditor::fileDragMove (const juce::StringArray&, int x, int y)
{
    foundNow.hover = dropSlot (x, y);
    foundNow.repaint();
}

void FilterlaborEditor::fileDragExit (const juce::StringArray&)
{
    foundNow.hover = -1;
    foundNow.repaint();
}

int FilterlaborEditor::slotCategory (int slot) const
{
    auto& lib = proc.foundLibrary;
    auto info = lib.selection (slot).fixed;
    if (info.category < 0) info = lib.info (proc.foundMixer.tokenNow[slot].load());
    if (info.category >= 0) return info.category;
    if (tab == 3 && soundPage == 1) return browser.folderIndex();
    auto mask = found::channelMask (proc.foundCategoryMask(), true, slot);
    return mask ? std::countr_zero (mask) : (int) found::roomTone;
}

void FilterlaborEditor::enableSamples()
{
    auto& on = parameter (proc, "foundOn");
    if (on.getValue() < 0.5f)
    {
        on.beginChangeGesture();
        on.setValueNotifyingHost (1);
        on.endChangeGesture();
    }
    proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
    foundNow.tick();
    canvas.repaint();
}

void FilterlaborEditor::importSound (int slot, const juce::File& file)
{
    proc.foundLibrary.importFile (slot, file, slotCategory (slot));
}

void FilterlaborEditor::confirmTrash (const juce::File& file)
{
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon)
        .withTitle (ui::translate ("Aus Bibliothek löschen?"))
        .withMessage ((ui::language() == ui::Language::english ? String ("Move ") : String()) + file.getFileName() + ui::translate (" in den Papierkorb verschieben? Auch andere Projekte können diese Aufnahme verwenden."))
        .withButton (ui::translate ("Abbrechen"), 0).withButton (ui::translate ("In den Papierkorb"), 1).withAssociatedComponent (this);
    trashDialog = juce::AlertWindow::showScopedAsync (options,
        [safe = juce::Component::SafePointer<FilterlaborEditor> (this), file] (int result) {
            if (! safe || result != 1) return;
            if (! safe->proc.foundLibrary.trash (file))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Filterlabor",
                    ui::translate ("Datei fehlt, ist geschützt oder die Bibliothek ist gerade beschäftigt."), "OK", safe);
            safe->proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
            safe->canvas.repaint();
        });
}

void FilterlaborEditor::setAmbient (bool on)
{
    if (on == ambientActive) return;
    if (! ambient)
    {
        ambient = std::make_unique<AmbientView> (proc);
        juce::Component::addChildComponent (*ambient);
        ambient->leave = [this] { setAmbient (false); };
        ambient->toggleScreen = [this] { setAmbientScreen (! ambient->isOnDesktop()); };
        ambient->toggleDrone = playDrone.onClick;
        ambient->makeMenu = presets.onBuildMenu;
        ambient->choosePreset = presets.onChoose;
        ambient->stepPreset = [this] (int d) { stepPreset (d); };
        ambient->savePreset = [this]
        {
            if (! proc.dronePresetChanged()) return;
            if (proc.userDronePreset().isNotEmpty() && proc.saveUserDronePreset (proc.userDronePreset())) return;
            setAmbient (false);
            if (tab != 1) { tabs.select (1); showTab (1); }
            beginPresetNaming (true);
        };
    }
    // Back from the full screen first: afterwards the view counts as left and would stay on the desktop.
    if (! on && ambient->isOnDesktop()) setAmbientScreen (false);
    ambientActive = on;
    proc.apvts.state.setProperty ("ambientView", on, nullptr);
    if (on)
    {
        stopPreview();
        proc.foundLibrary.preview.stop();
        endPresetNaming (false);
        canvas.setVisible (false);
        ambient->setBounds (getLocalBounds());
        ambient->setVisible (true);
        ambient->toFront (false);
        ambient->enter();
    }
    else
    {
        if (ambient->isOnDesktop()) setAmbientScreen (false);
        ambient->pause();
        ambient->setVisible (false);
        canvas.setVisible (true);
        showTab (tab);
        if (tab <= 1 && isShowing()) grabKeyboardFocus();
    }
}

void FilterlaborEditor::setAmbientScreen (bool full)
{
    if (! ambientActive || full == ambient->isOnDesktop()) return;
    if (full)
    {
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
        if (! display) return;
        const auto bounds = display->logicalBounds.getSmallestIntegerContainer();
        ambient->addToDesktop (0);
        ambient->setBounds (bounds);
        ambient->setVisible (true);
        ambient->toFront (true);
        if (auto* peer = ambient->getPeer()) peer->setFullScreen (true);
    }
    else
    {
        ambient->removeFromDesktop();
        juce::Component::addAndMakeVisible (*ambient);
        ambient->setBounds (getLocalBounds());
        ambient->toFront (true);
    }
    ambient->setFull (full);
}
