#pragma once
#include <array>
#include <cmath>

/**
    Nonlinear transistor ladder with zero-delay feedback. Four one-pole stages obey dv_i/dt = wc * (T(v_{i-1})
    - T(v_i)), where T(v) = tanh(v) and v_0 = in - k * v_4. Trapezoidal integration and the secant slope
    tanh(v)/v give a linear system for each iteration. Solve the feedback loop directly, then iterate to
    approach the fully implicit solution. For s > 0 use T_s(v) = tanh(sqrt(s) * v) / sqrt(s). Small-signal
    gain stays at unity, the cubic term scales with s and limiting starts around 1/sqrt(s). This is equivalent
    to scaling the input by sqrt(s) and compensating at the output, preserving stability. Blending a straight
    line with tanh instead leaves a large-signal slope of 1 - s and risks unbounded oscillation above roughly
    83% resonance. At s = 0 there is no intermodulation or limiting, so maxFeedback() caps resonance. At s = 1
    the original response is unchanged. The core is independent of JUCE for testing in tests/ladder_test.cpp.
*/
class LadderFilter
{
public:
    void reset() noexcept
    {
        z.fill (0.0);
        v.fill (0.0);
        u = 0.0;
    }

    /** Prewarped cutoff coefficient g = tan(pi * fc / fs). */
    static double coefficient (double cutoffHz, double sampleRate) noexcept
    {
        const double fc = std::fmin (std::fmax (cutoffHz, 5.0), 0.45 * sampleRate);
        return std::tan (3.14159265358979323846 * fc / sampleRate);
    }

    /**
        Snap tolerance for saturation smoothing. Near zero even s = 1e-5 produces appreciable curvature at
        high levels. Above 0.01 use 1e-9 so double precision can converge at high sample rates.
    */
    static double saturationSnap (double goal) noexcept     { return goal < 0.01 ? 1.0e-12 : 1.0e-9; }

    /**
        Smooth saturation towards goal using the per-sample coefficient. Decreasing s exponentially expands
        the limiting threshold 1/sqrt(s) smoothly. Increasing s from zero to 1e-4 in one sample would clamp at
        100 while the filter still holds hundreds, producing a transient (peak 2.1 vs steady 0.007 on
        2026-12-14). Limit growth to a fixed factor starting at 1e-10, about one decade per 12 ms for 50 ms
        smoothing.
    */
    static double saturationStep (double now, double goal, double coeff) noexcept
    {
        double next = now + coeff * (goal - now);
        if (goal > now)
        {
            const double grown = (now > 1.0e-10 ? now : 1.0e-10) * (1.0 + 9.6 * coeff);
            if (grown < next)
                next = grown;
        }
        return std::fabs (goal - next) < saturationSnap (goal) ? goal : next;
    }

    /**
        Maximum feedback at 100% resonance is 4.3 with full saturation (self-oscillation starts at 4). Cap
        the linear mode at 2.5 to prevent unbounded oscillation. The peak above the bass level is 11.2 dB
        at the 24 dB tap and 13.7, 16.2 and 18.8 dB at progressively shallower taps.
    */
    static double maxFeedback (double saturation) noexcept
    {
        return saturation >= 1.0 ? 4.3 : 2.5 + 1.8 * (saturation < 0.0 ? 0.0 : saturation);
    }

    /** Saturation 0 to 1:1=transistor characteristic as before, 0=linear. */
    void setSaturation (double s) noexcept
    {
        const double c = s < 0.0 ? 0.0 : (s > 1.0 ? 1.0 : s);
        if (c != sat) { sat = c; root = std::sqrt (c); }
    }

    /** Solver iterations per sample (1 for speed, 2 or 3 for accuracy). */
    void setIterations (int n) noexcept          { iterations = n < 1 ? 1 : (n > 4 ? 4 : n); }

    /**
        Relative deviation of the time constant per stage (component tolerance), e.g. {1.0, 1.02, 0.98, 1.01}.
    */
    void setStageScale (const std::array<double, 4>& s) noexcept   { stageScale = s; }

    /**
        Process one sample with input in, prewarped coefficient g and feedback k (0 to about 4.3,
        self-oscillation at 4). An input near 1 already drives saturation. Return stage four and retain all
        taps.
    */
    double process (double in, double g, double k) noexcept
    {
        // linearly, the system of equations is exactly solved in one pass
        const int passes = sat <= 0.0 ? 1 : iterations;
        for (int it = 0; it < passes; ++it)
        {
            // Secant slopes from the previous iteration
            const double a0 = slope (u);
            double a[4], G[4], S[4];

            for (int i = 0; i < 4; ++i)
                a[i] = slope (v[(size_t) i]);

            double aPrev = a0;
            for (int i = 0; i < 4; ++i)
            {
                const double gi  = g * stageScale[(size_t) i];
                const double den = 1.0 / (1.0 + gi * a[i]);
                G[i] = gi * aPrev * den;          // Step penetration
                S[i] = z[(size_t) i] * den;       // Proportion from the state
                aPrev = a[i];
            }

            // v4 = Gtot * u + Stot, u = in - k * v4 -> v4 directly solve
            const double Gtot = G[0] * G[1] * G[2] * G[3];
            const double Stot = ((S[0] * G[1] + S[1]) * G[2] + S[2]) * G[3] + S[3];
            const double v4   = (Gtot * in + Stot) / (1.0 + k * Gtot);

            u    = in - k * v4;
            v[0] = G[0] * u    + S[0];
            v[1] = G[1] * v[0] + S[1];
            v[2] = G[2] * v[1] + S[2];
            v[3] = G[3] * v[2] + S[3];
        }

        // Updating the status of integrators (TPT)
        for (size_t i = 0; i < 4; ++i)
            z[i] = 2.0 * v[i] - z[i];

        return v[3];
    }

    /** Taking off after step i (0..3) after the last process(): 6, 12, 18, 24 dB/octave. */
    double stage (int i) const noexcept          { return v[(size_t) i]; }

    /** Input of the first stage after the feedback (v0 = in - k * v4), valid after process(). */
    double input() const noexcept                { return u; }
    /** Pole mixer on the taps of the last process(): c[0] * u + c[1] * v1 + ... + c[4] * v4. */
    double mixed (const double* c) const noexcept { return c[0] * u + c[1] * v[0] + c[2] * v[1] + c[3] * v[2] + c[4] * v[3]; }

    /** The saturation control for each step (0=linear, approaching 1=full in the characteristic). */
    double saturation (int i) const noexcept     { return 1.0 - slope (v[(size_t) i]); }

private:
    // tanh(x)/x, numerically stable around 0
    static double sec (double x) noexcept
    {
        const double ax = std::fabs (x);
        if (ax < 1.0e-4)
            return 1.0 - x * x * (1.0 / 3.0);
        return std::tanh (ax) / ax;
    }

    // secant slope of the characteristic curve T_s: at full saturation, exactly the previous value
    double slope (double x) const noexcept
    {
        if (sat >= 1.0) return sec (x);
        if (sat <= 0.0) return 1.0;
        return sec (root * x);
    }

    std::array<double, 4> z { 0.0, 0.0, 0.0, 0.0 };   // Integrator stages
    std::array<double, 4> v { 0.0, 0.0, 0.0, 0.0 };   // Stage output
    std::array<double, 4> stageScale { 1.0, 1.0, 1.0, 1.0 };
    double u = 0.0;                                   // input of the first stage (after feedback)
    double sat = 1.0;                                 // Saturation 0..1
    double root = 1.0;                                // Root thereof
    int iterations = 2;
};
