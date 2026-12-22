#pragma once
#include <cmath>
#include <complex>
#include <limits>

/**
    Low pass gate (review docs/codex-filtermodelle-2026-12-22.md, section 6.6). Independent of JUCE, tested in
    tests/lpg_test.cpp.

    A light source and a photoresistor (sealed together) set one resistance, and that resistance sets brightness and
    level of the audio path at the same time. The model has four parts, as the review splits it.

    Where this model departs from the usual descriptions (and from the review):
    (a) The element. The usual structure is a light state that follows the control with asymmetric time constants
        (fast on, slow off, often two such followers mixed), and a power law from light to resistance. Here the
        element is instead a photoconductor with a second state for trapped charge (part 3). Reason: the
        recognisable traits (fast rise, a fall that slows down in the dark, memory of recent light, the power law
        between light and conductance) then follow from two rate equations without a switch between attack and
        release, the steady state can be inverted exactly (the held control lands exactly on its cutoff), and the
        step needs no exp or pow per sample.
    (b) The output divider with a second photoresistor on the same light (part 4) is this model's own addition. A
        single cell with a load resistor couples level and cutoff only weakly (gain = 1 - f0 / fc: -0.9 dB at 200 Hz),
        the divider makes the level follow the brightness over the whole range a drone uses.
    (c) All constants of the element are tuned to target times, not fitted to a real component: 90 % of the level
        a few milliseconds after the control opens (measured 2.17 ms), -20 dB in the order of 100 ms after a short
        pluck (131 ms), a clearly longer tail after a long open phase (-60 dB at 1.90 s against 0.22 s), and the
        review's starting table (rise 2 to 8 ms, slow fall 200 to 1000 ms). Real cells vary widely.

    Supported sample rates: designed for 176.4 to 768 kHz, safe from 44.1 kHz on. Below 40.8 kHz the top of the
    control range would reach 0.49 fs: the corner is then held at 0.49 fs (the coefficient never passes the pole of
    the tangent), so lower rates stay finite with a shortened range.

    1. Control. g = tan(pi fc / fs) arrives already smoothed by the caller. It is turned back into fc
       (fc = fs atan(g) / pi, clamped to 20 Hz ... 20 kHz) and names the cutoff the gate settles at if the control is
       held: 20 Hz is closed, 20 kHz is fully open. Within a relative distance of 1e-6 of either end the control
       snaps to that end, so a closed control gives exactly no light (the round trip tan, atan leaves values like
       20.00000000x Hz, which would hold the element at 1e-19 for ever).

    2. Light source. Its current is the generation rate I of the photoresistor. Light sources follow their current
       within microseconds, so I is taken as instantaneous. I is chosen so that the steady state of part 3 lands
       exactly on the named cutoff: I = beta n* + k n*^2 with n* = (fc - 20) / (20000 - 20).

    3. Photoresistor, two states (normalised): n is the density of free carriers (n = 1 fully open), T the carriers
       held in traps (0 ... N).
           dn/dt = I - beta n - k n^2 - q + e T
           dT/dt = q - e T,           q = c n (1 - T / N)   (capture into free traps, e T is the thermal release)
       beta n is the recombination through centres, k n^2 the direct (band to band) recombination. In steady state
       q = e T, so I = beta n + k n^2: d ln I / d ln n = (beta + 2 k n) / (beta + k n), which is 1 in the dark and
       85 / 60 at n = 1, so the conductance grows like I^1 in the dark and like I^0.71 when fully open. Exponents
       below 1 are what such cells are commonly reported to show (literature, not verified here). What makes
       the element recognisable follows from these two equations without any extra switch:
       - fast rise: generation I is large when the control opens, n climbs at once. Opening to a low target is
         slower (the linearised rate near the target is beta + 2 k n*),
       - slow fall that slows down in the dark: the relative rate of decay is beta + k n (60 per second when open,
         35 per second when dark),
       - memory of recent light: a long bright phase fills the traps (time constant 1 / (c / N + e) = 0.37 s when
         fully open), they release their carriers with 1 / e = 0.67 s during the fall and hold the cell partly
         conductive. A short pluck leaves the traps almost empty and closes quickly, a long held note closes with a
         long soft tail.
       Constants (tuned by measurement, tests/lpg_test.cpp prints the times): beta = 35 / s, k = 25 / s,
       c = 0.12 / s, e = 1.5 / s, N = 0.1. Measured: 90 % of the level 2.17 ms after the control opens (the cutoff
       needs 10.4 ms for 90 % of its octaves), -20 dB 131 ms and -60 dB 225 ms after a 5 ms pluck, -20 dB 185 ms
       and -60 dB 1.90 s after 2 s open. Integrated per sample with the linearly implicit trapezoidal rule
       (Rosenbrock with gamma = 1/2 and the exact 2 by 2 Jacobian): second order, stable for any step, one division
       and no transcendental function per sample.

    4. Audio path. The cell conductance is gamma = 0.2 Hz + 19980 Hz * n, expressed as the corner it gives with the
       filter capacitor (G / (2 pi C)). The dark conductance (0.2 Hz) keeps the cell finite when the light is off.
       A fixed load resistor to ground gives the load corner f0 = 19.8 Hz (GL / (2 pi C)), so the total corner is
       fc = f0 + gamma, from 20 Hz (dark) to 20 kHz (n = 1).
       6 dB cell, series photoresistor into a capacitor and a load resistor:
           C dy/dt = G (x - y) - GL y   ->   H6(s) = a / (1 + s / wc),   wc = 2 pi fc,   a = gamma / fc.
       12 dB cell, two such sections with buffers, the first capacitor returned to beta_r times the output instead of
       ground (a mild positive feedback through the capacitor, as in a unity gain two pole active filter):
           C dy1/dt = G (x - y1) - GL y1 + C beta_r dy2/dt
           C dy2/dt = G (y1 - y2) - GL y2
           ->   H12(s) = a^2 / (p^2 + (2 - beta_r a) p + 1),   p = s / wc.
       The natural frequency is exactly wc, the DC gain a^2, Q = 1 / (2 - beta_r a). beta_r = 1.4 res, so Q runs
       from 0.5 (res 0, two equal real poles) to 1 / (2 - 1.4 a) <= 1.67 when open (peak +4.83 dB at 20 kHz,
       +4.50 dB at 1 kHz, +3.27 dB at 200 Hz, +0.51 dB at 50 Hz above the pass band level). Self oscillation
       needs beta_r a >= 2, which never happens (a < 1). The resonance fades as the gate closes (a -> 0).
       The 6 dB cell has no feedback path: res has no effect on it.
       Output divider: a second photoresistor on the same light (a matched dual cell) in series with a fixed resistor
       to ground, buffered, b = gamma / (gamma + 300 Hz). Without it the level of a single cell only falls in the
       last octave and a half above 20 Hz (a = -0.9 dB at 200 Hz) and the gate would be a plain low pass over the
       whole range a drone uses. A fixed makeup gain sets the pass band of both outputs to exactly 1 at 20 kHz.
       Pass band level (DC) of the 6 dB output = a b m6, of the 12 dB output = a^2 b m12:
           cutoff 1 kHz: -2.35 dB and -2.52 dB, 200 Hz: -9.28 dB and -10.18 dB, 50 Hz: -25.02 dB and -29.39 dB,
           20 Hz (closed): -103.39 dB and -143.38 dB (tests/lpg_test.cpp, section 1).
       The cells are solved exactly with the trapezoidal rule (TPT) and the prewarped coefficient g = tan(pi fc / fs).
       The tangent is a 12 term series for x = pi fc / fs < 0.4 (every fc up to 20 kHz at 176.4 kHz and above,
       relative error measured in the test), std::tan above. The control itself is converted back with std::atan,
       only when g has changed since the last sample (the test prints the cost with a moving and a held control).

    sat is ignored: the photoresistor is ohmic at audio levels and the buffers are not driven into clipping in this
    model, there is no saturating element worth modelling.

    Steady state: with the control held, n settles at n* and T at its equilibrium, the gate is then exactly the low
    pass of magnitude() at the named cutoff.
*/
namespace fmodel
{
class LowPassGate
{
public:
    static constexpr double closedHz   = 20.0;      // control at or below: closed
    static constexpr double openHz     = 20000.0;   // control at or above: fully open (n = 1)
    static constexpr double loadHz     = 19.8;      // load resistor with the filter capacitor
    static constexpr double darkHz     = 0.2;       // dark conductance of the cell with the filter capacitor
    static constexpr double spanHz     = openHz - closedHz;
    static constexpr double dividerHz  = 300.0;     // fixed resistor of the output divider
    static constexpr double recombine  = 35.0;      // beta, per second
    static constexpr double direct     = 25.0;      // k, per second
    static constexpr double capture    = 0.12;      // c, per second
    static constexpr double release    = 1.5;       // e, per second
    static constexpr double trapSpace  = 0.1;       // N
    static constexpr double feedbackMax = 1.4;      // beta_r at res 1
    static constexpr double snapDistance = 1.0e-6;  // relative distance at which the control snaps to an end
    static constexpr double elementFloor = 1.0e-15; // n and T below this are exactly 0
    static constexpr double audioFloor   = 1.0e-30; // audio states below this (with zero input) are exactly 0

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate > 1000.0 ? sampleRate : 1000.0;
        h = 1.0 / fs;
        piOverFs = pi / fs;
        reset();
    }

    /** Dark element (no light, empty traps), silent audio states. */
    void reset() noexcept
    {
        n = T = 0.0;
        z6 = z1 = z2 = 0.0;
        out6 = out12 = 0.0;
        lastG = -1.0;
        drive = 0.0;
        updateCell();
    }

    /** Puts the element into the steady state of control g, as if g had been held for ever (traps in equilibrium).
        Audio states are kept. For tests and for a voice that should start from a held state. */
    void settle (double g) noexcept
    {
        if (! std::isfinite (g))
            return;
        const double nt = (controlHz (g, piOverFs) - closedHz) / spanHz;
        n = nt;
        T = trapEquilibrium (nt);
        lastG = g;
        drive = recombine * nt + direct * nt * nt;
        updateCell();
    }

    /** One sample. g = tan(pi fc / fs) is the control: the cutoff the gate would reach if it were held there forever.
        res 0 to 1 acts on the 12 dB cell only, sat is ignored (see above). */
    void process (double in, double g, double res, double sat) noexcept
    {
        (void) sat;
        if (! std::isfinite (in) || ! std::isfinite (g) || ! std::isfinite (res))
        {
            reset();
            return;
        }
        if (g != lastG)
        {
            lastG = g;
            drive = driveFor (controlHz (g, piOverFs));
        }
        stepLight (n, T, drive, h);
        updateCell();

        const double r  = res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res);
        const double br = feedbackMax * r;
        const double ga = gc * a;
        const double inv1 = 1.0 / (1.0 + gc);

        // 6 dB cell
        const double y6 = (z6 + ga * in) * inv1;
        z6 = 2.0 * y6 - z6;

        // 12 dB cell: v2 = (z2 + g a v1) / (1 + g), v1 from the 2 by 2 system, denominator (1 + g)^2 - g beta_r a > 0
        const double opg = 1.0 + gc;
        const double v1 = (opg * (z1 + ga * in) - gc * br * z2) / (opg * opg - gc * br * a);
        const double v2 = (z2 + ga * v1) * inv1;
        z1 = 2.0 * v1 - z1;
        z2 = 2.0 * v2 - z2;

        out6  = y6 * b * makeup6;
        out12 = v2 * b * makeup12;

        if (! std::isfinite (z6 + z1 + z2 + out6 + out12))
            reset();

        // Silence: with zero input the states decay into the denormal range and can stick there (one step of the
        // trapezoidal rule rounds 4.9e-324 to itself). Below audioFloor they are set to exactly 0.
        if (std::fabs (in) < audioFloor && std::fabs (z6) < audioFloor && std::fabs (z1) < audioFloor && std::fabs (z2) < audioFloor)
        {
            z6 = z1 = z2 = 0.0;
            out6 = out12 = 0.0;
        }
    }

    /** slope 0: 6 dB per octave, slope 1 (or more): 12 dB per octave. */
    double output (int slope) const noexcept       { return slope <= 0 ? out6 : out12; }

    /** 0 closed to 1 fully open, the present cutoff on the logarithmic control scale (for the display). */
    double openness() const noexcept
    {
        const double o = std::log (fcNow / closedHz) / std::log (openHz / closedHz);
        return o < 0.0 ? 0.0 : (o > 1.0 ? 1.0 : o);
    }

    /** Present cutoff in Hz and present pass band level of the 6 dB output (linear), for display and tests. */
    double cutoffHz() const noexcept               { return fcNow; }
    double level() const noexcept                  { return a * b * makeup6; }
    double carriers() const noexcept               { return n; }
    double trapped() const noexcept                { return T; }

    /** True when the element is exactly dark and every audio state and output is exactly 0. */
    bool isSilent() const noexcept
    {
        return n == 0.0 && T == 0.0 && z6 == 0.0 && z1 == 0.0 && z2 == 0.0 && out6 == 0.0 && out12 == 0.0;
    }

    /** Small signal gain (linear) in steady state, with the warping of the trapezoidal rule. slope 0: 6 dB,
        slope 1: 12 dB. Includes the level law (a, b, makeup). Bounded by construction (Q <= 1.67). */
    static double magnitude (int slope, double hz, double cutoffHz, double res, double sampleRate) noexcept
    {
        const double fc = clampHz (cutoffHz);
        const double gam = fc - loadHz;
        const double aa = gam / fc;
        const double bb = gam / (gam + dividerHz);
        const double fny = 0.4999999 * sampleRate;
        const double f = hz < 0.0 ? 0.0 : (hz > fny ? fny : hz);
        const double w = std::tan (pi * f / sampleRate) / tanFast (pi * fc / sampleRate);
        const std::complex<double> p (0.0, w);
        if (slope <= 0)
            return std::abs (aa * bb * makeup6 / (1.0 + p));
        const double r = res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res);
        return std::abs (aa * aa * bb * makeup12 / (p * p + (2.0 - feedbackMax * r * aa) * p + 1.0));
    }

    /** Seconds until a voice is silent after its control drops to closed, defined as the sum of
        (1) the time the element needs to go dark: from the steady state at cutoffHz held for ever (traps full,
            the longest tail) with the light off, until the pass band level of the 6 dB output (the slower of the
            two outputs) is below -60 dB absolute (60 dB under the fully open gate), zero if it already is,
        (2) the 60 dB decay of the slowest pole of either cell at the closed state (20 Hz), mapped through the
            trapezoidal rule as in StateVariable::ringSeconds.
        Never infinite: the gate does not self oscillate. Part (1) is integrated with 1 ms steps of the same
        Rosenbrock rule (the test measures its error against per sample steps). */
    static double ringSeconds (double cutoffHz, double res, double sampleRate) noexcept
    {
        const double fc = clampHz (cutoffHz);
        double nn = (fc - closedHz) / spanHz, tt = trapEquilibrium (nn);
        constexpr double step = 1.0e-3;
        double dark = 0.0;
        while (levelOf (nn) >= 1.0e-3 && dark < 120.0)
        {
            stepLight (nn, tt, 0.0, step);
            dark += step;
        }
        const double gc = std::tan (pi * closedHz / sampleRate);
        const double aa = darkHz / closedHz;
        const double r = res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res);
        auto t60 = [&] (std::complex<double> pole)
        {
            const double rad = std::abs ((1.0 + gc * pole) / (1.0 - gc * pole));
            return rad < 1.0 ? -std::log (1000.0) / (sampleRate * std::log (rad)) : std::numeric_limits<double>::infinity();
        };
        const double damp = 2.0 - feedbackMax * r * aa;
        const std::complex<double> p12 = -0.5 * damp + std::sqrt (std::complex<double> (0.25 * damp * damp - 1.0, 0.0));
        const double ring = std::fmax (t60 (std::complex<double> (-1.0, 0.0)), t60 (p12));
        return dark + ring;
    }

    /** Generation rate that settles the element at the cutoff fc (Hz). */
    static double driveFor (double fc) noexcept
    {
        const double nt = (clampHz (fc) - closedHz) / spanHz;
        return recombine * nt + direct * nt * nt;
    }

    /** Trapped carriers in equilibrium with free carriers nn. */
    static double trapEquilibrium (double nn) noexcept
    {
        return capture * nn / (capture * nn / trapSpace + release);
    }

    /** Pass band level of the 6 dB output at carrier density nn. */
    static double levelOf (double nn) noexcept
    {
        const double gam = darkHz + spanHz * nn;
        return gam / (gam + loadHz) * gam / (gam + dividerHz) * makeup6;
    }

    /** One step of the element (linearly implicit trapezoidal rule with the exact Jacobian). */
    static void stepLight (double& nn, double& tt, double gen, double dt) noexcept
    {
        const double freeTraps = 1.0 - tt / trapSpace;
        const double q  = capture * nn * freeTraps;
        const double fn = gen - recombine * nn - direct * nn * nn - q + release * tt;
        const double fT = q - release * tt;
        const double hh = 0.5 * dt;
        // A = 1 - (dt / 2) J
        const double a11 = 1.0 + hh * (recombine + 2.0 * direct * nn + capture * freeTraps);
        const double a12 = -hh * (capture * nn / trapSpace + release);
        const double a21 = -hh * capture * freeTraps;
        const double a22 = 1.0 + hh * (capture * nn / trapSpace + release);
        const double inv = dt / (a11 * a22 - a12 * a21);
        nn += (fn * a22 - a12 * fT) * inv;
        tt += (a11 * fT - a21 * fn) * inv;
        // Exactly dark below 1e-15 (a conductance of 2e-11 Hz, far below anything audible): no denormals, and a
        // closed gate reaches exact darkness about 20 s after a short burst (tests/lpg_test.cpp, section 9) instead of
        // the roughly 40 s the trap release (1.5 per second) needs down to 1e-30.
        nn = nn > elementFloor ? nn : 0.0;
        tt = tt > elementFloor ? (tt < trapSpace ? tt : trapSpace) : 0.0;
    }

    /** Largest argument of the coefficient: the corner is held at 0.49 fs (only reached below 40.8 kHz). */
    static constexpr double maxArgument = 0.49 * 3.14159265358979323846;

    /** tan(x) for 0 <= x: series below 0.4 (relative error below 1e-14, measured), std::tan above. The argument is
        clamped to [0, maxArgument], so the result is always finite and positive. */
    static double tanFast (double x) noexcept
    {
        x = x > 0.0 ? (x < maxArgument ? x : maxArgument) : 0.0;
        if (x >= 0.4)
            return std::tan (x);
        const double x2 = x * x;
        double s = 113927491862.0 / 2900518163668125.0;
        s = s * x2 + 18888466084.0 / 194896477400625.0;
        s = s * x2 + 443861162.0 / 1856156927625.0;
        s = s * x2 + 6404582.0 / 10854718875.0;
        s = s * x2 + 929569.0 / 638512875.0;
        s = s * x2 + 21844.0 / 6081075.0;
        s = s * x2 + 1382.0 / 155925.0;
        s = s * x2 + 62.0 / 2835.0;
        s = s * x2 + 17.0 / 315.0;
        s = s * x2 + 2.0 / 15.0;
        s = s * x2 + 1.0 / 3.0;
        s = s * x2 + 1.0;
        return x * s;
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr double topGamma = darkHz + spanHz;
    static constexpr double aTop = topGamma / (topGamma + loadHz);
    static constexpr double bTop = topGamma / (topGamma + dividerHz);
    static constexpr double makeup6  = 1.0 / (aTop * bTop);
    static constexpr double makeup12 = 1.0 / (aTop * aTop * bTop);

    static double clampHz (double f) noexcept     { return f < closedHz ? closedHz : (f > openHz ? openHz : f); }

    /** Control g back to Hz, snapped to the ends within a relative distance of 1e-6 and clamped. */
    static double controlHz (double g, double piOverRate) noexcept
    {
        const double fc = g > 0.0 ? std::atan (g) / piOverRate : 0.0;
        if (fc <= closedHz * (1.0 + snapDistance)) return closedHz;
        if (fc >= openHz * (1.0 - snapDistance))   return openHz;
        return fc;
    }

    void updateCell() noexcept
    {
        const double gam = darkHz + spanHz * n;
        fcNow = loadHz + gam;
        a = gam / fcNow;
        b = gam / (gam + dividerHz);
        gc = tanFast (piOverFs * fcNow);
    }

    double fs = 192000.0, h = 1.0 / 192000.0, piOverFs = pi / 192000.0;
    double n = 0.0, T = 0.0;                 // free and trapped carriers
    double drive = 0.0, lastG = -1.0;        // generation rate and the control it came from
    double fcNow = closedHz, a = 0.0, b = 0.0, gc = 0.0;
    double z6 = 0.0, z1 = 0.0, z2 = 0.0;
    double out6 = 0.0, out12 = 0.0;
};
}
