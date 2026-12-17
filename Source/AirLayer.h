#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include "DroneSources.h"

/** What the air layer per block needs to know. */
struct AirParams
{
    float  amount = 0.0f;       // control "air" 0..1, 0 = off
    float  drive = 0.0f;        // Drone level (RMS, measured by DroneEngine): the air follows it
    double baseHz = 0.0;        // Root for the Sparkle band, 0 disables Sparkle
    float  width = 1.0f;
    float  lines = -1.0f;       // Legacy parameter name. Negative values follow Air.
};

/** Air is a high noise band. Sparkle is a separate, softer stereo noise band
    coloured by the root and fifth. Both follow drone RMS before reverb. */
class AirLayer
{
public:
    void prepare (double sampleRate, uint32_t seed = 0x51ED270Bu) noexcept
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        rng = seed ? seed : 1u;
        smooth = (float) (1.0 - std::exp (-1.0 / (0.050 * sr)));
        colourSmooth = (float) (1.0 - std::exp (-(double) controlInterval / (0.35 * sr)));
        sparkleRng = rng ^ 0x9E3779B9u;
        if (! sparkleRng) sparkleRng = 1u;
        shimmer.start (19.0f, sparkleRng);

        // Second-order high-pass and low-pass filters without peaking.
        gHigh = (float) std::tan (3.14159265358979323846 * std::fmin (5500.0, 0.40 * sr) / sr);
        gLow  = (float) std::tan (3.14159265358979323846 * std::fmin (11000.0, 0.45 * sr) / sr);
        // Normalise white noise to unit RMS and compensate for bandwidth. The measured second factor accounts for
        // narrowing near Nyquist (tests/air_test.cpp).
        noiseNorm = (float) (std::sqrt (3.0) * std::sqrt (0.5 * sr / 7600.0) * std::pow (10.0, (86400.0 / sr - 0.4) / 20.0));

        breathRng = rng;
        breath.start (15.0f, breathRng);
        reset();
    }

    void reset() noexcept
    {
        for (auto& f : filters) f = {};
        for (auto& f : sparkleFilters) f = {};
        noiseGain = noiseTarget = sparkleGain = sparkleTarget = 0.0f;
        colourHz = 0.0;
        counter = 0;
        idle = true;
    }

    /** Add the air to the two channels, deliver false if nothing came along (the buffer is unaffected). */
    bool process (float* left, float* right, int numSamples, const AirParams& p) noexcept
    {
        const float amount = p.amount < 0.0f ? 0.0f : (p.amount > 1.0f ? 1.0f : p.amount);
        const float level = (p.drive > 0.0f ? p.drive : 0.0f) * amount;
        const float sparkle = p.lines < 0.0f ? amount : std::fmin (1.0f, p.lines);
        const float sparkleLevel = p.baseHz > 8.0 && p.drive > 0.0f ? p.drive * sparkle : 0.0f;
        const bool quiet = level <= 1.0e-7f && sparkleLevel <= 1.0e-7f;
        if (quiet && idle)
            return false;

        const float width = p.width < 0.0f ? 0.0f : (p.width > 1.0f ? 1.0f : p.width);
        // Relatedness of the two channels: 0.3 at full width, 1 at width 0
        const float corr = 1.0f - 0.7f * width;
        const float common = std::sqrt (corr), own = std::sqrt (1.0f - corr);
        float loudest = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            if (counter <= 0)
            {
                control (p, level, sparkleLevel);
                counter = controlInterval;
            }
            --counter;

            noiseGain += smooth * (noiseTarget - noiseGain);
            const float n0 = white (rng), n1 = white (rng), n2 = white (rng);
            float l = noiseGain * filters[1].lowpass (filters[0].highpass (common * n0 + own * n1, gHigh), gLow);
            float r = noiseGain * filters[3].lowpass (filters[2].highpass (common * n0 + own * n2, gHigh), gLow);
            loudest = noiseGain > loudest ? noiseGain : loudest;

            sparkleGain += smooth * (sparkleTarget - sparkleGain);
            if (sparkleGain > 1.0e-8f)
            {
                const float shared = common * white (sparkleRng);
                const float x = shared + own * white (sparkleRng);
                const float y = shared + own * white (sparkleRng);
                l += sparkleGain * sparkleFilters[1].lowpass (sparkleFilters[0].highpass (x, lower), upper);
                r += sparkleGain * sparkleFilters[3].lowpass (sparkleFilters[2].highpass (y, lower), upper);
                loudest = std::fmax (loudest, sparkleGain);
            }

            left[i]  += l;
            right[i] += r;
        }

        // completely faded away: next time again without work pass
        idle = quiet && loudest < 1.0e-7f;
        if (idle)
            reset();
        return true;
    }

private:
    static constexpr int controlInterval = 32;

    /** Second order state variable filter (TPT), Q = 0.707. */
    struct Svf
    {
        float highpass (float x, float g) noexcept     { return run (x, g, 0); }
        float lowpass (float x, float g) noexcept      { return run (x, g, 1); }
        float run (float x, float g, int which) noexcept
        {
            const float k = 1.41421356f;
            const float hp = (x - (k + g) * s1 - s2) / (1.0f + k * g + g * g);
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            const float lp = g * bp + s2;
            s2 = g * bp + lp;
            return which == 0 ? hp : lp;
        }
        float s1 = 0.0f, s2 = 0.0f;
    };

    static float white (uint32_t& state) noexcept
    {
        return (float) (drone::xorshift (state) >> 8) * (2.0f / 16777216.0f) - 1.0f;
    }

    void control (const AirParams& p, float level, float sparkleLevel) noexcept
    {
        const float seconds = (float) ((double) controlInterval / sr);

        // Noise: in air 100% about 26 dB under the drone, it breathes around 2 dB
        const float breathDb = 2.0f * breath.advance (seconds, breathRng);
        noiseTarget = level * 0.0501f * noiseNorm * std::pow (10.0f, breathDb / 20.0f);

        sparkleTarget = 0.0f;
        if (sparkleLevel <= 1.0e-7f || ! std::isfinite (p.baseHz)) return;

        // Fold the root into 800–1600 Hz. Smooth octave crossings before
        // updating both Butterworth edges, even during MIDI pitch changes.
        int exponent = 0;
        const double root = 1600.0 * std::frexp (p.baseHz / 800.0, &exponent);
        colourHz += colourHz == 0.0 ? root : colourSmooth * (root - colourHz);
        const double motion = 1.0 + 0.10 * shimmer.advance (seconds, sparkleRng);
        const double edge = std::fmin (colourHz * motion, 0.25 * sr);
        lower = (float) std::tan (3.141592653589793 * edge / sr);
        upper = (float) std::tan (3.141592653589793 * 1.5 * edge / sr);

        // Compensate for bandwidth and sample rate. No pitched oscillators.
        sparkleTarget = sparkleLevel * 0.019f * (float) std::sqrt (1.5 * sr / edge);
    }

    double sr = 48000.0;
    uint32_t rng = 1u, breathRng = 1u;
    float smooth = 0.001f, colourSmooth = 0.01f, gHigh = 0.4f, gLow = 0.9f, noiseNorm = 1.0f;
    float noiseGain = 0.0f, noiseTarget = 0.0f;
    int counter = 0;
    bool idle = true;
    drone::Wanderer breath;
    std::array<Svf, 4> filters;         // left high pass, low pass, right high pass, low pass
    std::array<Svf, 4> sparkleFilters;
    drone::Wanderer shimmer;
    uint32_t sparkleRng = 1u;
    double colourHz = 0.0;
    float lower = 0.0f, upper = 0.0f, sparkleGain = 0.0f, sparkleTarget = 0.0f;
};
