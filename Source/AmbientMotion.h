#pragma once

// Koordinaten in einem 320 x 180 großen Bezugsbild. Dieselbe Skalierung wie
// drawCover hält Fenster und Leuchten auch bei anderem Seitenverhältnis am Ort.
namespace ambientMotion
{
inline constexpr juce::uint32 gold = 0xffffb565, aqua = 0xff81eaff, red = 0xffff4832, white = 0xffecfaff;
inline void draw (juce::Graphics& g, const juce::Image& image, juce::Rectangle<int> area,
                  int scene, double t, float opacity)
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
    auto glow = [&] (float x, float y, float rx, float ry, uint32 colour, float level) {
        Graphics::ScopedSaveState local (g);
        g.addTransform (AffineTransform::scale (rx, ry).translated (x, y));
        const auto c = Colour (colour).withAlpha (opacity * level);
        ColourGradient light (c, 0, 0, c.withAlpha (0.f), 1, 0, true);
        light.addColour (0.43, c.withMultipliedAlpha (0.42f));
        g.setGradientFill (light);
        g.fillRect (-1.f, -1.f, 2.f, 2.f);
    };
    auto lamp = [&] (float x, float y, float w, float h, uint32 colour = gold) {
        glow (x,y,w,h,colour,0.04f + 0.24f * slow);
    };
    auto tube = [&] (float x, float y, float w, float h, uint32 colour = white) {
        glow (x,y,w,h,colour,0.06f + 0.24f * flutter);
        glow (x,y,w * 1.5f,h * 2.5f,colour,0.08f * flutter);
    };
    auto beacon = [&] (float x, float y) {
        const float pulse = std::pow (wave (0.38, x * 0.1), 6.f);
        glow (x,y,6,6,red,0.45f * pulse);
        glow (x,y,1.3f,1.3f,red,0.84f * pulse);
    };

    // Deterministische Tiefenebenen, keine Akkumulation von Zeitschrittfehlern.
    enum Kind { rain, snow, dust, marine };
    auto air = [&] (Kind kind, float x = 0, float y = 0, float w = 320, float h = 180) {
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (Rectangle<float> (x,y,w,h).toNearestInt());
        Random rng (16359 + scene);
        const bool wet = kind == rain;
        const int n = (int) (w * h * (wet ? 0.0028f : 0.00155f)) + 6;
        for (int layer = 0; layer < 3; ++layer)
        {
            Path particles;
            for (int i = 0; i < n; ++i)
            {
                const auto seed = rng.nextFloat();
                const auto speed = (wet ? 66. : kind == snow ? 6. : kind == marine ? -1.7 : 0.95)
                                 * (0.65 + 0.42 * layer + seed * 0.35);
                const double position = rng.nextFloat() + t * speed / (h + 12);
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
            const auto c = Colour (kind == dust ? 0xffffdfab : white);
            g.setColour (c.withAlpha (opacity * (wet ? 0.085f : 0.12f) * (1 + layer * 0.65f)));
            g.fillPath (particles);
        }
    };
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
}
}
