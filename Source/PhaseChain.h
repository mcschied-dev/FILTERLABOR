#pragma once
#include <cmath>
#include <complex>
#include <limits>

/**
    Phase chain: a chain of first order allpass stages with feedback around it, the core of the rows Allpass and
    Phaser of the filter matrix (review docs/codex-filtermodelle-2026-12-22.md, sections 6.7 and 6.8). Independent of
    JUCE, tested in tests/phase_test.cpp.

    The core is linear. sat is accepted for the common interface and ignored. A saturating element in the feedback
    path would bound a loop that never needs bounding (the feedback stays below the stability limit for every pole
    count, see below), it would move the notches with the level (they are the point of this row) and it would take
    away the closed formulas every claim below is checked against.

    One stage, continuous: dv/dt = wc (u - v), y = 2 v - u, so A(p) = (1 - p) / (1 + p) with p = s / wc. Its phase
    is -2 atan (w / wc): -90 degrees at the cutoff. TPT form with g = tan(pi fc / fs):
        v = (z + g u) / (1 + g),   y = 2 v - u,   z' = 2 v - z,
    computed as y = a u + c1 z and z' = c2 u - a z with a = (g - 1) / (g + 1), c1 = 2 / (1 + g), c2 = 2 g / (1 + g).
    In z this is A(z) = (a + z^-1) / (1 + a z^-1), an exact allpass (|A| = 1 on the unit circle) for every g > 0.
    All stages share g.

    Loop without a delay of one sample: every stage is affine in its input, so the chain is y = a^N w + B with
    B = sum over the stages of a^(N-1-i) c1 z_i (one pass over the states), and the summing node w = x + beta y has
    the closed solution
        w = (x + beta B) / (1 - beta a^N).
    The chain then runs once with this w and updates its states. 1 - beta a^N >= 1 - |beta| > 0 always.

    Outputs, both multiplied by the equal power gain n = sqrt (1 - beta^2) (see Level below):
      allpass mode   n y                     H_ap = n A^N / (1 - beta A^N)
      phaser mode    n (w + y) / 2           H_ph = n (1 + A^N) / (2 (1 - beta A^N))
    The phaser takes the chain input w (after the feedback node) instead of the dry input x. With x the numerator
    would be 1 + (1 - beta) A^N and the notches would lose their depth as soon as there is feedback; with w the
    numerator 1 + A^N does not depend on beta, so the notches stay exact zeros at every resonance (this equals
    dry x plus wet (1 + beta) y of review 6.8). The factor 1/2 makes the loudest point exactly 0 dB at res 0 (dry
    plus chain alone peaks at +6 dB).

    Notches (phaser): 1 + A^N = 0, i.e. 2 N atan (W) = (2 m + 1) pi with W = tan(pi f / fs) / g:
        f_m = fs / pi * atan (g tan ((2 m + 1) pi / (2 N))),   m = 0 .. N/2 - 1,
    so 4, 6, 8 and 12 stages give 2, 3, 4 and 6 notches, placed symmetrically around fc on the warped axis. For
    N = 6 one notch sits on fc, for N = 4, 8, 12 a peak does.
    Peaks under feedback: A^N = 1, i.e. W = tan(m pi / N), m = 0 .. N/2. m = 0 is DC and m = N/2 the Nyquist
    frequency (A = -1 there and N is even): the feedback lifts a band at each end of the spectrum as well as the
    peaks between the notches. The end bands are as high as the inner peaks; on the warped axis they reach up to
    about fc (1 - beta) / (2 N) and down to about fc 2 N / (1 - beta). With a low cutoff the upper one is audible
    (res 1, phaser 4 stages, cutoff 100 Hz: +10.8 dB at 10 kHz), with a high cutoff the lower one (cutoff 10 kHz:
    +12.2 dB at 50 Hz); without the equal power gain these were +18.0 and +19.4 dB. The analog circuit has the same
    bands (A tends to 1 at DC and to (-1)^N at infinity).

    Feedback and stability. The loop is 1 - beta A^N(z). A^N is a stable allpass, |A^N(z)| <= 1 on and outside the
    unit circle, so for |beta| < 1 there is no root there (small gain): stable for every pole count and every
    cutoff. At beta = 1 there is a root at z = 1 (A(1) = 1). The stability limit is therefore beta < 1 for N = 4,
    6, 8 and 12 alike. Sign: positive beta puts the resonances where A^N = 1, between the notches. Negative beta
    would put them on the notches, where the phaser numerator cancels them (narrower notches, no peaks).
    Mapping:  beta = 1 - 10^(-res)   (res 0: 0, res 0.5: 0.684, res 1: 0.9, 10 percent below the limit).

    Level. Without a correction every peak has the gain 1 / (1 - beta) and the end bands lift most of the spectrum
    (+18 to +19 dB at res 1): a loudness jump of the whole sound when res or the model changes. Both outputs are
    therefore multiplied by n = sqrt (1 - beta^2). For the allpass mode this keeps the power of white noise constant
    when the phase of the chain is spread evenly (the mean of 1 / |1 - beta e^(j phi)|^2 is 1 / (1 - beta^2)), and
    it makes peaks and dips mirror images in dB:
        peak  sqrt ((1 + beta) / (1 - beta)),   allpass dip  sqrt ((1 - beta) / (1 + beta)),
    +12.79 and -12.79 dB at res 1 for every pole count. Over the whole band of the core the allpass power is exactly
    constant only at fc = fs / 4 (a = 0); in the audio band 20 Hz to 20 kHz the measured level at res 0.5 and 1
    stays within 1.5 dB of res 0 at cutoff 10 kHz, rises by up to +11.5 dB at cutoff 50 to 100 Hz (the Nyquist end
    band covers the audio band) and falls by up to 5 dB at 1 to 3 kHz (the band sits mostly between the peaks).
    The phaser uses the same factor: with evenly spread phase its noise power is (1 + beta) / 2, so it rises by
    1 + beta relative to res 0 (at most +2.79 dB at res 1). res 0 is untouched (n = 1, bit identical). n follows
    every change of res (computed together with beta only when res changes, a pow and a sqrt), so a smoothed res
    gives a smooth gain without zipper.
    Peak height over res with this mapping: 0, 4.08, 7.26, 10.11, 12.79 dB at res 0, 0.25, 0.5, 0.75, 1, at most
    0.94 dB from a straight line (slope 20 dB per unit of res at 0, 10.5 at 1). The mapping is kept: a mapping with
    exactly linear dB (beta = tanh (res ln (19) / 2)) would change the feel of the lower half by less than 1 dB.
    The trapezoidal rule with held states is not energy preserving under fast cutoff modulation, so the static
    peak gain (4.36 at res 1) is no bound for a modulated chain. tests/phase_test.cpp measures, at res 1 with noise
    of peak 1 (uniform): cutoff jumping at random between 20 Hz and 20 kHz, at most 39.9; cutoff alternating every
    sample between 20 Hz and 20 kHz (the adversarial case), at most 48.9 over 30 s, about 11 times the static
    peak, the same in the first 10 s and in the last 10 s (bounded, no growth). With Gaussian noise of unit
    variance the peaks are about twice as high (scratch run: 80 to 100 over 30 s); the review measured up to
    117 (about 27 times the static peak) in its own probe. The output scales with the input (the core is linear):
    such a peak means the chain can amplify a pathological modulation by that much, not that it grows.

    Cutoff modulation: the states z are held when g changes. This is the trapezoidal rule of the time varying
    differential equation itself (z = v + (T/2) dv/dt with the old wc, the new wc enters the next step). In a
    comparison during development it followed a Runge-Kutta solution of the circuit equation (prewarped wc) more
    closely than re-deriving z for the new g or keeping z / sqrt(g) (the energy normalised lattice of review 6.7):
    4 stages, res 0, sweep from 20 Hz to 20 kHz in 50 ms at 192 kHz, largest error 2.6e-5, 5.7e-4 and 6.0e-2.

    Pole count and mode. select (mode, slope) chooses 4, 6, 8 or 12 stages and the output. There are two chains with
    storage for 12 stages each. Without a fade one chain runs, and only its N stages: the other chain costs nothing.
    - A change of mode with the same pole count fades the two outputs of the one running chain: exactly the
      crossfade of two warm cores.
    - A change of the pole count starts the other chain from silence. Warm start: for preRollSeconds the new chain
      runs on the input unheard while the output stays entirely on the old chain, then the two outputs are faded
      over fadeSeconds with a smoothstep ramp w, y = (1 - w) yOld + w yNew (review 6.8, first variant). The new
      chain gets its input through a smoothstep ramp of inputRampSeconds of its own: a cold resonant loop hit by a
      step rings in every band, above all in the end band at the Nyquist frequency. When the fade is done the old
      chain is cleared. A change of the pole count therefore takes preRollSeconds + fadeSeconds = 360 ms.
    Measured with tests/phase_test.cpp, section 8 (the equal power gain scales both chains alike, so these ratios
    are the same with and without it; 936 fades of the pole count over the fade and 200 ms after it,
    cutoff 50, 300, 2000 Hz, res 0, 0.5, 1, saw, noise and two sines), against the ideal crossfade of two warm chains,
    worst case over all of them. "Duck" is the level against the ideal crossfade (RMS over one period, 1 ms hop,
    sine 55 Hz and saw 110 Hz, cutoff 20, 50, 300 Hz, res 0.5 and 1, all 12 ordered pairs, both modes):
                                             step     second difference   duck res 0.5 / res 1
      warm start 300 ms, input ramp 50 ms    x1.29    x1.21               -0.45 / -4.20 dB, at most 5 ms below -3 dB
                                                                          (this core)
      warm start 200 ms                                                   -2.01 / -7.96 dB  (scratch run)
      warm start 150 ms                                                   -1.39 / -6.65 dB  (scratch run)
      warm start 100 ms                                                   -1.39 / -6.65 dB  (scratch run)
      no warm start, input ramp 50 ms        x1.48    x1.38               -14.05 / -15.82 dB, up to 47 ms below -3 dB
                                                                          (step and second difference from the test run
                                                                          before this change, duck from a scratch run)
    The duck is not monotonic in the warm start time: at res 1 and a low cutoff the new chain still rings out its
    start (seconds at 20 Hz), and the phase of that transient at the moment of the crossfade decides. The rows
    below are from development runs without warm start (step, second difference, dip beyond the ideal crossfade's
    lowest 5 ms window), not re-measured:
      two chains, input ramp 40 ms           x1.50    x1.51               -12.5 dB
      two chains, no input ramp              x2.27    x5.12               -13.3 dB
      one chain of max (N_old, N_new) stages with a crossfaded feedback tap (review 6.8, second variant)
                                             x1.71    x2.06               -20.2 dB
    Steps relative to the steady steps, second differences relative to the larger of the ideal crossfade's and the
    steady ones. Without warm start the ducks are level dips of pure tones at a resonance: a chain started from
    silence needs its ring time to build the resonance up. The ideal crossfade itself dips by up to 25.6 dB where
    the two chains are out of phase. With the crossfaded tap the loop gain of the two taps cancels half way and the
    resonance disappears for a moment. Also tried in prototypes and rejected: copying the states of the shared
    stages into the new chain (second difference up to 19 times the ideal one: the states do not fit the new
    feedback), and adding or removing stages by gliding their cutoff from or to the Nyquist frequency or zero (a
    stage at either end holds a state that rings or stays as an offset: steps of thousands of times the steady ones).
    fading() is true from the request until the crossfade has ended and the old chain is cleared. A further select
    during a change follows fmodel::Slot; the first two rules below are additions for the warm start, the last
    two are the rules of fmodel::Slot:
    - back to the source during the warm start aborts at once: the output never left the old chain, the new chain
      is cleared;
    - a request for the new pole count in the other mode during the warm start just takes that mode (the new chain
      is not heard yet);
    - back to the source during the crossfade reverses the ramp (the gain keeps its value, its slope turns with a
      corner, as in fmodel::Slot);
    - the running target again forgets a waiting request; any other request waits until the change is done (only
      the latest is kept).
    The first select after prepare or reset applies without a fade, provided no process call came in between:
    process clears that state. Audio processed before any select runs the default cell (allpass, 4 stages, or the
    cell a reset jumped to), and a later select is then an ordinary change with a fade.

    res: a non finite or negative res counts as 0, above 1 as 1 (process, magnitude, response, ringSeconds), so no
    input, g or res gives a non finite output.

    Silence: a linear chain with feedback decays geometrically and its states would enter the denormal range. When
    the node and the output of a chain are below 1e-25 and every state is too, the states are set to zero (the
    output changes by less than 1e-25, normal signals never get there). A chain whose states are all exactly zero
    and whose input is exactly 0 skips its arithmetic, which gives the same exact 0 for less time. A non finite
    result clears that chain and it gives 0 for that sample.
*/
namespace fmodel
{
class PhaseChain
{
public:
    enum Mode { allpassMode = 0, phaserMode = 1 };
    static constexpr int maxPoles = 12;
    static constexpr double fadeSeconds = 0.060;
    /** Input ramp of a chain that starts from silence during a change of the pole count. */
    static constexpr double inputRampSeconds = 0.050;
    /** Warm start of a new chain on a change of the pole count: it runs on the input this long before the
        crossfade begins, while the output stays on the old chain. */
    static constexpr double preRollSeconds = 0.300;
    /** Feedback at res 1. The stability limit is 1 for every pole count. */
    static constexpr double maxFeedback = 0.9;
    /** States below this are cleared in silence (see the header comment). */
    static constexpr double silenceFloor = 1.0e-25;

    /** The rate the core runs at (oversampled). Clears both chains. */
    void prepare (double sampleRate) noexcept
    {
        const double fs = sampleRate > 1.0 ? sampleRate : 1.0;
        fadeLength = (int) std::lround (fadeSeconds * fs);
        if (fadeLength < 1) fadeLength = 1;
        fadeInv = 1.0 / fadeLength;
        rampLength = (int) std::lround (inputRampSeconds * fs);
        if (rampLength < 1) rampLength = 1;
        rampInv = 1.0 / rampLength;
        preLength = (int) std::lround (preRollSeconds * fs);
        if (preLength < 0) preLength = 0;
        reset();
    }

    /** Clears both chains. A running fade jumps to its target (a waiting request included). */
    void reset() noexcept
    {
        if (waiting)
            to = pending;
        for (auto& c : chains)
        {
            c.clear();
            c.age = rampLength;                            // a chain started with the signal needs no ramp
        }
        to.chain = 0;
        chains[0].n = poles (to.slope);
        from = to;
        fadingNow = waiting = false;
        pos = preLeft = 0;
        fresh = true;
    }

    /** mode 0 allpass, 1 phaser. slope 0 to 3 selects 4, 6, 8 or 12 stages. A change of mode fades over
        fadeSeconds, a change of the pole count takes a warm start of preRollSeconds and then fades. The first select
        after prepare or reset applies without a fade, unless process was called before it (see the header comment). */
    void select (int mode, int slope) noexcept
    {
        Target c;
        c.mode  = mode == phaserMode ? phaserMode : allpassMode;
        c.slope = slope < 0 ? 0 : (slope > 3 ? 3 : slope);
        if (fresh)
        {
            fresh = false;
            c.chain = to.chain;
            chains[c.chain].clear();
            chains[c.chain].age = rampLength;
            chains[c.chain].n = poles (c.slope);
            to = from = c;
            fadingNow = waiting = false;
            pos = preLeft = 0;
            return;
        }
        if (fadingNow)
        {
            if (same (c, to))
                waiting = false;
            else if (same (c, from) && preLeft > 0)
            {
                chains[to.chain].clear();                  // back to the source during the pre-roll: the
                to = from;                                 // output never left the old chain
                fadingNow = waiting = false;
                pos = preLeft = 0;
            }
            else if (preLeft > 0 && c.slope == to.slope)
            {
                to.mode = c.mode;                          // the new chain is not heard yet: take the new mode
                waiting = false;
            }
            else if (same (c, from))
            {
                const Target swap = from;                  // back to the source: reverse the ramp
                from = to;
                to = swap;
                pos = fadeLength - pos;
                waiting = false;
            }
            else
            {
                pending = c;
                waiting = true;
            }
            return;
        }
        if (! same (c, to))
            begin (c);
    }

    /** One sample. g = tan(pi fc / fs), res 0 to 1 (smoothed by the caller), sat is ignored (linear core). */
    double process (double in, double g, double res, double sat) noexcept
    {
        (void) sat;
        fresh = false;
        res = res > 0.0 ? (res < 1.0 ? res : 1.0) : 0.0;  // NaN and negative count as 0, above 1 as 1
        if (res != lastRes)
        {
            lastRes = res;
            beta = feedback (res);
            norm = std::sqrt (1.0 - beta * beta);
        }
        const double gg = g > 0.0 ? g : 0.0;
        const double inv = 1.0 / (1.0 + gg);
        const Coeffs k { (gg - 1.0) * inv, 2.0 * inv, 2.0 * gg * inv };

        if (! fadingNow)
            return norm * output (to.mode, chains[to.chain], in, k);

        if (preLeft > 0)
        {
            --preLeft;                                     // warm start: the new chain runs unheard
            const double a = output (from.mode, chains[from.chain], in, k);
            output (to.mode, chains[to.chain], in, k);
            return norm * a;
        }

        const bool done = ++pos >= fadeLength;
        const double t = pos * fadeInv;
        const double w = done ? 1.0 : t * t * (3.0 - 2.0 * t);

        double y;
        if (from.chain == to.chain)
        {
            Chain& c = chains[to.chain];
            if (c.run (ramped (c, in), k, beta))
            {
                const double ya = modeOut (from.mode, c), yb = modeOut (to.mode, c);
                y = done ? yb : ya + w * (yb - ya);
            }
            else
                y = 0.0;
        }
        else
        {
            const double a = output (from.mode, chains[from.chain], in, k);
            const double b = output (to.mode, chains[to.chain], in, k);
            y = done ? b : a + w * (b - a);
        }
        if (done)
            finish();
        return norm * y;
    }

    /** True from a request until its change (warm start and crossfade) is done and the old chain is cleared. */
    bool fading() const noexcept          { return fadingNow; }
    /** Chains computed per sample: 1, or 2 during a change of the pole count (warm start and crossfade). */
    int runningChains() const noexcept    { return fadingNow && from.chain != to.chain ? 2 : 1; }
    /** Stages computed per sample now (the idle chain counts nothing). */
    int stagesRunning() const noexcept
    {
        return runningChains() == 2 ? chains[0].n + chains[1].n : chains[to.chain].n;
    }
    /** The target (the latest request). */
    int mode() const noexcept             { return waiting ? pending.mode : to.mode; }
    int slope() const noexcept            { return waiting ? pending.slope : to.slope; }

    static int poles (int slope) noexcept
    {
        switch (slope)
        {
            case 0:  return 4;
            case 1:  return 6;
            case 2:  return 8;
            default: return 12;
        }
    }

    /** Feedback beta for res 0 to 1: 1 - 10^(-res), from 0 to maxFeedback. With the output gain every peak has
        10 log10 ((1 + beta) / (1 - beta)) dB, +12.79 dB at res 1. */
    static double feedback (double res) noexcept
    {
        const double r = res > 0.0 ? (res < 1.0 ? res : 1.0) : 0.0;   // NaN and negative count as 0
        return r <= 0.0 ? 0.0 : 1.0 - std::pow (10.0, -r);
    }

    /** Equal power output gain sqrt (1 - beta^2): 1 at res 0, 0.436 (-7.21 dB) at res 1. */
    static double outputGain (double res) noexcept
    {
        const double b = feedback (res);
        return std::sqrt (1.0 - b * b);
    }

    /** Small signal gain (linear) with the warping of the trapezoidal rule and the output gain. Bounded by
        sqrt ((1 + beta) / (1 - beta)) <= sqrt (19) (+12.8 dB) everywhere. */
    static double magnitude (int mode, int slope, double hz, double cutoffHz, double res, double sampleRate) noexcept
    {
        return std::abs (response (mode, slope, hz, cutoffHz, res, sampleRate));
    }

    /** Complex response, the same formula (for phase and group delay). */
    static std::complex<double> response (int mode, int slope, double hz, double cutoffHz, double res, double sampleRate) noexcept
    {
        const double fny = 0.4999999 * sampleRate;
        const double f = hz < 0.0 ? 0.0 : (hz > fny ? fny : hz);
        const double W = std::tan (3.14159265358979323846 * f / sampleRate) / coefficient (cutoffHz, sampleRate);
        const std::complex<double> A = std::complex<double> (1.0, -W) / std::complex<double> (1.0, W);
        const std::complex<double> AN = std::pow (A, poles (slope));
        const double b = feedback (res);
        const std::complex<double> den = 1.0 - b * AN;
        const double n = std::sqrt (1.0 - b * b);
        return mode == phaserMode ? 0.5 * n * (1.0 + AN) / den : n * AN / den;
    }

    /** Tail length: a conservative bound on the time from an impulse until the energy still to come is 60 dB
        below the total energy of the impulse response (backward integrated energy, as for a reverberation time).
        Not an asymptotic rate. Two terms, the larger counts:
        - the cascade: at res 0 all N poles sit at z = -a, an N-fold pole whose envelope n^(N-1) |a|^n first rises
          and then falls. The time until that envelope is 60 dB below its peak, times 1.25 (the energy of the
          N-fold pole decays a little more slowly than this envelope: without the factor 12 stages at 3 kHz came
          out 12 percent short).
        - the slowest pole under feedback: the poles solve A(z)^N = 1 / beta, A = c_m = beta^(-1/N) e^(j 2 pi m / N),
          and A(z) = c gives z = (1 - c a) / (c - a). Its time to decay by 60 dB.
        The second term starts at the single pole |a| for res 0 and grows continuously with res, so the bound has
        no jump over res. Measured in tests/phase_test.cpp (cutoff 20 Hz, 300 Hz, 3 kHz, 4 and 12 stages, res 0 to 1):
        never shorter than the measured time, at most about 7 times longer (low cutoff at res 1, where the slow
        end band pole holds little energy). Both modes have the same poles. Never infinite (beta < 1). */
    static double ringSeconds (int mode, int slope, double cutoffHz, double res, double sampleRate) noexcept
    {
        (void) mode;
        const int n = poles (slope);
        const double g = coefficient (cutoffHz, sampleRate);
        const double a = (g - 1.0) / (g + 1.0);
        const double b = feedback (res);
        const double ra = std::fabs (a);
        double r = ra;
        if (b > 0.0)
        {
            const double rho = std::pow (b, -1.0 / n);
            r = 0.0;
            for (int m = 0; m < n; ++m)
            {
                const std::complex<double> c = std::polar (rho, 2.0 * 3.14159265358979323846 * m / n);
                const double zr = std::abs ((1.0 - c * a) / (c - a));
                r = zr > r ? zr : r;
            }
        }
        if (! (r < 1.0) || ! (ra < 1.0))
            return std::numeric_limits<double>::infinity();
        const double sixty = std::log (1000.0);
        double samples = r > 0.0 ? -sixty / std::log (r) : 0.0;
        if (ra > 0.0)
        {
            // envelope (N - 1) ln n + n ln ra, peak at ns = (N - 1) / (-ln ra); solve for 60 dB below it, n > ns
            const double lr = std::log (ra), m1 = n - 1.0, ns = m1 / -lr;
            double x = ns + sixty / -lr;
            for (int it = 0; it < 40; ++it)
            {
                const double f = m1 * std::log (x / ns) + (x - ns) * lr + sixty;
                const double d = m1 / x + lr;
                const double next = x - f / d;
                x = next > ns ? next : 0.5 * (x + ns);
            }
            samples = std::fmax (samples, 1.25 * x);
        }
        return samples / sampleRate;
    }

    /** g = tan(pi fc / fs), the same rule as LadderFilter::coefficient. */
    static double coefficient (double cutoffHz, double sampleRate) noexcept
    {
        return std::tan (3.14159265358979323846 * cutoffHz / sampleRate);
    }

private:
    struct Coeffs { double a, c1, c2; };

    struct Chain
    {
        double z[maxPoles] = {};
        double w = 0.0, y = 0.0;   // node and output of the last sample
        int n = 4;
        int age = 1 << 30;         // samples since the chain started from silence (input ramp)
        bool quiet = true;         // every state is exactly 0: silence in gives silence out without arithmetic

        void clear() noexcept
        {
            for (auto& s : z) s = 0.0;
            w = y = 0.0;
            quiet = true;
        }

        /** One sample. False (and cleared) on a non finite result. */
        bool run (double x, const Coeffs& k, double fb) noexcept
        {
            if (quiet && x == 0.0)
            {
                w = y = 0.0;
                return true;
            }
            quiet = false;
            double A = 1.0, B = 0.0;
            for (int i = 0; i < n; ++i)
            {
                B = k.a * B + k.c1 * z[i];
                A *= k.a;
            }
            const double node = (x + fb * B) / (1.0 - fb * A);
            double s = node;
            for (int i = 0; i < n; ++i)
            {
                const double out = k.a * s + k.c1 * z[i];
                z[i] = k.c2 * s - k.a * z[i];
                s = out;
            }
            w = node;
            y = s;
            if (! std::isfinite (node + s))
            {
                clear();
                return false;
            }
            if (std::fabs (node) + std::fabs (s) < silenceFloor)
            {
                double m = 0.0;
                for (int i = 0; i < n; ++i)
                    m = std::fmax (m, std::fabs (z[i]));
                if (m < silenceFloor)
                {
                    for (int i = 0; i < n; ++i)
                        z[i] = 0.0;
                    quiet = true;
                }
            }
            return true;
        }
    };

    struct Target { int mode = allpassMode, slope = 0, chain = 0; };

    static bool same (const Target& a, const Target& b) noexcept { return a.mode == b.mode && a.slope == b.slope; }

    static double modeOut (int mode, const Chain& c) noexcept
    {
        return mode == phaserMode ? 0.5 * (c.w + c.y) : c.y;
    }

    /** The input of a chain, ramped while the chain is young (started from silence by a change of pole count). */
    double ramped (Chain& c, double in) noexcept
    {
        if (c.age >= rampLength)
            return in;
        const double r = ++c.age * rampInv;
        return in * (r >= 1.0 ? 1.0 : r * r * (3.0 - 2.0 * r));
    }

    /** One sample of a chain with its output in the given mode. */
    double output (int mode, Chain& c, double in, const Coeffs& k) noexcept
    {
        return c.run (ramped (c, in), k, beta) ? modeOut (mode, c) : 0.0;
    }

    void begin (const Target& c) noexcept
    {
        from = to;
        to = c;
        preLeft = 0;
        if (c.slope == from.slope)
            to.chain = from.chain;
        else
        {
            to.chain = 1 - from.chain;
            Chain& young = chains[to.chain];
            young.clear();
            young.n = poles (c.slope);
            young.age = 0;
            preLeft = preLength;
        }
        pos = 0;
        fadingNow = true;
        waiting = false;
    }

    void finish() noexcept
    {
        if (from.chain != to.chain)
            chains[from.chain].clear();
        from = to;
        fadingNow = false;
        pos = 0;
        if (waiting)
        {
            waiting = false;
            if (! same (pending, to))
                begin (pending);
        }
    }

    Chain chains[2];
    Target from, to, pending;
    double beta = 0.0, lastRes = 0.0, norm = 1.0;   // norm = outputGain (lastRes)
    // Until prepare: the lengths at 192 kHz, so an unprepared core behaves like one prepared at 192 kHz
    double fadeInv = 1.0 / 11520.0, rampInv = 1.0 / 9600.0;
    int pos = 0, fadeLength = 11520, rampLength = 9600;  // 60 ms and 50 ms at 192 kHz
    int preLeft = 0, preLength = 57600;                  // 300 ms at 192 kHz
    bool fadingNow = false, waiting = false, fresh = true;
};
}
