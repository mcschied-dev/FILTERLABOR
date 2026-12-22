#pragma once

// Included by LayerGenerator after Material and the sine table. These short stereo samples are
// composed here, without recordings. Render once during prepare, shared read-only by all layers.
namespace drone
{
struct GrainReel
{
    Material data;
    std::array<float, 512> peak {};

    explicit GrainReel (int kind)
    {
        constexpr int rate = 24000, frames = 8 * rate;
        // Quiet space between events is intentional. Compensate for it before the layer fader.
        data.gain = kind == 2 ? 3.0f : kind == 3 ? 2.1f : kind == 5 ? 2.3f : 1.0f;
        data.reference = 220;
        data.rate = rate;
        data.samples.resize (frames);
        auto add = [&] (double start, double seconds, float pan, auto sound)
        {
            const int n = (int) (seconds * rate);
            for (int i = 0; i < n; ++i)
            {
                auto& frame = data.samples[((int) (rate * start) + i) % frames];
                const float v = sound ((double) i / rate, (double) i / n);
                frame.l += (1 - pan) * v;
                frame.r += (1 + pan) * v;
            }
        };
        using waves::read;
        if (kind == 1)
        {
            // Breathy, overlapping vowel fragments. No words. Very slow shifts of the first
            // two formants, and a slight downward inflection at the ends of the phrases.
            struct Vowel { double at, len, pitch, colour; float pan; };
            for (auto v : { Vowel { .12, 1.73, 1, .14, -.18f }, { 1.47, .83, 1.5, .82, .13f },
                            { 2.67, 1.95, 1, .52, .23f }, { 4.12, .91, 2, .08, -.28f },
                            { 5.37, 1.13, 1.5, .94, .09f }, { 6.22, 1.68, 1, .32, -.21f } })
            {
                uint32_t seed = 1131;
                float air = 0;
                add (v.at, v.len, v.pan, [&] (double t, double x)
                {
                    const double ph = 220 * v.pitch * t + .024 * read (4.7 * t) - .52 * x*x*x;
                    const float vowel = (float) (.7 * v.colour + .3 * x);
                    const float tone = .45f * read (ph) + (.44f - .29f * vowel) * read (2 * ph)
                                     + (.09f + .38f * vowel) * read (3 * ph) + .11f * read (4 * ph + .13)
                                     + (.17f - .09f * vowel) * read (5 * ph) + .12f * vowel * read (7 * ph);
                    air += .2f * (bipolar (seed) - air);
                    const float env = read (.5 * x);
                    return env * env * (.73f * tone + .11f * air);
                });
            }
        }
        else if (kind == 2)
        {
            // Irregular drops with a rounded rise, a small pitch bend and a second, damped mode.
            uint32_t seed = 529;
            for (double at = 0; at < 8; at += .065 + .38 * uniform01 (seed))
            {
                const double hz = 360 + 1040 * uniform01 (seed);
                const float level = .12f + .45f * uniform01 (seed);
                add (at, .49, .6f * bipolar (seed), [=] (double t, double x)
                {
                    const double phase = hz * t - 1.7 * std::exp (-58 * t);
                    return level * (float) (std::exp (-17 * t) * (1 - std::exp (-128 * t)) * (1 - x))
                           * (read (phase) + .22f * read (phase * 1.51));
                });
            }
        }
        else if (kind == 3)
        {
            // Felt-like notes in an open fifth. The long gaps are part of the phrase.
            constexpr double ratios[] { 1, 1.5, 2, 0, 3, 2, 1.5, 0, 1, 2, 0, 1.5, 2, 0, 3, 0 };
            for (int i = 0; i < 16; ++i)
            {
                const double hz = 220 * ratios[i];
                if (hz == 0) continue;
                add (i * .5, 1.8, i % 2 ? .18f : -.21f, [=] (double t, double x)
                {
                    const double ph = hz * t;
                    return (float) ((1 - std::exp (-35 * t)) * std::exp (-3.4 * t) * (1 - x))
                          * (.65f * read (ph) + .22f * read (ph * 2.001) + .08f * read (ph * 3.005));
                });
            }
        }
        else if (kind == 4)
        {
            // A bowed open chord. Each of the 18 strands has its own pitch drift and swell.
            constexpr double intervals[] { 1, 1.5, 2, 2.25, 3, 4 };
            uint32_t seed = 41;
            for (int i = 0; i < 18; ++i)
            {
                const double hz = 220 * intervals[i % 6] * (1 + .0045 * bipolar (seed));
                const double phase = uniform01 (seed);
                const float amplitude = .16f / (1 + .19f * (i % 6));
                const double start = 8 * uniform01 (seed);
                const double duration = 3.8 + 4 * uniform01 (seed);
                add (start, duration, .55f * bipolar (seed), [=] (double t, double x)
                {
                    const double ph = hz * t + phase + .34 * read (phase + x) + .033 * read (4.3 * t + phase);
                    const float env = read (.5 * x);
                    return amplitude * env * env * (read (ph) + .49f * read (ph * 2) + .22f * read (ph * 3)
                           + .12f * read (ph * 4) + .06f * read (ph * 5));
                });
            }
        }
        else
        {
            // Swells with slightly stretched partials and a soft, very short release.
            // Keeping the fifth quiet leaves room for the pitch of the layer above.
            struct Bell { double at, len, ratio; float pan; };
            for (auto v : { Bell { .1, 1.65, 1, -.28f }, { 1.23, 1.15, 2, .17f }, { 3.08, 2.45, 1.5, .28f },
                            { 4.68, 1.67, 1, -.14f }, { 6.7, .93, 2, -.22f } })
                add (v.at, v.len, v.pan, [=] (double t, double x)
                {
                    const double ph = 220 * v.ratio * t;
                    const float env = (float) (x * x * (1 - std::exp (-48 * (1 - x))));
                    return env * (.62f * read (ph) + .27f * read (2.007 * ph)
                                + .14f * read (3.012 * ph) + .045f * read (5.39 * ph));
                });
        }
        for (size_t i = 0; i < data.samples.size(); ++i)
        {
            auto& p = peak[i * peak.size() / data.samples.size()];
            p = std::max ({ p, std::abs (data.samples[i].l), std::abs (data.samples[i].r) });
        }
        // Each octave is a low-pass decimation for faster grain playback.
        for (int o = 0; o < 3; ++o)
        {
            const auto& src = data.audio (o);
            auto& dst = data.octaves[(size_t) o];
            dst.resize (src.size() / 2);
            for (size_t i = 0; i < dst.size(); ++i)
            {
                const auto a = src[(2*i + src.size() - 1) % src.size()], b = src[2*i], c = src[2*i+1];
                dst[i] = { .25f * (a.l + 2*b.l + c.l), .25f * (a.r + 2*b.r + c.r) };
            }
        }
    }
};

inline constexpr int reelCount = 5;
inline const std::array<GrainReel, reelCount>& grainReels()
{
    static const std::array<GrainReel, reelCount> samples { GrainReel (1), GrainReel (2), GrainReel (3), GrainReel (4), GrainReel (5) };
    return samples;
}
}
