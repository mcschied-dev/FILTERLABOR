#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "Oscillator.h"

/**
    Drone generators (tests/drone_test.cpp). Classic uses a slightly detuned oscillator pair in
    DroneEngine. Swarm spreads seven oscillators across the stereo field. Harmonics lets each partial swell
    independently. Breath turns each into narrow-band noise. Choir applies moving vowel formants. Singing
    bowl uses inharmonic modes with two beating lines per mode.

    Two detuned sawtooths beat faster at higher harmonics. The partial bank instead gives each sinusoid
    independent slow motion per channel, regardless of harmonic order.
*/
namespace drone
{
    enum Source { classic = 0, swarm, overtones, breath, choir, bowl, granular, wavetable, fm, resonator, pulsar, spectralFreeze, numSources };

    inline uint32_t xorshift (uint32_t& s) noexcept
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return s;
    }
    inline float uniform01 (uint32_t& s) noexcept   { return (float) (xorshift (s) >> 8) * (1.0f / 16777216.0f); }
    inline float bipolar (uint32_t& s) noexcept     { return uniform01 (s) * 2.0f - 1.0f; }

    /** Approximately normal with unit variance (sum of four uniform samples). */
    inline float gauss (uint32_t& s) noexcept
    {
        return (uniform01 (s) + uniform01 (s) + uniform01 (s) + uniform01 (s) - 2.0f) * 1.7320508f;
    }

    /** Soft random curve between -1 and 1. */
    struct Wanderer
    {
        void start (float periodSeconds, uint32_t& seed) noexcept
        {
            period = periodSeconds;
            from = next (seed);
            to = next (seed);
            phase = (double) (xorshift (seed) >> 8) * (1.0 / 16777216.0);
            length = 0.6f + 0.8f * (float) (xorshift (seed) >> 8) * (1.0f / 16777216.0f);
        }

        float advance (float seconds, uint32_t& seed) noexcept
        {
            // double: at a slow pace, the steps are smaller than the resolution of float
            phase += (double) seconds / (double) (period * length);
            while (phase >= 1.0)
            {
                phase -= 1.0;
                from = to;
                to = next (seed);
                length = 0.6f + 0.8f * (float) (xorshift (seed) >> 8) * (1.0f / 16777216.0f);
            }
            const float x = (float) phase;
            const float t = x * x * (3.0f - 2.0f * x);                 // Soft harmonics
            return from + (to - from) * t;
        }

        static float next (uint32_t& seed) noexcept   { return (float) (xorshift (seed) >> 8) * (2.0f / 16777216.0f) - 1.0f; }

        float period = 60.0f, length = 1.0f, from = 0.0f, to = 0.0f;
        double phase = 0.0;
    };

    /** A negative Fade follows Beating. A negative Sparkle follows Air. */
    constexpr float follows = -0.1f;

    /**
        A value below zero means "follows". The small threshold approximates rounding when converting the
        parameter.
    */
    inline bool isFollowing (float v) noexcept { return v < -0.001f; }

    /**
        A step of smoothing to a target that arrives safely: latches when the rest is small or the step does
        not change anything in simple accuracy (for very high sampling rates, the value would otherwise remain
        close to the target, Codex found on 14.12.2026).
    */
    inline float approach (float now, float goal, float coeff) noexcept
    {
        const float next = now + coeff * (goal - now);
        return (next == now || std::fabs (goal - next) < 1.0e-4f) ? goal : next;
    }

    /** What a source needs to know in the control tick. */
    struct SourceControl
    {
        float tilt = .5f, colour = .5f, voices = 1;
        double f0 = 110.0;              // fundamental frequency of the layer in Hz
        double sampleRate = 192000.0;
        float  realSeconds = 0.0003f;   // Duration of a control tick
        float  wanderSeconds = 0.0003f; // same duration, scaled with movement and tempo (for the walkers)
        float  depth = 0.5f;            // Depth of movement 0..1
        float  beat = 1.0f;             // Beat control 0..3
        float  smooth = 0.0f;           // Smooth 0..1 (0 = off)
        float  width = 0.7f;            // Stereowidth of this layer 0..1
        float  pan = 0.0f;              // Position of the layer in the panorama, -1..1
        int    interval = 64;           // Samples per control tick
        float  detune = 1.0f;           // Detuning 0..1: fixed detuning of the partials, own drift of the swarm voices (1 = as before)
        float  fading = -1.0f;          // Fade 0..3: Tempo of the envelope curves of the partial bank, negative = follows the beat
        float  thinCoeff = 0.0f;        // Unmask: smoothing of the lowering per control cycle (approximately 300 ms)
    };

    /**
        Smoothness sets the harmonic cutoff for a layer with fundamental f0. At full strength, roll off at
        12 dB per octave where adjacent harmonics become difficult to resolve. Example fundamental/cutoff
        pairs in Hz are 36/100, 73/285, 110/520, 220/1450 and 440/4000. This reduces rough beating on low
        notes. Multiply the cutoff by 2.4 at 50% or 7 at 25%. Zero bypasses smoothing.
    */
    inline double smoothCutoff (double f0, float smooth) noexcept
    {
        const double f = f0 < 20.0 ? 20.0 : f0;
        const double rest = 1.0 - (double) smooth;
        return f * 2.8 * std::pow (f / 36.0, 0.47) * std::exp2 (5.0 * rest * rest);
    }

    //==============================================================================
    /**
        Up to 16 partials. Rotate each phasor once per sample and multiply it by a complex envelope per
        channel. Each envelope combines a steady tone, low-pass filtered complex noise for narrow-band
        amplitude and phase variation, and a slow swell. Interpolate linearly between control ticks.
    */
    class PartialBank
    {
    public:
        static constexpr int maxPartials = 16;

        void prepare (uint32_t seed) noexcept
        {
            rng = seed ? seed : 1u;
            setSource (overtones);
        }

        /** Call only when the layer is silent. Envelopes start at zero. */
        void setSource (int newSource) noexcept
        {
            source = newSource;
            count = 0;
            vowel.start (23.0f, rng);

            auto add = [this] (float ratio, float amp, float offsetHz, float panOffset)
            {
                if (count >= maxPartials)
                    return;
                auto& p = partials[(size_t) count++];
                p = Partial();
                const float cents = 1.5f * bipolar (rng);                                               // Small fixed detuning
                p.ratio = (double) ratio * std::pow (2.0, (double) cents / 1200.0);
                p.base = (double) ratio;
                p.cents = cents;
                p.amp = amp;
                p.offsetHz = offsetHz;
                p.panOffset = panOffset;
                p.phaseOffset = 0.75f * 3.14159265f * bipolar (rng);
                p.order = ratio;
                const double angle = 6.283185307179586 * (double) uniform01 (rng);
                p.re = std::cos (angle);
                p.im = std::sin (angle);
                p.swell.start (8.0f + 22.0f * uniform01 (rng), rng);
                for (auto& v : p.z)
                    v = 0.70710678f * gauss (rng);
            };

            switch (source)
            {
                case breath:
                    // Emphasise odd harmonics as in a blown pipe.
                    for (int n = 1; n <= 12; ++n)
                        add ((float) n, std::pow ((float) n, -1.3f) * ((n & 1) ? 1.0f : 0.55f), 0.0f, 0.8f * bipolar (rng));
                    fading = 1.0f;  swellDepth = 0.55f;  bandwidth = 0.6f;  growth = 0.35f;
                    break;

                case choir:
                    for (int n = 1; n <= 16; ++n)
                        add ((float) n, 1.0f, 0.0f, 0.7f * bipolar (rng));
                    fading = 0.6f;  swellDepth = 0.4f;   bandwidth = 0.5f;  growth = 0.5f;
                    break;

                case bowl:
                {
                    // Modes of a sonic bowl, each double: the two lines lie fractions of a hertz apart
                    const float ratios[5] = { 1.0f, 2.76f, 5.12f, 7.96f, 11.2f };
                    const float amps[5]   = { 1.0f, 0.55f, 0.32f, 0.18f, 0.10f };
                    const float split[5]  = { 0.35f, 0.6f, 0.9f, 1.3f, 1.7f };
                    for (int m = 0; m < 5; ++m)
                    {
                        add (ratios[m], amps[m], 0.0f, -0.7f);
                        add (ratios[m], 0.7f * amps[m], split[m], 0.7f);
                        partials[(size_t) count - 1].ratio = partials[(size_t) count - 2].ratio;    // Both lines share the mode detuning.
                        partials[(size_t) count - 1].cents = partials[(size_t) count - 2].cents;
                    }
                    fading = 0.12f; swellDepth = 0.7f;   bandwidth = 0.15f; growth = 0.0f;
                    break;
                }

                default:        // Overtones
                {
                    // a selection of the series instead of all 16: fewer lines, more air in between
                    const int orders[10] = { 1, 2, 3, 4, 5, 6, 8, 10, 12, 16 };
                    for (int n : orders)
                        add ((float) n, std::pow ((float) n, -1.2f), 0.0f, 0.8f * bipolar (rng));
                    fading = 0.2f;  swellDepth = 0.95f;  bandwidth = 0.25f; growth = 0.0f;
                    break;
                }
            }
        }

        int currentSource() const noexcept      { return source; }

        // --- Unmask: the drone reads the lines and sets a lowering for each partial (DroneEngine.h, thinSearch) ---
        int lineCount() const noexcept                  { return count; }
        double lineHz (int i) const noexcept            { return partials[(size_t) i].freq; }
        float lineLevel (int i) const noexcept          { return partials[(size_t) i].level; }      // stationary level without lowering
        float lineOrder (int i) const noexcept          { return partials[(size_t) i].order; }
        float lineThin (int i) const noexcept           { return partials[(size_t) i].thin; }
        void setThin (int i, float gain) noexcept       { partials[(size_t) i].thinTarget = gain; }
        void releaseThin() noexcept                     { for (auto& p : partials) p.thinTarget = 1.0f; }
        void resetThin() noexcept                       { for (auto& p : partials) p.thin = p.thinTarget = 1.0f; }

        void control (const SourceControl& c) noexcept
        {
            const float vowelPos = std::clamp (2.0f + 2.0f * vowel.advance (c.wanderSeconds, rng) + 4 * (c.colour - .5f), 0.0f, 4.0f);          // 0..4
            const float depth = swellDepth * (0.25f + 0.75f * c.depth);
            const float alpha = 0.28f * 3.14159265f * c.width;                                  // Difference in fade rate between channels
            const float ca = std::cos (alpha), sa = std::sin (alpha);
            const float steady = 1.0f - fading;
            const float mix = 1.0f / std::sqrt (steady * steady + fading * fading);
            const double limit = 0.085 * c.sampleRate;                                          // 16 kHz at 192 kHz
            const float perSample = 1.0f / (float) c.interval;

            // Smooth: partials above the corner fall with 12 dB per octave, plus a steeper inclination of the row and
            // fewer bases between the formants in the choir
            const bool smoothing = c.smooth > 0.001f;
            const double corner = smoothing ? smoothCutoff (c.f0, c.smooth) : 0.0;
            const float floorLevel = 0.02f - 0.017f * c.smooth;

            // Sound strength regardless of how many partial sounds
            float sum = 0.0f, sumPlain = 0.0f;
            float amps[maxPartials];
            for (int i = 0; i < count; ++i)
            {
                auto& p = partials[(size_t) i];
                // Detuning: at 100% the stored ratio (bit-accurate as before), below it proportionally, at 0 pure
                const double ratio = c.detune >= 1.0f ? p.ratio : p.base * std::exp2 ((double) (c.detune * p.cents) / 1200.0);
                double f = c.f0 * ratio + (double) (p.offsetHz * c.beat);
                if (c.colour != .5f && (source == overtones || source == bowl))
                    f *= std::exp2 (.018 * (c.colour - .5) * (p.order - 1));
                p.freq = f;
                float a = (f > 12.0 && f < limit) ? p.amp : 0.0f;
                if (source == choir)
                    a *= formant ((float) f, vowelPos, floorLevel);
                if (c.tilt != .5f) a *= std::pow (p.order, 1.8f * (c.tilt - .5f));
                sumPlain += a * a;
                if (smoothing)
                {
                    const double q = f / corner;
                    a *= (float) (1.0 / std::sqrt (1.0 + q * q * q * q)) * std::pow (p.order, -0.5f * c.smooth);
                }
                amps[i] = a;
                sum += a * a;
            }
            // what the smoothness takes away, is compensated at most by 3 dB: otherwise the remaining lines will
            // emerge
            const float energy = sum > 0.5f * sumPlain ? sum : 0.5f * sumPlain;
            const float scale = energy > 1.0e-12f ? 0.8f / std::sqrt (energy) : 0.0f;
            // Fade: own control or as before the beat
            float fadeRate = c.fading < 0.0f ? c.beat : c.fading;
            if (source == breath) fadeRate *= 2 * c.colour;

            for (int i = 0; i < count; ++i)
            {
                auto& p = partials[(size_t) i];

                // Pointer: rotation per sample, adjustment of amount
                const double w = 6.283185307179586 * p.freq / c.sampleRate;
                p.cw = std::cos (w);
                p.sw = std::sin (w);
                const double fix = 1.5 - 0.5 * (p.re * p.re + p.im * p.im);
                p.re *= fix;
                p.im *= fix;

                // complex low-pass noise, two steps, variance 1: middle and side width of the line in Hz, limited
                // upwards: faster from shrinking a flutter
                const float wanted = bandwidth * fadeRate * (growth > 0.0f ? std::pow (p.order, growth) : 1.0f);
                const float hz = wanted < 2.5f ? wanted : 2.5f;
                const float a = 1.0f - std::exp (-6.2831853f * 0.78f * hz * c.realSeconds);
                if (a > 1.0e-9f)
                {
                    const float b = 1.0f - a;
                    const float sigma = std::sqrt (0.5f * (2.0f - a) * (2.0f - a) * (2.0f - a) / (a * (1.0f + b * b)));
                    for (int k = 0; k < 4; ++k)
                    {
                        p.z[k] += a * (sigma * gauss (rng) - p.z[k]);
                        p.z[4 + k] += a * (p.z[k] - p.z[4 + k]);
                    }
                }
                const float mRe = p.z[4], mIm = p.z[5], sRe = p.z[6], sIm = p.z[7];

                float g = scale * amps[i] * mix * (1.0f - depth * (0.5f + 0.5f * p.swell.advance (c.wanderSeconds, rng)));

                // Unmask: the lowering runs smoothly on its target and sits behind the compensation of the sound
                // (what is lowered is missing in the level).
                p.level = scale * amps[i];
                if (p.thin != p.thinTarget)
                    p.thin = approach (p.thin, p.thinTarget, c.thinCoeff);
                if (p.thin != 1.0f)
                    g *= p.thin;

                float pan = c.pan + c.width * p.panOffset;
                pan = pan < -1.0f ? -1.0f : (pan > 1.0f ? 1.0f : pan);
                const float gl = g * std::sqrt (0.5f * (1.0f - pan)), gr = g * std::sqrt (0.5f * (1.0f + pan));

                // the quiet part is offset left and right in the phase: wide, without jumping in the panorama
                const float half = 0.5f * c.width * p.phaseOffset;
                const float sRe2 = steady * std::cos (half), sIm2 = steady * std::sin (half);

                const float target[4] = { gl * (sRe2 + fading * (ca * mRe + sa * sRe)), gl * ( sIm2 + fading * (ca * mIm + sa * sIm)),
                                          gr * (sRe2 + fading * (ca * mRe - sa * sRe)), gr * (-sIm2 + fading * (ca * mIm - sa * sIm)) };
                for (int k = 0; k < 4; ++k)
                    p.de[k] = (target[k] - p.e[k]) * perSample;
            }
        }

        /** A sample is added to l and r. */
        void render (float& l, float& r) noexcept
        {
            for (int i = 0; i < count; ++i)
            {
                auto& p = partials[(size_t) i];
                const double re = p.re * p.cw - p.im * p.sw;
                p.im = p.re * p.sw + p.im * p.cw;
                p.re = re;
                p.e[0] += p.de[0];  p.e[1] += p.de[1];  p.e[2] += p.de[2];  p.e[3] += p.de[3];
                const float x = (float) p.re, y = (float) p.im;
                l += p.e[0] * x - p.e[1] * y;
                r += p.e[2] * x - p.e[3] * y;
            }
        }

    private:
        struct Partial
        {
            double re = 1.0, im = 0.0, cw = 1.0, sw = 0.0, ratio = 1.0, freq = 0.0;
            float e[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, de[4] = { 0.0f, 0.0f, 0.0f, 0.0f };   // Envelope components L real, L imaginary, R real, R imaginary and increments
            float z[8] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };               // Noise stages 1 and 2, each with complex mid and side components
            float amp = 0.0f, offsetHz = 0.0f, panOffset = 0.0f, phaseOffset = 0.0f, order = 1.0f;
            double base = 1.0;                              // Relationship without detunement
            float cents = 0.0f;                             // fixed detuning in cents for detuning 100 %
            float level = 0.0f;                             // stationary level from the last control tick
            float thin = 1.0f, thinTarget = 1.0f;           // Unmask: lowering as a factor and its goal
            Wanderer swell;
        };

        /** Formant envelope: three resonances that travel between five vowels (U, O, A, E, I). */
        static float formant (float hz, float position, float floorLevel) noexcept
        {
            static const float table[5][3] = { { 320.0f, 750.0f, 2300.0f }, { 450.0f, 800.0f, 2600.0f }, { 700.0f, 1150.0f, 2600.0f },
                                               { 450.0f, 1900.0f, 2550.0f }, { 290.0f, 2250.0f, 2950.0f } };
            const float pos = position < 0.0f ? 0.0f : (position > 3.999f ? 3.999f : position);
            const int v = (int) pos;
            const float t = pos - (float) v;
            const float gains[3] = { 1.0f, 0.35f, 0.12f }, widths[3] = { 90.0f, 110.0f, 160.0f };
            float sum = floorLevel + 0.5f / (1.0f + (hz / 250.0f) * (hz / 250.0f));      // The root note remains even under the first formant.
            for (int k = 0; k < 3; ++k)
            {
                const float centre = table[v][k] + t * (table[v + 1][k] - table[v][k]);
                const float d = (hz - centre) / widths[k];
                sum += gains[k] / (1.0f + d * d);
            }
            return sum;
        }

        std::array<Partial, maxPartials> partials;
        Wanderer vowel;
        int source = overtones, count = 0;
        float fading = 0.2f, swellDepth = 0.9f, bandwidth = 0.25f, growth = 0.0f;
        uint32_t rng = 1u;
    };

    //==============================================================================
    /** Seven detuned oscillators with their own slight drift, distributed in the panorama. */
    class Swarm
    {
    public:
        static constexpr int numVoices = 7;

        void prepare (uint32_t seed) noexcept
        {
            rng = seed ? seed : 1u;
            for (int v = 0; v < numVoices; ++v)
            {
                osc[v].setPhase ((double) uniform01 (rng));
                drift[v].start (13.0f + 4.0f * (float) v, rng);
                gl[v] = gr[v] = 0.0f;
            }
        }

        /** spreadCents: distance of the outermost voice from the center at beat 1. */
        void control (const SourceControl& c, float spreadCents) noexcept
        {
            static const float offset[numVoices] = { 0.0f, -0.21f, 0.24f, -0.55f, 0.5f, -1.0f, 0.93f };
            static const float place[numVoices]  = { 0.0f, -0.35f, 0.35f, 0.7f, -0.7f, -1.0f, 1.0f };
            static const float level[numVoices]  = { 1.0f, 0.8f, 0.8f, 0.7f, 0.7f, 0.6f, 0.6f };

            for (int v = 0; v < numVoices; ++v)
            {
                // Detuning scales the own drift of the voices, the spread remains in the beat
                const float cents = c.detune >= 1.0f ? spreadCents * c.beat * offset[v] + 3.0f * c.depth * drift[v].advance (c.wanderSeconds, rng)
                                                     : spreadCents * c.beat * offset[v] + c.detune * (3.0f * c.depth * drift[v].advance (c.wanderSeconds, rng));
                osc[v].setIncrement (c.f0 * std::pow (2.0, (double) cents / 1200.0) / c.sampleRate);

                float pan = c.pan + c.width * place[v];
                pan = pan < -1.0f ? -1.0f : (pan > 1.0f ? 1.0f : pan);
                const float g = 0.42f * level[v] * std::clamp (1 + 6 * c.voices - v, 0.0f, 1.0f);                       // Sum of squares about 0.7
                gl[v] += 0.05f * (g * std::sqrt (0.5f * (1.0f - pan)) - gl[v]);
                gr[v] += 0.05f * (g * std::sqrt (0.5f * (1.0f + pan)) - gr[v]);
            }
        }

        /** Levels of all voices together (root from the sum of squares), for Unmask. */
        static constexpr float sumLevel = 0.838f;

        void render (float& l, float& r, int wave) noexcept
        {
            for (int v = 0; v < numVoices; ++v)
            {
                const float s = osc[v].next (wave);
                l += gl[v] * s;
                r += gr[v] * s;
            }
        }

    private:
        Oscillator osc[numVoices];
        Wanderer drift[numVoices];
        float gl[numVoices] = {}, gr[numVoices] = {};
        uint32_t rng = 1u;
    };
}
