#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

/** Parameters of the reverb, set once per block. */
struct ReverbParams
{
    float mix = 0.0f;               // 0 = off (signal passes unchanged), 1 = reverb only
    int   mode = 1;                 // Reverb: Mode
    float decay = 6.0f;             // Reverberation time in seconds (down 60 dB at low and medium frequencies)
    float size = 1.0f;              // Scale all delay times
    float preDelayMs = 20.0f;
    float diffusion = 0.7f;         // How much the input is blurred
    float dampHz = 6000.0f;         // High frequencies above this cutoff decay faster
    float lowCutHz = 80.0f;         // Low frequencies below this cutoff decay faster
    float mod = 0.3f;               // Modulate delay times to reduce metallic ringing
    float width = 1.0f;             // Stereo width of the reverb
    float shimmer = 0.0f;           // Pitch-shifted fraction of the feedback
    int   pitch = 0;                // Reverb: Pitch
    bool  freeze = false;           // Freeze the tail and block new input
};

/**
    Stereo reverb (tests/reverb_test.cpp). Pre-delay and four all-pass diffusers per channel feed eight
    slowly modulated delay lines coupled by a Hadamard matrix. Per-line gain and high- and low-frequency
    damping set the decay. Shimmer shifts part of the feedback using two crossfaded delay taps. Each pass
    moves that signal up an octave, fifth or twelfth, or down an octave, until damping absorbs it.
*/
class Reverb
{
public:
    enum Mode  { room = 0, hall, plate, wide, numModes };
    enum Pitch { octaveUp = 0, fifthUp, twelfthUp, octaveDown, numPitches };
    static constexpr int numLines = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;

        for (int i = 0; i < numLines; ++i)
        {
            line[i].resize (sizeFor (0.62 * sr));
            loopAp[i].resize (sizeFor (0.14 * sr));
            lfoRe[i] = 1.0;  lfoIm[i] = 0.0;
            const double w = 6.283185307179586 * (0.23 + 0.11 * i) / sr;        // 0.23 to 1.0 Hz, each line different
            lfoCos[i] = std::cos (w);  lfoSin[i] = std::sin (w);
        }
        for (int c = 0; c < 2; ++c)
        {
            pre[c].resize (sizeFor (0.32 * sr));
            for (auto& a : inAp[c]) a.resize (sizeFor (0.06 * sr));
            shifter[c].buffer.resize (sizeFor (0.13 * sr));
        }

        smooth     = (float) (1.0 - std::exp (-1.0 / (0.05 * sr)));
        lenSmooth  = 1.0 - std::exp (-1.0 / (0.25 * sr));
        meterDecay = (float) std::exp (-1.0 / (0.3 * sr));
        reset();
    }

    void reset() noexcept
    {
        for (auto& l : line)   l.clear();
        for (auto& a : loopAp) a.clear();
        for (int c = 0; c < 2; ++c)
        {
            pre[c].clear();
            for (auto& a : inAp[c]) a.clear();
            shifter[c].buffer.clear();
            shifter[c].phase = 0.0;
            shiftLp[c] = 0.0f;
        }
        for (int i = 0; i < numLines; ++i)
        {
            lp[i] = lowState[i] = 0.0f;
            len[i] = -1.0;
        }
        mixNow = 0.0f; extraNow = 0.0f; inputNow = 0.0f; hold = 0.0f; shimmerNow = 0.0f; widthNow = 1.0f; preLen = -1.0;
        meter = 0.0f;
        modNow = -1.0;
        tailSamples = 0;
        fresh = true;
    }

    /** Average turnaround time of the lines in seconds (without modulation). */
    static double loopSeconds (const ReverbParams& p, int index) noexcept
    {
        const auto& m = modeTable()[(size_t) clampInt (p.mode, 0, numModes - 1)];
        const double s = (double) clampF (p.size, 0.2f, 3.0f) * m.lengthScale;
        return baseMs()[index] * 0.001 * s * (1.0 + m.loopAllpass);
    }

    static constexpr float maxDiffusion = 0.85f;        // Maximum input all-pass coefficient

    /**
        Reverberation time at a frequency resulting from amplification and damping per round trip (means over
        the lines).
    */
    static double decayAt (const ReverbParams& p, double hz, double sampleRate) noexcept
    {
        if (p.freeze)
            return 1.0e6;

        const auto& m = modeTable()[(size_t) clampInt (p.mode, 0, numModes - 1)];
        const double t60 = clampF (p.decay, 0.1f, 200.0f);
        const double a = dampCoefficient (p.dampHz * m.bright, sampleRate);
        const double b = 1.0 - std::exp (-6.283185307179586 * (double) clampF (p.lowCutHz, 5.0f, 2000.0f) / sampleRate);
        const double w = 6.283185307179586 * hz / sampleRate;
        auto denominator = [w] (double c) { return std::sqrt (1.0 + (1.0 - c) * (1.0 - c) - 2.0 * (1.0 - c) * std::cos (w)); };
        const double low  = a / denominator (a);                                               // Low-pass filter of the high-frequency damping
        const double high = (1.0 - b) * 2.0 * std::fabs (std::sin (0.5 * w)) / denominator (b);    // High-pass filter of the low-frequency damping

        double sum = 0.0;
        for (int i = 0; i < numLines; ++i)
        {
            const double tau = loopSeconds (p, i);
            const double perPassDb = -60.0 * tau / t60 + 20.0 * std::log10 (std::fmax (1.0e-9, low * high));
            sum += perPassDb < -1.0e-9 ? -60.0 * tau / perPassDb : 1.0e6;
        }
        return sum / numLines;
    }

    /** How long the reverb is still audible after the last input (roughly, for the message to the host). */
    static double tailSeconds (const ReverbParams& p) noexcept
    {
        return p.mix <= 0.0f ? 0.0 : (p.freeze ? 1.0e6 : (double) p.decay * 1.5 + 0.5);
    }

    void process (float* left, float* right, int numSamples, const ReverbParams& p) noexcept
    {
        process (left, right, nullptr, nullptr, 0.0f, numSamples, p);
    }

    /**
        Mix a second stereo signal into the shared reverb. extraMix sets its wet fraction independently of
        p.mix (0 = dry, 1 = wet). Both sources use one reverb network.
    */
    void process (float* left, float* right, const float* extraL, const float* extraR, float extraMix,
                  int numSamples, const ReverbParams& p, const float* sendL = nullptr, const float* sendR = nullptr) noexcept
    {
        const bool first = fresh;           // first block after preparation or reset: take shares without start-up
        fresh = false;
        const float mixTarget = clampF (p.mix, 0.0f, 1.0f);
        const bool hasExtra = extraL != nullptr && extraR != nullptr;
        const float extraTarget = clampF (extraMix, 0.0f, 1.0f);

        // out and decayed: nothing to touch (the second signal comes dry)
        const bool extraIdle = hasExtra ? (extraTarget <= 0.0f && extraNow < 1.0e-5f) : true;
        if (mixTarget <= 0.0f && mixNow < 1.0e-5f && extraIdle && tailSamples <= 0)
        {
            mixNow = 0.0f;
            extraNow = 0.0f;
            meter = 0.0f;
            if (hasExtra)
                for (int n = 0; n < numSamples; ++n)
                {
                    left[n] += extraL[n];
                    right[n] += extraR[n];
                }
            return;
        }

        const auto& m = modeTable()[(size_t) clampInt (p.mode, 0, numModes - 1)];
        const double t60 = clampF (p.decay, 0.1f, 200.0f);
        const double sizeScale = (double) clampF (p.size, 0.2f, 3.0f) * m.lengthScale;
        // The coefficient of the input all-pass filters remains below 1: at exactly 1 (plate with full diffusion),
        // the allpass passes through the input only inversely, and its memory waches without limit (found by Codex on
        // 14.12.2026).
        const float  diff = std::min (maxDiffusion, clampF (p.diffusion, 0.0f, 1.0f) * m.diffusion);
        const float  dampA = (float) dampCoefficient (p.dampHz * m.bright, sr);
        const float  lowB  = (float) (1.0 - std::exp (-6.283185307179586 * (double) clampF (p.lowCutHz, 5.0f, 2000.0f) / sr));
        const double modDepth = (double) clampF (p.mod, 0.0f, 1.0f) * m.modScale * 0.00035 * sr * (p.freeze ? 0.0 : 1.0);   // up to approximately 0.35 ms
        const float  shimmerTarget = p.freeze ? 0.0f : 0.7f * clampF (p.shimmer, 0.0f, 1.0f);
        const double ratio = pitchRatio (p.pitch);
        const double window = 0.1 * sr;
        const float  shiftA = (float) (1.0 - std::exp (-6.283185307179586 * 7000.0 / sr));
        const double preTarget = (double) clampF (p.preDelayMs, 0.0f, 300.0f) * 0.001 * sr;

        // amplification per round trip for the reverberation time, and the input level which keeps the reverberation
        // approximately the same at each reverberation time (otherwise a long reverberation would be louder and
        // louder with standing pitches)
        double targetLen[numLines];
        float gain[numLines];
        double meanSq = 0.0;
        for (int i = 0; i < numLines; ++i)
        {
            // entire samples: without modulation, nothing is lost when reading out (fractional delays attenuate treble)
            targetLen[i] = std::floor (baseMs()[i] * 0.001 * sr * sizeScale + 0.5);
            const double tau = targetLen[i] * (1.0 + m.loopAllpass) / sr;
            const double g = std::pow (10.0, -3.0 * tau / t60);
            gain[i] = (float) g;
            const double gn = std::pow (10.0, -3.0 * tau / std::fmin (t60, 30.0));
            meanSq += gn * gn / numLines;
        }
        const float inputTarget = p.freeze ? 0.0f : (float) std::sqrt (std::fmax (1.0e-4, 1.0 - meanSq));
        const float holdTarget = p.freeze ? 1.0f : 0.0f;

        // readjust the pointers of the modulation
        for (int i = 0; i < numLines; ++i)
        {
            const double fix = 1.5 - 0.5 * (lfoRe[i] * lfoRe[i] + lfoIm[i] * lfoIm[i]);
            lfoRe[i] *= fix;  lfoIm[i] *= fix;
        }
        modNow = modNow < 0.0 ? modDepth : modNow;

        if (preLen < 0.0)
        {
            preLen = preTarget;
            for (int i = 0; i < numLines; ++i) len[i] = targetLen[i];
            inputNow = inputTarget;  widthNow = clampF (p.width, 0.0f, 1.0f);
            if (first)
            {
                // otherwise, at the beginning of a recording, the dry signal would pass through until the mix has
                // started.
                mixNow = mixTarget;  extraNow = extraTarget;  hold = holdTarget;  shimmerNow = shimmerTarget;
            }
        }

        static const float inApMs[2][4] = { { 4.31f, 3.17f, 11.83f, 8.03f }, { 4.67f, 3.49f, 12.61f, 8.69f } };
        double peak = 0.0;

        for (int n = 0; n < numSamples; ++n)
        {
            mixNow     += smooth * (mixTarget - mixNow);
            if (mixTarget <= 0.0f && mixNow < 1.0e-5f)
                mixNow = 0.0f;
            extraNow   += smooth * (extraTarget - extraNow);
            if (extraTarget <= 0.0f && extraNow < 1.0e-5f)
                extraNow = 0.0f;
            modNow     += (double) smooth * (modDepth - modNow);
            inputNow   += smooth * (inputTarget - inputNow);
            hold       += smooth * (holdTarget - hold);
            shimmerNow += smooth * (shimmerTarget - shimmerNow);
            widthNow   += smooth * (clampF (p.width, 0.0f, 1.0f) - widthNow);
            preLen     += lenSmooth * (preTarget - preLen);

            const float dry[2] = { left[n], right[n] };
            const float extra[2] = { hasExtra ? extraL[n] : 0.0f, hasExtra ? extraR[n] : 0.0f };
            // Own send controls per recording: only the transmitted part is taken from the dry signal and sent into
            // the common room.
            const float send[2] = { sendL ? sendL[n] : extra[0], sendR ? sendR[n] : extra[1] };

            // The reverb comes out with the larger of the two parts, in each signal runs in proportion to it.
            // Without a second signal, wet is equal to mixNow and the input is the unchanged signal.
            const float wet = mixNow > extraNow ? mixNow : extraNow;
            const float feedMain = wet > 0.0f ? mixNow / wet : 0.0f, feedExtra = wet > 0.0f ? extraNow / wet : 0.0f;

            // Pre-delay and diffusion of the input
            float in[2];
            for (int c = 0; c < 2; ++c)
            {
                pre[c].write (feedMain * dry[c] + feedExtra * send[c]);
                float x = pre[c].read (preLen);
                for (int a = 0; a < 4; ++a)
                    x = inAp[c][(size_t) a].allpass (x, (double) inApMs[c][a] * 0.001 * sr * (0.5 + 0.5 * m.lengthScale), diff);
                in[c] = x * inputNow;
            }

            // Read lines (modulated runtime), dampen, reverberate
            float d[numLines], x[numLines];
            for (int i = 0; i < numLines; ++i)
            {
                len[i] += lenSmooth * (targetLen[i] - len[i]);
                const double re = lfoRe[i] * lfoCos[i] - lfoIm[i] * lfoSin[i];
                lfoIm[i] = lfoRe[i] * lfoSin[i] + lfoIm[i] * lfoCos[i];
                lfoRe[i] = re;

                d[i] = line[i].read (len[i] + modNow * (1.0 + lfoRe[i]));

                lp[i] += dampA * (d[i] - lp[i]);                         // High frequencies
                lowState[i] += lowB * (lp[i] - lowState[i]);             // Depth
                const float shaped = (lp[i] - lowState[i]) * gain[i];
                x[i] = shaped + hold * (d[i] - shaped);                  // Holding: undamped and without loss
            }

            // Hadamard matrix (lossless): each line feeds all the others
            for (int span = 1; span < numLines; span <<= 1)
                for (int i = 0; i < numLines; i += span << 1)
                    for (int j = i; j < i + span; ++j)
                    {
                        const float a = x[j], b = x[j + span];
                        x[j] = a + b;
                        x[j + span] = a - b;
                    }
            for (auto& v : x) v *= 0.35355339f;

            // Shimmer: part of the feedback comes back offset in the pitch, the rest correspondingly quieter
            if (shimmerNow > 1.0e-4f)
            {
                const float keep = std::sqrt (1.0f - shimmerNow * shimmerNow);
                for (int c = 0; c < 2; ++c)
                {
                    const float sum = 0.5f * (x[c] + x[c + 2] + x[c + 4] + x[c + 6]);
                    shiftLp[c] += shiftA * (shifter[c].process (sum, ratio, window) - shiftLp[c]);
                    const float back = 0.5f * shimmerNow * shiftLp[c];
                    for (int i = c; i < numLines; i += 2)
                        x[i] = keep * x[i] + back;
                }
            }
            else
            {
                // Drain the shifter while disabled to avoid replaying stale audio.
                for (int c = 0; c < 2; ++c)
                {
                    shifter[c].buffer.write (0.0f);
                    shiftLp[c] = std::fabs (shiftLp[c]) > 1.0e-15f ? shiftLp[c] * (1.0f - shiftA) : 0.0f;
                }
            }

            // back to the lines, to the input: even lines on the left, odd right
            for (int i = 0; i < numLines; ++i)
            {
                float v = x[i] + in[i & 1] * 0.5f;
                if (m.loopAllpass > 0.0)
                    v = loopAp[i].allpass (v, len[i] * m.loopAllpass, 0.55f);
                else
                    loopAp[i].write (0.0f);                                 // Flush the inactive loop all-pass.
                v = v > 8.0f ? 8.0f : (v < -8.0f ? -8.0f : v);           // Emergency brake, never reached in service
                line[i].write (v);
            }

            // Output: per channel four lines with changing sign 1.28: measured compensation so that the reverb is as
            // loud as the input itself when the input is stationary
            const float wl = 1.28f * (d[0] - d[2] + d[4] - d[6]);
            const float wr = 1.28f * (d[1] - d[3] + d[5] - d[7]);
            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * widthNow;

            left[n]  = dry[0] + (wet * (mid + side) - mixNow * dry[0]) + (sendL ? extra[0] - extraNow * send[0] : (1.0f - extraNow) * extra[0]);
            right[n] = dry[1] + (wet * (mid - side) - mixNow * dry[1]) + (sendR ? extra[1] - extraNow * send[1] : (1.0f - extraNow) * extra[1]);

            const double a = std::fabs ((double) wl) + std::fabs ((double) wr);
            peak = a > peak ? a : peak;
            meter = (float) (a * 0.5) > meter ? (float) (a * 0.5) : meter * meterDecay;
        }

        // Notice if something else sounds (so that a switched-off reverb passes through again bit accurately)
        if (peak > 1.0e-6 || mixTarget > 0.0f || (hasExtra && extraTarget > 0.0f))
            tailSamples = (long) (0.5 * sr);
        else
            tailSamples -= numSamples;
    }

    /** level of the reverb (top, softly sloping), for display. */
    float level() const noexcept    { return meter; }

    static double pitchRatio (int pitch) noexcept
    {
        static const double ratios[numPitches] = { 2.0, 1.4983070768766815, 2.9966141537533630, 0.5 };
        return ratios[(size_t) clampInt (pitch, 0, numPitches - 1)];
    }

private:
    struct ModeInfo { double lengthScale, loopAllpass, modScale; float diffusion, bright; };

    static const std::array<ModeInfo, numModes>& modeTable() noexcept
    {
        static const std::array<ModeInfo, numModes> table {{
            { 0.45, 0.0,  0.5, 0.80f, 1.0f },      // Space: short lines, fast tight
            { 1.00, 0.0,  1.0, 0.90f, 1.0f },      // reverb
            { 0.30, 0.0,  0.7, 1.00f, 1.6f },      // Plate: very dense, bright
            { 1.60, 0.31, 1.5, 0.95f, 0.8f },      // Width: long lines, all-pass filters in circulation, builds up slowly
        }};
        return table;
    }

    /** Runtimes of the eight lines at Size 1 in milliseconds, without common dividers. */
    static const double* baseMs() noexcept
    {
        static const double ms[numLines] = { 31.71, 37.11, 41.27, 47.93, 53.89, 61.13, 67.31, 73.69 };
        return ms;
    }

    /** From 19 kHz, it is off: a single-pole low-pass filter also attenuates treble. */
    static double dampCoefficient (float hz, double sampleRate) noexcept
    {
        return hz >= 19000.0f ? 1.0 : 1.0 - std::exp (-6.283185307179586 * (double) clampF (hz, 200.0f, 19000.0f) / sampleRate);
    }

    static float clampF (float v, float lo, float hi) noexcept   { return v < lo ? lo : (v > hi ? hi : v); }
    static int   clampInt (int v, int lo, int hi) noexcept       { return v < lo ? lo : (v > hi ? hi : v); }
    static size_t sizeFor (double samples)                       { size_t n = 64; while ((double) n < samples + 8.0) n <<= 1; return n; }

    /** Ring buffer with fractional delay (Hermite interpolation) and an all-pass on it. */
    struct Delay
    {
        void resize (size_t n)      { data.assign (n, 0.0f); mask = n - 1; pos = 0; }
        void clear() noexcept       { std::fill (data.begin(), data.end(), 0.0f); }
        void write (float v) noexcept
        {
            pos = (pos + 1) & mask;
            data[pos] = v;
        }
        /** Value of pre-delay samples (at least 1, fractional values allowed). */
        float read (double delay) const noexcept
        {
            delay = delay < 1.0 ? 1.0 : (delay > (double) mask - 4.0 ? (double) mask - 4.0 : delay);
            const size_t whole = (size_t) delay;
            const float t = (float) (delay - (double) whole);
            const float y0 = data[(pos - whole + 1) & mask], y1 = data[(pos - whole) & mask],
                        y2 = data[(pos - whole - 1) & mask], y3 = data[(pos - whole - 2) & mask];
            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + y1;
        }
        /** Allpass according to Schroeder with the runtime delay and the coefficient g. */
        float allpass (float x, double delay, float g) noexcept
        {
            const float delayed = read (delay < 2.0 ? 1.0 : delay - 1.0);
            const float v = x + g * delayed;
            write (v);
            return delayed - g * v;
        }

        std::vector<float> data;
        size_t mask = 0, pos = 0;
    };

    /** Pitch shift using two crossfaded delay taps. */
    struct Shifter
    {
        float process (float x, double ratio, double window) noexcept
        {
            buffer.write (x);
            phase += (ratio - 1.0) / window;
            phase -= std::floor (phase);

            float out = 0.0f;
            for (int tap = 0; tap < 2; ++tap)
            {
                double ph = phase + 0.5 * tap;
                ph -= std::floor (ph);
                const double s = std::sin (3.141592653589793 * ph);
                out += (float) (s * s) * buffer.read (1.0 + (1.0 - ph) * window);
            }
            return out;
        }

        Delay buffer;
        double phase = 0.0;
    };

    double sr = 48000.0, lenSmooth = 0.001, preLen = -1.0, modNow = -1.0;
    float smooth = 0.001f, meterDecay = 0.999f;
    float mixNow = 0.0f, extraNow = 0.0f, inputNow = 0.0f, hold = 0.0f, shimmerNow = 0.0f, widthNow = 1.0f, meter = 0.0f;
    long tailSamples = 0;
    bool fresh = true;

    std::array<Delay, numLines> line, loopAp;
    std::array<Delay, 2> pre;
    std::array<std::array<Delay, 4>, 2> inAp;
    std::array<Shifter, 2> shifter;
    float shiftLp[2] = { 0.0f, 0.0f };
    float lp[numLines] = {}, lowState[numLines] = {};
    double len[numLines] = {}, lfoRe[numLines] = {}, lfoIm[numLines] = {}, lfoCos[numLines] = {}, lfoSin[numLines] = {};
};
