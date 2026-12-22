// Test of the phase chain, the core of the rows Allpass and Phaser (Source/PhaseChain.h).
//   clang++ -std=c++20 -O2 -Wall -Wextra -I Source tests/phase_test.cpp -o build/filter/phase_test && ./build/filter/phase_test
//
// The core is linear, so every claim is checked against a closed formula:
//   A  the small signal response with the warping of the trapezoidal rule (PhaseChain::response), compared with the
//      spectrum of the core's own impulse response,
//   B  closed formulas for notches, peaks, peak height, noise gain, group delay at DC and pole radius,
//   C  for time varying cutoff, the circuit equation itself (N stages dv/dt = wc (u - v), y = 2 v - u, feedback node
//      solved algebraically) with Runge-Kutta 4 and prewarped wc, checked against itself with twice the steps.
// The filter runs at 4 times the host rate: 176.4, 192, 384 and 768 kHz are measured.
#include "../Source/PhaseChain.h"
#include "../Source/StateVariable.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

using namespace fmodel;

static const double PI = 3.14159265358979323846;
static const double rates[4] = { 176400.0, 192000.0, 384000.0, 768000.0 };
static int fails = 0, checks = 0;
/** Largest output allowed in the adversarial cutoff test per slope (set from the measurement with a margin). */
static const double adversarialBound[4] = { 60.0, 60.0, 56.0, 58.0 };   // measured 48.9, 48.5, 45.0, 47.0
static char line[640];

static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what);
    ++checks;
    if (! ok) ++fails;
}

static double dB (double x)                    { return 20.0 * std::log10 (std::fabs (x) + 1e-300); }
static double cents (double f, double ref)     { return 1200.0 * std::log2 (f / ref); }
/** Height of every peak with the equal power output, from the formula: 10 log10 ((1 + beta) / (1 - beta)). */
static double peakDb (double res)              { const double b = PhaseChain::feedback (res); return 10.0 * std::log10 ((1.0 + b) / (1.0 - b)); }
static const char* modeName (int m)            { return m == PhaseChain::phaserMode ? "phaser" : "allpass"; }

/** Deterministic noise from -1 to 1 (xorshift), the same on every platform. */
struct Noise
{
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    double next() noexcept
    {
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        return (double) (state >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;
    }
};

/** A core prepared for fs and set to mode and slope without a fade. */
static PhaseChain makeCore (double fs, int mode, int slope)
{
    PhaseChain c;
    c.prepare (fs);
    c.select (mode, slope);
    return c;
}

/** The chain without feedback and without output gain, written out independently with the same arithmetic as
    the core: what the core computed at res 0 before the equal power factor existed. */
struct PlainChain
{
    int n; double z[PhaseChain::maxPoles] = {};
    double process (int mode, double x, double g)
    {
        const double gg = g > 0.0 ? g : 0.0, inv = 1.0 / (1.0 + gg);
        const double a = (gg - 1.0) * inv, c1 = 2.0 * inv, c2 = 2.0 * gg * inv;
        double A = 1.0, B = 0.0;
        for (int i = 0; i < n; ++i) { B = a * B + c1 * z[i]; A *= a; }
        const double w = (x + 0.0 * B) / (1.0 - 0.0 * A);
        double sg = w;
        for (int i = 0; i < n; ++i) { const double o = a * sg + c1 * z[i]; z[i] = c2 * sg - a * z[i]; sg = o; }
        return mode == PhaseChain::phaserMode ? 0.5 * (w + sg) : sg;
    }
};

/** Impulse response until the last 4096 samples are below 1e-19 of the peak (at most maxLen samples). */
static std::vector<double> impulse (double fs, int mode, int slope, double fc, double res, size_t maxLen = 12000000)
{
    PhaseChain c = makeCore (fs, mode, slope);
    const double g = PhaseChain::coefficient (fc, fs);
    std::vector<double> h;
    double peak = 0.0, recent = 0.0;
    for (size_t n = 0; n < maxLen; ++n)
    {
        const double y = c.process (n == 0 ? 1.0 : 0.0, g, res, 0.0);
        h.push_back (y);
        peak = std::fmax (peak, std::fabs (y));
        recent = std::fmax (recent, std::fabs (y));
        if ((n + 1) % 4096 == 0)
        {
            if (n > 8192 && recent < 1e-19 * peak)
                break;
            recent = 0.0;
        }
    }
    return h;
}

/** Spectrum of h at frequency f (DFT at one point, phasor renormalised every 4096 samples). */
static std::complex<double> dft (const std::vector<double>& h, double f, double fs)
{
    const double w = 2.0 * PI * f / fs;
    const std::complex<double> rot = std::polar (1.0, -w);
    std::complex<double> ph (1.0, 0.0), sum (0.0, 0.0);
    for (size_t n = 0; n < h.size(); ++n)
    {
        if (n % 4096 == 0) ph = std::polar (1.0, -w * (double) n);
        sum += h[n] * ph;
        ph *= rot;
    }
    return sum;
}

static double notchHz (int slope, int m, double fc, double fs)
{
    const int n = PhaseChain::poles (slope);
    return fs / PI * std::atan (PhaseChain::coefficient (fc, fs) * std::tan ((2 * m + 1) * PI / (2.0 * n)));
}

static double peakHz (int slope, int m, double fc, double fs)
{
    const int n = PhaseChain::poles (slope);
    return fs / PI * std::atan (PhaseChain::coefficient (fc, fs) * std::tan (m * PI / n));
}

/** Golden section search for an extremum of |H| of an impulse response between lo and hi (log axis). */
static double extremum (const std::vector<double>& h, double fs, double lo, double hi, bool findMax)
{
    const double r = 0.6180339887498949;
    double a = std::log (lo), b = std::log (hi);
    double c = b - r * (b - a), d = a + r * (b - a);
    auto val = [&] (double x) { const double m = std::abs (dft (h, std::exp (x), fs)); return findMax ? -m : m; };
    double fc = val (c), fd = val (d);
    for (int it = 0; it < 32; ++it)
    {
        if (fc < fd) { b = d; d = c; fd = fc; c = b - r * (b - a); fc = val (c); }
        else         { a = c; c = d; fc = fd; d = a + r * (b - a); fd = val (d); }
    }
    return std::exp (0.5 * (a + b));
}

//==============================================================================================================
// Reference C: the circuit equation with Runge-Kutta 4.
struct Ode
{
    int n; double beta; double v[PhaseChain::maxPoles] = {};

    /** Node w for states vv and input x: y_N = c w + S with c = (-1)^N, w = x + beta y_N. */
    double node (const double* vv, double x) const
    {
        double c = 1.0, S = 0.0;
        for (int i = 0; i < n; ++i) { S = 2.0 * vv[i] - S; c = -c; }
        return (x + beta * S) / (1.0 - beta * c);
    }
    void deriv (const double* vv, double x, double wc, double* d) const
    {
        double s = node (vv, x);
        for (int i = 0; i < n; ++i) { d[i] = wc * (s - vv[i]); s = 2.0 * vv[i] - s; }
    }
    double chainOut (double x) const { double s = node (v, x); for (int i = 0; i < n; ++i) s = 2.0 * v[i] - s; return s; }
    double out (int mode, double x) const
    {
        const double w = node (v, x), y = chainOut (x), n = std::sqrt (1.0 - beta * beta);
        return n * (mode == PhaseChain::phaserMode ? 0.5 * (w + y) : y);
    }
    void step (double x0, double x1, double wc0, double wc1, double h)
    {
        double k1[12], k2[12], k3[12], k4[12], t[12];
        const double xm = 0.5 * (x0 + x1), wm = 0.5 * (wc0 + wc1);
        deriv (v, x0, wc0, k1);
        for (int i = 0; i < n; ++i) t[i] = v[i] + 0.5 * h * k1[i];
        deriv (t, xm, wm, k2);
        for (int i = 0; i < n; ++i) t[i] = v[i] + 0.5 * h * k2[i];
        deriv (t, xm, wm, k3);
        for (int i = 0; i < n; ++i) t[i] = v[i] + h * k3[i];
        deriv (t, x1, wc1, k4);
        for (int i = 0; i < n; ++i) v[i] += h / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
    }
    /** Largest |pole| / wc of the loop: A(p) = beta^(-1/N) e^(j 2 pi m / N), p = (1 - c) / (1 + c). */
    double stiffness() const
    {
        if (beta <= 0.0) return 1.0;
        const double rho = std::pow (beta, -1.0 / n);
        double m = 1.0;
        for (int k = 0; k < n; ++k)
        {
            const std::complex<double> c = std::polar (rho, 2.0 * PI * k / n);
            m = std::fmax (m, std::abs ((1.0 - c) / (1.0 + c)));
        }
        return m;
    }
};

struct SweepResult { double err, refPeak, refCheck, stepSweep, stepFixed; };

/** Cutoff sweep through the core and through the reference. Input 0.3 sin (200 Hz) + 0.2 sin (530 Hz), low enough
    that the warping of the input frequencies is negligible. kind 0: 500 to 1000 Hz in 2 s, 1: 20 Hz to 20 kHz in
    50 ms, 2: 20 kHz to 20 Hz in 50 ms. Warm-up 0.5 s at the start cutoff, 50 ms hold at the end. */
static SweepResult sweep (int kind, int mode, int slope, double res, double fs, double stepScale = 1.0)
{
    const double dur = kind == 0 ? 2.0 : 0.05, pre = 0.5, post = 0.05;
    auto fcAt = [&] (double t) -> double
    {
        const double u = t < 0.0 ? 0.0 : (t > dur ? 1.0 : t / dur);
        if (kind == 0) return 500.0 * std::pow (2.0, u);
        if (kind == 1) return 20.0 * std::pow (1000.0, u);
        return 20000.0 * std::pow (0.001, u);
    };
    auto xAt = [&] (double t) { return 0.3 * std::sin (2.0 * PI * 200.0 * t) + 0.2 * std::sin (2.0 * PI * 530.0 * t); };
    auto wcAt = [&] (double t) { return 2.0 * fs * std::tan (PI * fcAt (t) / fs); };

    auto run = [&] (double scale, std::vector<double>* ref, std::vector<double>* core)
    {
        PhaseChain c = makeCore (fs, mode, slope);
        Ode o { PhaseChain::poles (slope), PhaseChain::feedback (res) };
        const double stiff = o.stiffness();
        const int total = (int) ((pre + dur + post) * fs);
        for (int i = 0; i < total; ++i)
        {
            const double t = i / fs - pre;
            if (core) core->push_back (c.process (xAt (t), PhaseChain::coefficient (fcAt (t), fs), res, 0.0));
            if (i > 0)
            {
                const double t0 = t - 1.0 / fs;
                const double lam = std::fmax (wcAt (t0), wcAt (t)) * stiff / fs;
                const int sub = (int) std::ceil (std::fmax (4.0, lam / 0.5) * scale);
                const double h = 1.0 / (fs * sub);
                for (int k = 0; k < sub; ++k)
                {
                    const double a = t0 + k * h, b = a + h;
                    o.step (xAt (a), xAt (b), wcAt (a), wcAt (b), h);
                }
            }
            ref->push_back (o.out (mode, xAt (t)));
        }
    };
    std::vector<double> ref, ref2, core;
    run (stepScale, &ref, &core);
    run (2.0 * stepScale, &ref2, nullptr);

    SweepResult r { 0.0, 0.0, 0.0, 0.0, 0.0 };
    const int start = (int) (pre * fs);
    for (size_t i = (size_t) start; i < core.size(); ++i)
    {
        r.err = std::fmax (r.err, std::fabs (core[i] - ref[i]));
        r.refCheck = std::fmax (r.refCheck, std::fabs (ref[i] - ref2[i]));
        r.refPeak = std::fmax (r.refPeak, std::fabs (ref[i]));
        if (i > (size_t) start) r.stepSweep = std::fmax (r.stepSweep, std::fabs (core[i] - core[i - 1]));
    }
    // the same signal through the fixed chain at the end cutoff, warm (1 s), steps over the next 0.2 s
    PhaseChain fixed = makeCore (fs, mode, slope);
    const double gEnd = PhaseChain::coefficient (fcAt (dur), fs);
    double prev = 0.0;
    for (int i = 0; i < (int) (1.2 * fs); ++i)
    {
        const double y = fixed.process (xAt (i / fs), gEnd, res, 0.0);
        if (i > (int) fs) r.stepFixed = std::fmax (r.stepFixed, std::fabs (y - prev));
        prev = y;
    }
    return r;
}

//==============================================================================================================
// Fades, measured as tests/slot_test.cpp does (checks 2a and 2b): two warm reference cores fixed on a and on b run
// on the same input from the start, ideal = (1 - w) yA + w yB with the same smoothstep. Measured over the fade and
// the 200 ms after it (a chain that is still building up shows there; the ideal is then the warm reference b).
//   stepRatio: largest |y[n] - y[n-1]| against the larger of the steady steps (before: rig, after: warm reference b)
//   d2Ratio:   largest second difference against the larger of the ideal crossfade's and the steady ones
//   devDb:     largest |y - ideal| against the steady peak
//   dipDb:     lowest 5 ms window against the lower of the level before and the level of the warm target during the
//              same time (lowest 5 ms windows): below 0 dB the fade is quieter than both ends
//   idealDipDb the same for the ideal crossfade (two differently phased chains can cancel in the ideal mix)
struct FadeResult { double stepRatio, d2Ratio, devDb, dipDb, idealDipDb; };

static double lowestWindow (const std::vector<double>& v, double fs)
{
    const int win = (int) (0.005 * fs), hop = (int) (0.001 * fs);
    double lowest = 1e300;
    for (size_t s = 0; s + (size_t) win <= v.size(); s += (size_t) hop)
    {
        double ss = 0.0;
        for (int i = 0; i < win; ++i) ss += v[s + (size_t) i] * v[s + (size_t) i];
        lowest = std::fmin (lowest, std::sqrt (ss / win));
    }
    return lowest;
}

struct Source
{
    int kind; double fs; double ph = 0.0; Noise n;
    double operator()()
    {
        if (kind == 1) return 0.3 * n.next();
        const double hz = kind == 0 ? 110.0 : (kind == 2 ? 55.0 : 220.0);
        double y;
        if (kind == 0) { y = 0.5 * (2.0 * ph - 1.0); ph += hz / fs; if (ph >= 1.0) ph -= 1.0; }
        else           { y = 0.5 * std::sin (2.0 * PI * ph); ph += hz / fs; if (ph >= 1.0) ph -= 1.0; }
        return y;
    }
};
static const char* sourceName (int k) { static const char* const n[4] = { "saw 110", "noise", "sine 55", "sine 220" }; return n[k]; }

static FadeResult measureFade (int ma, int sa, int mb, int sb, int sig, double fc, double res, double fs, bool print)
{
    PhaseChain rig = makeCore (fs, ma, sa), refA = makeCore (fs, ma, sa), refB = makeCore (fs, mb, sb);
    Source src { sig, fs, 0.0, Noise {} };
    const double g = PhaseChain::coefficient (fc, fs);
    const int settle = (int) (0.4 * fs), steady = (int) (0.1 * fs);
    const int length = (int) std::lround (PhaseChain::fadeSeconds * fs);
    std::vector<double> fade, ideal, pre, target;
    double prev = 0.0, prev2 = 0.0, iprev = 0.0, iprev2 = 0.0, step = 0.0, stepSteady = 0.0, peak = 0.0;
    double d2 = 0.0, d2Ideal = 0.0, d2Steady = 0.0, dev = 0.0;
    for (int i = 0; i < settle; ++i)
    {
        const double x = src();
        const double y = rig.process (x, g, res, 0.0);
        refA.process (x, g, res, 0.0);
        refB.process (x, g, res, 0.0);
        if (i >= settle - steady)
        {
            stepSteady = std::fmax (stepSteady, std::fabs (y - prev));
            d2Steady = std::fmax (d2Steady, std::fabs (y - 2.0 * prev + prev2));
            peak = std::fmax (peak, std::fabs (y));
            pre.push_back (y);
        }
        prev2 = prev; prev = y; iprev2 = iprev; iprev = y;
    }
    rig.select (mb, sb);
    // a change of the pole count starts with the warm start: the output stays on the old chain
    const int preRoll = sa == sb ? 0 : (int) std::lround (PhaseChain::preRollSeconds * fs);
    for (int i = 0; i < preRoll; ++i)
    {
        const double x = src();
        const double y = rig.process (x, g, res, 0.0), ya = refA.process (x, g, res, 0.0);
        refB.process (x, g, res, 0.0);
        step = std::fmax (step, std::fabs (y - prev));
        d2 = std::fmax (d2, std::fabs (y - 2.0 * prev + prev2));
        d2Ideal = std::fmax (d2Ideal, std::fabs (ya - 2.0 * iprev + iprev2));
        dev = std::fmax (dev, std::fabs (y - ya));
        fade.push_back (y); ideal.push_back (ya); target.push_back (ya);
        prev2 = prev; prev = y; iprev2 = iprev; iprev = ya;
    }
    for (int i = 1; i <= length; ++i)
    {
        const double x = src();
        const double y = rig.process (x, g, res, 0.0), ya = refA.process (x, g, res, 0.0), yb = refB.process (x, g, res, 0.0);
        const double t = (double) i / length, w = i >= length ? 1.0 : t * t * (3.0 - 2.0 * t);
        const double id = i >= length ? yb : ya + w * (yb - ya);
        step = std::fmax (step, std::fabs (y - prev));
        d2 = std::fmax (d2, std::fabs (y - 2.0 * prev + prev2));
        d2Ideal = std::fmax (d2Ideal, std::fabs (id - 2.0 * iprev + iprev2));
        dev = std::fmax (dev, std::fabs (y - id));
        fade.push_back (y); ideal.push_back (id); target.push_back (yb);
        prev2 = prev; prev = y; iprev2 = iprev; iprev = id;
    }
    // 200 ms after the ramp: a chain that is still building up shows here; the ideal is the warm reference b
    for (int i = 0; i < (int) (0.2 * fs); ++i)
    {
        const double x = src();
        const double y = rig.process (x, g, res, 0.0), id = refB.process (x, g, res, 0.0);
        step = std::fmax (step, std::fabs (y - prev));
        d2 = std::fmax (d2, std::fabs (y - 2.0 * prev + prev2));
        d2Ideal = std::fmax (d2Ideal, std::fabs (id - 2.0 * iprev + iprev2));
        dev = std::fmax (dev, std::fabs (y - id));
        fade.push_back (y); ideal.push_back (id); target.push_back (id);
        prev2 = prev; prev = y; iprev2 = iprev; iprev = id;
    }
    for (int i = 0; i < steady; ++i)
    {
        const double y = refB.process (src(), g, res, 0.0);
        stepSteady = std::fmax (stepSteady, std::fabs (y - iprev));
        d2Steady = std::fmax (d2Steady, std::fabs (y - 2.0 * iprev + iprev2));
        peak = std::fmax (peak, std::fabs (y));
        iprev2 = iprev; iprev = y;
    }
    const double ends = std::fmin (lowestWindow (pre, fs), lowestWindow (target, fs));
    const FadeResult r { step / stepSteady, d2 / std::fmax (d2Ideal, d2Steady), dB (dev / peak),
                         dB (lowestWindow (fade, fs) / ends), dB (lowestWindow (ideal, fs) / ends) };
    if (print)
        std::printf ("  %-7s %2dP -> %-7s %2dP  fc %5.0f res %.2f %-8s step x%.3f, second difference x%.3f, "
                     "deviation from the ideal %+.1f dB of the peak, dip %+.2f dB (ideal crossfade %+.2f dB)\n",
                     modeName (ma), PhaseChain::poles (sa), modeName (mb), PhaseChain::poles (sb), fc, res,
                     sourceName (sig), r.stepRatio, r.d2Ratio, r.devDb, r.dipDb, r.idealDipDb);
    return r;
}

/** The level against the ideal crossfade of two warm chains on a change of the pole count (same mode on both
    sides): RMS over one period of the input, 1 ms hop, from the request to 300 ms after the crossfade.
    worst: lowest ratio in dB, span: longest run of windows more than 3 dB below the ideal. */
struct Duck { double worst, span; };
static Duck measureDuck (int mode, int sa, int sb, int sig, double fc, double res, double fs)
{
    PhaseChain rig = makeCore (fs, mode, sa), a = makeCore (fs, mode, sa), b = makeCore (fs, mode, sb);
    const double g = PhaseChain::coefficient (fc, fs), hz = sig == 0 ? 55.0 : 110.0;
    double ph = 0.0;
    auto src = [&]
    {
        const double y = sig == 0 ? 0.5 * std::sin (2.0 * PI * ph) : 0.5 * (2.0 * ph - 1.0);
        ph += hz / fs; if (ph >= 1.0) ph -= 1.0;
        return y;
    };
    for (int i = 0; i < (int) (0.4 * fs); ++i) { const double x = src(); rig.process (x, g, res, 0.0); a.process (x, g, res, 0.0); b.process (x, g, res, 0.0); }
    rig.select (mode, sb);
    const int pre = (int) std::lround (PhaseChain::preRollSeconds * fs), len = (int) std::lround (PhaseChain::fadeSeconds * fs);
    const int total = pre + len + (int) (0.3 * fs);
    std::vector<double> y, id;
    for (int i = 1; i <= total; ++i)
    {
        const double x = src();
        const double yr = rig.process (x, g, res, 0.0), ya = a.process (x, g, res, 0.0), yb = b.process (x, g, res, 0.0);
        const int k = i - pre;
        double w = 0.0;
        if (k >= len) w = 1.0;
        else if (k > 0) { const double t = (double) k / len; w = t * t * (3.0 - 2.0 * t); }
        y.push_back (yr);
        id.push_back (k >= len ? yb : ya + w * (yb - ya));
    }
    const int win = (int) std::lround (fs / hz), hop = (int) (0.001 * fs);
    Duck d { 0.0, 0.0 };
    int run = 0, longest = 0;
    for (size_t s = 0; s + (size_t) win <= y.size(); s += (size_t) hop)
    {
        double e = 0.0, f = 0.0;
        for (int i = 0; i < win; ++i) { e += y[s + (size_t) i] * y[s + (size_t) i]; f += id[s + (size_t) i] * id[s + (size_t) i]; }
        const double ex = 10.0 * std::log10 ((e + 1e-300) / (f + 1e-300));
        d.worst = std::fmin (d.worst, ex);
        if (ex < -3.0) { ++run; longest = std::max (longest, run); } else run = 0;
    }
    d.span = longest * 0.001;
    return d;
}

/** Continuity of a scripted sequence of selects: largest step and second difference of the core against the
    larger of the steady ones of warm fixed cores for every cell that is heard (A and B), sine 55 Hz and saw 110 Hz. */
struct Continuity { double step, d2; };
static Continuity scripted (int ma, int sa, int mb, int sb, int sig, double fc, double res, double fs,
                            const std::vector<std::pair<int, std::pair<int, int>>>& script, int after)
{
    PhaseChain rig = makeCore (fs, ma, sa), a = makeCore (fs, ma, sa), b = makeCore (fs, mb, sb);
    const double g = PhaseChain::coefficient (fc, fs), hz = sig == 0 ? 55.0 : 110.0;
    double ph = 0.0;
    auto src = [&]
    {
        const double y = sig == 0 ? 0.5 * std::sin (2.0 * PI * ph) : 0.5 * (2.0 * ph - 1.0);
        ph += hz / fs; if (ph >= 1.0) ph -= 1.0;
        return y;
    };
    for (int i = 0; i < (int) (0.4 * fs); ++i) { const double x = src(); rig.process (x, g, res, 0.0); a.process (x, g, res, 0.0); b.process (x, g, res, 0.0); }
    double y1 = 0.0, y2 = 0.0, a1 = 0.0, a2 = 0.0, b1 = 0.0, b2 = 0.0;
    double step = 0.0, d2 = 0.0, sStep = 0.0, sD2 = 0.0;
    size_t next = 0;
    int i = 0, quietFor = 0;
    while (quietFor < after && i < (int) (10.0 * fs))
    {
        while (next < script.size() && script[next].first == i) { rig.select (script[next].second.first, script[next].second.second); ++next; }
        const double x = src();
        const double y = rig.process (x, g, res, 0.0), ya = a.process (x, g, res, 0.0), yb = b.process (x, g, res, 0.0);
        if (i > 2)
        {
            step = std::fmax (step, std::fabs (y - y1));
            d2 = std::fmax (d2, std::fabs (y - 2.0 * y1 + y2));
            sStep = std::fmax (sStep, std::fmax (std::fabs (ya - a1), std::fabs (yb - b1)));
            sD2 = std::fmax (sD2, std::fmax (std::fabs (ya - 2.0 * a1 + a2), std::fabs (yb - 2.0 * b1 + b2)));
        }
        y2 = y1; y1 = y; a2 = a1; a1 = ya; b2 = b1; b1 = yb;
        quietFor = next >= script.size() && ! rig.fading() ? quietFor + 1 : 0;
        ++i;
    }
    return Continuity { step / sStep, d2 / sD2 };
}

/** Time from an impulse until the energy still to come is 60 dB below the total (backward integration). */
static double energyTime60 (const std::vector<double>& h, double fs)
{
    double total = 0.0;
    for (double v : h) total += v * v;
    double rest = total;
    size_t last = 0;
    for (size_t i = 0; i < h.size(); ++i)
    {
        rest -= h[i] * h[i];
        if (rest > 1e-6 * total) last = i + 1;
    }
    return (double) last / fs;
}

int main()
{
    std::printf ("Phase chain (Source/PhaseChain.h): allpass and phaser, 4, 6, 8 and 12 stages, linear\n\n");

    //==========================================================================================================
    std::printf ("0. What this row adds (192 kHz, cutoff 1 kHz)\n");
    {
        const double fs = 192000.0, fc = 1000.0;
        for (int s = 0; s < 4; ++s)
        {
            const int n = PhaseChain::poles (s);
            std::printf ("  %2d stages: %d notches at", n, n / 2);
            for (int m = 0; m < n / 2; ++m) std::printf (" %.1f", notchHz (s, m, fc, fs));
            std::printf (" Hz; peaks under feedback at");
            for (int m = 0; m <= n / 2; ++m) std::printf (" %.1f", m == n / 2 ? fs / 2 : peakHz (s, m, fc, fs));
            std::printf (" Hz; group delay at DC %.3f ms (allpass mode, res 0)\n", 1000.0 * n / (PhaseChain::coefficient (fc, fs) * fs));
        }
        std::printf ("  State Variable notch 12 and 24: one notch at 1000.0 Hz; at 500 Hz %.1f and %.1f dB, at 2 kHz %.1f and %.1f dB\n",
                     dB (StateVariable::magnitude (notch, 1, 500.0, fc, 0.0, 0.0, fs)), dB (StateVariable::magnitude (notch, 3, 500.0, fc, 0.0, 0.0, fs)),
                     dB (StateVariable::magnitude (notch, 1, 2000.0, fc, 0.0, 0.0, fs)), dB (StateVariable::magnitude (notch, 3, 2000.0, fc, 0.0, 0.0, fs)));
        std::printf ("  Phaser 4P at res 0: 500 Hz %.1f dB, 2 kHz %.1f dB. The phase chain cuts several narrow notches spread over\n"
                     "  decades and leaves the rest of the spectrum near 0 dB; with feedback it adds resonant peaks between them.\n"
                     "  Moving the cutoff moves all of them together: that is the movement a drone gets from this row.\n",
                     dB (PhaseChain::magnitude (1, 0, 500.0, fc, 0.0, fs)), dB (PhaseChain::magnitude (1, 0, 2000.0, fc, 0.0, fs)));
        // what a delay of one sample in the feedback would do: H = A^N / (1 - beta z^-1 A^N), peak m = 1
        for (double rate : { 176400.0, 768000.0 })
            for (int s : { 0, 3 })
            {
                const double fcd = 5000.0, b = PhaseChain::feedback (1.0);
                const int n = PhaseChain::poles (s);
                const double want = peakHz (s, 1, fcd, rate);
                auto delayed = [&] (double f)
                {
                    const double W = std::tan (PI * f / rate) / PhaseChain::coefficient (fcd, rate);
                    const std::complex<double> AN = std::pow (std::complex<double> (1.0, -W) / std::complex<double> (1.0, W), n);
                    return std::abs (AN / (1.0 - b * std::polar (1.0, -2.0 * PI * f / rate) * AN));
                };
                double best = want, bestV = 0.0;
                for (double c = -600.0; c <= 600.0; c += 0.05)
                {
                    const double f = want * std::pow (2.0, c / 1200.0), v = delayed (f);
                    if (v > bestV) { bestV = v; best = f; }
                }
                std::printf ("  with a delay of one sample in the feedback (%.1f kHz, %2d stages, cutoff 5 kHz, res 1) the first inner peak would sit "
                             "%+.1f cents from %.1f Hz; the core solves the loop without it\n", rate / 1000.0, n, cents (best, want), want);
            }
    }

    //==========================================================================================================
    std::printf ("\n1. Small signal: spectrum of the impulse response against PhaseChain::response (absolute complex error)\n");
    {
        double worst = 0.0, worstAp = 0.0;
        int cases = 0;
        for (double fs : rates)
            for (double fc : { 300.0, 3000.0, 15000.0 })
            {
                if (fs > 200000.0 && fc != 3000.0) continue;
                for (int mode = 0; mode < 2; ++mode)
                    for (int s = 0; s < 4; ++s)
                        for (double res : { 0.0, 0.5, 1.0 })
                        {
                            const std::vector<double> h = impulse (fs, mode, s, fc, res);
                            double e = 0.0;
                            for (int k = 0; k < 120; ++k)
                            {
                                const double f = 10.0 * std::pow (0.45 * fs / 10.0, k / 119.0);
                                const std::complex<double> hc = dft (h, f, fs);
                                e = std::fmax (e, std::abs (hc - PhaseChain::response (mode, s, f, fc, res, fs)));
                                if (mode == 0 && res == 0.0) worstAp = std::fmax (worstAp, std::fabs (std::abs (hc) - 1.0));
                            }
                            worst = std::fmax (worst, e);
                            ++cases;
                        }
            }
        std::snprintf (line, sizeof line, "%d cases (2 modes, 4 pole counts, res 0, 0.5, 1, cutoff 300 Hz, 3 kHz, 15 kHz at 176.4 and 192 kHz, "
                       "3 kHz at 384 and 768 kHz), 120 frequencies each: largest error %.2e (limit 1e-9)", cases, worst);
        check (worst < 1e-9, line);
        std::snprintf (line, sizeof line, "allpass mode at res 0 has magnitude 1 at every frequency: largest | |H| - 1 | %.2e (limit 1e-9)", worstAp);
        check (worstAp < 1e-9, line);
    }

    //==========================================================================================================
    std::printf ("\n2. Notches of the phaser against the formula f_m = fs / pi atan (g tan ((2m + 1) pi / 2N))\n");
    {
        double worstCents = 0.0;
        for (double fs : rates)
            for (double fc : { 100.0, 1000.0, 8000.0 })
                for (int s = 0; s < 4; ++s)
                {
                    const std::vector<double> h = impulse (fs, 1, s, fc, 0.0);
                    const int n = PhaseChain::poles (s);
                    for (int m = 0; m < n / 2; ++m)
                    {
                        const double want = notchHz (s, m, fc, fs);
                        const double got = extremum (h, fs, want * 0.995, want * 1.005, false);
                        worstCents = std::fmax (worstCents, std::fabs (cents (got, want)));
                    }
                }
        std::snprintf (line, sizeof line, "every notch of every pole count at cutoff 100 Hz, 1 kHz, 8 kHz and 176.4 to 768 kHz: largest distance "
                       "%.2e cents (limit 0.01)", worstCents);
        check (worstCents < 0.01, line);

        // depth with a sine at the formula frequency, small and large level, res 0 and res 1
        double worstDepth = -1e300;
        for (double fs : { 176400.0, 768000.0 })
            for (int s = 0; s < 4; ++s)
                for (double res : { 0.0, 1.0 })
                    for (double level : { 1e-3, 10.0 })
                    {
                        const double fc = 1000.0, f = notchHz (s, 0, fc, fs), g = PhaseChain::coefficient (fc, fs);
                        PhaseChain c = makeCore (fs, 1, s);
                        const int settle = (int) ((0.2 + 8.0 * PhaseChain::ringSeconds (1, s, fc, res, fs)) * fs), len = (int) (0.1 * fs);
                        double ss = 0.0;
                        for (int i = 0; i < settle + len; ++i)
                        {
                            const double y = c.process (level * std::sin (2.0 * PI * f * i / fs), g, res, 0.0);
                            if (i >= settle) ss += y * y;
                        }
                        const double depth = dB (std::sqrt (ss / len) / (level / std::sqrt (2.0)));
                        worstDepth = std::fmax (worstDepth, depth);
                    }
        std::snprintf (line, sizeof line, "depth of the first notch, sine at the formula frequency, level 0.001 and 10, res 0 and 1, every pole count, "
                       "176.4 and 768 kHz: at most %.1f dB (limit -80, the notch stays exact under feedback)", worstDepth);
        check (worstDepth < -80.0, line);
    }

    //==========================================================================================================
    std::printf ("\n3. Peaks under feedback, level and noise gain\n");
    {
        double worstCents = 0.0, worstHeight = 0.0;
        for (double fs : { 176400.0, 768000.0 })
            for (double fc : { 300.0, 5000.0 })
                for (int s = 0; s < 4; ++s)
                    for (int mode = 0; mode < 2; ++mode)
                    {
                        const std::vector<double> h = impulse (fs, mode, s, fc, 1.0);
                        const int n = PhaseChain::poles (s);
                        for (int m = 1; m < n / 2; ++m)
                        {
                            const double want = peakHz (s, m, fc, fs);
                            const double got = extremum (h, fs, want * 0.99, want * 1.01, true);
                            worstCents = std::fmax (worstCents, std::fabs (cents (got, want)));
                            worstHeight = std::fmax (worstHeight, std::fabs (dB (std::abs (dft (h, got, fs))) - peakDb (1.0)));
                        }
                    }
        std::snprintf (line, sizeof line, "inner peaks at res 1 (both modes, every pole count, cutoff 300 Hz and 5 kHz, 176.4 and 768 kHz) sit at "
                       "W = tan (m pi / N): largest distance %.2e cents (limit 0.01)", worstCents);
        check (worstCents < 0.01, line);
        std::snprintf (line, sizeof line, "their height is 10 log10 ((1 + beta) / (1 - beta)) = %+.3f dB for every pole count: largest difference %.2e dB (limit 1e-6)",
                       peakDb (1.0), worstHeight);
        check (worstHeight < 1e-6, line);

        // loudest point at res 0, dips of the allpass mode, end bands
        const double fs = 192000.0, fc = 1000.0;
        double phMax = 0.0, apMin = 1e9, apMax = 0.0;
        for (int s = 0; s < 4; ++s)
        {
            const std::vector<double> h0 = impulse (fs, 1, s, fc, 0.0);
            const std::vector<double> h1 = impulse (fs, 0, s, fc, 1.0);
            const int n = PhaseChain::poles (s);
            std::vector<double> grid;
            for (int k = 0; k < 400; ++k) grid.push_back (5.0 * std::pow (0.45 * fs / 5.0, k / 399.0));
            for (int m = 0; m < n / 2; ++m) grid.push_back (peakHz (s, m, fc, fs));
            for (double f : grid)
                phMax = std::fmax (phMax, std::abs (dft (h0, f, fs)));
            for (int m = 0; m < n / 2; ++m) apMin = std::fmin (apMin, std::abs (dft (h1, notchHz (s, m, fc, fs), fs)));
            apMax = std::fmax (apMax, std::abs (dft (h1, 0.0, fs)));
        }
        std::snprintf (line, sizeof line, "phaser at res 0: loudest point over 400 frequencies and the formula peaks %.9f (%+.6f dB, plain dry plus chain would be +6.02 dB)", phMax, dB (phMax));
        check (std::fabs (phMax - 1.0) < 1e-9, line);
        {
            const double b = PhaseChain::feedback (1.0), dipWant = std::sqrt ((1.0 - b) / (1.0 + b)), peakWant = std::sqrt ((1.0 + b) / (1.0 - b));
            std::snprintf (line, sizeof line, "allpass mode at res 1: dips %.6f (formula sqrt ((1 - beta) / (1 + beta)) = %.6f, %+.2f dB), "
                           "DC %.6f (formula %.6f, %+.2f dB): symmetric in dB", apMin, dipWant, dB (apMin), apMax, peakWant, dB (peakWant));
            check (std::fabs (apMin - dipWant) < 1e-9 && std::fabs (apMax - peakWant) < 1e-6, line);
        }
        {
            // peak height over res with beta = 1 - 10^(-res): how far from a straight line in dB
            std::printf ("  peak height (and dip of the allpass mode, its mirror) over res, mapping beta = 1 - 10^(-res):\n   ");
            double worstBend = 0.0;
            for (double r : { 0.0, 0.25, 0.5, 0.75, 1.0 })
            {
                std::printf (" res %.2f: %+.2f dB", r, peakDb (r));
                worstBend = std::fmax (worstBend, std::fabs (peakDb (r) - r * peakDb (1.0)));
            }
            double bend = 0.0;
            for (int i = 0; i <= 1000; ++i) bend = std::fmax (bend, std::fabs (peakDb (i / 1000.0) - (i / 1000.0) * peakDb (1.0)));
            std::printf ("\n  printed: largest distance from the straight line 0 to %+.2f dB: %.2f dB (at the five points %.2f dB); slope %.1f dB per unit\n"
                         "  of res at res 0 and %.1f at res 1\n", peakDb (1.0), bend, worstBend,
                         (peakDb (0.001) - peakDb (0.0)) / 0.001, (peakDb (1.0) - peakDb (0.999)) / 0.001);
        }
        {
            bool same = PhaseChain::outputGain (0.0) == 1.0;
            for (int mode = 0; mode < 2; ++mode)
                for (int sl = 0; sl < 4; ++sl)
                {
                    PhaseChain c = makeCore (fs, mode, sl);
                    PlainChain p { PhaseChain::poles (sl) };
                    Noise nz;
                    for (int i = 0; i < 200000; ++i)
                    {
                        const double x = nz.next(), g = PhaseChain::coefficient (300.0 * std::pow (30.0, 0.5 + 0.5 * std::sin (i * 3e-4)), fs);
                        const double a = c.process (x, g, 0.0, 0.0), b = p.process (mode, x, g);
                        if (std::memcmp (&a, &b, sizeof a) != 0) same = false;
                    }
                }
            check (same, "res 0 is unchanged by the equal power factor: output gain exactly 1, both modes and every pole count bit identical "
                         "to a plain chain without feedback and factor (noise, cutoff modulated every sample)");
        }
        {
            // zipper: res moving per sample against the factor updated only every 64 samples (as a block wise update would)
            auto run = [&] (int every, double& d2Moving, double fixedRes = -1.0)
            {
                PhaseChain c = makeCore (fs, 1, 0);
                const double g = PhaseChain::coefficient (1000.0, fs);
                double ph = 0.0, y1 = 0.0, y2 = 0.0, held = 0.0;
                const int warm = (int) (0.5 * fs), move = (int) (0.02 * fs);
                d2Moving = 0.0;
                double d2Steady = 0.0;
                for (int i = 0; i < warm + 2 * move + warm; ++i)
                {
                    const double x = 0.2 * (2.0 * ph - 1.0);
                    ph += 110.0 / fs; if (ph >= 1.0) ph -= 1.0;
                    double res = 0.0;
                    if (i >= warm && i < warm + move) { const double t = (double) (i - warm) / move; res = t * t * (3.0 - 2.0 * t); }
                    else if (i >= warm + move && i < warm + 2 * move) { const double t = (double) (i - warm - move) / move; res = 1.0 - t * t * (3.0 - 2.0 * t); }
                    if (fixedRes >= 0.0) res = fixedRes;
                    if (i % every == 0) held = res;
                    const double y = c.process (x, g, held, 0.0);
                    const double d2 = std::fabs (y - 2.0 * y1 + y2);
                    if (i > 2 && i < warm) d2Steady = std::fmax (d2Steady, d2);
                    if (i >= warm && i < warm + 2 * move) d2Moving = std::fmax (d2Moving, d2);
                    y2 = y1; y1 = y;
                }
                return d2Steady;
            };
            double movingSample = 0.0, movingBlock = 0.0, unused = 0.0;
            run (1, movingSample);
            run (64, movingBlock);
            const double steady = std::fmax (run (1, unused, 0.0), run (1, unused, 1.0));
            std::snprintf (line, sizeof line, "res moving 0 to 1 and back in 2 x 20 ms (phaser 4P, cutoff 1 kHz, saw 110 Hz): the factor follows every "
                           "sample, largest second difference x%.3f the larger steady one at res 0 and res 1 (updated only every 64 samples x%.3f)",
                           movingSample / steady, movingBlock / steady);
            check (movingSample / steady < 1.5, line);
        }
        std::printf ("  end bands at res 1 (both modes have them, phaser 4P): cutoff 100 Hz: %.1f dB at 10 kHz, %.1f dB at 15 kHz; "
                     "cutoff 10 kHz: %.1f dB at 50 Hz, %.1f dB at 120 Hz\n",
                     dB (PhaseChain::magnitude (1, 0, 10000.0, 100.0, 1.0, fs)), dB (PhaseChain::magnitude (1, 0, 15000.0, 100.0, 1.0, fs)),
                     dB (PhaseChain::magnitude (1, 0, 50.0, 10000.0, 1.0, fs)), dB (PhaseChain::magnitude (1, 0, 120.0, 10000.0, 1.0, fs)));
        std::printf ("  the same with 12 stages: %.1f, %.1f, %.1f, %.1f dB\n",
                     dB (PhaseChain::magnitude (1, 3, 10000.0, 100.0, 1.0, fs)), dB (PhaseChain::magnitude (1, 3, 15000.0, 100.0, 1.0, fs)),
                     dB (PhaseChain::magnitude (1, 3, 50.0, 10000.0, 1.0, fs)), dB (PhaseChain::magnitude (1, 3, 120.0, 10000.0, 1.0, fs)));

        // level of white noise limited to the audio band (mean of |H|^2 over 20 Hz to 20 kHz, linear frequency axis)
        auto bandLevel = [&] (int mode, int sl, double fcb, double res)
        {
            double e = 0.0;
            const int k = 20000;
            for (int i = 0; i < k; ++i)
            {
                const double m = PhaseChain::magnitude (mode, sl, 20.0 + (19980.0 * (i + 0.5)) / k, fcb, res, fs);
                e += m * m / k;
            }
            return 10.0 * std::log10 (e);
        };
        std::printf ("  printed: level of white noise in the band 20 Hz to 20 kHz (192 kHz), dB against the input, res 0 / 0.5 / 1\n");
        const double cuts[9] = { 50.0, 100.0, 300.0, 1000.0, 2000.0, 3000.0, 5000.0, 10000.0, 15000.0 };
        double lowMax = -1e9, midMin = 1e9, judged = 0.0, phRise = -1e9;
        for (int mode = 0; mode < 2; ++mode)
            for (int sl = 0; sl < 4; ++sl)
            {
                std::printf ("    %-7s %2dP:", modeName (mode), PhaseChain::poles (sl));
                for (double fcb : cuts)
                {
                    const double l0 = bandLevel (mode, sl, fcb, 0.0), l5 = bandLevel (mode, sl, fcb, 0.5), l1 = bandLevel (mode, sl, fcb, 1.0);
                    std::printf (" %s%.0f: %+.1f %+.1f %+.1f", fcb == cuts[0] ? "" : "| ", fcb, l0, l5, l1);
                    if (mode == 0)
                    {
                        if (fcb <= 100.0) lowMax = std::fmax (lowMax, std::fmax (l5, l1) - l0);
                        if (fcb >= 1000.0 && fcb <= 3000.0) midMin = std::fmin (midMin, std::fmin (l5, l1) - l0);
                        if (fcb == 10000.0) judged = std::fmax (judged, std::fmax (std::fabs (l5 - l0), std::fabs (l1 - l0)));
                    }
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "allpass mode, cutoff 10 kHz (the audio band then spans the phase of the chain about evenly), res 0.5 and 1, "
                       "every pole count: white noise in the audio band within %.2f dB of its level at res 0 (limit 2)", judged);
        check (judged < 2.0, line);
        std::printf ("  printed, not judged: allpass mode, cutoff 50 and 100 Hz: up to %+.1f dB (the end band at the Nyquist frequency covers the\n"
                     "  audio band); cutoff 1 to 3 kHz: down to %+.1f dB (the audio band sits mostly between the peaks)\n", lowMax, midMin);
        // over the whole band of the core the allpass power is exactly (1 - beta^2) / (1 - beta^2) only when a = 0 (fc = fs / 4)
        for (int sl : { 0, 3 })
        {
            const double gq = PhaseChain::coefficient (fs / 4.0, fs);
            double e0 = 0.0, e1 = 0.0;
            for (double res : { 0.0, 1.0 })
            {
                PhaseChain c = makeCore (fs, 0, sl);
                double e = 0.0;
                for (int i = 0; i < 400000; ++i) { const double y = c.process (i == 0 ? 1.0 : 0.0, gq, res, 0.0); e += y * y; }
                (res == 0.0 ? e0 : e1) = e;
            }
            std::snprintf (line, sizeof line, "allpass mode %2dP, cutoff fs / 4 (a = 0): impulse response energy at res 1 against res 0 %+.2e dB "
                           "(the equal power law holds exactly over the whole band)", PhaseChain::poles (sl), 10.0 * std::log10 (e1 / e0));
            check (std::fabs (10.0 * std::log10 (e1 / e0)) < 1e-6, line);
        }
        for (int sl = 0; sl < 4; ++sl)
            for (double fcb : cuts)
            {
                // the phaser numerator |1 + A^N|^2 / 4 has the mean 1/2 and its peaks the power (1 + beta) / (1 - beta) times n^2
                phRise = std::fmax (phRise, bandLevel (1, sl, fcb, 1.0) - bandLevel (1, sl, fcb, 0.0));
            }
        std::printf ("  phaser mode: with uniformly spread phase the noise power rises by 1 + beta relative to res 0 (res 1: %+.2f dB);\n"
                     "  largest rise in the audio band over the cutoffs above %+.1f dB\n", 10.0 * std::log10 (1.0 + PhaseChain::feedback (1.0)), phRise);
        std::printf ("  (over the whole band up to fs / 2 the end band at the Nyquist frequency dominates: allpass 4P res 1, cutoff 1 kHz,\n"
                     "  impulse response energy %+.1f dB)\n", [&] { const std::vector<double> h = impulse (fs, 0, 0, fc, 1.0); double e = 0.0;
                                                                for (double v : h) e += v * v; return 10.0 * std::log10 (e); } ());
    }

    //==========================================================================================================
    std::printf ("\n4. Group delay at DC (sum n h[n] / sum h[n] of the impulse response, 192 kHz, cutoff 1 kHz)\n");
    {
        const double fs = 192000.0, fc = 1000.0, g = PhaseChain::coefficient (fc, fs);
        double worst = 0.0;
        for (int s = 0; s < 4; ++s)
            for (int mode = 0; mode < 2; ++mode)
                for (double res : { 0.0, 1.0 })
                {
                    const std::vector<double> h = impulse (fs, mode, s, fc, res);
                    double sn = 0.0, sh = 0.0;
                    for (size_t i = 0; i < h.size(); ++i) { sn += (double) i * h[i]; sh += h[i]; }
                    const double n = PhaseChain::poles (s), b = PhaseChain::feedback (res), chain = n / g;
                    const double want = mode == 1 ? chain * (0.5 + b / (1.0 - b)) : chain / (1.0 - b);
                    worst = std::fmax (worst, std::fabs (sn / sh / want - 1.0));
                    std::printf ("  %2.0f stages %-7s res %.0f: %.4f ms (formula %.4f ms)\n", n, modeName (mode), res, 1000.0 * sn / sh / fs, 1000.0 * want / fs);
                }
        std::snprintf (line, sizeof line, "group delay at DC against N / g (allpass mode: / (1 - beta), phaser: times (1/2 + beta / (1 - beta))): "
                       "largest relative difference %.2e", worst);
        check (worst < 1e-8, line);
    }

    //==========================================================================================================
    std::printf ("\n5. Tail: ringSeconds against the measured time to -60 dB (energy still to come, 192 kHz)\n");
    {
        const double fs = 192000.0;
        double shortest = 1e9, longest = 0.0;
        char shortWhat[120] = "", longWhat[120] = "";
        for (int mode = 0; mode < 2; ++mode)
            for (double fc : { 20.0, 300.0, 3000.0 })
                for (int s : { 0, 3 })
                    for (double res : { 0.0, 0.05, 0.5, 1.0 })
                    {
                        const std::vector<double> h = impulse (fs, mode, s, fc, res, (size_t) (60.0 * fs));
                        const double got = energyTime60 (h, fs), want = PhaseChain::ringSeconds (mode, s, fc, res, fs);
                        const double ratio = want / got;
                        char what[120];
                        std::snprintf (what, sizeof what, "%s %dP cutoff %.0f Hz res %.2f: measured %.4f s, ringSeconds %.4f s",
                                       modeName (mode), PhaseChain::poles (s), fc, res, got, want);
                        if (ratio < shortest) { shortest = ratio; std::snprintf (shortWhat, sizeof shortWhat, "%s", what); }
                        if (ratio > longest) { longest = ratio; std::snprintf (longWhat, sizeof longWhat, "%s", what); }
                        if (mode == 0) std::printf ("  %s (x%.2f)\n", what, ratio);
                    }
        std::snprintf (line, sizeof line, "both modes, cutoff 20 Hz, 300 Hz, 3 kHz, 4 and 12 stages, res 0, 0.05, 0.5, 1: ringSeconds never shorter than "
                       "measured by more than 5 %%: smallest ratio x%.3f (%s)", shortest, shortWhat);
        check (shortest > 0.95, line);
        std::snprintf (line, sizeof line, "and never longer than 8 times the measured time: largest ratio x%.2f (%s)", longest, longWhat);
        check (longest < 8.0, line);
        double jump = 0.0;
        for (int s : { 0, 3 })
            for (double fc : { 20.0, 300.0, 3000.0 })
                for (int k = 0; k < 1000; ++k)
                {
                    const double r0 = PhaseChain::ringSeconds (0, s, fc, k / 1000.0, fs), r1 = PhaseChain::ringSeconds (0, s, fc, (k + 1) / 1000.0, fs);
                    jump = std::fmax (jump, r1 / r0);
                }
        std::snprintf (line, sizeof line, "continuous over res: largest ratio between neighbours 0.001 apart %.4f (4 and 12 stages, three cutoffs)", jump);
        check (jump < 1.05, line);
        std::printf ("  ringSeconds at res 1, cutoff 20 Hz, 768 kHz: 4P %.2f s, 12P %.2f s; cutoff 20 kHz: 4P %.4f s, 12P %.4f s\n",
                     PhaseChain::ringSeconds (1, 0, 20.0, 1.0, 768000.0), PhaseChain::ringSeconds (1, 3, 20.0, 1.0, 768000.0),
                     PhaseChain::ringSeconds (1, 0, 20000.0, 1.0, 768000.0), PhaseChain::ringSeconds (1, 3, 20000.0, 1.0, 768000.0));
    }

    //==========================================================================================================
    std::printf ("\n6. Cutoff sweeps against the circuit equation (Runge-Kutta 4, prewarped wc), 192 kHz, input 200 and 530 Hz\n");
    {
        const char* const kinds[3] = { "500 Hz to 1 kHz in 2 s", "20 Hz to 20 kHz in 50 ms", "20 kHz to 20 Hz in 50 ms" };
        double worst = -1e300, worstRef = -1e300, worstKind[3] = { -1e300, -1e300, -1e300 };
        for (int kind = 0; kind < 3; ++kind)
            for (int s : { 0, 3 })
                for (int mode = 0; mode < 2; ++mode)
                    for (double res : { 0.0, 0.5, 1.0 })
                    {
                        const SweepResult r = sweep (kind, mode, s, res, 192000.0);
                        worst = std::fmax (worst, dB (r.err / r.refPeak));
                        worstKind[kind] = std::fmax (worstKind[kind], dB (r.err / r.refPeak));
                        worstRef = std::fmax (worstRef, dB (r.refCheck / r.refPeak));
                        std::printf ("  %-25s %2dP %-7s res %.1f: error %.1f dB of the peak %.3f (reference against twice its steps %.1f dB), "
                                     "largest step %.5f, fixed chain at the end %.5f (x%.2f)\n",
                                     kinds[kind], PhaseChain::poles (s), modeName (mode), res, dB (r.err / r.refPeak), r.refPeak,
                                     dB (r.refCheck / r.refPeak), r.stepSweep, r.stepFixed, r.stepSweep / r.stepFixed);
                    }
        const double kindLimit[3] = { -50.0, -33.0, -70.0 };
        for (int kind = 0; kind < 3; ++kind)
        {
            std::snprintf (line, sizeof line, "%s: largest error %.1f dB of the reference peak (limit %.0f)", kinds[kind], worstKind[kind], kindLimit[kind]);
            check (worstKind[kind] < kindLimit[kind], line);
        }
        std::snprintf (line, sizeof line, "the reference itself is settled to %.1f dB, at least 20 dB below the largest error %.1f dB", worstRef, worst);
        check (worstRef < worst - 20.0, line);
        // the largest error is the trapezoidal rule at high cutoff: it must fall with the second power of the rate
        double e[3];
        const double conv[3] = { 192000.0, 384000.0, 768000.0 };
        for (int i = 0; i < 3; ++i)
        {
            const SweepResult r = sweep (1, 0, 3, 1.0, conv[i]);
            e[i] = dB (r.err / r.refPeak);
        }
        std::snprintf (line, sizeof line, "the worst sweep (20 Hz to 20 kHz, 12P, res 1) converges with the second power of the rate: error %.1f, %.1f, %.1f dB "
                       "at 192, 384, 768 kHz (at least 10 dB per doubling)", e[0], e[1], e[2]);
        check (e[0] - e[1] > 10.0 && e[1] - e[2] > 10.0, line);
        std::printf ("  The step criterion of the plan (at most twice the step of the fixed chain at the end) is printed, not judged: with\n"
                     "  resonance the peaks pass the two tones during a sweep and lift them by up to 12.8 dB, which the fixed chain at the\n"
                     "  end does not do. The reference above is the stricter criterion.\n");
    }

    //==========================================================================================================
    std::printf ("\n7. Stability at res 1: noise at level 1, cutoff jumping between 20 Hz and 20 kHz, then silence\n");
    {
        bool allFinite = true, allQuiet = true;
        double worstPeak = 0.0;
        for (double fs : { 176400.0, 768000.0 })
            for (int s = 0; s < 4; ++s)
                for (int mode = 0; mode < 2; ++mode)
                    for (int hold : { 1, 7, 64, 1000 })
                    {
                        PhaseChain c = makeCore (fs, mode, s);
                        Noise n;
                        double g = 0.1, peak = 0.0;
                        for (int i = 0; i < (int) fs; ++i)
                        {
                            if (i % hold == 0) g = PhaseChain::coefficient (20.0 * std::pow (1000.0, 0.5 + 0.5 * n.next()), fs);
                            const double y = c.process (n.next(), g, 1.0, 0.0);
                            if (! std::isfinite (y)) allFinite = false;
                            peak = std::fmax (peak, std::fabs (y));
                        }
                        worstPeak = std::fmax (worstPeak, peak);
                        const double gq = PhaseChain::coefficient (1000.0, fs);
                        double tail = 0.0;
                        for (int i = 0; i < (int) (3.0 * fs); ++i)
                        {
                            const double y = c.process (0.0, gq, 1.0, 0.0);
                            if (i > (int) (2.9 * fs)) tail = std::fmax (tail, std::fabs (y));
                        }
                        if (tail > 1e-12) allQuiet = false;
                    }
        std::snprintf (line, sizeof line, "every pole count, both modes, 176.4 and 768 kHz, jumps every 1, 7, 64 and 1000 samples: finite, "
                       "largest output %.1f (static peak gain %.2f), silent after 3 s", worstPeak, std::pow (10.0, peakDb (1.0) / 20.0));
        check (allFinite && allQuiet && worstPeak < 100.0, line);

        // adversarial: g alternates every sample between 20 Hz and 20 kHz, 30 s, peak in 0 to 10 s and in 20 to 30 s
        for (int s = 0; s < 4; ++s)
        {
            double early = 0.0, late = 0.0;
            bool finite = true;
            for (double fs : { 176400.0, 768000.0 })
                for (int mode = 0; mode < 2; ++mode)
                {
                    PhaseChain c = makeCore (fs, mode, s);
                    Noise n;
                    const double gLow = PhaseChain::coefficient (20.0, fs), gHigh = PhaseChain::coefficient (20000.0, fs);
                    const long total = (long) (30.0 * fs), tenth = (long) (10.0 * fs);
                    for (long i = 0; i < total; ++i)
                    {
                        const double y = c.process (n.next(), (i & 1) ? gHigh : gLow, 1.0, 0.0);
                        if (! std::isfinite (y)) finite = false;
                        if (i < tenth) early = std::fmax (early, std::fabs (y));
                        else if (i >= 2 * tenth) late = std::fmax (late, std::fabs (y));
                    }
                }
            std::snprintf (line, sizeof line, "%2d stages, cutoff alternating every sample between 20 Hz and 20 kHz, noise at level 1, res 1, both modes, "
                           "176.4 and 768 kHz: largest output %.1f in the first 10 s, %.1f in 20 to 30 s (bound %.0f, measured with a margin of about 20 %%; no growth: late at most 1.1 times early)",
                           PhaseChain::poles (s), early, late, adversarialBound[s]);
            check (finite && early < adversarialBound[s] && late < adversarialBound[s] && late < 1.1 * early, line);
        }
    }

    //==========================================================================================================
    std::printf ("\n8. Changing pole count and mode in a running sound (192 kHz)\n");
    {
        const double fs = 192000.0;
        double modeDev = -1e300;
        double worstStep = 0.0, worstD2 = 0.0, worstDev = -1e300, worstDip = 0.0, worstIdealDip = 0.0;
        double worstExcess[3] = { 0.0, 0.0, 0.0 }, dipOfWorst[3] = { 0.0, 0.0, 0.0 }, idealOfWorst[3] = { 0.0, 0.0, 0.0 };
        char worstStepWhat[160] = "", worstD2What[160] = "", worstLevelWhat[3][160] = { "", "", "" };
        int dips3[3] = { 0, 0, 0 }, perRes[3] = { 0, 0, 0 };
        int fades = 0;
        for (int sa = 0; sa < 4; ++sa)
            for (int sb = 0; sb < 4; ++sb)
                for (int ma = 0; ma < 2; ++ma)
                    for (int mb = 0; mb < 2; ++mb)
                    {
                        if (sa == sb && ma == mb) continue;
                        const bool modeOnly = sa == sb;
                        if (! modeOnly && ma != mb && ! (sa == 0 && sb == 3)) continue;   // mode and pole count together: one pair
                        for (double fc : { 50.0, 300.0, 2000.0 })
                            for (double res : { 0.0, 0.5, 1.0 })
                                for (int sig = 0; sig < 4; ++sig)
                                {
                                    const FadeResult r = measureFade (ma, sa, mb, sb, sig, fc, res, fs, false);
                                    ++fades;
                                    if (modeOnly) { modeDev = std::fmax (modeDev, r.devDb); continue; }
                                    worstDev = std::fmax (worstDev, r.devDb);
                                    char what[160];
                                    std::snprintf (what, sizeof what, "%s %dP -> %s %dP, cutoff %.0f, res %.1f, %s", modeName (ma), PhaseChain::poles (sa),
                                                   modeName (mb), PhaseChain::poles (sb), fc, res, sourceName (sig));
                                    if (r.stepRatio > worstStep) { worstStep = r.stepRatio; std::snprintf (worstStepWhat, sizeof worstStepWhat, "%s", what); }
                                    if (r.d2Ratio > worstD2) { worstD2 = r.d2Ratio; std::snprintf (worstD2What, sizeof worstD2What, "%s", what); }
                                    worstDip = std::fmin (worstDip, r.dipDb);
                                    worstIdealDip = std::fmin (worstIdealDip, r.idealDipDb);
                                    const double excess = r.dipDb - std::fmin (0.0, r.idealDipDb);
                                    const int ri = res == 0.0 ? 0 : (res == 0.5 ? 1 : 2);
                                    ++perRes[ri];
                                    if (excess < -3.0) ++dips3[ri];
                                    if (excess < worstExcess[ri])
                                    {
                                        worstExcess[ri] = excess; dipOfWorst[ri] = r.dipDb; idealOfWorst[ri] = r.idealDipDb;
                                        std::snprintf (worstLevelWhat[ri], sizeof worstLevelWhat[ri], "%s", what);
                                    }
                                }
                    }
        std::printf ("  %d fades (pole counts with the same mode, modes with the same pole count, 4P to 12P with a change of mode; cutoff 50, 300, 2000 Hz;\n"
                     "  res 0, 0.5, 1; saw 110 Hz, noise, sine 55 Hz, sine 220 Hz). Some of them:\n", fades);
        measureFade (1, 0, 1, 3, 2, 50.0, 1.0, fs, true);
        measureFade (1, 3, 1, 0, 2, 50.0, 1.0, fs, true);
        measureFade (0, 1, 0, 2, 3, 300.0, 1.0, fs, true);
        measureFade (1, 2, 1, 3, 3, 300.0, 0.5, fs, true);
        measureFade (1, 0, 1, 1, 1, 2000.0, 0.0, fs, true);
        measureFade (0, 2, 1, 2, 0, 300.0, 1.0, fs, true);
        std::snprintf (line, sizeof line, "a change of mode only is the ideal crossfade of two warm cores: largest deviation %.1f dB of the peak", modeDev);
        check (modeDev < -200.0, line);
        std::snprintf (line, sizeof line, "a change of pole count adds no click: largest sample step x%.3f the larger of the steady steps (limit 1.5, the criterion of tests/slot_test.cpp; %s)", worstStep, worstStepWhat);
        check (worstStep < 1.5, line);
        std::snprintf (line, sizeof line, "a change of pole count adds no click: largest second difference x%.3f the larger of ideal crossfade and steady (limit 1.5, as in tests/slot_test.cpp; %s)",
                       worstD2, worstD2What);
        check (worstD2 < 1.5, line);
        for (int ri = 0; ri < 3; ++ri)
        {
            std::snprintf (line, sizeof line, "res %.1f: dips beyond those of the ideal crossfade: worst %+.2f dB (dip %+.2f dB, ideal %+.2f dB, %s), "
                           "%d of %d fades more than 3 dB deeper", 0.5 * ri, worstExcess[ri], dipOfWorst[ri], idealOfWorst[ri], worstLevelWhat[ri],
                           dips3[ri], perRes[ri]);
            std::printf ("  printed, not judged (a level dip on the way, not a click): %s\n", line);
        }
        std::printf ("  printed, not judged: deepest dip %+.2f dB, deepest dip of the ideal crossfade %+.2f dB, largest deviation from the ideal\n"
                     "  crossfade %.1f dB of the peak.\n", worstDip, worstIdealDip, worstDev);

        // the level on a change of the pole count against the ideal crossfade (judged)
        {
            const int pre = (int) std::lround (PhaseChain::preRollSeconds * fs);
            std::printf ("  level against the ideal crossfade of two warm chains, warm start %.0f ms (RMS over one period, 1 ms hop, 12 ordered\n"
                         "  pairs of pole counts, both modes):\n", 1000.0 * pre / fs);
            double worstRes[2] = { 0.0, 0.0 }, spanRes[2] = { 0.0, 0.0 };
            for (int sig = 0; sig < 2; ++sig)
                for (double fc : { 20.0, 50.0, 300.0 })
                    for (int ri = 0; ri < 2; ++ri)
                    {
                        const double res = ri == 0 ? 0.5 : 1.0;
                        Duck w { 0.0, 0.0 };
                        char what[80] = "";
                        for (int mode = 0; mode < 2; ++mode)
                            for (int sa = 0; sa < 4; ++sa)
                                for (int sb = 0; sb < 4; ++sb)
                                {
                                    if (sa == sb) continue;
                                    const Duck d = measureDuck (mode, sa, sb, sig, fc, res, fs);
                                    if (d.worst < w.worst)
                                    {
                                        w.worst = d.worst;
                                        std::snprintf (what, sizeof what, "%s %dP -> %dP", modeName (mode), PhaseChain::poles (sa), PhaseChain::poles (sb));
                                    }
                                    w.span = std::fmax (w.span, d.span);
                                }
                        std::printf ("    %-8s cutoff %3.0f Hz res %.1f: worst %+6.2f dB (%s), longest span more than 3 dB below %3.0f ms\n",
                                     sig == 0 ? "sine 55" : "saw 110", fc, res, w.worst, what, 1000.0 * w.span);
                        worstRes[ri] = std::fmin (worstRes[ri], w.worst);
                        spanRes[ri] = std::fmax (spanRes[ri], w.span);
                    }
            std::snprintf (line, sizeof line, "res 0.5: worst level against the ideal crossfade %+.2f dB (limit -6), longest span below -3 dB %.0f ms",
                           worstRes[0], 1000.0 * spanRes[0]);
            check (worstRes[0] > -6.0, line);
            std::snprintf (line, sizeof line, "res 1: worst level against the ideal crossfade %+.2f dB (limit -5), longest span below -3 dB %.0f ms",
                           worstRes[1], 1000.0 * spanRes[1]);
            check (worstRes[1] > -5.0, line);
        }

        // control logic
        const int pre = (int) std::lround (PhaseChain::preRollSeconds * fs), fadeLen = (int) std::lround (PhaseChain::fadeSeconds * fs);
        PhaseChain c;
        c.prepare (fs);
        c.select (1, 2);
        check (! c.fading() && c.mode() == 1 && c.slope() == 2 && c.stagesRunning() == 8, "the first select after prepare applies without a fade (phaser 8P, 8 stages run)");
        for (int i = 0; i < 100; ++i) c.process (0.1, 0.05, 0.5, 0.0);
        c.select (1, 0);
        check (c.fading() && c.runningChains() == 2 && c.stagesRunning() == 12, "a later change of pole count fades with two chains (8 + 4 stages from the request on)");
        for (int i = 0; i < 1000; ++i) c.process (0.1, 0.05, 0.5, 0.0);
        c.select (1, 2);
        check (! c.fading() && c.slope() == 2 && c.runningChains() == 1 && c.stagesRunning() == 8,
               "back to the source during the warm start aborts at once: one chain of 8 stages, no fade");
        c.select (1, 0);
        int run1 = 0;
        for (; run1 < pre + 1000; ++run1) c.process (0.1, 0.05, 0.5, 0.0);
        c.select (1, 2);
        const bool reversed = c.fading() && c.slope() == 2;
        int left = 0;
        while (c.fading()) { c.process (0.1, 0.05, 0.5, 0.0); ++left; }
        std::snprintf (line, sizeof line, "back to the source during the crossfade reverses the ramp: done after %d more samples (1000 into the fade of %d)",
                       left, fadeLen);
        check (reversed && left == 1000 && c.slope() == 2 && c.runningChains() == 1 && c.stagesRunning() == 8, line);
        c.select (0, 2);
        const bool sameChain = c.fading() && c.runningChains() == 1 && c.stagesRunning() == 8;
        c.select (1, 3);
        c.select (0, 1);
        const bool waits = c.mode() == 0 && c.slope() == 1;
        int n1 = 0;
        while (c.fading() && n1 < 1000000) { c.process (0.1, 0.05, 0.5, 0.0); ++n1; }
        std::snprintf (line, sizeof line, "a change of mode runs one chain; further requests during a fade wait, only the latest is kept "
                       "(done after %d samples: the mode fade %d, then warm start %d and crossfade %d), then 6 stages run", n1, fadeLen, pre, fadeLen);
        check (sameChain && waits && n1 == 2 * fadeLen + pre && c.mode() == 0 && c.slope() == 1 && c.stagesRunning() == 6, line);
        c.select (0, 3);
        for (int i = 0; i < 100; ++i) c.process (0.1, 0.05, 0.5, 0.0);
        c.select (1, 3);
        int n2 = 0;
        while (c.fading() && n2 < 1000000) { c.process (0.1, 0.05, 0.5, 0.0); ++n2; }
        std::snprintf (line, sizeof line, "a change of mode to the new pole count during the warm start is taken at once (the new chain is not heard yet): "
                       "done after %d samples (%d), phaser 12P", n2 + 100, pre + fadeLen);
        check (n2 + 100 == pre + fadeLen && c.mode() == 1 && c.slope() == 3 && c.stagesRunning() == 12, line);
        c.select (1, 0);
        c.reset();
        check (! c.fading() && c.mode() == 1 && c.slope() == 0 && c.stagesRunning() == 4, "reset during a fade jumps to the target");
        {
            PhaseChain e;
            e.prepare (fs);
            for (int i = 0; i < 10; ++i) e.process (0.1, 0.05, 0.5, 0.0);
            e.select (1, 3);
            check (e.fading() && e.slope() == 3, "audio before the first select: the core runs allpass 4P (the default) and a later select fades as usual");
        }

        // continuity of reversals and of a mode change during the warm start (step and second difference against steady)
        {
            const double fcs[2] = { 50.0, 300.0 };
            double worstS = 0.0, worstD = 0.0, worstDx = 0.0;
            char what[160] = "", whatX[160] = "";
            struct Case { const char* name; int at; bool modeSwitch; };
            const Case cases[6] = { { "reversal 10 % into the warm start", pre / 10, false }, { "reversal 90 % into the warm start", pre * 9 / 10, false },
                                    { "reversal 10 % into the crossfade", pre + fadeLen / 10, false }, { "reversal 50 % into the crossfade", pre + fadeLen / 2, false },
                                    { "reversal 90 % into the crossfade", pre + fadeLen * 9 / 10, false },
                                    { "mode change of the target 50 % into the warm start", pre / 2, true } };
            for (const Case& k : cases)
                for (int sig = 0; sig < 2; ++sig)
                    for (double fc : fcs)
                        for (double res : { 0.0, 1.0 })
                            for (int sb : { 1, 3 })
                            {
                                std::vector<std::pair<int, std::pair<int, int>>> script;
                                script.push_back ({ 0, { 0, sb } });
                                script.push_back ({ k.at, k.modeSwitch ? std::make_pair (1, sb) : std::make_pair (0, 0) });
                                const Continuity r = k.modeSwitch ? scripted (0, 0, 1, sb, sig, fc, res, fs, script, (int) (0.2 * fs))
                                                                  : scripted (0, 0, 0, sb, sig, fc, res, fs, script, (int) (0.2 * fs));
                                const bool inFade = k.at > pre;
                                char here[160];
                                std::snprintf (here, sizeof here, "%s, 4P -> %dP, %s, cutoff %.0f, res %.0f", k.name, PhaseChain::poles (sb),
                                               sig == 0 ? "sine 55" : "saw 110", fc, res);
                                if (r.step > worstS || (! inFade && r.d2 > worstD)) std::snprintf (what, sizeof what, "%s", here);
                                worstS = std::fmax (worstS, r.step);
                                if (inFade) { if (r.d2 > worstDx) { worstDx = r.d2; std::snprintf (whatX, sizeof whatX, "%s", here); } }
                                else worstD = std::fmax (worstD, r.d2);
                            }
            std::snprintf (line, sizeof line, "reversals at 10 and 90 %% of the warm start and 10, 50, 90 %% of the crossfade, and a mode change during the "
                           "warm start: largest step x%.3f the steady ones (limit 1.5; worst: %s)", worstS, what);
            check (worstS < 1.5, line);
            std::snprintf (line, sizeof line, "reversals during the warm start and the mode change during it: largest second difference x%.3f the steady ones (limit 1.5)",
                           worstD);
            check (worstD < 1.5, line);
            std::printf ("  printed, not judged: reversals during the crossfade turn the ramp with a corner (the gain keeps its value, its slope\n"
                         "  changes sign, as in fmodel::Slot): largest second difference x%.1f the steady one (%s). On a low sine the steady\n"
                         "  second difference is tiny; the corner is 2 max |w'| |B - A| / L, about 2.6e-4 |B - A| per sample at 192 kHz.\n", worstDx, whatX);
        }

        // fuzz: a random request every 64 samples (half of them repeat the last one), 20 s, then the last one must arrive
        {
            PhaseChain f;
            f.prepare (48000.0);
            f.select (0, 0);
            Noise n;
            std::uint64_t st = 0x9E3779B97F4A7C15ull;
            auto rnd = [&] { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return st; };
            int lastMode = 0, lastSlope = 0;
            bool finite = true;
            long longest = 0, run = 0;
            for (long i = 0; i < 20L * 48000; ++i)
            {
                if (i % 64 == 0 && (rnd() & 1))
                {
                    lastMode = (int) (rnd() % 2); lastSlope = (int) (rnd() % 4);
                }
                if (i % 64 == 0) f.select (lastMode, lastSlope);
                const double y = f.process (n.next(), PhaseChain::coefficient (300.0, 48000.0), 0.8, 0.0);
                if (! std::isfinite (y)) finite = false;
                run = f.fading() ? run + 1 : 0;
                longest = std::max (longest, run);
            }
            long settle = 0;
            while (f.fading() && settle < 10L * 48000) { f.process (n.next(), PhaseChain::coefficient (300.0, 48000.0), 0.8, 0.0); ++settle; }
            const long bound = 2L * (std::lround (PhaseChain::preRollSeconds * 48000.0) + std::lround (PhaseChain::fadeSeconds * 48000.0));
            std::snprintf (line, sizeof line, "fuzz, 20 s of random selects every 64 samples: finite, the last request arrives %.3f s after the requests stop "
                           "(bound %.2f s: a running change plus the waiting one), ends on that cell with one chain", settle / 48000.0, bound / 48000.0);
            check (finite && settle <= bound && ! f.fading() && f.mode() == lastMode && f.slope() == lastSlope
                   && f.runningChains() == 1 && f.stagesRunning() == PhaseChain::poles (lastSlope), line);
            std::printf ("  printed: longest uninterrupted fading during the fuzz run %.2f s (requests keep coming)\n", longest / 48000.0);
        }
    }

    //==========================================================================================================
    std::printf ("\n9. sat, NaN, silence\n");
    {
        const double fs = 192000.0, g = PhaseChain::coefficient (800.0, fs);
        PhaseChain a = makeCore (fs, 1, 3), b = makeCore (fs, 1, 3);
        Noise n;
        bool same = true;
        for (int i = 0; i < 100000; ++i) { const double x = n.next(); if (a.process (x, g, 0.7, 0.0) != b.process (x, g, 0.7, 1.0)) same = false; }
        check (same, "sat is ignored: sat 0 and sat 1 give bit identical output (the core is linear)");

        bool healed = true;
        for (const double bad : { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() })
        {
            PhaseChain c = makeCore (fs, 1, 3), fresh = makeCore (fs, 1, 3);
            for (int i = 0; i < 5000; ++i) c.process (n.next(), g, 1.0, 0.0);
            const double y = c.process (bad, g, 1.0, 0.0);
            if (y != 0.0 && ! std::isfinite (y)) healed = false;
            for (int i = 0; i < 5000; ++i)
            {
                const double x = n.next();
                if (c.process (x, g, 1.0, 0.0) != fresh.process (x, g, 1.0, 0.0)) { healed = false; break; }
            }
        }
        {
            PhaseChain c = makeCore (fs, 0, 0), fresh = makeCore (fs, 0, 0);
            for (int i = 0; i < 100; ++i) c.process (n.next(), g, 1.0, 0.0);
            const double y = c.process (0.3, std::numeric_limits<double>::infinity(), 1.0, 0.0);
            if (y != 0.0) healed = false;
            for (int i = 0; i < 1000; ++i) { const double x = n.next(); if (c.process (x, g, 1.0, 0.0) != fresh.process (x, g, 1.0, 0.0)) healed = false; }
        }
        check (healed, "NaN, plus and minus infinite input or an infinite g: 0 for that sample, afterwards bit identical to a fresh core");

        bool resOk = true;
        for (const double bad : { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -0.5, 7.0 })
            for (int mode = 0; mode < 2; ++mode)
            {
                const double meant = bad > 1.0 ? 1.0 : (bad > 0.0 ? bad : 0.0);   // NaN and negative: 0, above 1: 1
                PhaseChain c = makeCore (fs, mode, 1), ref = makeCore (fs, mode, 1);
                for (int i = 0; i < 3000; ++i) { const double x = n.next(); c.process (x, g, 0.6, 0.0); ref.process (x, g, 0.6, 0.0); }
                for (int i = 0; i < 50; ++i)
                {
                    const double x = n.next();
                    const double y = c.process (x, g, bad, 0.0), yr = ref.process (x, g, meant, 0.0);
                    if (! std::isfinite (y) || y != yr) resOk = false;
                }
                for (int i = 0; i < 3000; ++i)
                {
                    const double x = n.next();
                    if (c.process (x, g, 0.6, 0.0) != ref.process (x, g, 0.6, 0.0)) resOk = false;
                }
                if (! (std::isfinite (PhaseChain::magnitude (mode, 1, 500.0, 800.0, bad, fs))
                       && std::isfinite (PhaseChain::ringSeconds (mode, 1, 800.0, bad, fs)))) resOk = false;
            }
        check (resOk, "res NaN, plus or minus infinite, negative or above 1: finite output, the same as res 0 (NaN, negative) or res 1 (above 1), "
                      "and the next finite res works normally (bit identical to a core that got the clamped value); magnitude and ringSeconds finite");

        PhaseChain z = makeCore (fs, 1, 3);
        bool silent = true;
        for (int i = 0; i < 100000; ++i) if (z.process (0.0, g, 1.0, 0.0) != 0.0) silent = false;
        check (silent, "silence from reset gives exactly 0");

        // decay into exact zero after a signal, low cutoff, res 1, 12 stages: the slowest case
        PhaseChain d = makeCore (fs, 1, 3);
        const double gl = PhaseChain::coefficient (20.0, fs);
        for (int i = 0; i < 20000; ++i) d.process (n.next(), gl, 1.0, 0.0);
        long zeroAt = -1;
        double smallest = 1.0;
        for (long i = 0; i < (long) (600.0 * fs); ++i)
        {
            const double y = d.process (0.0, gl, 1.0, 0.0);
            if (y != 0.0) { zeroAt = -1; smallest = std::fmin (smallest, std::fabs (y)); }
            else if (zeroAt < 0) zeroAt = i;
        }
        std::snprintf (line, sizeof line, "after noise, cutoff 20 Hz, res 1, 12 stages: output reaches exact 0 after %.1f s (ringSeconds %.1f s), "
                       "smallest nonzero output %.1e (no denormal ever leaves the core)", zeroAt / fs, PhaseChain::ringSeconds (1, 3, 20.0, 1.0, fs), smallest);
        check (zeroAt > 0 && smallest >= std::numeric_limits<double>::min(), line);
    }

    //==========================================================================================================
    std::printf ("\n10. Speed (ns per sample, 192 kHz, cutoff modulated every sample)\n");
    {
        const double fs = 192000.0;
        const int len = 4000000;
        std::vector<double> in ((size_t) len), gs ((size_t) len);
        Noise n;
        for (int i = 0; i < len; ++i) { in[(size_t) i] = 0.3 * n.next(); gs[(size_t) i] = PhaseChain::coefficient (500.0 + 400.0 * std::sin (i * 1e-4), fs); }
        auto time = [&] (PhaseChain& c, bool silence, bool fadeLoop, double gFixed = 0.0) -> double
        {
            double sink = 0.0;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < len; ++i)
            {
                if (fadeLoop && ! c.fading()) c.select (1, c.slope() == 0 ? 3 : 0);
                sink += c.process (silence ? 0.0 : in[(size_t) i], gFixed > 0.0 ? gFixed : gs[(size_t) i], silence ? 1.0 : 0.8, 0.0);
            }
            const auto t1 = std::chrono::steady_clock::now();
            if (sink == 12345.678) std::printf (" ");
            return std::chrono::duration<double, std::nano> (t1 - t0).count() / len;
        };
        PhaseChain c4 = makeCore (fs, 1, 0), c12 = makeCore (fs, 1, 3), cf = makeCore (fs, 1, 0);
        const double t4 = time (c4, false, false), t12 = time (c12, false, false), tf = time (cf, false, true);
        std::printf ("  4 stages %.2f ns, 12 stages %.2f ns, permanently fading between 4 and 12 stages (16 run) %.2f ns\n", t4, t12, tf);
        {
            // res moving every sample: feedback and output gain recomputed each sample (pow and sqrt)
            PhaseChain cm = makeCore (fs, 1, 0);
            double sink = 0.0;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < len; ++i)
                sink += cm.process (in[(size_t) i], gs[(size_t) i], 0.5 + 0.5 * std::sin (i * 1e-3), 0.0);
            const auto t1 = std::chrono::steady_clock::now();
            if (sink == 12345.678) std::printf (" ");
            std::printf ("  4 stages with res moving every sample (feedback and output gain recomputed each sample, the sine for res included): %.2f ns\n",
                         std::chrono::duration<double, std::nano> (t1 - t0).count() / len);
        }
        // silence after a signal: the states decay towards the denormal range, then are cleared
        PhaseChain s = makeCore (fs, 1, 3);
        const double gl = PhaseChain::coefficient (20.0, fs);
        for (int i = 0; i < 20000; ++i) s.process (n.next(), gl, 1.0, 0.0);
        double tSilence = 0.0, tSilenceMax = 0.0;
        for (int k = 0; k < 30; ++k)
        {
            const double t = time (s, true, false, gl);
            tSilence += t / 30.0;
            tSilenceMax = std::fmax (tSilenceMax, t);
        }
        std::snprintf (line, sizeof line, "12 stages in silence after a signal (cutoff 20 Hz, res 1, 120 million samples: the decay until the "
                       "states are cleared below 1e-25, then exact silence): mean %.2f ns, slowest block of 4 million %.2f ns (with signal %.2f ns)", tSilence, tSilenceMax, t12);
        check (tSilenceMax < 3.0 * t12, line);
    }

    std::printf ("\n%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
