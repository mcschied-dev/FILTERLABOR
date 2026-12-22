#pragma once
#include "FilterModels.h"
#include <cmath>
#include <complex>
#include <limits>

/**
    Soft state variable filter (review docs/codex-filtermodelle-2026-12-22.md, section 2.4). Independent of JUCE,
    tested in tests/svf_test.cpp.

    Model of one section: two linear integrators and a softly saturating positive resonance path,
        h = x - l - d0 b + q T_s(b),   db/dt = wc h,   dl/dt = wc b,
    with T_s(b) = tanh(sqrt(s) b) / sqrt(s) (s = 1 full characteristic, s = 0 linear, the convention of
    LadderFilter). Small signal: d = d0 - q, Q = 1 / d. For x = 0 the energy E = (b^2 + l^2) / 2 obeys
    dE/dt = wc b (q T_s(b) - d0 b): for q > d0 a small oscillation grows, for large |b| the term d0 b wins (s > 0),
    so the self oscillation is bounded. Its amplitude scales with 1 / sqrt(s) (substitute b = B / sqrt(s)).

    Damping at resonance 0: d0 = sqrt 2 (Butterworth, Q = 0.707, -3 dB at fc), not the d0 = 2 of the review (Q = 0.5,
    -6 dB at fc). With d0 = 2 and the linear resonance mapping the lower 40 % of the control leave the low pass
    without a peak (res 0.5: +1.1 dB), with sqrt 2 res 0.25 gives +0.9 dB and res 0.5 +3.3 dB, and res 0 is
    maximally flat. The curves are printed in tests/svf_test.cpp, section 0.

    Resonance mapping (review, shifted by d0): q = res * (d0 - 0.05 + 0.15 sat). At sat 0, res 1 gives d = 0.05
    (Q = 20, no self oscillation: the model is linear there and could not limit it). At sat 1, res 1 gives d = -0.1:
    self oscillation from res = d0 / (d0 + 0.1) = 0.934 on. Self oscillation is released for sat > 1/3.

    Solver: TPT (b = zb + g h, l = zl + g b) gives one scalar equation for b,
        R(b) = A b - g q T_s(b) - C = 0,   A = 1 + g d0 + g^2,   C = zb + g (x - zl).
    R'(b) = A - g q T'_s(b) lies in [A - g q, A] with A - g q >= 1 + g (d0 - q) + g^2 > 0.99 for q <= d0 + 0.1,
    so the root is unique and lies between C / A and C / (A - g q). Newton is used: with R' bounded in [m, M] one
    step shrinks the error at least by the factor M / m - 1 = g q / (A - g q) (at most 0.80 for any g, 0.51 at the
    highest g of the plugin, 20 kHz at 176.4 kHz), so it converges from any start, and quadratically near the root.
    The secant iteration of the ladder (b = C / (A - g q sigma(b))) converges only linearly with the same factor;
    tests/svf_test.cpp prints the residual of both after 1, 2 and 3 passes. The start is the secant estimate with
    the secant slope of the previous sample, which lies inside the bracket. Each pass costs one tanh. After the last
    pass T_s(b) is taken from the Newton tangent, so the summing node and both integrators agree exactly (the
    linearised equation is solved exactly) and no further tanh is needed. The remaining error is the solver residual
    R(b), which tests/svf_test.cpp measures.

    The 24 dB cells: a second section in series, fed with the same type of the first section. Only the first section
    resonates. The second one is linear with fixed Butterworth damping d2 = sqrt 2: it adds no peak (two Butterworth
    sections in series are the flattest series pair without a peak when the first one has d = sqrt 2: any d2 below
    sqrt 2 gives a peak at res 0), its response at fc is -3 dB, and it does not multiply the resonance of the first
    section. Because the four types feed the second section with four different signals, there are four linear second
    sections, all running every sample, so every cell can be read after every process().

    Output levels: LP and HP have unity pass band gain at every resonance (no bass compensation). The band pass has a
    fixed level d0 (section 1) and d2 (section 2), so that it peaks at 0 dB at res 0 and grows with Q (the review
    warns against normalising by d, which reaches zero at self oscillation). Notch = h + l.
*/
namespace fmodel
{
class StateVariable
{
public:
    static constexpr double d0 = 1.41421356237309504880;   // damping of the first section at res 0 (Q = 0.707)
    static constexpr double d2 = 1.41421356237309504880;   // fixed damping of the second section

    void reset() noexcept
    {
        zb = zl = h1 = b1 = l1 = 0.0;
        sigma = 1.0;
        lastA = lastGq = lastC = 0.0;
        for (auto& s : second)
            s = Linear {};
    }

    /** Newton passes per sample, 1 to 4 (one tanh each). */
    void setIterations (int n) noexcept          { iterations = n < 1 ? 1 : (n > 4 ? 4 : n); }

    /** Resonance feedback q of the first section for res 0 to 1 and sat 0 to 1. */
    static double feedback (double res, double sat) noexcept
    {
        const double r = res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res);
        const double s = sat < 0.0 ? 0.0 : (sat > 1.0 ? 1.0 : sat);
        return r * (d0 - 0.05 + 0.15 * s);
    }

    /** One sample. g = tan(pi fc / fs), res 0 to 1, sat 0 to 1. Afterwards output (type, slope) returns any valid
        cell (slope 1 = 12 dB: first section, slope 3 = 24 dB: both sections). */
    void process (double in, double g, double res, double sat) noexcept
    {
        processFeedback (in, g, feedback (res, sat), sat);
    }

    /** The same with the feedback q given directly (0 to d0 + 0.1), for measurements beyond the mapping. Note: at
        sat 0 any q above d0 grows without bound, the mapping of process() never asks for that. */
    void processFeedback (double in, double g, double q, double sat) noexcept
    {
        q = q < 0.0 ? 0.0 : (q > d0 + 0.1 ? d0 + 0.1 : q);
        const double s = sat < 0.0 ? 0.0 : (sat > 1.0 ? 1.0 : sat);
        if (s != satNow) { satNow = s; root = std::sqrt (s); }

        const double A  = 1.0 + g * d0 + g * g;
        const double gq = g * q;
        const double C  = zb + g * (in - zl);

        double b, t;   // t: the value of T_s(b) the integrators see
        if (s <= 0.0 || gq <= 0.0)
        {
            b = C / (A - gq);
            t = b;
            sigma = 1.0;
        }
        else
        {
            b = C / (A - gq * sigma);   // secant start, inside [C / A, C / (A - g q)]
            t = sigma * b;
            for (int it = 0; it < iterations; ++it)
            {
                const double tv = std::tanh (root * b) / root;
                const double dv = 1.0 - s * tv * tv;
                const double bn = b - (A * b - gq * tv - C) / (A - gq * dv);
                t = tv + dv * (bn - b);   // Newton tangent at the new b: solves the linearised equation exactly
                b = bn;
            }
            const double sg = std::fabs (b) > 1.0e-30 ? t / b : 1.0;
            sigma = sg < 0.0 ? 0.0 : (sg > 1.0 ? 1.0 : sg);
        }

        lastA = A; lastGq = gq; lastC = C;
        b1 = b;
        l1 = zl + g * b;
        h1 = in - l1 - d0 * b + q * t;
        zb = 2.0 * b1 - zb;
        zl = 2.0 * l1 - zl;

        const double A2inv = 1.0 / (1.0 + g * d2 + g * g);
        second[lowPass].tick (l1, g, A2inv);
        second[bandPass].tick (d0 * b1, g, A2inv);
        second[highPass].tick (h1, g, A2inv);
        second[notch].tick (h1 + l1, g, A2inv);

        // A non finite input (or result) would stay in the states for good: clear them, every output reads 0.
        double sum = zb + zl + b1 + l1 + h1;
        for (const auto& sec : second)
            sum += sec.zb + sec.zl + sec.b + sec.l + sec.h;
        if (! std::isfinite (sum))
            reset();
    }

    /** Output of the last process(). slope 1 = 12 dB, slope 3 = 24 dB, any other request goes to the nearest valid
        cell (fmodel::nearest). */
    double output (int type, int slope) const noexcept
    {
        const Cell c = nearest (stateVariable, type, slope);
        if (c.slope == 3)
        {
            const Linear& s = second[c.type];
            switch (c.type)
            {
                case bandPass: return d2 * s.b;
                case highPass: return s.h;
                case notch:    return s.h + s.l;
                default:       return s.l;
            }
        }
        switch (c.type)
        {
            case bandPass: return d0 * b1;
            case highPass: return h1;
            case notch:    return h1 + l1;
            default:       return l1;
        }
    }

    /** For the display, 0 = linear, towards 1 = deep in the characteristic. The only nonlinear element is the
        resonance path of the first section, driven by the band pass integrator: i = 0 is 1 - T_s(b) / b there.
        The low pass integrator (i = 1) and the second section (i = 2, 3) are linear in this model and return 0. */
    double stageSaturation (int i) const noexcept   { return i == 0 ? 1.0 - sigma : 0.0; }

    /** Residual R(b) of the implicit equation of the last sample with the true characteristic (one tanh, for
        tests). Zero up to rounding when the solver has converged. */
    double residual() const noexcept
    {
        const double tv = satNow <= 0.0 ? b1 : std::tanh (root * b1) / root;
        return lastA * b1 - lastGq * tv - lastC;
    }

    /** Small signal gain (linear, not dB) with the frequency warping of the trapezoidal rule.
        Damping floor: near and above the threshold of self oscillation the small signal gain goes unbounded (84 dB at
        sat 1, res 0.934) while the real filter is held by its limit cycle, so a drawn curve would spike. The damping
        of the first section is therefore held at d >= 0.016 here: LP 12 and HP 12 then peak at +35.9 dB, BP 12 and
        BP 24 at +38.9 dB, LP 24 and HP 24 at +32.9 dB. Every setting with d >= 0.016 is unchanged (res 0.9 at sat 1
        has d = 0.051, res 1 at sat 0 has d = 0.05). ringSeconds() is not floored. */
    static double magnitude (int type, int slope, double hz, double cutoffHz, double res, double sat, double sampleRate) noexcept
    {
        constexpr double magnitudeDampingFloor = 0.016;
        const Cell c   = nearest (stateVariable, type, slope);
        const double fny = 0.4999999 * sampleRate;
        const double f = hz < 0.0 ? 0.0 : (hz > fny ? fny : hz);
        const double w = std::tan (3.14159265358979323846 * f / sampleRate) / LadderFilter::coefficient (cutoffHz, sampleRate);
        const std::complex<double> p (0.0, w);
        const double dRaw = d0 - feedback (res, sat);
        const double d = dRaw > magnitudeDampingFloor ? dRaw : magnitudeDampingFloor;

        // one section with damping dd and band pass level, as the response of its type
        auto section = [&] (double dd, double bandLevel) -> std::complex<double>
        {
            const std::complex<double> den = p * p + dd * p + 1.0;
            switch (c.type)
            {
                case bandPass: return bandLevel * p / den;
                case highPass: return p * p / den;
                case notch:    return (1.0 + p * p) / den;
                default:       return 1.0 / den;
            }
        };
        std::complex<double> hTotal = section (d, d0);
        if (c.slope == 3)
            hTotal *= section (d2, d2);
        return std::abs (hTotal);
    }

    /** Seconds until the slowest pole of the small signal model has decayed by 60 dB: p = -d/2 +- sqrt(d^2/4 - 1)
        mapped to z = (1 + g p) / (1 - g p) (review, section 4.5). Covers both sections. Infinity where the first
        section self oscillates (d <= 0). The nonlinear resonance path only removes energy faster at large levels
        (q T_s(b) <= q b for b > 0), so the linear time is the conservative one. */
    static double ringSeconds (double cutoffHz, double res, double sat, double sampleRate) noexcept
    {
        const double d = d0 - feedback (res, sat);
        if (! (d > 0.0))
            return std::numeric_limits<double>::infinity();
        const double g = LadderFilter::coefficient (cutoffHz, sampleRate);
        auto t60 = [&] (double damping)
        {
            const std::complex<double> p = -0.5 * damping + std::sqrt (std::complex<double> (0.25 * damping * damping - 1.0, 0.0));
            const double r = std::abs ((1.0 + g * p) / (1.0 - g * p));
            return r < 1.0 ? -std::log (1000.0) / (sampleRate * std::log (r)) : std::numeric_limits<double>::infinity();
        };
        const double a = t60 (d), b = t60 (d2);
        return a > b ? a : b;
    }

private:
    /** Linear TPT section with damping d2, solved exactly. */
    struct Linear
    {
        double zb = 0.0, zl = 0.0, h = 0.0, b = 0.0, l = 0.0;
        void tick (double y, double g, double A2inv) noexcept
        {
            b = (zb + g * (y - zl)) * A2inv;
            l = zl + g * b;
            h = y - l - d2 * b;
            zb = 2.0 * b - zb;
            zl = 2.0 * l - zl;
        }
    };

    double zb = 0.0, zl = 0.0;            // integrator states of the first section
    double h1 = 0.0, b1 = 0.0, l1 = 0.0;  // outputs of the first section
    double sigma = 1.0;                   // secant slope T_s(b) / b of the last sample (start of the next solve)
    double satNow = -1.0, root = 0.0;
    double lastA = 0.0, lastGq = 0.0, lastC = 0.0;
    static constexpr int numSections = 4;  // one second section per response (lowPass, bandPass, highPass, notch)
    Linear second[numSections];
    int iterations = 2;
};
}
