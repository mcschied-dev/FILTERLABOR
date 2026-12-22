#pragma once

// Included by LayerGenerator after waves::read. The stereo sources have random access at any
// position. Store slowly varying cycles instead of a full PCM copy for every possible selection.
// 110 Hz is the grid, 220 Hz is the reference note so an open fifth is exactly representable.
namespace drone::atlas
{
inline constexpr int first = 6;   // keep Wave and the five Nocturnes materials at their original IDs
inline constexpr const char* families[] {
    "Wave Gardens", "Glass Choirs", "Twin Horizons", "Velvet Circuits", "Low Orbits", "Breath & Bow"
};
struct Sound
{
    const char* name;
    int seconds;
    float colour, detune, speed, motion;
    int phrase;
};
// Each source has its own harmonic balance, stereo beating, tempo, modulation depth and phrasing.
inline constexpr Sound sounds[] {
    { "Iris Drift",    28, .42f, .22f, .09f, .78f, 0 },
    { "Rain Dial",     23, .68f, .17f, .21f, .66f, 3 },
    { "Violet Tide",   34, .27f, .38f, .07f, .51f, 2 },
    { "Amber Fold",    27, .33f, .19f, .13f, .85f, 4 },
    { "Halo Field",    36, .63f, .28f, .06f, .71f, 5 },
    { "Paper Dusk",    24, .26f, .12f, .18f, .65f, 1 },
    { "Thin Blue",     31, .75f, .16f, .11f, .54f, 7 },
    { "Tidal Lines",   32, .51f, .44f, .08f, .97f, 6 },

    { "Opal Snow",     32, .42f, .19f, .17f, .76f, 3 },
    { "Glass Hymn",    30, .22f, .21f, .08f, .40f, 0 },
    { "Frost Bell",    24, .72f, .08f, .22f, .54f, 1 },
    { "Ice Letters",   35, .39f, .26f, .10f, .82f, 7 },
    { "Ghost Keys",    26, .47f, .17f, .28f, .72f, 5 },
    { "Stone Light",   38, .31f, .29f, .05f, .62f, 4 },
    { "Sea Prism",     27, .58f, .40f, .13f, .86f, 2 },
    { "Sky Chimes",    29, .68f, .11f, .19f, .94f, 6 },

    { "Slow Twin",     36, .33f, .16f, .07f, .61f, 2 },
    { "Far Shore",     33, .54f, .37f, .10f, .85f, 0 },
    { "Night Kite",    25, .46f, .54f, .19f, .74f, 5 },
    { "Still Sails",   31, .22f, .26f, .06f, .37f, 1 },
    { "June Haze",     27, .63f, .41f, .12f, .60f, 3 },
    { "Fireflies",     24, .70f, .31f, .21f, .91f, 7 },
    { "Cloud Piers",   37, .44f, .57f, .08f, .87f, 4 },
    { "Hidden Sun",    30, .37f, .46f, .11f, .53f, 6 },

    { "Felt Brass",    26, .56f, .37f, .11f, .84f, 1 },
    { "Soft Relay",    22, .37f, .18f, .26f, .74f, 5 },
    { "Rose Tape",     34, .31f, .47f, .07f, .61f, 4 },
    { "Night Bus",     28, .51f, .22f, .21f, .86f, 3 },
    { "Old Satin",     29, .28f, .14f, .14f, .47f, 0 },
    { "Sunblind",      25, .68f, .31f, .16f, .72f, 6 },
    { "Pine Shadow",   35, .22f, .37f, .09f, .81f, 7 },
    { "Red Lantern",   32, .41f, .49f, .12f, .93f, 2 },

    { "Deep Keel",     38, .26f, .17f, .05f, .86f, 0 },
    { "Basalt Air",    33, .52f, .28f, .08f, .46f, 1 },
    { "Distant Ore",   36, .39f, .14f, .11f, .73f, 7 },
    { "Dark Current",  40, .17f, .33f, .04f, .67f, 4 },
    { "Hull Echo",     26, .41f, .21f, .18f, .82f, 3 },
    { "Earth Pulse",   28, .35f, .26f, .22f, .96f, 5 },
    { "Black Sand",    31, .57f, .43f, .07f, .62f, 2 },
    { "Dawn Relay",    34, .47f, .10f, .13f, .74f, 6 },

    { "Vowel Mist",    31, .33f, .19f, .12f, .71f, 0 },
    { "Silk Cello",    36, .51f, .27f, .07f, .64f, 1 },
    { "Air Thread",    27, .69f, .13f, .16f, .82f, 2 },
    { "Lost Verse",    29, .45f, .32f, .14f, .93f, 3 },
    { "Pale Reed",     26, .56f, .11f, .21f, .74f, 4 },
    { "Night Viola",   33, .31f, .37f, .09f, .46f, 5 },
    { "Hushed Room",   37, .21f, .28f, .06f, .86f, 6 },
    { "Last Vowel",    40, .43f, .16f, .05f, .97f, 7 }
};
inline constexpr int count = (int) std::size (sounds);
static_assert (count == 8 * std::size (families));

struct Tape
{
    static constexpr int fps = 32, points = 128;
    using Frame = std::array<Stereo, points + 1>;
    std::vector<Frame> frames;
    std::array<float, 512> peak {};
    int seconds = 0;

    void compose (int index)
    {
        const auto& s = sounds[index];
        const int group = index / 8;
        seconds = s.seconds;
        frames.resize ((size_t) (seconds * fps + 1));
        using waves::read;
        const double seed = (index + 1) * .61803398875;
        const auto pulse = [] (double x) { return .5f + .5f * waves::read (x); };
        const auto band = [] (float d) { return 1.f / (1 + d * d); };
        double energy = 0;
        float maxPeak = .001f;
        for (size_t j = 0; j < frames.size(); ++j)
        {
            auto& out = frames[j];
            const double t = (double) j / fps, u = t * s.speed;
            const float bloom = pulse (u + seed), slow = pulse (.37 * u + .21 * seed);
            const float light = .12f + .67f * s.colour + .41f * s.motion * (bloom - .5f);
            const float swell = .26f + .53f * slow + .21f * pulse (u * .74 + seed);
            const float flutter = .009f * read (t * (4.1 + .11 * s.phrase)) * slow;
            const float centre = 3 + 9 * bloom;
            const double beat = t * (.16 + 1.21 * s.speed) + .1 * s.phrase;
            constexpr int steps[8][8] {
                {2,4,0,3,2,6,0,4}, {4,0,6,3,0,2,4,0}, {2,3,4,0,6,4,3,0}, {0,6,4,0,2,0,3,4},
                {6,0,3,0,4,3,2,0}, {2,4,6,4,0,3,0,2}, {4,2,3,0,0,6,4,3}, {0,2,0,4,6,0,3,2}
            };
            const int note = steps[s.phrase][(int) beat % 8];
            const float x = (float) waves::wrap (beat);
            const float shape = read (.5 * x);
            const float strike = shape * shape * (s.phrase % 2 ? 2 * x : 2 * (1 - x));
            auto strand = [&] (int h, float amp, double offset, float side)
            {
                if (std::abs (amp) < .00005f) return;
                const auto a = amp * read (offset), b = amp * read (offset + .25);
                // Sum sinusoids as rotating coefficients against the shared lookup table.
                for (int k = 0; k < points; ++k)
                {
                    const int p = (h * k * (waves::n / points)) & (waves::n - 1);
                    const float v = b * waves::sine[p] + a * waves::sine[(p + waves::n / 4) & (waves::n - 1)];
                    out[(size_t) k].l += v * (1 - side);
                    out[(size_t) k].r += v * (1 + side);
                }
            };
            for (int h = 1; h <= 16; ++h)
            {
                const float f = (float) h, tilt = 1 / (1 + f * f * .033f);
                const float pan = (.13f + .31f * s.motion) * read (seed + .17 * h + u * (.21 + .013 * h));
                const double drift = .11 * read (seed + .31 * h + u * .47) + .032 * read (u * 1.19 + .56 * h);
                const double ph = seed * h + drift + .015 * t * s.detune * h;
                const float env = (.30f + .70f * pulse (seed + h * .41 + u * (.52 + .027 * h)));
                const bool even = (h % 2 == 0);
                float amp = 0;
                switch (group)
                {
                    case 0: // Two moving peaks, with alternate even and odd partials.
                        amp = (h == 2 ? .72f : h == 3 ? .22f : 0) + light * tilt * env
                            * (.24f + band ((f - centre) * .71f) + .47f * band (f - 12 * slow)) * (even ? 1.f : .53f);
                        break;
                    case 1: // Frozen strands alternate with the overtones of a new bell.
                        amp = (h == 2 ? .16f : 0) + tilt * light * env * env * (even ? .48f : .23f);
                        if (note && (h == note || h == note * 2 || h == note * 3))
                            strand (h, strike * note / f, ph + .13 * t * h, -.6f * pan);
                        break;
                    case 2: // Opposite slow detuning; the two sides share a quiet centre.
                        if (even || h == 3)
                        {
                            const float a = tilt * (h == 2 ? .48f : (h == 3 ? .18f : light * env * .53f));
                            const double shift = s.detune * (.24 * t + .18 * bloom) * h;
                            strand (h, a, ph + shift, -.73f);
                            strand (h, a, ph - shift, .73f);
                            amp = .3f * a;
                        }
                        break;
                    case 3: // Rounded pulse-width sweep with syncopated swells.
                        if (even) amp = tilt * read (f * (.072 + .136 * light)) * (1.7f / f + .31f * light);
                        if (note == h) amp += .58f * strike;
                        break;
                    case 4: // Octave pedal, moving fifth and a slow low-pass contour.
                        amp = h == 1 ? .35f : h == 2 ? .67f : h == 3 ? .24f * env
                            : even ? .54f * band (f / (2 + 5 * light)) * bloom : 0;
                        if (note == h) amp += .37f * strike;
                        break;
                    default: // Vowel formants and a fine bow vibrato, separated by breathing spaces.
                        if (even)
                        {
                            const float f1 = 2.4f + 3.9f * bloom, f2 = 6.7f + 6.8f * slow;
                            amp = (h == 2 ? .34f : 0.f) + .49f * band (f - f1) + light * .38f * band (.73f * (f - f2));
                            strand (h, .32f * amp, ph + f * (flutter + .13 * t * s.detune), -pan);
                        }
                        break;
                }
                const float breath = group == 5 ? .16f + .84f * shape * shape : 1;
                strand (h, amp * swell * breath, ph + (group == 5 ? f * flutter : 0), pan);
            }
            const float fade = (float) std::min ({ 1., t * 1.6, (seconds - t) * 1.6 });
            auto& p = peak[std::min (peak.size() - 1, j * peak.size() / frames.size())];
            for (auto& v : out)
            {
                v.l *= fade; v.r *= fade;
                p = std::max ({ p, std::abs (v.l), std::abs (v.r) });
                energy += v.l * v.l + v.r * v.r;
            }
            maxPeak = std::max (maxPeak, p);
            out[points] = out[0];
        }
        const float gain = std::min (.91f / maxPeak, .19f * (float) std::sqrt (2. * frames.size() * points / energy));
        for (auto& frame : frames)
            for (auto& v : frame) { v.l *= gain; v.r *= gain; }
    }

    Stereo read (double secondsIn) const noexcept
    {
        const double x = std::clamp (secondsIn, 0., (double) seconds);
        const double pos = x * fps, phase = waves::wrap (110 * x) * points;
        const size_t j = std::min ((size_t) pos, frames.size() - 2), k = (size_t) phase;
        const auto mix = [] (Stereo a, Stereo b, float w) { return Stereo { a.l + w * (b.l - a.l), a.r + w * (b.r - a.r) }; };
        const auto sample = [&] (size_t i) { return mix (frames[i][k], frames[i][k+1], (float) (phase - k)); };
        return mix (sample (j), sample (j+1), (float) (pos - j));
    }
};

inline const std::array<Tape, count>& library()
{
    static const auto bank = []
    {
        std::array<Tape, count> result;
        for (int i = 0; i < count; ++i) result[(size_t) i].compose (i);
        return result;
    }();
    return bank;
}
}
