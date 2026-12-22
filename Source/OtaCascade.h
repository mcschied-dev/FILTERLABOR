#pragma once
#include "FilterModels.h"
#include <cmath>
#include <complex>
#include <limits>

namespace fmodel
{
/**
    Four buffered OTA integrator stages with global feedback (review docs/codex-filtermodelle-2026-12-22.md,
    section 2.3). An OTA with a differential pair delivers a current proportional to tanh of its input voltage
    difference. That current charges a capacitor, and a buffer feeds the capacitor voltage back to the negative
    input. In normalised quantities, with T_s(x) = tanh(sqrt(s) x) / sqrt(s) (small signal gain 1 for every s):

        u = x - T_s(k v4)                  (summing node, feedback amplifier with the same characteristic)
        dv1/dt = wc T_s(u  - v1)
        dv2/dt = wc T_s(v1 - v2)
        dv3/dt = wc T_s(v2 - v3)
        dv4/dt = wc T_s(v3 - v4)

    The nonlinearity acts on the difference, T(a - b), not on each voltage, T(a) - T(b), as in the transistor
    ladder: a stage keeps reacting to a difference of 1 even when both voltages are large, and its slew rate is
    limited to wc / sqrt(s).

    Why the feedback saturates (variant B of the review, headroom A = 1, measured in tests/ota_test.cpp): with a
    linear feedback u = x - k v4 (variant A) the cascade does have a bounded limit cycle above k = 4, but its
    pitch falls far below the cutoff and moves with the resonance (reference at 1 kHz: -146 cents at k = 4.05,
    -334 cents at k = 4.3, -1092 cents at k = 12). With F(q) = A T_s(q / A) the feedback amplifier limits the loop
    as well, the internal voltages stay below A / sqrt(s) plus the input for every k, and at A = 1 the limit cycle
    sits at -5.0 cents (k = 4.05) and -27.4 cents (k = 4.3) with amplitude 0.055 and 0.130, close to the
    transistor ladder in this project (-5.3 and -28.1 cents, 0.057 and 0.132). At k = 4.3 a smaller A detunes less
    but is quieter (A = 0.5: -7.0 cents, 0.065), a larger one detunes more (A = 2: -100 cents, 0.256). A = 1 is also the
    natural choice: the feedback amplifier is one more differential pair with the characteristic of the stages, so
    no further constant appears.

    Every variant of this equation scales exactly with the saturation: v -> sqrt(s) v turns it into the equation
    at s = 1. A limit cycle at saturation s has the frequency of s = 1 and 1 / sqrt(s) times its amplitude.
    maxFeedback(s) = 3.8 + 0.5 s (review) crosses k = 4 at s = 0.4, so the oscillation is released only where its
    amplitude stays at or below the one at s = 1 (0.13 at the LP 24 tap). At s = 0 the model is linear
    and stays at k = 3.8, the value of LinearCascade.

    Solver: trapezoidal integration (TPT) with zero-delay feedback, v_i = z_i + g T_s(v_{i-1} - v_i), z' = 2 v - z.
    Newton's method as the review recommends for this topology: each pass replaces every characteristic by its
    tangent at the current estimate, T_s(d) ~ a d + c with a = 1 - s T_s(d)^2 and c = T_s(d) - a d, the same for the
    feedback amplifier, so each stage becomes affine, v_i = G_i v_{i-1} + S_i with G_i = g a_i / (1 + g a_i) and
    S_i = (z_i + g c_i) / (1 + g a_i), and the loop is solved directly as in LinearCascade (no matrix inversion).
    Since 0 <= a <= 1 and k a_F >= 0, every denominator is at least 1. The secant slope T(d) / d of LadderFilter
    would converge only linearly and was clearly worse in a comparison during development, above all for the self
    oscillation at high cutoff. With Newton, 2 passes at 192 kHz stay within 0.13 cents and 0.001 dB of the
    reference (tests/ota_test.cpp). The estimate starts from the stage voltages of the previous sample. The
    integrator states z are updated only after the last pass. At s = 0 one pass is exact.

    Convergence, measured (tests/ota_test.cpp, section 2R): across the operating range (176.4 to 768 kHz, cutoff 5
    to 20 kHz, sine up to level 64 at res 0.5 and 1, noise at level 64 with cutoff jumps) no pass ever increased
    the residual of the implicit system (0 of 1.26 million samples), so there is no safeguard. Hardest case,
    176.4 kHz, cutoff 20 kHz, level 64, res 1: largest residual 1.8, 0.040, 1.4e-4, 4.3e-9 after passes 1 to 4.
    What remains at 2 passes there is mainly the time discretisation of the trapezoidal rule, not the solver: the
    fundamental is 0.48 dB off the Runge-Kutta reference with 2 and with 3 passes (the transistor ladder 0.41 dB),
    at 768 kHz 0.025 dB. A NaN or infinite result clears the states (the output is 0 for that sample).
*/
class OtaCascade
{
public:
    void reset() noexcept
    {
        for (int i = 0; i < 4; ++i)
            z[i] = v[i] = d[i] = 0.0;
        u = 0.0;
    }

    /** Newton passes per sample, 1 to 4 (1 fast, 2 standard, 3 precise), the same meaning as in LadderFilter. */
    void setIterations (int n) noexcept              { iterations = n < 1 ? 1 : (n > 4 ? 4 : n); }

    /** g = tan(pi fc / fs), res 0 to 1, sat 0 to 1 (1 = full characteristic, 0 = linear). Returns the mixed output. */
    double process (double in, double g, double res, double sat, const Mix& mix) noexcept
    {
        const double s    = sat < 0.0 ? 0.0 : (sat > 1.0 ? 1.0 : sat);
        const double k    = feedback (res, s);
        const double root = std::sqrt (s);
        const int passes  = s > 0.0 ? iterations : 1;

        double w[4] = { v[0], v[1], v[2], v[3] };   // the estimate, starting from the last sample
        double ue = in - characteristic (k * w[3], s, root);

        for (int it = 0; it < passes; ++it)
        {
            double G[4], S[4];
            double prev = ue;
            for (int i = 0; i < 4; ++i)
            {
                double a, c;
                tangent (prev - w[i], s, root, a, c);
                const double den = 1.0 / (1.0 + g * a);
                G[i] = g * a * den;
                S[i] = (z[i] + g * c) * den;
                prev = w[i];
            }

            double aF, cF;
            tangent (k * w[3], s, root, aF, cF);
            const double ke   = k * aF;
            const double Gtot = G[0] * G[1] * G[2] * G[3];
            const double Stot = ((S[0] * G[1] + S[1]) * G[2] + S[2]) * G[3] + S[3];

            ue   = (in - cF - ke * Stot) / (1.0 + ke * Gtot);
            w[0] = G[0] * ue   + S[0];
            w[1] = G[1] * w[0] + S[1];
            w[2] = G[2] * w[1] + S[2];
            w[3] = G[3] * w[2] + S[3];
        }

        // A NaN or infinite input (or a result beyond double range) would stay in z for good: start again from silence
        if (! std::isfinite (ue + w[0] + w[1] + w[2] + w[3]))
        {
            reset();
            return 0.0;
        }

        u = ue;
        d[0] = ue - w[0];
        d[1] = w[0] - w[1];
        d[2] = w[1] - w[2];
        d[3] = w[2] - w[3];
        for (int i = 0; i < 4; ++i)
        {
            v[i] = w[i];
            z[i] = 2.0 * w[i] - z[i];
        }
        satNow = s;
        rootNow = root;

        return mix.c[0] * u + mix.c[1] * v[0] + mix.c[2] * v[1] + mix.c[3] * v[2] + mix.c[4] * v[3];
    }

    /** Input of the first stage after the feedback (u = x - T_s(k v4)), valid after process(). */
    double input() const noexcept                    { return u; }
    /** Output of stage i (0 to 3, that is v1 to v4) after the last process(). */
    double stage (int i) const noexcept              { return v[i < 0 ? 0 : (i > 3 ? 3 : i)]; }

    /** How deep stage i (0 to 3) sits in its characteristic after the last process(): 1 - T_s(d) / d of its input
        difference d. 0 = linear, towards 1 = deep in the characteristic, for the display. */
    double stageSaturation (int i) const noexcept
    {
        if (i < 0 || i > 3 || satNow <= 0.0)
            return 0.0;
        const double x = std::fabs (rootNow * d[i]);
        return x < 1.0e-4 ? x * x * (1.0 / 3.0) : 1.0 - std::tanh (x) / x;
    }

    /** Feedback at res 1: 3.8 at sat 0 (linear, as LinearCascade), 4.3 at sat 1. Self oscillation (k > 4) starts at
        sat 0.4, where its amplitude is still small (see the class comment). */
    static double maxFeedback (double sat) noexcept
    {
        return 3.8 + 0.5 * (sat < 0.0 ? 0.0 : (sat > 1.0 ? 1.0 : sat));
    }

    /** The k that process() uses. The caller multiplies the input of low pass cells by 1 + bass * k. */
    static double feedback (double res, double sat) noexcept
    {
        return (res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res)) * maxFeedback (sat);
    }

    /** Highest k magnitude() uses: 3.9, the share of the threshold k = 4 that the display of the transistor ladder
        has always used (its caller caps res to 3.9 / LadderFilter::maxFeedback (sat)). */
    static constexpr double displayFeedback = 3.9;

    /** Small signal gain (linear, not dB) with the frequency warping of the trapezoidal rule. Around zero every
        characteristic has slope 1, so this is the linear four pole with k = feedback(res, sat): the pole mixer
        polynomial in L = 1 / (1 + p) over 1 + k L^4 (review, section 4.2).
        Display bound: the small signal gain grows without bound as k approaches 4 from below (and the formula is
        the response of an unstable system above 4), while the real filter is held by its limit cycle. So k is held
        at most at displayFeedback = 3.9 here, as DiodeLadder::magnitude and StateVariable::magnitude bound their
        own curves; every k below 3.9 is unchanged. The bounded ceiling over every cell is checked in
        tests/ota_test.cpp (section 1e). process() and ringSeconds() are not bounded. */
    static double magnitude (int type, int slope, double hz, double cutoffHz, double res, double sat, double sampleRate) noexcept
    {
        const double kRaw = feedback (res, sat);
        const double k    = kRaw < displayFeedback ? kRaw : displayFeedback;
        const double fny = 0.4999999 * sampleRate;
        const double f   = hz < 0.0 ? 0.0 : (hz > fny ? fny : hz);
        const double w   = std::tan (3.14159265358979323846 * f / sampleRate) / LadderFilter::coefficient (cutoffHz, sampleRate);
        const Mix m      = poleMix (type, slope);

        const std::complex<double> L = 1.0 / std::complex<double> (1.0, w);
        const std::complex<double> L2 = L * L;
        std::complex<double> num = m.c[4];
        for (int i = 3; i >= 0; --i)
            num = num * L + m.c[i];
        return std::abs (num / (1.0 + k * L2 * L2));
    }

    /** Seconds until the resonant peak has decayed by 60 dB in the small signal (slowest pole of the linear four
        pole with k = feedback(res, sat), mapped with the trapezoidal rule as in LinearCascade::ringSeconds).
        Infinity when it self oscillates (k >= 4). Large signals decay faster, the feedback amplifier compresses. */
    static double ringSeconds (double cutoffHz, double res, double sat, double sampleRate) noexcept
    {
        const double k = feedback (res, sat);
        if (k >= 4.0)
            return std::numeric_limits<double>::infinity();
        const double g = LadderFilter::coefficient (cutoffHz, sampleRate);
        const double a = std::sqrt (std::sqrt (k)) * 0.70710678118654752440;
        const std::complex<double> p (-1.0 + a, a);
        const double r = std::abs ((1.0 + g * p) / (1.0 - g * p));
        if (! (r < 1.0))
            return std::numeric_limits<double>::infinity();
        return -std::log (1000.0) / (sampleRate * std::log (r));
    }

private:
    /** T_s(x) = tanh(sqrt(s) x) / sqrt(s), and x itself at s = 0. */
    static double characteristic (double x, double s, double root) noexcept
    {
        return s > 0.0 ? std::tanh (root * x) / root : x;
    }

    /** Tangent of T_s at x: T_s(y) ~ a y + c near y = x, a = T_s'(x) = 1 - s T_s(x)^2, c = T_s(x) - a x. */
    static void tangent (double x, double s, double root, double& a, double& c) noexcept
    {
        if (s <= 0.0) { a = 1.0; c = 0.0; return; }
        const double t = std::tanh (root * x);
        a = (1.0 - t) * (1.0 + t);   // keeps its relative precision deep in the characteristic, where t is near 1
        c = t / root - a * x;
    }

    double z[4] {};        // integrator states
    double v[4] {};        // stage outputs
    double d[4] {};        // input difference of each stage, for the display
    double u = 0.0;        // input of the first stage after the feedback
    double satNow = 0.0, rootNow = 0.0;
    int iterations = 2;
};
}
