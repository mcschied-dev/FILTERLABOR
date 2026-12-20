#pragma once
#include "FoundSounds.h"

// Coordinates in a 320 x 180 reference image, the same scale as drawCover keeps windows and luminaires in place for
// different aspect ratios.
namespace ambientMotion
{
inline constexpr juce::uint32 gold = 0xffffb565, aqua = 0xff81eaff, red = 0xffff4832, white = 0xffecfaff;
// Weather colours: cold sheet lightning, glints on ice, the wandering band of a radio, warm dust from the ground.
inline constexpr juce::uint32 lightning = 0xffdde8ff, glint = 0xffe8f7ff, band = 0xffd4ecff, sand = 0xffffdfab;

enum class Weather { none, storm, frost, radio, water, ground, room };

// Which weather a pot of the Found Sounds brings (index into found::categories).
inline Weather weatherFor (int category) noexcept
{
    switch (category)
    {
        case found::thunder:     return Weather::storm;
        case found::ice:         return Weather::frost;
        case found::shortwave:
        case found::field:       return Weather::radio;
        case found::hydrophone:
        case found::underwater:  return Weather::water;
        case found::geophone:
        case found::contact:
        case found::metal:       return Weather::ground;
        case found::factory:
        case found::roomTone:
        case found::bunker:      return Weather::room;
        default:                 return Weather::none;
    }
}

struct Sky
{
    Weather kind = Weather::none;
    float level = 0.0f;       // 0 .. 1, already smoothed by the caller
    double drift = 0.0;       // time integral of level in seconds, only ever grows
    Weather other = Weather::none;      // the previous weather while the caller blends from it to kind
    float otherLevel = 0.0f;            // its share, 0 .. 1 (level * (1 - blend))
};

// Flicker of the sheet lightning, 0 .. 1: three unrelated sine waves multiplied and clipped at 0, so the flashes come
// in bursts with dark gaps between them.
inline float flash (double t) noexcept
{
    const auto s = [t] (double hz, double phase) { return std::sin (juce::MathConstants<double>::twoPi * hz * t + phase); };
    return (float) std::max (0.0, s (0.23, 0.4) * s (1.37, 1.1) * s (5.3, 2.6));
}

inline void draw (juce::Graphics& g, const juce::Image& image, juce::Rectangle<int> area,
                  int scene, double t, float opacity, const Sky& sky = {})
{
    using namespace juce;
    if (! image.isValid() || opacity <= 0 || area.isEmpty()) return;
    Graphics::ScopedSaveState save (g);
    const auto dest = RectanglePlacement (RectanglePlacement::centred | RectanglePlacement::fillDestination)
        .appliedTo (image.getBounds().toFloat(), area.toFloat());
    g.addTransform (AffineTransform::scale (dest.getWidth() / 320.f, dest.getHeight() / 180.f)
                    .translated (dest.getX(), dest.getY()));
    const auto wave = [t] (double hz, double phase = 0.) {
        return 0.5f + 0.5f * (float) std::sin (MathConstants<double>::twoPi * hz * t + phase);
    };
    const float slow = 0.65f * wave (0.063, scene) + 0.35f * wave (0.109, 1.4);
    const float flutter = 0.55f * wave (0.57) + 0.3f * wave (1.29) + 0.15f * wave (3.17);

    // Weather: everything below is skipped at level 0, factors are exactly 1 there. Two kinds can be present at once
    // while the caller blends from one to the other; each effect takes the share of its kind.
    const bool calm = ! (sky.level > 0.0f || sky.otherLevel > 0.0f);
    auto share = [&] (Weather w) {
        if (calm || w == Weather::none) return 0.0f;
        return std::min (1.0f, (sky.kind == w ? std::max (0.0f, sky.level) : 0.0f)
                             + (sky.other == w ? std::max (0.0f, sky.otherLevel) : 0.0f));
    };
    const float storm = share (Weather::storm), frost = share (Weather::frost), radio = share (Weather::radio),
                water = share (Weather::water), ground = share (Weather::ground), room = share (Weather::room);
    // The lightning grows with the square of the level, but a blend between two kinds fades it linearly.
    const float whole = calm ? 0.0f : std::min (1.0f, std::max (0.0f, sky.level) + std::max (0.0f, sky.otherLevel));
    const float calmer = frost + radio + water + ground + room;      // all weather that is not a storm
    constexpr double rush = 1.0;       // extra speed of weather particles, the same for every kind
    auto jitter = [&] (float x, float y) {      // fast flicker per light, -0.85 .. 0.85
        const double p = x * 0.37 + y * 0.53;
        return 0.55f * (float) (std::sin (MathConstants<double>::twoPi * 9.7 * t + p)
                                * std::sin (MathConstants<double>::twoPi * 13.3 * t + 1.3 + p))
             + 0.3f * (float) std::sin (MathConstants<double>::twoPi * 23.1 * t + scene + 2 * p);
    };
    auto gain = [&] (float x, float y, bool lampOrTube) {
        float k = 1.0f;
        if (radio > 0) k += radio * jitter (x, y);
        if (room > 0 && lampOrTube) k += room;
        return k;
    };

    auto glow = [&] (float x, float y, float rx, float ry, uint32 colour, float level) {
        Graphics::ScopedSaveState local (g);
        g.addTransform (AffineTransform::scale (rx, ry).translated (x, y));
        const auto c = Colour (colour).withAlpha (opacity * level);
        ColourGradient light (c, 0, 0, c.withAlpha (0.f), 1, 0, true);
        light.addColour (0.43, c.withMultipliedAlpha (0.42f));
        g.setGradientFill (light);
        g.fillRect (-1.f, -1.f, 2.f, 2.f);
    };
    auto sheen = [&] (float x, float y, float rx, float ry, uint32 colour, float level) {      // weather light
        if (level > 0) glow (x,y,rx,ry,colour,level);
    };
    auto spill = [&] (float x, float y, float w, float h, uint32 colour) {      // room: light spills slowly further
        sheen (x,y,w * 1.4f,h * 1.4f,colour,room * (0.16f + 0.10f * slow));
    };
    auto lamp = [&] (float x, float y, float w, float h, uint32 colour = gold) {
        glow (x,y,w,h,colour,(0.04f + 0.24f * slow) * gain (x, y, true));
        spill (x,y,w,h,colour);
    };
    auto tube = [&] (float x, float y, float w, float h, uint32 colour = white) {
        const float k = gain (x, y, true);
        glow (x,y,w,h,colour,(0.06f + 0.24f * flutter) * k);
        glow (x,y,w * 1.5f,h * 2.5f,colour,0.08f * flutter * k);
        spill (x,y,w,h,colour);
    };
    auto beacon = [&] (float x, float y) {
        const float pulse = std::pow (wave (0.38, x * 0.1), 6.f);
        const float k = gain (x, y, false);
        glow (x,y,6,6,red,std::min (1.0f, 0.45f * pulse * k));
        glow (x,y,1.3f,1.3f,red,std::min (1.0f, 0.84f * pulse * k));
    };

    // Deterministic depth levels, not an accumulation of time step errors. A weather layer is the same field with
    // its own seed, an alpha that follows the level and a shift by the drift: it runs faster without ever jumping.
    enum Kind { rain, snow, dust, marine, grit };
    auto field = [&] (Kind kind, float x, float y, float w, float h, float strength, int salt, double shift) {
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (Rectangle<float> (x,y,w,h).toNearestInt());
        Random rng (16359 + scene + salt);
        const bool wet = kind == rain;
        const int n = (int) (w * h * (wet ? 0.0028f : 0.00155f)) + 6;
        for (int layer = 0; layer < 3; ++layer)
        {
            Path particles;
            for (int i = 0; i < n; ++i)
            {
                const auto seed = rng.nextFloat();
                const auto speed = (wet ? 66. : kind == snow ? 6. : kind == marine ? -1.7 : kind == grit ? -2.4 : 0.95)
                                 * (0.65 + 0.42 * layer + seed * 0.35);
                double position = rng.nextFloat() + t * speed / (h + 12);
                if (shift != 0) position += shift * speed / (h + 12);
                const float v = (float) (position - std::floor (position));
                const float py = y - 6 + v * (h + 12);
                const float px = x + w * rng.nextFloat() + (wet ? -v * 8.f : 7.f * wave (0.04 + seed * 0.05, i) - 3.5f);
                if (wet)
                {
                    const float length = 1.3f + layer * 1.15f + seed;
                    particles.addLineSegment ({px,py,px - length * 8.f / (h + 12),py + length}, 0.13f + layer * 0.045f);
                }
                else
                {
                    const float size = (kind == snow ? 0.43f : 0.28f) * (1.f + layer * 0.60f + seed);
                    particles.addEllipse (px,py,size,size);
                }
            }
            const auto c = Colour (kind == dust || kind == grit ? sand : white);
            g.setColour (c.withAlpha (opacity * strength * (wet ? 0.085f : 0.12f) * (1 + layer * 0.65f)));
            g.fillPath (particles);
        }
    };
    bool hasRain = false, hasMarine = false;
    auto air = [&] (Kind kind, float x = 0, float y = 0, float w = 320, float h = 180) {
        hasRain |= kind == rain;
        hasMarine |= kind == marine;
        field (kind, x, y, w, h, 1.0f, 0, 0.0);
        if (calm) return;
        const float strength = storm * (kind == rain ? 1.0f : 0.6f) + calmer * 0.45f;
        if (! (strength > 0.0f)) return;      // every share is 0 (a weather without particles): no extra field at all
        field (kind, x, y, w, h, strength, 7919, sky.drift * rush);
    };

    // Light that lies behind the particles: sheet lightning in the sky, water breathing from below.
    sheen (90 + 140 * wave (0.047, scene), 6, 250, 88, lightning, 0.5f * storm * whole * flash (t));
    sheen (160, 205, 300, 115, aqua, water * (0.08f + 0.07f * wave (0.09, scene)));

    switch (scene)
    {
        case 0: beacon (122,28); beacon (230,92); lamp (183,105,47,6); glow (235,44,86,32,0xff87ffbd,0.13f * slow); break;
        case 1: air (rain,175,0,124,122); air (rain,63,16,61,78); tube (33,127,18,17,0xff62ffa9); lamp (246,59,32,4); break;
        case 2: lamp (277,51,67,49); air (dust,49,71,139,92); break;
        case 3: beacon (198,39); tube (161,11,18,13,gold); lamp (106,84,25,21); break;
        case 4: air (marine,44,25,239,90); lamp (14,65,11,17); glow (92,36,53,48,aqua,0.14f * slow); break;
        case 5: air (snow); lamp (192,108,52,14); break;
        case 6: air (rain,55,19,214,99); tube (25,98,11,18,0xff69ff96); lamp (305,54,13,22); break;
        case 7: beacon (221,17); lamp (45,101,46,16); lamp (45,145,35,16); break;
        case 8: air (rain,0,28,106,81); air (rain,130,54,39,49); lamp (125,53,9,16); lamp (159,114,15,12); break;
        case 9: air (rain); lamp (214,72,29,6); break;
        case 10: tube (165,28,57,6); glow (276,81,35,52,aqua,0.12f * slow); break;
        case 11: tube (284,129,24,12,gold); lamp (76,118,9,10); break;
        case 12: air (rain); tube (198,62,24,5,gold); lamp (205,118,17,29); break;
        case 13: air (dust,90,42,183,104); tube (44,75,11,8,0xff9aff87); lamp (159,82,27,17); break;
        case 14: lamp (237,84,6,6); lamp (237,153,4,19); beacon (282,45); break;
        case 15: tube (180,85,12,10,aqua); glow (208,85,13,10,aqua,0.27f * wave (0.73)); lamp (122,69,14,9); break;
        case 16: beacon (131,58); lamp (69,51,6,7); glow (263,56,52,18,gold,0.12f * slow); break;
        case 17: air (rain,53,43,261,72); tube (144,17,44,7,gold); lamp (145,156,55,18); break;
        case 18: air (snow); lamp (97,75,29,10); beacon (274,74); break;
        case 19: air (marine,137,35,88,60); glow (179,39,43,48,0xffb0ffca,0.18f * slow); lamp (184,115,13,6); break;
        case 20: beacon (256,21); beacon (152,61); beacon (122,74); beacon (84,79); break;
        case 21: lamp (252,63,29,29); lamp (213,138,52,13); break;
        case 22: tube (159,28,8,14); tube (159,57,6,7); tube (159,151,7,24); break;
        case 23: air (dust); lamp (110,87,20,9); glow (247,49,42,41,red,0.12f * slow); break;
        case 24: air (rain,48,31,264,53); air (rain,192,85,121,23); tube (130,13,6,7,gold); beacon (78,54); break;
        case 25: lamp (252,71,26,13); lamp (242,130,19,19); lamp (40,47,37,18); break;
    }
    if (calm) return;

    // Layers on top that a scene does not bring by itself.
    if (storm > 0 && ! hasRain)
        field (rain, 0, 0, 320, 180, storm * 0.5f, 5051, sky.drift * rush);
    if (water > 0 && ! hasMarine)
        field (marine, 0, 0, 320, 180, water * 0.6f, 2111, sky.drift * rush);
    if (ground > 0)
    {
        sheen (160, 200, 320, 70, sand, ground * (0.05f + 0.03f * slow));
        field (grit, 0, 0, 320, 180, ground * 0.8f, 3557, sky.drift * rush);
        field (grit, 0, 60, 320, 120, ground * 0.8f, 3559, sky.drift * rush);
    }
    if (frost > 0)
    {
        Random rng (48271 + 31 * scene);
        for (int i = 0; i < 28; ++i)
        {
            const float x = 8 + 304 * rng.nextFloat(), y = 6 + 168 * rng.nextFloat();
            const double hz = 0.3 + 0.8 * rng.nextFloat(), phase = MathConstants<double>::twoPi * rng.nextFloat();
            const float a = frost * (0.25f + 0.75f * std::pow (wave (hz, phase), 6.f));
            glow (x, y, 5.5f, 5.5f, glint, 0.5f * a);
            glow (x, y, 1.1f, 1.1f, white, a);
            g.setColour (Colour (glint).withAlpha (opacity * 0.5f * a));
            g.fillRect (x - 3.f, y - 0.07f, 6.f, 0.14f);
            g.fillRect (x - 0.07f, y - 3.f, 0.14f, 6.f);
        }
    }
    if (radio > 0)
    {
        const float y = (float) (std::fmod (t * 11.0 + scene * 23.0, 220.0) - 20.0);
        const auto c = Colour (band).withAlpha (opacity * radio * (0.07f + 0.04f * flutter));
        ColourGradient light (c.withAlpha (0.f), 0, y - 9, c.withAlpha (0.f), 0, y + 9, false);
        light.addColour (0.5, c);
        g.setGradientFill (light);
        g.fillRect (0.f, y - 9, 320.f, 18.f);
    }
}
}
