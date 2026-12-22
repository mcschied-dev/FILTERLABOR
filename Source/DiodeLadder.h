#pragma once
#include "LadderFilter.h"
#include <cmath>
#include <complex>
#include <limits>

namespace fmodel
{
/**
    Four coupled diode ladder stages with global feedback (review docs/codex-filtermodelle-2026-12-22.md, section
    6.1). Independent of JUCE, tested in tests/diode_test.cpp.

    Circuit: a differential input pair at the bottom steers its tail current into a ladder of four capacitors. The
    capacitors are joined by diode pairs (rungs), the last rung leads to the fixed top of the ladder. A rung carries
    a differential current proportional to tanh of the voltage difference of the two capacitors it joins, the input
    pair one proportional to tanh of its input. Every capacitor gets the current of the rung below and gives the
    current of the rung above, so neighbouring stages load each other (no buffers as in the transistor ladder or the
    OTA cascade). The bottom capacitor is half the size of the other three: this ratio follows the form given in the
    literature for this topology (the review names Zavalishin, "The Art of VA Filter Design", the passage itself was
    not checked here). The equation below was derived here from the circuit with that ratio. In normalised
    quantities, with T_s(x) = tanh(sqrt(s) x) / sqrt(s) (small signal gain 1 for every s, T_0(x) = x), this is the
    equation the code and the reference solve:

        u      = x - k v4
        dv1/dt = W     [T_s(u)       - T_s(v1 - v2)]
        dv2/dt = W / 2 [T_s(v1 - v2) - T_s(v2 - v3)]
        dv3/dt = W / 2 [T_s(v2 - v3) - T_s(v3 - v4)]
        dv4/dt = W / 2 [T_s(v3 - v4) - T_s(v4)]

    It is the review's equation, derived again: the rung between v_i and v_{i+1} appears with opposite signs in the
    two neighbouring equations, the input pair only in the first, the top rung (v4 against the fixed top) only in
    the last. The review is right on the equation, the small signal form, the DC state and kcrit = 17.

    Small signal: with q = 1 + p and p = s / W, back substitution from the top gives v3 = 2 q v4,
    v2 = (4 q^2 - 1) v4, v1 = (8 q^3 - 4 q) v4 and u = (8 q^4 - 8 q^2 + 1) v4 = C4(q) v4, where C4 is the Chebyshev
    polynomial of degree 4. With the feedback:

        LP 24 = v4     = 1 / (C4(q) + k)
        LP 18 = v3 / 2 = q / (C4(q) + k)          (DC state v1:v2:v3:v4 = 4:3:2:1, so the tap after the third stage
                                                  needs the gain 1/2 for unity pass band gain at res 0)

    Pole spread at k = 0: the roots of C4 are q = cos((2m + 1) pi / 8), so p = -1 + cos((2m + 1) pi / 8):
    -0.0761, -0.6173, -1.3827, -1.9239 (times W). A buffered cascade has a fourfold pole at -1. With feedback
    C4(q) = -k, that is q^2 = (1 +- sqrt(1 - (1 + k) / 2)) / 2.

    Critical feedback: on p = j w, Im C4(1 + j w) = 16 w (1 - 2 w^2) vanishes at w = 1 / sqrt 2, where
    Re C4 = -17. So kcrit = 17 and the oscillation starts at W / sqrt 2 (the transistor ladder: 4 and W).

    Cutoff calibration (the rule): the resonance peak at the threshold of self oscillation lies exactly at the
    cutoff. So W = sqrt 2 * 2 pi fc, and in the discrete core the integrator coefficient is G = sqrt 2 * g with
    g = tan(pi fc / fs). The trapezoidal rule is the bilinear transform with W prewarped, so the small signal
    threshold sits exactly at fc for every rate and cutoff (tan(pi f / fs) = G / sqrt 2 = g). The price of the
    spread poles: at res 0 the slowest pole lies at 0.1077 fc, the response at fc is -24.6 dB (transistor ladder
    -12.0 dB) and the -3 dB point lies at 0.106 fc (transistor ladder 0.644 fc). The cutoff control names the
    resonance, not the corner of the pass band.

    Self oscillation (Runge-Kutta reference, tests/diode_test.cpp): above k = 17 the loop is limited by the input
    pair and the rungs, the limit cycle is bounded and steady and its pitch falls slowly with k (k = 18.275 at
    sat 1: amplitude 0.0323 at LP 24, -17.2 cents; the transistor ladder at 1.075 of its threshold: 0.132,
    -28.1 cents). As in every model of this family the equation scales with the
    saturation: v -> sqrt(s) v turns it into the equation at s = 1, so a limit cycle at saturation s has the pitch of
    s = 1 and 1 / sqrt(s) times its amplitude. maxFeedback(s) = 16.15 + 2.125 s is the mapping of the OTA cascade
    (3.8 + 0.5 s) scaled by kcrit / 4: 0.95 kcrit at s = 0 (linear, no self oscillation), the threshold at s = 0.4,
    1.075 kcrit at s = 1. Along res 1 the amplitude stayed at or below the one at s = 1 at every saturation measured
    (0, 0.2, 0.38, 0.42, 0.5, 0.6, 0.8, 1 in tests/diode_test.cpp, check 3d): measured at these points, not proven.

    Silence: when the input and all states have fallen below 1e-30 in magnitude, the states are set to exactly 0
    (otherwise they sit in the denormal range for good). No normal signal comes near this threshold.

    Solver: trapezoidal integration (TPT) with zero-delay feedback, v_i = z_i + G_i F_i(v), z' = 2 v - z,
    G_1 = G, G_2..4 = G / 2. Newton: every characteristic is replaced by its tangent at the current estimate,
    T_s(d) ~ a d + c with a = 1 - s T_s(d)^2 in (0, 1] and c = T_s(d) - a d. The linearised system is tridiagonal
    plus the feedback corner (v4 in the first equation). It is solved directly by elimination from the top:
    v4 = al4 v3 + be4, v3 = al3 v2 + be3, v2 = al2 v1 + be2 with every al in [0, 1), then the first equation for v1
    with the feedback folded in. Every denominator is at least 1 (all a >= 0, k >= 0), so no matrix inversion and
    no pivoting. The estimate starts from the stage voltages of the previous sample, z is updated only after the
    last pass. At s = 0 one pass is exact. Convergence and the residual are measured in tests/diode_test.cpp.

    A NaN or infinite result clears the states (the outputs are 0 for that sample).
*/
class DiodeLadder
{
public:
    /** kcrit of the linearised network and the factor between g and the integrator coefficient. */
    static constexpr double criticalFeedback = 17.0;
    static constexpr double tuning = 1.41421356237309504880;

    void reset() noexcept
    {
        for (int i = 0; i < 4; ++i)
            z[i] = v[i] = d[i] = 0.0;
    }

    /** Newton passes per sample, 1 to 4 (1 fast, 2 standard, 3 precise), the same meaning as in LadderFilter. */
    void setIterations (int n) noexcept              { iterations = n < 1 ? 1 : (n > 4 ? 4 : n); }

    /** One sample. g = tan(pi fc / fs), res 0 to 1, sat 0 to 1 (1 = full characteristic, 0 = linear).
        Afterwards output() reads either tap. */
    void process (double in, double g, double res, double sat) noexcept
    {
        const double s    = sat < 0.0 ? 0.0 : (sat > 1.0 ? 1.0 : sat);
        const double k    = feedback (res, s);
        const double root = std::sqrt (s);
        const int passes  = s > 0.0 ? iterations : 1;
        const double G1   = tuning * g;
        const double G    = 0.5 * G1;

        double w[4] = { v[0], v[1], v[2], v[3] };   // the estimate, starting from the last sample

        for (int it = 0; it < passes; ++it)
        {
            double a0, c0, a1, c1, a2, c2, a3, c3, a4, c4;
            tangent (in - k * w[3], s, root, a0, c0);
            tangent (w[0] - w[1], s, root, a1, c1);
            tangent (w[1] - w[2], s, root, a2, c2);
            tangent (w[2] - w[3], s, root, a3, c3);
            tangent (w[3], s, root, a4, c4);

            // elimination from the top: v4 = al4 v3 + be4, v3 = al3 v2 + be3, v2 = al2 v1 + be2
            const double den4 = 1.0 / (1.0 + G * (a3 + a4));
            const double al4  = G * a3 * den4;
            const double be4  = (z[3] + G * (c3 - c4)) * den4;
            const double den3 = 1.0 / (1.0 + G * (a2 + a3 * (1.0 - al4)));
            const double al3  = G * a2 * den3;
            const double be3  = (z[2] + G * (c2 - c3 + a3 * be4)) * den3;
            const double den2 = 1.0 / (1.0 + G * (a1 + a2 * (1.0 - al3)));
            const double al2  = G * a1 * den2;
            const double be2  = (z[1] + G * (c1 - c2 + a2 * be3)) * den2;

            // v4 = A v1 + B, then the first equation with u = x - k v4
            const double A = al4 * al3 * al2;
            const double B = al4 * (al3 * be2 + be3) + be4;
            const double ka = k * a0;
            w[0] = (z[0] + G1 * (a0 * in + c0 - c1 + a1 * be2 - ka * B)) / (1.0 + G1 * (a1 * (1.0 - al2) + ka * A));
            w[1] = al2 * w[0] + be2;
            w[2] = al3 * w[1] + be3;
            w[3] = al4 * w[2] + be4;
        }

        const double ue = in - k * w[3];

        // A NaN or infinite input (or a result beyond double range) would stay in z for good: start again from silence
        if (! std::isfinite (ue + w[0] + w[1] + w[2] + w[3]))
        {
            reset();
            return;
        }

        d[0] = ue;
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

        // Silence: below 1e-30 the decay would end in the denormal range and stay there, so end it at exactly 0
        // (the sum is at least the largest magnitude, so every single value is below the threshold too)
        if (std::fabs (in) + std::fabs (z[0]) + std::fabs (z[1]) + std::fabs (z[2]) + std::fabs (z[3])
            + std::fabs (v[0]) + std::fabs (v[1]) + std::fabs (v[2]) + std::fabs (v[3]) < silenceFloor)
            reset();
    }

    /** slope 2: tap after the third stage (LP 18, v3 / 2), slope 3: tap after the fourth (LP 24, v4).
        Both have unity gain at DC at res 0. Any other slope reads the nearest of the two. */
    double output (int slope) const noexcept         { return slope >= 3 ? v[3] : 0.5 * v[2]; }

    /** Capacitor voltage i (0 to 3, that is v1 to v4) after the last process(). */
    double stage (int i) const noexcept              { return v[i < 0 ? 0 : (i > 3 ? 3 : i)]; }

    /** How deep the element that feeds capacitor i (0 to 3) sits in its characteristic after the last process():
        1 - T_s(d) / d, with d = u for the input pair (i = 0) and d = v_i - v_{i+1} for the rung below capacitor
        i + 1. 0 = linear, towards 1 = deep in the characteristic, for the display. */
    double stageSaturation (int i) const noexcept
    {
        if (i < 0 || i > 3 || satNow <= 0.0)
            return 0.0;
        const double x = std::fabs (rootNow * d[i]);
        return x < 1.0e-4 ? x * x * (1.0 / 3.0) : 1.0 - std::tanh (x) / x;
    }

    /** Feedback at res 1: 16.15 at sat 0 (0.95 kcrit, linear, no self oscillation), 18.275 at sat 1 (1.075 kcrit).
        Self oscillation (k > 17) starts at sat 0.4 (see the class comment). */
    static double maxFeedback (double sat) noexcept
    {
        return 16.15 + 2.125 * (sat < 0.0 ? 0.0 : (sat > 1.0 ? 1.0 : sat));
    }

    /** The k that process() uses. The caller multiplies the input of the low pass cells by 1 + bass * k. */
    static double feedback (double res, double sat) noexcept
    {
        return (res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res)) * maxFeedback (sat);
    }

    /** Small signal gain (linear, not dB) with the frequency warping of the trapezoidal rule: LP 24 = 1 / (C4(q) + k),
        LP 18 = q / (C4(q) + k), q = 1 + j tan(pi f / fs) / (sqrt 2 g). Slopes below 2 read LP 18.
        Display bound: near and above the threshold the small signal gain goes unbounded while the real filter is held
        by its limit cycle, so k is held at most at 0.975 kcrit = 16.575 here (the share of the threshold the
        slot uses for the transistor ladder display, 3.9 of 4). Every k below is unchanged. The bounded peak is printed
        in tests/diode_test.cpp. ringSeconds() is not bounded. */
    static double magnitude (int slope, double hz, double cutoffHz, double res, double sat, double sampleRate) noexcept
    {
        const double kRaw = feedback (res, sat);
        const double k    = kRaw < displayFeedback ? kRaw : displayFeedback;
        const double fny  = 0.4999999 * sampleRate;
        const double f    = hz < 0.0 ? 0.0 : (hz > fny ? fny : hz);
        const double w    = std::tan (3.14159265358979323846 * f / sampleRate) / (tuning * LadderFilter::coefficient (cutoffHz, sampleRate));
        const std::complex<double> q (1.0, w);
        const std::complex<double> q2 = q * q;
        const std::complex<double> den = 8.0 * q2 * q2 - 8.0 * q2 + 1.0 + k;
        return std::abs ((slope >= 3 ? std::complex<double> (1.0, 0.0) : q) / den);
    }

    /** Seconds until the slowest pole of the small signal model has decayed by 60 dB: the roots of C4(q) = -k mapped
        with the trapezoidal rule, z = (1 + G p) / (1 - G p). Infinity where it self oscillates (k >= 17). Large signals
        decay faster: the input pair compresses the loop gain. */
    static double ringSeconds (double cutoffHz, double res, double sat, double sampleRate) noexcept
    {
        const double k = feedback (res, sat);
        if (k >= criticalFeedback)
            return std::numeric_limits<double>::infinity();
        const double G = tuning * LadderFilter::coefficient (cutoffHz, sampleRate);
        const std::complex<double> root = std::sqrt (std::complex<double> (1.0 - 0.5 * (1.0 + k), 0.0));
        double r = 0.0;
        for (int branch = 0; branch < 2; ++branch)
        {
            const std::complex<double> q2 = 0.5 * (1.0 + (branch == 0 ? root : -root));
            const std::complex<double> qa = std::sqrt (q2);
            for (const std::complex<double> q : { qa, -qa })
            {
                const std::complex<double> p = q - 1.0;
                r = std::fmax (r, std::abs ((1.0 + G * p) / (1.0 - G * p)));
            }
        }
        if (! (r < 1.0))
            return std::numeric_limits<double>::infinity();
        return -std::log (1000.0) / (sampleRate * std::log (r));
    }

private:
    static constexpr double displayFeedback = 0.975 * criticalFeedback;
    static constexpr double silenceFloor = 1.0e-30;

    /** Tangent of T_s at x: T_s(y) ~ a y + c near y = x, a = T_s'(x) = 1 - s T_s(x)^2, c = T_s(x) - a x. */
    static void tangent (double x, double s, double root, double& a, double& c) noexcept
    {
        if (s <= 0.0) { a = 1.0; c = 0.0; return; }
        const double t = std::tanh (root * x);
        a = (1.0 - t) * (1.0 + t);   // keeps its relative precision deep in the characteristic, where t is near 1
        c = t / root - a * x;
    }

    double z[4] {};        // integrator states
    double v[4] {};        // capacitor voltages v1 to v4
    double d[4] {};        // input of the element feeding each capacitor, for the display
    double satNow = 0.0, rootNow = 0.0;
    int iterations = 2;
};
}
