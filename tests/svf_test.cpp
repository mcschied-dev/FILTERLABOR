// Test of the soft state variable filter (Source/StateVariable.h).
//   clang++ -std=c++20 -O2 -Wall -Wextra -I Source tests/svf_test.cpp -o build/filter/svf_test && ./build/filter/svf_test
//
// Three references (review docs/codex-filtermodelle-2026-12-22.md, section 5.1):
//   A  the closed small signal formula with the warping of the trapezoidal rule (StateVariable::magnitude),
//   B  the same TPT equation solved to convergence (class Converged below, Newton until the residual is rounding),
//   C  the differential equation itself, solved with Runge-Kutta 4 at 1.536 MHz (class Ode below, checked against
//      3.072 MHz), as tests/compare_test.cpp does for the ladder.
// The filter runs at 4 times the host rate: 176.4, 192, 384 and 768 kHz are measured.
#include "../Source/StateVariable.h"
#include <chrono>
#include <cstdint>
#include <limits>
#include <cstdio>
#include <vector>

using namespace fmodel;

static const double PI = 3.14159265358979323846;
static const double refRate = 1536000.0;
static const double rates[4] = { 176400.0, 192000.0, 384000.0, 768000.0 };
static int fails = 0;
static char line[512];

static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (! ok) ++fails;
}

static double dB (double x)                     { return 20.0 * std::log10 (std::fabs (x) + 1e-300); }
static double cents (double f, double ref)       { return 1200.0 * std::log2 (f / ref); }

struct CellDef { int type, slope; };
static const CellDef cells[8] = { { lowPass, 1 }, { bandPass, 1 }, { highPass, 1 }, { notch, 1 },
                                  { lowPass, 3 }, { bandPass, 3 }, { highPass, 3 }, { notch, 3 } };
static const char* name (const CellDef& c)
{
    static const char* const n[2][4] = { { "LP 12", "BP 12", "HP 12", "Notch 12" }, { "LP 24", "BP 24", "HP 24", "Notch 24" } };
    return n[c.slope == 3 ? 1 : 0][c.type];
}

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

//==============================================================================================================
// Reference C: the model equation with Runge-Kutta 4. Section 1 nonlinear, the four second sections linear, each fed
// with its type of section 1, the input linearly interpolated within a step as in tests/compare_test.cpp.
struct Ode
{
    static constexpr int N = 10;   // b, l, then b2 and l2 of the second sections LP, BP, HP, Notch

    Ode (double rate, double fc, double q, double s) : h (1.0 / rate), wc (2.0 * PI * fc), qq (q), sat (s), root (std::sqrt (s)) {}

    void setCutoff (double fc)      { wc = 2.0 * PI * fc; }
    double T (double b) const       { return sat <= 0.0 ? b : std::tanh (root * b) / root; }

    /** Inputs of the four second sections for state y and input x. */
    void feeds (const double* y, double x, double* u) const
    {
        const double hp = x - y[1] - StateVariable::d0 * y[0] + qq * T (y[0]);
        u[0] = y[1];
        u[1] = StateVariable::d0 * y[0];
        u[2] = hp;
        u[3] = hp + y[1];
    }

    void derivative (const double* y, double x, double* d) const
    {
        double u[4];
        feeds (y, x, u);
        d[0] = wc * u[2];
        d[1] = wc * y[0];
        for (int k = 0; k < 4; ++k)
        {
            const double b2 = y[2 + 2 * k], l2 = y[3 + 2 * k];
            d[2 + 2 * k] = wc * (u[k] - l2 - StateVariable::d2 * b2);
            d[3 + 2 * k] = wc * b2;
        }
    }

    void tick (double in)
    {
        const double mid = 0.5 * (last + in);
        double k1[N], k2[N], k3[N], k4[N], t[N];
        derivative (y, last, k1);
        for (int i = 0; i < N; ++i) t[i] = y[i] + 0.5 * h * k1[i];
        derivative (t, mid, k2);
        for (int i = 0; i < N; ++i) t[i] = y[i] + 0.5 * h * k2[i];
        derivative (t, mid, k3);
        for (int i = 0; i < N; ++i) t[i] = y[i] + h * k3[i];
        derivative (t, in, k4);
        for (int i = 0; i < N; ++i) y[i] += h / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
        last = in;
    }

    double output (int type, int slope) const
    {
        double u[4];
        feeds (y, last, u);
        if (slope == 3)
        {
            const double b2 = y[2 + 2 * type], l2 = y[3 + 2 * type], h2 = u[type] - l2 - StateVariable::d2 * b2;
            switch (type)
            {
                case bandPass: return StateVariable::d2 * b2;
                case highPass: return h2;
                case notch:    return h2 + l2;
                default:       return l2;
            }
        }
        return u[type];   // LP: l, BP: d0 b, HP: h, Notch: h + l
    }

    double y[N] = {};
    double h, wc, qq, sat, root, last = 0.0;
};

//==============================================================================================================
// Reference B and the solver comparison: the first section alone, the same TPT equation, with a selectable solver.
struct Converged
{
    enum Solver { newton, secant, full };
    Solver solver = full;
    int passes = 2;
    double zb = 0.0, zl = 0.0, sigma = 1.0, b = 0.0, l = 0.0, h = 0.0, res = 0.0;

    double process (double x, double g, double q, double sat)
    {
        const double root = std::sqrt (sat), d0 = StateVariable::d0;
        auto T = [&] (double v) { return sat <= 0.0 ? v : std::tanh (root * v) / root; };
        const double A = 1.0 + g * d0 + g * g, gq = g * q, C = zb + g * (x - zl);
        double bb = C / (A - gq * sigma), t = sigma * bb;
        if (solver == secant)
            for (int it = 0; it < passes; ++it)
            {
                const double tv = T (bb);
                const double sg = std::fabs (bb) > 1e-30 ? tv / bb : 1.0;
                bb = C / (A - gq * sg);
                t = sg * bb;
            }
        else
            for (int it = 0; it < (solver == full ? 60 : passes); ++it)
            {
                const double tv = T (bb), dv = 1.0 - sat * tv * tv;
                const double bn = bb - (A * bb - gq * tv - C) / (A - gq * dv);
                t = tv + dv * (bn - bb);
                const bool done = std::fabs (bn - bb) <= 1e-16 * std::fabs (bn);
                bb = bn;
                if (solver == full && done) { t = T (bb); break; }
            }
        res = A * bb - gq * T (bb) - C;
        const double sg = std::fabs (bb) > 1e-30 ? t / bb : 1.0;
        sigma = sg < 0.0 ? 0.0 : (sg > 1.0 ? 1.0 : sg);
        b = bb;
        l = zl + g * b;
        h = x - l - d0 * b + q * t;
        zb = 2.0 * b - zb;
        zl = 2.0 * l - zl;
        return l;
    }
};

//==============================================================================================================
// Small signal measurements

/** Gain at f from the impulse response (input 1e-4, so the resonance path stays linear to 1e-9). */
struct ImpulseResponse
{
    std::vector<double> h;
    double fs = 0.0;
    double gain (double f) const
    {
        const std::complex<double> w = std::polar (1.0, -2.0 * PI * f / fs);
        std::complex<double> p (1.0, 0.0), sum (0.0, 0.0);
        for (double v : h) { sum += v * p; p *= w; }
        return std::abs (sum);
    }
};

static ImpulseResponse impulse (const CellDef& c, double fc, double res, double sat, double fs)
{
    StateVariable f; f.setIterations (2);
    const double g = LadderFilter::coefficient (fc, fs);
    const double ring = StateVariable::ringSeconds (fc, res, sat, fs);
    ImpulseResponse r; r.fs = fs;
    r.h.resize ((size_t) ((0.02 + 14.0 * ring) * fs));
    for (size_t i = 0; i < r.h.size(); ++i)
    {
        f.process (i == 0 ? 1e-4 : 0.0, g, res, sat);
        r.h[i] = f.output (c.type, c.slope) * 1e4;
    }
    return r;
}

/** Amplitude of the fundamental at f for a settled sine of amplitude level, relative to level (Hann demodulation).
    rmsRatio gets output RMS over input RMS in the measured part (all harmonics). */
template <class Step>
static double sineGain (Step&& step, double f, double fs, double level, double settle, double* rmsRatio = nullptr)
{
    const int skip = (int) (settle * fs);
    const int m = (int) (std::fmax (0.25, 20.0 / f) * fs);
    double re = 0.0, im = 0.0, wsum = 0.0, yy = 0.0;
    const double w = 2.0 * PI * f / fs;
    for (int i = 0; i < skip + m; ++i)
    {
        const double y = step (level * std::sin (w * i));
        if (i >= skip)
        {
            const int n = i - skip;
            const double win = 0.5 - 0.5 * std::cos (2.0 * PI * (n + 0.5) / m);
            re += win * y * std::cos (w * i);
            im += win * y * std::sin (w * i);
            wsum += win;
            yy += y * y;
        }
    }
    if (rmsRatio != nullptr)
        *rmsRatio = std::sqrt (yy / m) / (level / std::sqrt (2.0));
    return 2.0 * std::sqrt (re * re + im * im) / wsum / level;
}

/** Highest value of a gain function between lo and hi (log grid, then golden section). */
template <class Fn>
static double peakOf (Fn&& gain, double lo, double hi, double* where = nullptr)
{
    double best = 0.0, bestF = lo;
    for (int i = 0; i <= 400; ++i)
    {
        const double f = lo * std::pow (hi / lo, i / 400.0);
        const double v = gain (f);
        if (v > best) { best = v; bestF = f; }
    }
    double a = bestF * std::pow (hi / lo, -1.0 / 400.0), b = bestF * std::pow (hi / lo, 1.0 / 400.0);
    for (int i = 0; i < 60; ++i)
    {
        const double m1 = a + (b - a) / 3.0, m2 = b - (b - a) / 3.0;
        if (gain (m1) < gain (m2)) a = m1; else b = m2;
    }
    if (where != nullptr) *where = 0.5 * (a + b);
    return gain (0.5 * (a + b));
}

//==============================================================================================================
// Large signal: self oscillation and drive, for the filter and the reference with the same interface

struct Osc { double hz = 0.0, amp = 0.0, settle = 0.0; bool finite = true, swings = false; };

/** Tiny defined start (review 5.4): a kick of 1e-4 for 0.2 ms, then silence. Frequency from the zero crossings and
    amplitude (RMS times sqrt 2) in the last 0.5 s of total seconds. Settle time: the moment after which the peak of
    every window of one period stays within 1 dB of the last one (growth from 1e-4 included). */
template <class Tick>
static Osc selfOscillation (Tick&& tick, double fs, double fc, double total)
{
    const long n = (long) (total * fs), measureFrom = n - (long) (0.5 * fs);
    const long kick = (long) (0.0002 * fs), period = std::max (1L, (long) std::lround (fs / fc));
    Osc r;
    double prev = 0.0, first = -1.0, last = -1.0, sq = 0.0;
    long count = 0;
    std::vector<double> windows;
    double wpeak = 0.0;
    for (long i = 0; i < n; ++i)
    {
        const double y = tick (i < kick ? 1e-4 : 0.0);
        if (! std::isfinite (y) || std::fabs (y) > 1e6) { r.finite = false; return r; }
        wpeak = std::fmax (wpeak, std::fabs (y));
        if ((i + 1) % period == 0) { windows.push_back (wpeak); wpeak = 0.0; }
        if (i >= measureFrom)
        {
            sq += y * y;
            if (prev <= 0.0 && y > 0.0)
            {
                const double t = (double) (i - 1) + prev / (prev - y);
                if (first < 0.0) first = t;
                last = t;
                ++count;
            }
        }
        prev = y;
    }
    r.amp = std::sqrt (2.0 * sq / (double) (n - measureFrom));
    r.swings = count >= 3 && r.amp > 1e-3;
    if (r.swings)
    {
        r.hz = (double) (count - 1) * fs / (last - first);
        const double finalPeak = windows.empty() ? 0.0 : windows.back();
        long lastOut = -1;
        for (size_t k = 0; k < windows.size(); ++k)
            if (std::fabs (dB (windows[k] / finalPeak)) > 1.0) lastOut = (long) k;
        r.settle = (double) ((lastOut + 1) * period) / fs;
    }
    return r;
}

struct Tone { double gainDb = 0.0, thd = 0.0; bool finite = true; };

/** Sine of frequency f with amplitude level, settled for 0.3 s, then fundamental and THD (harmonics to 20 kHz)
    over 0.2 s with a Hann window. */
template <class Tick>
static Tone driveTone (Tick&& tick, double fs, double f, double level)
{
    const long settle = (long) (0.3 * fs), m = (long) (0.2 * fs);
    const int harmonics = std::min (40, (int) (20000.0 / f));
    std::vector<double> re ((size_t) harmonics + 1, 0.0), im ((size_t) harmonics + 1, 0.0);
    double wsum = 0.0;
    Tone r;
    const double w = 2.0 * PI * f / fs;
    for (long i = 0; i < settle + m; ++i)
    {
        const double y = tick (level * std::sin (w * (double) i));
        if (! std::isfinite (y) || std::fabs (y) > 1e6) { r.finite = false; return r; }
        if (i >= settle)
        {
            const double win = 0.5 - 0.5 * std::cos (2.0 * PI * ((double) (i - settle) + 0.5) / (double) m);
            wsum += win;
            for (int k = 1; k <= harmonics; ++k)
            {
                re[(size_t) k] += win * y * std::cos (k * w * (double) i);
                im[(size_t) k] += win * y * std::sin (k * w * (double) i);
            }
        }
    }
    double fundamental = 0.0, rest = 0.0;
    for (int k = 1; k <= harmonics; ++k)
    {
        const double a = 2.0 * std::hypot (re[(size_t) k], im[(size_t) k]) / wsum;
        if (k == 1) fundamental = a; else rest += a * a;
    }
    r.gainDb = dB (fundamental / level);
    r.thd = 100.0 * std::sqrt (rest) / std::fmax (fundamental, 1e-300);
    return r;
}

//==============================================================================================================
int main()
{
    const double sqrt2 = StateVariable::d0;

    //==========================================================================================================
    // 0) The choices: damping at res 0, the second section, band pass level, notch
    std::printf ("0) Choices\n\n");
    {
        // a) Low pass 12 for both candidate dampings at res 0 (closed formula, analog, w = f / fc)
        const double ws[] = { 0.25, 0.5, 0.71, 1.0, 1.41, 2.0, 4.0 };
        std::printf ("a) LP 12 at res 0, gain in dB at f / fc =");
        for (double w : ws) std::printf (" %6.2f", w);
        std::printf ("\n");
        for (double dd : { 2.0, sqrt2 })
        {
            std::printf ("   d0 = %.3f (Q %.3f)                     ", dd, 1.0 / dd);
            for (double w : ws) std::printf (" %+6.2f", dB (1.0 / std::abs (std::complex<double> (1.0 - w * w, dd * w))));
            std::printf ("\n");
        }
        // resonance mapping q = res (d0 - 0.05 + 0.15 sat) for both, peak of LP 12
        std::printf ("   resonance mapping, LP 12 peak in dB (sat 0 / sat 1):\n   res   ");
        const double resList[] = { 0.1, 0.25, 0.5, 0.75, 0.9, 1.0 };
        for (double r : resList) std::printf ("      %4.2f     ", r);
        std::printf ("\n");
        for (double dd : { 2.0, sqrt2 })
        {
            std::printf ("   d0 %.3f", dd);
            for (double r : resList)
            {
                double v[2];
                for (int s = 0; s < 2; ++s)
                {
                    const double d = dd - r * (dd - 0.05 + 0.15 * s);
                    v[s] = d <= 0.0 ? 999.0 : dB (peakOf ([&] (double w) { return 1.0 / std::abs (std::complex<double> (1.0 - w * w, d * w)); }, 0.01, 2.0));
                }
                if (v[1] > 900.0) std::printf ("  %+5.2f/ self ", v[0]);
                else              std::printf ("  %+5.2f/%+5.2f ", v[0], v[1]);
            }
            std::printf ("\n");
        }

        // b) The second section for LP 24 at res 0 (closed formula): peak, gain at fc, -3 dB point, distance to a
        //    fourth order Butterworth below fc
        std::printf ("\nb) LP 24 at res 0 with first section d0 and second section d2 (closed formula):\n");
        auto bw4 = [] (double w) { const std::complex<double> p (0.0, w);
                                   return 1.0 / std::abs ((p * p + 1.8477590650225735 * p + 1.0) * (p * p + 0.7653668647301796 * p + 1.0)); };
        for (double dd : { sqrt2, 2.0 })
            for (double e : { 2.0, sqrt2, 1.2, 1.0, 0.7653668647301796 })
            {
                auto lp24 = [&] (double w) { const std::complex<double> p (0.0, w);
                                             return 1.0 / std::abs ((p * p + dd * p + 1.0) * (p * p + e * p + 1.0)); };
                double dev = 0.0, w3 = 0.0;
                for (int i = 0; i <= 2000; ++i)
                {
                    const double w = 0.01 * std::pow (100.0, i / 2000.0);
                    dev = std::fmax (dev, std::fabs (dB (lp24 (w) / bw4 (w))));
                    if (w3 == 0.0 && dB (lp24 (w)) < -3.0103) w3 = w;
                }
                std::printf ("   d0 %.3f d2 %.3f: peak %+6.3f dB, at fc %+6.2f dB, -3 dB at %.3f fc, largest distance to Butterworth 4 below fc %.2f dB\n",
                             dd, e, dB (peakOf (lp24, 0.01, 2.0)), dB (lp24 (1.0)), w3, dev);
            }
        std::printf ("   chosen: d0 = sqrt 2, d2 = sqrt 2 (see the header comment)\n");

        // c) Measured curves of the chosen filter at 192 kHz, cutoff 1 kHz, sat 1
        std::printf ("\nc) Measured curves (impulse response, 192 kHz, cutoff 1 kHz, sat 1), gain in dB at f / fc =");
        for (double w : ws) std::printf (" %6.2f", w);
        std::printf ("\n");
        for (const CellDef& c : cells)
            for (double res : { 0.0, 0.5, 0.9 })
            {
                const auto ir = impulse (c, 1000.0, res, 1.0, 192000.0);
                std::printf ("   %-8s res %.1f                                                    ", name (c), res);
                for (double w : ws) std::printf (" %+6.2f", dB (ir.gain (1000.0 * w)));
                std::printf ("\n");
            }

        // distance of the measured LP 24 at res 0 from a fourth order Butterworth (warped like the filter)
        {
            const auto ir = impulse ({ lowPass, 3 }, 1000.0, 0.0, 1.0, 192000.0);
            double dev = 0.0, w3 = 0.0;
            const double g = LadderFilter::coefficient (1000.0, 192000.0);
            for (int i = 0; i <= 400; ++i)
            {
                const double f = 10.0 * std::pow (100.0, i / 400.0);
                const double w = std::tan (PI * f / 192000.0) / g;
                dev = std::fmax (dev, std::fabs (dB (ir.gain (f) / bw4 (w))));
                if (w3 == 0.0 && dB (ir.gain (f)) < -3.0103) w3 = f;
            }
            std::printf ("   LP 24 at res 0 measured: -3 dB at %.1f Hz, largest distance to Butterworth 4 below fc %.2f dB\n", w3, dev);
        }

        // d) Peak heights of both slopes at res 0.5 and 0.9 (and band pass at res 0), sat 0 and 1
        std::printf ("\nd) Peak gain in dB (and where, f / fc), 192 kHz, cutoff 1 kHz, measured:\n");
        for (int type : { (int) lowPass, (int) bandPass, (int) highPass })
            for (int slope : { 1, 3 })
            {
                const CellDef c { type, slope };
                std::printf ("   %-6s", name (c));
                for (double sat : { 0.0, 1.0 })
                    for (double res : { 0.0, 0.5, 0.9 })
                    {
                        const auto ir = impulse (c, 1000.0, res, sat, 192000.0);
                        double at = 0.0;
                        const double pk = peakOf ([&] (double f) { return ir.gain (f); }, 100.0, 10000.0, &at);
                        std::printf ("  sat %.0f res %.1f %+6.2f (%.3f)", sat, res, dB (pk), at / 1000.0);
                    }
                std::printf ("\n");
            }

        // e) Notch: depth and width at small signal, depth at input levels 1 and 4 at res 0.7
        std::printf ("\ne) Notch, 192 kHz, cutoff 1 kHz, sat 1:\n");
        for (int slope : { 1, 3 })
        {
            const CellDef c { notch, slope };
            for (double res : { 0.0, 0.7 })
            {
                const auto ir = impulse (c, 1000.0, res, 1.0, 192000.0);
                auto edge = [&] (double a, double b)   // -3 dB point between a (inside) and b (outside)
                {
                    for (int i = 0; i < 60; ++i) { const double m = std::sqrt (a * b); (dB (ir.gain (m)) < -3.0103 ? a : b) = m; }
                    return std::sqrt (a * b);
                };
                const double lo = edge (1000.0, 10.0), hi = edge (1000.0, 50000.0);
                StateVariable f;
                const double g = LadderFilter::coefficient (1000.0, 192000.0);
                const double depth = sineGain ([&] (double x) { f.process (x, g, res, 1.0); return f.output (notch, slope); }, 1000.0, 192000.0, 1e-4, 0.3);
                std::printf ("   %-8s res %.1f small signal: depth %.1f dB, -3 dB points %.1f Hz and %.1f Hz (%.2f octaves)\n",
                             name (c), res, dB (depth), lo, hi, std::log2 (hi / lo));
            }
            // At fc the fundamental of h + l = (D / wc + wc / D) b vanishes for any b, so the fundamental stays
            // cancelled even with the nonlinear resonance path: the notch fills with harmonics of b only.
            for (double sat : { 1.0, 0.5 })
                for (double level : { 0.25, 1.0, 4.0 })
                {
                    StateVariable f;
                    const double g = LadderFilter::coefficient (1000.0, 192000.0);
                    double rms = 0.0;
                    const double fund = sineGain ([&] (double x) { f.process (x, g, 0.7, sat); return f.output (notch, slope); }, 1000.0, 192000.0, level, 0.3, &rms);
                    std::printf ("   %-8s res 0.7 sat %.1f input level %4.2f at fc: fundamental %.1f dB, whole output (with harmonics) %.1f dB\n", name (c), sat, level, dB (fund), dB (rms));
                }
        }
    }

    //==========================================================================================================
    // 1) Small signal gain of the eight cells against magnitude()
    std::printf ("\n1) Small signal\n");
    {
        // sine at 192 kHz, cutoff 1 kHz, sat 1
        double worst = 0.0, notchDepth = -999.0;
        for (const CellDef& c : cells)
            for (double res : { 0.0, 0.5, 0.9 })
            {
                const double fs = 192000.0, fc = 1000.0, g = LadderFilter::coefficient (fc, fs);
                for (int k = 0; k < 8; ++k)
                {
                    const double f = fc * std::pow (2.0, -2.0 + k * 4.0 / 7.0);
                    StateVariable sv;
                    const double settle = 0.05 + 12.0 * StateVariable::ringSeconds (fc, res, 1.0, fs);
                    const double m = sineGain ([&] (double x) { sv.process (x, g, res, 1.0); return sv.output (c.type, c.slope); }, f, fs, 1e-4, settle);
                    const double t = StateVariable::magnitude (c.type, c.slope, f, fc, res, 1.0, fs);
                    if (t > 1e-3) worst = std::fmax (worst, std::fabs (dB (m / t)));
                }
                if (c.type == notch)
                {
                    StateVariable sv;
                    const double depth = sineGain ([&] (double x) { sv.process (x, g, res, 1.0); return sv.output (notch, c.slope); }, fc, fs, 1e-4, 0.05 + 12.0 * StateVariable::ringSeconds (fc, res, 1.0, fs));
                    notchDepth = std::fmax (notchDepth, dB (depth));
                }
            }
        std::snprintf (line, sizeof line, "1a. sines (192 kHz, cutoff 1 kHz, res 0, 0.5, 0.9, eight frequencies fc/4 to 4 fc): every cell on magnitude() within 0.05 dB (largest %.5f dB)", worst);
        check (worst < 0.05, line);
        std::snprintf (line, sizeof line, "1b. notch depth at the centre below -60 dB in both slopes (deepest is %.1f dB)", notchDepth);
        check (notchDepth < -60.0, line);

        // impulse responses: every rate, cutoff 20 Hz, 1 kHz, 20 kHz, res 0, 0.5, 0.9, sat 0 and 1
        double worstIr = 0.0;
        for (double fs : rates)
            for (double fc : { 20.0, 1000.0, 20000.0 })
                for (double sat : { 0.0, 1.0 })
                    for (double res : { 0.0, 0.5, 0.9 })
                        for (const CellDef& c : cells)
                        {
                            const auto ir = impulse (c, fc, res, sat, fs);
                            for (int k = 0; k < 8; ++k)
                            {
                                const double f = fc * std::pow (2.0, -2.0 + k * 4.0 / 7.0);
                                if (f > 0.45 * fs) continue;
                                const double t = StateVariable::magnitude (c.type, c.slope, f, fc, res, sat, fs);
                                if (t > 1e-3) worstIr = std::fmax (worstIr, std::fabs (dB (ir.gain (f) / t)));
                            }
                        }
        std::snprintf (line, sizeof line, "1c. impulse responses at 176.4, 192, 384, 768 kHz, cutoff 20 Hz, 1 kHz, 20 kHz, sat 0 and 1: on magnitude() within 0.05 dB (largest %.5f dB)", worstIr);
        check (worstIr < 0.05, line);

        // sat 0 at full resonance stays below self oscillation, and ringSeconds is finite there
        bool decays = true;
        for (double fs : rates)
            for (double fc : { 20.0, 1000.0, 20000.0 })
            {
                StateVariable sv; const double g = LadderFilter::coefficient (fc, fs);
                const double ring = StateVariable::ringSeconds (fc, 1.0, 0.0, fs);
                const long n = (long) ((0.01 + 6.0 * ring) * fs);
                double early = 0.0, late = 0.0;
                for (long i = 0; i < n; ++i)
                {
                    sv.process (i == 0 ? 1.0 : 0.0, g, 1.0, 0.0);
                    const double y = std::fabs (sv.output (lowPass, 1));
                    if (i < n / 6) early = std::fmax (early, y);
                    if (i > n - n / 6) late = std::fmax (late, y);
                }
                decays = decays && std::isfinite (ring) && late < 1e-4 * early;
            }
        check (decays, "1d. sat 0, res 1: no self oscillation at any rate and cutoff (the ring decays by more than 80 dB within 6 predicted T60)");

        // sat towards 0 joins the linear path continuously (review 5.2: the range 0 to 0.01 deserves attention)
        {
            double diff = 0.0, satMeter = 0.0;
            for (double sat : { 1e-12, 1e-9, 1e-6 })
            {
                StateVariable a, b; Noise nz;
                const double g = LadderFilter::coefficient (1000.0, 192000.0);
                double d = 0.0;
                for (int i = 0; i < 192000; ++i)
                {
                    const double x = nz.next();
                    a.process (x, g, 0.9, sat); b.process (x, g, 0.9, 0.0);
                    for (const CellDef& c : cells) d = std::fmax (d, std::fabs (a.output (c.type, c.slope) - b.output (c.type, c.slope)));
                    satMeter = std::fmax (satMeter, a.stageSaturation (0));
                }
                std::printf ("    sat %.0e against sat 0, noise level 1, res 0.9: largest difference %.3e\n", sat, d);
                if (sat < 1e-8) diff = std::fmax (diff, d);
            }
            std::snprintf (line, sizeof line, "1e. sat 1e-9 and below gives the linear filter within 1e-6 (largest %.2e), stage meter %.2e", diff, satMeter);
            check (diff < 1e-6, line);
        }

        // magnitude() at and beyond the threshold of self oscillation: the damping floor keeps the drawn peak finite
        {
            double highest = 0.0;
            for (double res : { 0.934, 0.97, 1.0 })
            {
                std::printf ("    magnitude peak at sat 1, res %.3f, 192 kHz, cutoff 1 kHz:", res);
                for (const CellDef& c : cells)
                {
                    if (c.type == notch) continue;
                    const double pk = peakOf ([&] (double f) { return StateVariable::magnitude (c.type, c.slope, f, 1000.0, res, 1.0, 192000.0); }, 100.0, 10000.0);
                    std::printf (" [%s %+.1f dB]", name (c), dB (pk));
                    if (c.type == lowPass && c.slope == 1) highest = std::fmax (highest, dB (pk));
                }
                std::printf ("\n");
            }
            std::snprintf (line, sizeof line, "1f. magnitude() stays bounded at and above the threshold of self oscillation (LP 12 peak %.1f dB, between 34 and 37 dB)", highest);
            check (highest > 34.0 && highest < 37.0, line);
        }
    }

    //==========================================================================================================
    // 2) Against the reference
    std::printf ("\n2) Against the Runge-Kutta reference of the model equation (%.3f MHz)\n", refRate / 1e6);
    {
        // a) Is the reference converged? Same runs at twice its rate.
        {
            const double q = sqrt2 + 0.1;
            Ode a (refRate, 8000.0, q, 1.0), b (2.0 * refRate, 8000.0, q, 1.0);
            const Osc oa = selfOscillation ([&] (double x) { a.tick (x); return a.output (lowPass, 1); }, refRate, 8000.0, 1.0);
            const Osc ob = selfOscillation ([&] (double x) { b.tick (x); return b.output (lowPass, 1); }, 2.0 * refRate, 8000.0, 1.0);
            Ode c (refRate, 1000.0, StateVariable::feedback (0.3, 1.0), 1.0), d (2.0 * refRate, 1000.0, StateVariable::feedback (0.3, 1.0), 1.0);
            const Tone tc = driveTone ([&] (double x) { c.tick (x); return c.output (lowPass, 1); }, refRate, 220.0, 16.0);
            const Tone td = driveTone ([&] (double x) { d.tick (x); return d.output (lowPass, 1); }, 2.0 * refRate, 220.0, 16.0);
            std::printf ("2a. reference at 1.536 against 3.072 MHz: self oscillation 8 kHz %+.4f cents, %+.5f dB, drive 16 at 220 Hz fundamental %+.5f dB, THD %+.5f points\n",
                         cents (oa.hz, ob.hz), dB (oa.amp / ob.amp), tc.gainDb - td.gainDb, tc.thd - td.thd);
            check (std::fabs (cents (oa.hz, ob.hz)) < 0.05 && std::fabs (dB (oa.amp / ob.amp)) < 0.005 && std::fabs (tc.gainDb - td.gainDb) < 0.005
                   && std::fabs (tc.thd - td.thd) < 0.01, "2a. the reference itself has converged (doubling its rate changes it by less than a tenth of the tolerances)");
        }

        // b) Small signal resonance peak frequency, LP 12 and LP 24, res 0.5 and 0.9, against the reference
        {
            double worst = 0.0, worstBroad = 0.0;
            std::printf ("2b. resonance peak (impulse response, 1e-4), cents against the reference:\n");
            for (double fs : { 176400.0, 192000.0, 768000.0 })
            {
                std::printf ("    %.1f kHz:", fs / 1000.0);
                for (double fc : { 100.0, 1000.0, 8000.0, 20000.0 })
                    for (double res : { 0.5, 0.9 })
                        for (int slope : { 1, 3 })
                        {
                            const double ring = StateVariable::ringSeconds (fc, res, 1.0, fs);
                            Ode o (refRate, fc, StateVariable::feedback (res, 1.0), 1.0);
                            ImpulseResponse ref; ref.fs = refRate; ref.h.resize ((size_t) ((0.02 + 14.0 * ring) * refRate));
                            for (size_t i = 0; i < ref.h.size(); ++i) { o.tick (i == 0 ? 1e-4 * refRate / fs : 0.0); ref.h[i] = o.output (lowPass, slope) * 1e4 * fs / refRate; }
                            // the reference interpolates its input linearly: a one sample pulse of the filter is a
                            // triangle there, the same area. Compare the peak positions only.
                            const auto ir = impulse ({ lowPass, slope }, fc, res, 1.0, fs);
                            double at = 0.0, atRef = 0.0;
                            peakOf ([&] (double f) { return ir.gain (f); }, 0.3 * fc, 2.0 * fc, &at);
                            peakOf ([&] (double f) { return ref.gain (f); }, 0.3 * fc, 2.0 * fc, &atRef);
                            std::printf (" [%.0f Hz res %.1f %s %+.2f]", fc, res, slope == 1 ? "12" : "24", cents (at, atRef));
                            double& slot = res > 0.8 ? worst : worstBroad;
                            slot = std::fmax (slot, std::fabs (cents (at, atRef)));
                        }
                std::printf ("\n");
            }
            // The broad peak at res 0.5 lies below fc (0.89 fc for LP 12, 0.77 fc for LP 24), where the trapezoidal rule
            // warps the frequency axis: tan(pi f / fs) / tan(pi fc / fs) is not f / fc. Only fc itself is prewarped.
            std::printf ("    largest deviation of the broad peaks at res 0.5 (frequency warping, printed only): %.2f cents\n", worstBroad);
            std::snprintf (line, sizeof line, "2b. resonance peak at res 0.9 within 2 cents of the reference at 176.4, 192, 768 kHz, cutoff to 20 kHz (largest %.3f cents)", worst);
            check (worst < 2.0, line);

            // the broad peak at res 0.5 sits where the warped prediction puts it
            double worstWarped = 0.0;
            std::printf ("2b. broad peak at res 0.5, sat 1, measured against the peak of magnitude(), cents:");
            for (double fs : { 176400.0, 768000.0 })
                for (double fc : { 1000.0, 10000.0 })
                    for (CellDef c : { CellDef { lowPass, 1 }, CellDef { lowPass, 3 }, CellDef { highPass, 1 }, CellDef { highPass, 3 } })
                    {
                        const auto ir = impulse (c, fc, 0.5, 1.0, fs);
                        const double hi = std::fmin (3.0 * fc, 0.45 * fs);
                        double at = 0.0, atM = 0.0;
                        peakOf ([&] (double f) { return ir.gain (f); }, 0.3 * fc, hi, &at);
                        peakOf ([&] (double f) { return StateVariable::magnitude (c.type, c.slope, f, fc, 0.5, 1.0, fs); }, 0.3 * fc, hi, &atM);
                        std::printf (" [%.1f kHz %.0f Hz %s %+.4f]", fs / 1000.0, fc, name (c), cents (at, atM));
                        worstWarped = std::fmax (worstWarped, std::fabs (cents (at, atM)));
                    }
            std::printf ("\n");
            std::snprintf (line, sizeof line, "2b. broad peak at res 0.5 within 0.5 cents of the warped prediction of magnitude() at 176.4 and 768 kHz, cutoff 1 and 10 kHz (largest %.4f cents)", worstWarped);
            check (worstWarped < 0.5, line);
        }

        // c) Self oscillation: limit cycle at q = d0 + 0.1 (the feedback of res 1 at sat 1) for sat 1, 0.5, 0.1, and
        //    with the mapping of process() at res 1
        {
            double worstCents = 0.0, worstDb = 0.0;
            bool bounded = true;
            std::printf ("2c. self oscillation, LP 12, start from 1e-4: reference (frequency in cents against the cutoff, amplitude, settle time),\n"
                         "    then the filter against the reference at 192 kHz with 1, 2, 3 passes and at 176.4 and 768 kHz with 2 passes\n");
            struct OscCase { int mode; double sat; };
            for (const OscCase oc : { OscCase { 0, 1.0 }, OscCase { 0, 0.5 }, OscCase { 0, 0.1 }, OscCase { 1, 0.5 }, OscCase { 1, 0.1 }, OscCase { 1, 0.0 } })
                for (double fc : { 100.0, 1000.0, 8000.0, 20000.0 })
                {
                    const double sat = oc.sat;
                    const double q = oc.mode == 0 ? sqrt2 + 0.1 : StateVariable::feedback (1.0, sat);
                    const double total = oc.mode == 0 ? 2.5 : 4.0;
                    Ode o (refRate, fc, q, sat);
                    const Osc ro = selfOscillation ([&] (double x) { o.tick (x); return o.output (lowPass, 1); }, refRate, fc, total);
                    std::printf ("    %s sat %.1f fc %5.0f Hz: ref ", oc.mode == 0 ? "q = d0 + 0.1   " : "res 1 (mapping)", sat, fc);
                    if (! ro.swings) std::printf ("no oscillation (%.1e)              ", ro.amp);
                    else std::printf ("%+5.2f cents, amp %.4f, %.3f s", cents (ro.hz, fc), ro.amp, ro.settle);
                    struct Run { double fs; int passes; };
                    for (const Run run : { Run { 192000.0, 1 }, Run { 192000.0, 2 }, Run { 192000.0, 3 }, Run { 176400.0, 2 }, Run { 768000.0, 2 } })
                    {
                        StateVariable sv; sv.setIterations (run.passes);
                        const double g = LadderFilter::coefficient (fc, run.fs);
                        const Osc lo = selfOscillation ([&] (double x) { sv.processFeedback (x, g, q, sat); return sv.output (lowPass, 1); }, run.fs, fc, total);
                        if (! lo.finite) { std::printf (" | unbounded"); bounded = false; continue; }
                        if (! lo.swings || ! ro.swings)
                        {
                            std::printf (" | %s", lo.swings == ro.swings ? "none" : "DIFFERS");
                            if (lo.swings != ro.swings && run.passes == 2) worstDb = 99.0;
                            continue;
                        }
                        std::printf (" | %+.3f c %+.4f dB", cents (lo.hz, ro.hz), dB (lo.amp / ro.amp));
                        if (run.passes == 2)
                        {
                            worstCents = std::fmax (worstCents, std::fabs (cents (lo.hz, ro.hz)));
                            worstDb = std::fmax (worstDb, std::fabs (dB (lo.amp / ro.amp)));
                        }
                    }
                    std::printf ("\n");
                }
            std::snprintf (line, sizeof line, "2c. self oscillation bounded, frequency within 2 cents and amplitude within 0.2 dB of the reference, 2 passes (largest %.3f cents, %.3f dB)", worstCents, worstDb);
            check (bounded && worstCents < 2.0 && worstDb < 0.2, line);
        }

        // d) Drive: 220 Hz through cutoff 1 kHz at levels 1, 4, 16, res 0.3 (and 0.9), sat 1
        {
            double worstGain = 0.0, worstThd = 0.0;
            std::printf ("2d. drive, 220 Hz sine, cutoff 1 kHz, sat 1, 192 kHz: fundamental gain dB and THD %% (reference | 1, 2, 3 passes)\n");
            for (double res : { 0.3, 0.9 })
                for (CellDef c : { CellDef { lowPass, 1 }, CellDef { bandPass, 1 }, CellDef { highPass, 1 }, CellDef { lowPass, 3 } })
                    for (double level : { 1.0, 4.0, 16.0 })
                    {
                        const double q = StateVariable::feedback (res, 1.0);
                        Ode o (refRate, 1000.0, q, 1.0);
                        const Tone rt = driveTone ([&] (double x) { o.tick (x); return o.output (c.type, c.slope); }, refRate, 220.0, level);
                        std::printf ("    res %.1f %-6s level %4.0f: %+8.3f %7.3f%% |", res, name (c), level, rt.gainDb, rt.thd);
                        for (int passes : { 1, 2, 3 })
                        {
                            StateVariable sv; sv.setIterations (passes);
                            const double g = LadderFilter::coefficient (1000.0, 192000.0);
                            const Tone t = driveTone ([&] (double x) { sv.process (x, g, res, 1.0); return sv.output (c.type, c.slope); }, 192000.0, 220.0, level);
                            std::printf ("  %+8.3f %7.3f%%", t.gainDb, t.thd);
                            if (passes == 2)
                            {
                                worstGain = std::fmax (worstGain, std::fabs (t.gainDb - rt.gainDb));
                                worstThd = std::fmax (worstThd, std::fabs (t.thd - rt.thd));
                            }
                        }
                        std::printf ("\n");
                    }
            std::snprintf (line, sizeof line, "2d. drive: fundamental within 0.05 dB and THD within 0.1 points of the reference, 2 passes (largest %.4f dB, %.4f points)", worstGain, worstThd);
            check (worstGain < 0.05 && worstThd < 0.1, line);
        }

        // e) Solver: residual of the implicit equation at drive 16, res 1, cutoff 8 kHz, sat 1 (Newton and, for
        //    comparison, the secant iteration of the ladder), and the distance to the converged solution (reference B)
        {
            std::printf ("2e. solver at drive 16 (220 Hz sine), res 1, cutoff 8 kHz, sat 1, 192 kHz: largest |R(b)| and largest |b - b converged|\n");
            const double fs = 192000.0, g = LadderFilter::coefficient (8000.0, fs), q = StateVariable::feedback (1.0, 1.0);
            const long n = (long) (0.5 * fs);
            double newton2 = 0.0, header2 = 0.0, headerVsB = 0.0;
            for (int passes : { 1, 2, 3 })
            {
                double rN = 0.0, rS = 0.0, eN = 0.0, eS = 0.0, rH = 0.0;
                Converged cn, cs, cf; cn.solver = Converged::newton; cs.solver = Converged::secant; cn.passes = cs.passes = passes;
                StateVariable sv; sv.setIterations (passes);
                for (long i = 0; i < n; ++i)
                {
                    const double x = 16.0 * std::sin (2.0 * PI * 220.0 * (double) i / fs);
                    // each solver on the states of the converged run, so that only the error of one solve counts
                    cn.zb = cs.zb = cf.zb; cn.zl = cs.zl = cf.zl; cn.sigma = cs.sigma = cf.sigma;
                    cn.process (x, g, q, 1.0); cs.process (x, g, q, 1.0); cf.process (x, g, q, 1.0);
                    rN = std::fmax (rN, std::fabs (cn.res)); rS = std::fmax (rS, std::fabs (cs.res));
                    eN = std::fmax (eN, std::fabs (cn.b - cf.b)); eS = std::fmax (eS, std::fabs (cs.b - cf.b));
                    sv.process (x, g, 1.0, 1.0);
                    rH = std::fmax (rH, std::fabs (sv.residual()));
                }
                std::printf ("    %d pass%s: Newton |R| %.3e, |db| %.3e   secant |R| %.3e, |db| %.3e   (the filter on its own path: |R| %.3e)\n",
                             passes, passes == 1 ? " " : "es", rN, eN, rS, eS, rH);
                if (passes == 2) { newton2 = rN; header2 = rH; }
            }
            // the whole run of the filter (2 passes) against reference B: what the residual does to the output
            {
                StateVariable sv; Converged cf;
                for (long i = 0; i < n; ++i)
                {
                    const double x = 16.0 * std::sin (2.0 * PI * 220.0 * (double) i / fs);
                    sv.process (x, g, 1.0, 1.0);
                    cf.process (x, g, q, 1.0);
                    headerVsB = std::fmax (headerVsB, std::fabs (sv.output (lowPass, 1) - cf.l));
                }
                std::printf ("    2 passes over the whole run, LP 12 against the converged TPT solution: largest difference %.3e\n", headerVsB);
            }
            std::snprintf (line, sizeof line, "2e. Newton residual after 2 passes below 1e-6 (one solve %.2e, on its own path %.2e) and the output within 1e-4 of the converged solution (%.2e)", newton2, header2, headerVsB);
            check (newton2 < 1e-6 && header2 < 1e-6 && headerVsB < 1e-4, line);
        }
    }

    //==========================================================================================================
    // 3) Slopes, two to three octaves from the corner at cutoff 200 Hz, 192 kHz, res 0 (warping is negligible there)
    std::printf ("\n3) Slopes\n");
    {
        const double fs = 192000.0, fc = 200.0, g = LadderFilter::coefficient (fc, fs);
        double worst = 0.0;
        std::printf ("   dB per octave between 4 fc and 8 fc (above) and between fc / 4 and fc / 8 (below):");
        for (const CellDef& c : cells)
        {
            if (c.type == notch) continue;
            auto gainAt = [&] (double f) { StateVariable sv; return sineGain ([&] (double x) { sv.process (x, g, 0.0, 1.0); return sv.output (c.type, c.slope); }, f, fs, 1e-4, 0.1); };
            const double per = c.slope == 3 ? 24.0 : 12.0;
            double above = 0.0, below = 0.0, wantAbove = 0.0, wantBelow = 0.0;
            if (c.type != highPass) { above = dB (gainAt (8.0 * fc) / gainAt (4.0 * fc)); wantAbove = c.type == bandPass ? -per / 2.0 : -per; }
            if (c.type != lowPass)  { below = dB (gainAt (fc / 4.0) / gainAt (fc / 8.0)); wantBelow = c.type == bandPass ? per / 2.0 : per; }
            std::printf (" [%s above %+.2f below %+.2f]", name (c), above, below);
            worst = std::fmax (worst, std::fmax (std::fabs (above - wantAbove), std::fabs (below - wantBelow)));
        }
        std::printf ("\n");
        std::snprintf (line, sizeof line, "3. slopes 12 and 24 dB per octave (band pass 6 and 12 on each side) within 0.3 (largest deviation %.3f)", worst);
        check (worst < 0.3, line);
    }

    //==========================================================================================================
    // 4) Cutoff sweep in a running tone: 20 Hz to 20 kHz and back in 50 ms each, res 0.9, sat 1, 440 Hz sine of 0.5.
    //    Steps are compared as slopes (largest step times the rate), so that different rates are comparable.
    //    The plan's measure, the sweep against a fixed cutoff at 20 kHz, is printed. It cannot be the check: a fixed
    //    20 kHz band pass or high pass passes almost nothing of a 440 Hz tone (HP 24: about -120 dB, so the ratio
    //    is millions and depends on the warping of that tiny denominator), and the sweep itself rings the resonance
    //    at every cutoff it passes (the reference does the same: LP 12 3.16). The check is therefore the reference
    //    with the identical cutoff function of time: the filter must not step more than twice what the model
    //    equation steps (the plan's factor), and in fact within 5 percent of it.
    std::printf ("\n4) Cutoff sweep in a running tone (440 Hz, 0.5, res 0.9, sat 1, 20 Hz to 20 kHz and back in 50 ms each)\n");
    {
        const double settleS = 0.1, sweepS = 0.05;
        auto cutoffAt = [&] (double t, bool moving)
        {
            if (! moving) return 20000.0;
            const double j = t - settleS;
            const double pos = j < 0.0 ? 0.0 : (j < sweepS ? j / sweepS : (j < 2.0 * sweepS ? 2.0 - j / sweepS : 0.0));
            return 20.0 * std::pow (1000.0, pos);
        };
        // largest slope of the filter (fs > 0) or of the reference (fs = 0)
        auto slopeOf = [&] (const CellDef& c, double fs, bool moving)
        {
            const double rate = fs > 0.0 ? fs : refRate;
            const long n = (long) ((2.0 * settleS + 2.0 * sweepS) * rate);
            double prev = 0.0, step = 0.0;
            StateVariable sv;
            Ode o (refRate, 20000.0, StateVariable::feedback (0.9, 1.0), 1.0);
            for (long i = 0; i < n; ++i)
            {
                const double t = (double) i / rate, x = 0.5 * std::sin (2.0 * PI * 440.0 * t);
                double y;
                if (fs > 0.0) { sv.process (x, LadderFilter::coefficient (cutoffAt (t, moving), fs), 0.9, 1.0); y = sv.output (c.type, c.slope); }
                else          { o.setCutoff (cutoffAt (t - 0.5 / rate, moving)); o.tick (x); y = o.output (c.type, c.slope); }
                if (t >= 0.5 * settleS) step = std::fmax (step, std::fabs (y - prev));
                prev = y;
            }
            return step * rate;
        };
        double worstRef = 0.0, worstDev = 0.0;
        double refSlope[8], refPlan[8];
        std::printf ("   reference, sweep slope / fixed 20 kHz slope:");
        for (int k = 0; k < 8; ++k)
        {
            refSlope[k] = slopeOf (cells[k], 0.0, true);
            refPlan[k] = refSlope[k] / slopeOf (cells[k], 0.0, false);
            std::printf (" [%s %.2f]", name (cells[k]), refPlan[k]);
        }
        std::printf ("\n");
        for (double fs : rates)
        {
            std::printf ("   %.1f kHz, sweep slope / fixed 20 kHz slope, then / the reference's sweep slope:", fs / 1000.0);
            for (int k = 0; k < 8; ++k)
            {
                const double s = slopeOf (cells[k], fs, true), plan = s / slopeOf (cells[k], fs, false);
                std::printf (" [%s %.2f, %.4f]", name (cells[k]), plan, s / refSlope[k]);
                worstRef = std::fmax (worstRef, s / refSlope[k]);
                worstDev = std::fmax (worstDev, std::fabs (s / refSlope[k] - 1.0));
            }
            std::printf ("\n");
        }
        std::snprintf (line, sizeof line, "4. sweep: largest step at most twice that of the reference under the same cutoff function (largest ratio %.4f), within 5 %% of it (largest deviation %.2f %%)",
                       worstRef, 100.0 * worstDev);
        check (worstRef < 2.0 && worstDev < 0.05, line);
    }

    //==========================================================================================================
    // 5) Stress, silence, ring time, speed
    std::printf ("\n5) Stress, silence, speed\n");
    {
        bool finite = true; double overall = 0.0;
        for (double fs : { 176400.0, 768000.0 })
        {
            std::printf ("   stress res 1, noise 4, cutoff and sat jumping, %.1f kHz, peaks:", fs / 1000.0);
            for (const CellDef& c : cells)
            {
                StateVariable sv; Noise nz;
                double peak = 0.0, g = 0.0, sat = 1.0;
                const long n = (long) (2.0 * fs);
                for (long i = 0; i < n; ++i)
                {
                    if (i % 64 == 0)
                    {
                        const double fc = i < n / 2 ? ((i / 64) % 2 ? 20000.0 : 20.0) : 20.0 * std::pow (1000.0, 0.5 + 0.5 * nz.next());
                        g = LadderFilter::coefficient (fc, fs);
                    }
                    if (i % 448 == 0) { static const double sats[4] = { 1.0, 0.0, 0.5, 1e-3 }; sat = sats[(i / 448) % 4]; }
                    sv.process (4.0 * nz.next(), g, 1.0, sat);
                    const double y = sv.output (c.type, c.slope);
                    if (! std::isfinite (y)) { finite = false; break; }
                    peak = std::fmax (peak, std::fabs (y));
                }
                std::printf (" [%s %.1f]", name (c), peak);
                overall = std::fmax (overall, peak);
            }
            std::printf ("\n");
        }
        std::snprintf (line, sizeof line, "5a. stress: every cell stays finite and bounded (largest peak %.1f, limit 1000)", overall);
        check (finite && overall < 1000.0, line);

        // silence: noise for 0.25 s, then nothing; time until the output stays below 1e-12 against ringSeconds
        bool ok = true; double worstRatio = 0.0;
        for (double sat : { 0.0, 1.0 })
            for (double fs : { 176400.0, 768000.0 })
            {
                const double ring = StateVariable::ringSeconds (1000.0, 0.9, sat, fs);
                std::printf ("   silence res 0.9, sat %.0f, %.1f kHz, ringSeconds %.2f ms, time to 1e-12 (prediction):", sat, fs / 1000.0, 1000.0 * ring);
                for (const CellDef& c : cells)
                {
                    StateVariable sv; Noise nz;
                    const double g = LadderFilter::coefficient (1000.0, fs);
                    const long on = (long) (0.25 * fs), total = on + (long) (1.5 * fs);
                    double level = 0.0; long last = on;
                    for (long i = 0; i < total; ++i)
                    {
                        sv.process (i < on ? nz.next() : 0.0, g, 0.9, sat);
                        const double y = sv.output (c.type, c.slope);
                        if (i >= on - (long) (0.01 * fs) && i < on) level = std::fmax (level, std::fabs (y));
                        if (i >= on && std::fabs (y) >= 1e-12) last = i;
                    }
                    const double t = (double) (last + 1 - on) / fs, predicted = ring * dB (level / 1e-12) / 60.0;
                    std::printf (" [%s %.1f (%.1f)]", name (c), 1000.0 * t, 1000.0 * predicted);
                    ok = ok && t <= 2.0 * predicted;
                    worstRatio = std::fmax (worstRatio, t / predicted);
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "5b. silence: every cell below 1e-12 within twice the predicted time (largest ratio %.2f)", worstRatio);
        check (ok, line);

        // ringSeconds against the decay of an impulse response (fit to the local maxima between -10 and -70 dB)
        double worst = 0.0;
        for (double sat : { 0.0, 1.0 })
            for (double res : { 0.5, 0.9 })
                for (double fs : { 176400.0, 768000.0 })
                    for (int type : { (int) lowPass, (int) bandPass })
                    {
                        StateVariable sv;
                        const double g = LadderFilter::coefficient (1000.0, fs);
                        const long n = (long) (0.5 * fs);
                        std::vector<double> y ((size_t) n);
                        for (long i = 0; i < n; ++i) { sv.process (i == 0 ? 1e-3 : 0.0, g, res, sat); y[(size_t) i] = std::fabs (sv.output (type, 1)); }
                        double top = 0.0; long topAt = 0;
                        for (long i = 0; i < n; ++i) if (y[(size_t) i] > top) { top = y[(size_t) i]; topAt = i; }
                        double sx = 0, sy = 0, sxx = 0, sxy = 0; int cnt = 0;
                        for (long i = topAt + 1; i < n - 1; ++i)
                        {
                            if (! (y[(size_t) i] >= y[(size_t) i - 1] && y[(size_t) i] > y[(size_t) i + 1])) continue;
                            const double lv = dB (y[(size_t) i] / top);
                            if (lv > -10.0 || lv < -70.0) continue;
                            const double t = (double) i / fs;
                            sx += t; sy += lv; sxx += t * t; sxy += t * lv; ++cnt;
                        }
                        const double slope = (cnt * sxy - sx * sy) / (cnt * sxx - sx * sx);
                        const double measured = -60.0 / slope, predicted = StateVariable::ringSeconds (1000.0, res, sat, fs);
                        const double dev = measured / predicted - 1.0;
                        std::printf ("   ringing %s 12 res %.1f sat %.0f, %.1f kHz: measured T60 %.3f ms, predicted %.3f ms (%+.2f %%, %d maxima)\n",
                                     type == lowPass ? "LP" : "BP", res, sat, fs / 1000.0, 1000.0 * measured, 1000.0 * predicted, 100.0 * dev, cnt);
                        worst = std::fmax (worst, std::fabs (dev));
                    }
        std::snprintf (line, sizeof line, "5c. ringSeconds agrees with the measured decay within 15 %% (largest deviation %.2f %%)", 100.0 * worst);
        check (worst < 0.15, line);

        // non finite input: NaN, +inf, -inf at sat 1 and sat 0, res 1, then one second of silence
        {
            bool allFinite = true, zeroAtEnd = true;
            const double bad[3] = { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };
            for (double sat : { 1.0, 0.0 })
                for (double x : bad)
                {
                    StateVariable sv; Noise nz;
                    const double g = LadderFilter::coefficient (1000.0, 192000.0);
                    for (int i = 0; i < 9600; ++i) sv.process (nz.next(), g, 1.0, sat);   // running sound first
                    sv.process (x, g, 1.0, sat);
                    for (const CellDef& c : cells) allFinite = allFinite && std::isfinite (sv.output (c.type, c.slope));
                    for (int i = 0; i < 192000; ++i)
                    {
                        sv.process (0.0, g, 1.0, sat);
                        for (const CellDef& c : cells) allFinite = allFinite && std::isfinite (sv.output (c.type, c.slope));
                    }
                    for (const CellDef& c : cells) zeroAtEnd = zeroAtEnd && sv.output (c.type, c.slope) == 0.0;
                }
            check (allFinite && zeroAtEnd, "5d. NaN, +inf and -inf in (sat 1 and 0, res 1): every output of every cell finite, exactly 0 after one second of silence");
        }

        // speed
        std::vector<double> input (65536);
        Noise nz;
        for (double& x : input) x = nz.next();
        for (int passes : { 1, 2, 3 })
        {
            StateVariable sv; sv.setIterations (passes);
            const double g = LadderFilter::coefficient (1500.0, 192000.0);
            const int n = 20000000;
            double acc = 0.0;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                sv.process (input[(size_t) (i & 65535)], g, 0.6, 1.0);
                acc += sv.output (lowPass, 3);
            }
            const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / n;
            std::printf ("   speed, %d pass%s (both sections, all four second sections): %.2f ns per sample (checksum %.3f)\n", passes, passes == 1 ? "" : "es", ns, acc);
        }
    }

    //==========================================================================================================
    // 6) Difference to the transistor ladder at 12 dB (its tap after stage 2, k = res * 4.3 at saturation 1)
    std::printf ("\n6) State Variable against the transistor ladder at 12 dB, small signal, 192 kHz, cutoff 1 kHz\n");
    {
        const double fs = 192000.0, fc = 1000.0, g = LadderFilter::coefficient (fc, fs);
        bool keepsBass = true;
        for (double res : { 0.0, 0.5, 0.9 })
        {
            const auto sv = impulse ({ lowPass, 1 }, fc, res, 1.0, fs);
            LadderFilter lf;
            ImpulseResponse ld; ld.fs = fs; ld.h.resize ((size_t) (0.5 * fs));
            for (size_t i = 0; i < ld.h.size(); ++i) { lf.process (i == 0 ? 1e-4 : 0.0, g, res * LadderFilter::maxFeedback (1.0)); ld.h[i] = lf.stage (1) * 1e4; }
            double atS = 0.0, atL = 0.0;
            const double pS = peakOf ([&] (double f) { return sv.gain (f); }, 100.0, 5000.0, &atS);
            const double pL = peakOf ([&] (double f) { return ld.gain (f); }, 100.0, 5000.0, &atL);
            const double bS = sv.gain (fc / 20.0), bL = ld.gain (fc / 20.0);
            std::printf ("   res %.1f: State Variable pass band %+.2f dB, peak %+.2f dB at %.0f Hz (%+.2f dB over its pass band) | ladder pass band %+.2f dB, peak %+.2f dB at %.0f Hz (%+.2f dB over its pass band)\n",
                         res, dB (bS), dB (pS), atS, dB (pS / bS), dB (bL), dB (pL), atL, dB (pL / bL));
            keepsBass = keepsBass && std::fabs (dB (bS)) < 0.05;
        }
        check (keepsBass, "6. the State Variable keeps its pass band at 0 dB under resonance (within 0.05 dB at fc / 20)");
    }

    std::printf (fails ? "\n%d test(s) failed\n" : "\nAll tests passed\n", fails);
    return fails ? 1 : 0;
}
