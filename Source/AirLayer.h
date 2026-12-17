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
    double baseHz = 0.0;        // Drone's root note, from which the high lines (0 = none)
    float  width = 1.0f;        // Stereo width, 0..1
    float  lines = -1.0f;       // "Shine" control 0..1: own level of the high lines, negative = follows the air (as before)
};

/**
    Air adds a quiet layer above the ladder cutoff. Band-limited noise (5.5–11 kHz) has low stereo correlation
    and breathes by 2 dB. Up to five slow sine tones follow octaves and fifths of the root between 1.7 and 7.2
    kHz. At full Air the noise follows about 26 dB below the drone and goes silent with it. Runs at host rate
    after Fat and downsampling, before reverb.
*/
class AirLayer
{
public:
    static constexpr int numLines = 5;

    void prepare (double sampleRate, uint32_t seed = 0x51ED270Bu) noexcept
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        rng = seed ? seed : 1u;
        smooth = (float) (1.0 - std::exp (-1.0 / (0.050 * sr)));
        gate = (float) (1.0 - std::exp (-(double) controlInterval / (0.080 * sr)));

        // Second-order high-pass and low-pass filters without peaking.
        gHigh = (float) std::tan (3.14159265358979323846 * std::fmin (5500.0, 0.40 * sr) / sr);
        gLow  = (float) std::tan (3.14159265358979323846 * std::fmin (11000.0, 0.45 * sr) / sr);
        // Normalise white noise to unit RMS and compensate for bandwidth. The measured second factor accounts for
        // narrowing near Nyquist (tests/air_test.cpp).
        noiseNorm = (float) (std::sqrt (3.0) * std::sqrt (0.5 * sr / 7600.0) * std::pow (10.0, (86400.0 / sr - 0.4) / 20.0));

        breath.start (15.0f, rng);
        for (int i = 0; i < numLines; ++i)
            lines[(size_t) i].swell.start (9.0f + 2.0f * (float) i, rng);
        for (auto& l : lines)
            l.phase = 0.0;                  // same preparation, same result (the phases continue when in and out)
        reset();
    }

    void reset() noexcept
    {
        for (auto& f : filters) f = {};
        for (auto& l : lines) { l.gain = l.open = 0.0f; l.mult = 0; }
        noiseGain = 0.0f;
        counter = 0;
        idle = true;
    }

    /** Add the air to the two channels, deliver false if nothing came along (the buffer is unaffected). */
    bool process (float* left, float* right, int numSamples, const AirParams& p) noexcept
    {
        const float amount = p.amount < 0.0f ? 0.0f : (p.amount > 1.0f ? 1.0f : p.amount);
        const float level = (p.drive > 0.0f ? p.drive : 0.0f) * amount;
        // Shine: own level of the lines, otherwise they hang on the air as before
        const float lineLevel = p.lines < 0.0f ? level : (p.drive > 0.0f ? p.drive : 0.0f) * (p.lines > 1.0f ? 1.0f : p.lines);
        const bool quiet = level <= 1.0e-7f && lineLevel <= 1.0e-7f;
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
                control (p, level, lineLevel, width);
                counter = controlInterval;
            }
            --counter;

            noiseGain += smooth * (noiseTarget - noiseGain);
            const float n0 = white(), n1 = white(), n2 = white();
            float l = noiseGain * filters[1].lowpass (filters[0].highpass (common * n0 + own * n1, gHigh), gLow);
            float r = noiseGain * filters[3].lowpass (filters[2].highpass (common * n0 + own * n2, gHigh), gLow);
            loudest = noiseGain > loudest ? noiseGain : loudest;

            for (auto& line : lines)
            {
                line.gain += smooth * (line.target - line.gain);
                if (line.gain <= 1.0e-8f)
                    continue;
                line.phase += line.inc;
                if (line.phase >= 1.0) line.phase -= 1.0;
                const float s = line.gain * (float) std::sin (6.283185307179586 * line.phase);
                l += line.panL * s;
                r += line.panR * s;
                loudest = line.gain > loudest ? line.gain : loudest;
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

    struct Line
    {
        drone::Wanderer swell;
        double phase = 0.0, inc = 0.0;
        float gain = 0.0f, target = 0.0f, open = 0.0f, panL = 0.7f, panR = 0.7f;
        int mult = 0;               // Multiples of the root note, 0 = no line
    };

    float white() noexcept      { return (float) (drone::xorshift (rng) >> 8) * (2.0f / 16777216.0f) - 1.0f; }

    void control (const AirParams& p, float level, float lineLevel, float width) noexcept
    {
        const float seconds = (float) ((double) controlInterval / sr);

        // Noise: in air 100% about 26 dB under the drone, it breathes around 2 dB
        const float breathDb = 2.0f * breath.advance (seconds, rng);
        noiseTarget = level * 0.0501f * noiseNorm * std::pow (10.0f, breathDb / 20.0f);

        // Lines: octaves and fifths of the root note falling between 1.7 and 7.2 kHz
        static const int candidates[] = { 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512 };
        static const float place[numLines] = { -0.6f, 0.5f, -0.25f, 0.7f, 0.1f };
        int wanted[numLines] = { 0, 0, 0, 0, 0 };
        if (p.baseHz > 8.0)
        {
            int found = 0;
            for (int m : candidates)
            {
                const double f = p.baseHz * (double) m;
                if (f >= 1700.0 && f <= 7200.0 && f < 0.45 * sr && found < numLines)
                    wanted[found++] = m;
            }
        }

        for (int i = 0; i < numLines; ++i)
        {
            auto& line = lines[(size_t) i];

            // other line desired (the root note has changed): first close, then switch, then back on
            const bool change = wanted[i] != line.mult;
            line.open += gate * ((change ? 0.0f : 1.0f) - line.open);
            if (change && line.open < 1.0e-3f)
            {
                line.mult = wanted[i];
                line.open = 0.0f;
            }

            const double f = p.baseHz * (double) line.mult;
            line.inc = f / sr;

            // Rare and slow: half of the time is silent, 6 dB quieter over 4 kHz per octave.
            const float w = line.swell.advance (seconds, rng);
            const float swell = w > 0.0f ? w * w : 0.0f;
            const float tilt = f > 4000.0 ? (float) (4000.0 / f) : 1.0f;
            line.target = line.mult > 0 ? lineLevel * 0.1f * tilt * swell * line.open : 0.0f;

            const float pan = place[i] * width;
            line.panL = std::sqrt (0.5f * (1.0f - pan));
            line.panR = std::sqrt (0.5f * (1.0f + pan));
        }
    }

    double sr = 48000.0;
    uint32_t rng = 1u;
    float smooth = 0.001f, gate = 0.01f, gHigh = 0.4f, gLow = 0.9f, noiseNorm = 1.0f;
    float noiseGain = 0.0f, noiseTarget = 0.0f;
    int counter = 0;
    bool idle = true;
    drone::Wanderer breath;
    std::array<Svf, 4> filters;         // left high pass, low pass, right high pass, low pass
    std::array<Line, numLines> lines;
};
