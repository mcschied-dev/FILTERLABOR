// Test of the diode ladder (Source/DiodeLadder.h) against its closed small signal formula, the closed form of its
// poles and a Runge-Kutta reference of its own differential equation.
//   clang++ -std=c++20 -O2 -Wall -Wextra -I Source tests/diode_test.cpp -o build/filter/diode_test && ./build/filter/diode_test
//
// The reference (as in tests/compare_test.cpp and tests/ota_test.cpp) solves the model equation of the header with
// classic Runge-Kutta at 1.536 MHz, with the analog W = sqrt 2 * 2 pi fc (the calibration of the header) and the
// input interpolated linearly between samples. Every gain of a sine is its fundamental, demodulated at its own
// frequency with a Hann window. "Same res" between two models means the same share of their own feedback range.
#include "DiodeLadder.h"
#include <chrono>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <vector>

static const double PI = 3.14159265358979323846;
static const double refRate = 1536000.0;
static int fails = 0;

static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (! ok) ++fails;
}

static double dB (double x)                          { return 20.0 * std::log10 (x + 1e-300); }
static double cents (double f, double reference)     { return 1200.0 * std::log2 (f / reference); }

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

/** Amplitude of the fundamental at f behind step (x -> y) for an input sine of amplitude level, relative to level.
    settle seconds are discarded, then at least 20 periods (and at least 0.25 s) are demodulated with a Hann window. */
template <class Step>
static double sineGain (Step&& step, double f, double fs, double level, double settle)
{
    const int skip = (int) (settle * fs);
    const int m = (int) (std::fmax (0.25, 20.0 / f) * fs);
    double re = 0.0, im = 0.0, wsum = 0.0;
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
        }
    }
    return 2.0 * std::sqrt (re * re + im * im) / wsum / level;
}

//==============================================================================================================
// The models behind one interface: set (cutoff, k) and tick (in) -> the selected tap

/** The model equation of the header, classic Runge-Kutta. tap 3: v4, tap 2: v3 / 2. */
struct Ode
{
    Ode (double rate, double saturation) : h (1.0 / rate), s (saturation), root (std::sqrt (saturation)) {}
    void set (double fc, double kk)  { W = fmodel::DiodeLadder::tuning * 2.0 * PI * fc; k = kk; }

    double T (double x) const        { return s > 0.0 ? std::tanh (root * x) / root : x; }

    void derivative (const double* v, double in, double* dv) const
    {
        const double i0 = T (in - k * v[3]), i1 = T (v[0] - v[1]), i2 = T (v[1] - v[2]), i3 = T (v[2] - v[3]), i4 = T (v[3]);
        dv[0] = W * (i0 - i1);
        dv[1] = 0.5 * W * (i1 - i2);
        dv[2] = 0.5 * W * (i2 - i3);
        dv[3] = 0.5 * W * (i3 - i4);
    }

    double tick (double in)
    {
        const double mid = 0.5 * (last + in);
        double k1[4], k2[4], k3[4], k4[4], t[4];
        derivative (y, last, k1);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + 0.5 * h * k1[i];
        derivative (t, mid, k2);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + 0.5 * h * k2[i];
        derivative (t, mid, k3);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + h * k3[i];
        derivative (t, in, k4);
        for (int i = 0; i < 4; ++i) y[i] += h / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
        last = in;
        for (int i = 0; i < 4; ++i) biggest = std::fmax (biggest, std::fabs (y[i]));
        return tap == 3 ? y[3] : 0.5 * y[2];
    }

    double y[4] = { 0.0, 0.0, 0.0, 0.0 };
    double h, s, root, W = 0.0, k = 0.0, last = 0.0, biggest = 0.0;
    int tap = 3;
};

/** DiodeLadder at a given saturation, k set directly through res = k / maxFeedback(sat). */
struct Diode
{
    Diode (double rate, double saturation, int passes) : fs (rate), s (saturation)   { f.setIterations (passes); }
    void set (double fc, double kk)   { g = LadderFilter::coefficient (fc, fs); res = kk / fmodel::DiodeLadder::maxFeedback (s); }
    double tick (double in)           { f.process (in, g, res, s); return f.output (tap); }

    fmodel::DiodeLadder f;
    double fs, s, g = 0.0, res = 0.0;
    int tap = 3;
};

/** The transistor ladder of this project, saturation 1. */
struct Ladder
{
    Ladder (double rate, int passes) : fs (rate)   { f.setIterations (passes); f.setSaturation (1.0); }
    void set (double fc, double kk)   { g = LadderFilter::coefficient (fc, fs); k = kk; }
    double tick (double in)           { return f.process (in, g, k); }

    LadderFilter f;
    double fs, g = 0.0, k = 0.0;
};

/** The equation of the transistor ladder (saturation 1) with the same Runge-Kutta scheme, for context in 2L. */
struct LadderOde
{
    explicit LadderOde (double rate) : h (1.0 / rate) {}
    void set (double fc, double kk)  { wc = 2.0 * PI * fc; k = kk; }

    void derivative (const double* v, double in, double* dv) const
    {
        const double c0 = std::tanh (v[0]), c1 = std::tanh (v[1]), c2 = std::tanh (v[2]), c3 = std::tanh (v[3]);
        dv[0] = wc * (std::tanh (in - k * v[3]) - c0);
        dv[1] = wc * (c0 - c1);
        dv[2] = wc * (c1 - c2);
        dv[3] = wc * (c2 - c3);
    }

    double tick (double in)
    {
        const double mid = 0.5 * (last + in);
        double k1[4], k2[4], k3[4], k4[4], t[4];
        derivative (y, last, k1);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + 0.5 * h * k1[i];
        derivative (t, mid, k2);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + 0.5 * h * k2[i];
        derivative (t, mid, k3);
        for (int i = 0; i < 4; ++i) t[i] = y[i] + h * k3[i];
        derivative (t, in, k4);
        for (int i = 0; i < 4; ++i) y[i] += h / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
        last = in;
        return y[3];
    }

    double y[4] = { 0.0, 0.0, 0.0, 0.0 };
    double h, wc = 0.0, k = 0.0, last = 0.0;
};

//==============================================================================================================
// Self oscillation: a kick for 0.2 ms, then silence. Frequency from the zero crossings of the last part, amplitude
// as the largest peak there, the spread of the period peaks tells whether the cycle is steady, the settling time is
// the last moment a period peak was more than 0.1 dB away from the final amplitude. growth is the slope of the
// period peaks in dB per second over the last part (for runs near the threshold, where the amplitude is tiny).

struct Osc { double hz = 0.0, amp = 0.0, spread = 0.0, settle = 0.0, growth = 0.0; bool finite = true, swings = false; };

template <class M>
static Osc selfOscillation (M& m, double fs, double fc, double k, double seconds, double kickLevel = 0.5, double measureSeconds = -1.0)
{
    m.set (fc, k);
    const long kick = (long) (0.0002 * fs), total = (long) (seconds * fs);
    const long measureFrom = total - (long) ((measureSeconds > 0.0 ? measureSeconds : std::fmax (40.0 / fc, 0.25)) * fs);
    std::vector<double> peaks, times;
    Osc r;
    double prev = 0.0, first = -1.0, last = -1.0, cur = 0.0, lo = 1e300, hi = 0.0;
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    long count = 0;
    for (long i = 0; i < total; ++i)
    {
        const double y = m.tick (i < kick ? kickLevel : 0.0);
        if (! std::isfinite (y) || std::fabs (y) > 1.0e6) { r.finite = false; return r; }
        cur = std::fmax (cur, std::fabs (y));
        if (prev <= 0.0 && y > 0.0)
        {
            peaks.push_back (cur); times.push_back ((double) i / fs); cur = 0.0;
            if (i >= measureFrom)
            {
                const double t = (double) (i - 1) + prev / (prev - y);
                if (first < 0.0) first = t;
                last = t;
                ++count;
                lo = std::fmin (lo, peaks.back()); hi = std::fmax (hi, peaks.back());
                const double tt = (double) i / fs, lv = dB (peaks.back());
                sx += tt; sy += lv; sxx += tt * tt; sxy += tt * lv;
            }
        }
        prev = y;
    }
    r.swings = count >= 3 && hi > 1.0e-30;
    if (! r.swings)
        return r;
    r.hz = (double) (count - 1) * fs / (last - first);
    r.amp = hi;
    r.spread = dB (hi / lo);
    r.growth = (count * sxy - sx * sy) / (count * sxx - sx * sx);
    for (size_t j = peaks.size(); j-- > 0;)
        if (std::fabs (dB (peaks[j] / hi)) > 0.1) { r.settle = times[j]; break; }
    return r;
}

//==============================================================================================================
// Drive: sine of fixed level, fundamental and harmonics over whole periods in the steady state

struct Tone { double gainDb = 0.0, thd = 0.0, h[8] = {}; bool finite = true; };

template <class M>
static Tone driveTone (M& m, double fs, double f, double fc, double k, double level, double offset = 0.0)
{
    m.set (fc, k);
    const long period = std::lround (fs / f);
    const long settle = period * std::lround (0.3 * f), n = period * std::lround (0.2 * f);
    const int harmonics = (int) std::fmin (40.0, 20000.0 / f);

    std::vector<double> re ((size_t) harmonics + 1, 0.0), im ((size_t) harmonics + 1, 0.0);
    Tone r;
    for (long i = 0; i < settle + n; ++i)
    {
        const double phase = 2.0 * PI * (double) (i % period) / (double) period;
        const double y = m.tick (level * (std::sin (phase) + offset));
        if (! std::isfinite (y) || std::fabs (y) > 1.0e6) { r.finite = false; return r; }
        if (i >= settle)
            for (int h = 1; h <= harmonics; ++h)
            {
                re[(size_t) h] += y * std::cos (h * phase);
                im[(size_t) h] += y * std::sin (h * phase);
            }
    }
    double fundamental = 0.0, rest = 0.0;
    for (int h = 1; h <= harmonics; ++h)
    {
        const double a = 2.0 * std::hypot (re[(size_t) h], im[(size_t) h]) / (double) n;
        if (h < 8) r.h[h] = a;
        if (h == 1) fundamental = a; else rest += a * a;
    }
    r.gainDb = dB (fundamental / level);
    r.thd = 100.0 * std::sqrt (rest) / std::fmax (fundamental, 1.0e-12);
    return r;
}

template <class M>
static double nanosecondsPerSample (M& m, double fs, double k)
{
    m.set (1500.0, k);
    Noise nz;
    std::vector<double> in ((size_t) fs);
    for (auto& v : in) v = nz.next();
    double sink = 0.0;
    const auto start = std::chrono::steady_clock::now();
    for (int pass = 0; pass < 10; ++pass)
        for (double v : in)
            sink += m.tick (v);
    const auto stop = std::chrono::steady_clock::now();
    if (! std::isfinite (sink)) return -1.0;
    return std::chrono::duration<double, std::nano> (stop - start).count() / (10.0 * (double) in.size());
}

//==============================================================================================================
// Poles from an impulse response (Prony): the impulse response of v4 obeys a recurrence of order 4 from sample 5 on
// (the numerator of the bilinear transform has degree 4). Least squares for its coefficients, Durand-Kerner for the
// roots, then back to the analog plane in units of W: p = (z - 1) / (G (z + 1)).

static void solve4 (double A[4][5])
{
    for (int c = 0; c < 4; ++c)
    {
        int piv = c;
        for (int r = c + 1; r < 4; ++r) if (std::fabs (A[r][c]) > std::fabs (A[piv][c])) piv = r;
        for (int j = 0; j < 5; ++j) std::swap (A[c][j], A[piv][j]);
        for (int r = 0; r < 4; ++r)
        {
            if (r == c) continue;
            const double f = A[r][c] / A[c][c];
            for (int j = c; j < 5; ++j) A[r][j] -= f * A[c][j];
        }
    }
    for (int c = 0; c < 4; ++c) A[c][4] /= A[c][c];
}

static std::vector<std::complex<double>> polesFromImpulse (const std::vector<double>& h, double G)
{
    double A[4][5] = {};
    for (size_t n = 5; n < h.size(); ++n)
    {
        const double row[4] = { h[n - 1], h[n - 2], h[n - 3], h[n - 4] };
        for (int i = 0; i < 4; ++i)
        {
            for (int j = 0; j < 4; ++j) A[i][j] += row[i] * row[j];
            A[i][4] -= row[i] * h[n];
        }
    }
    solve4 (A);
    const double a[4] = { A[0][4], A[1][4], A[2][4], A[3][4] };   // z^4 + a0 z^3 + a1 z^2 + a2 z + a3
    auto poly = [&] (std::complex<double> z) { return (((z + a[0]) * z + a[1]) * z + a[2]) * z + a[3]; };
    std::complex<double> r[4];
    for (int i = 0; i < 4; ++i) r[i] = std::pow (std::complex<double> (0.4, 0.9), i);
    for (int it = 0; it < 500; ++it)
        for (int i = 0; i < 4; ++i)
        {
            std::complex<double> den = 1.0;
            for (int j = 0; j < 4; ++j) if (j != i) den *= r[i] - r[j];
            r[i] -= poly (r[i]) / den;
        }
    std::vector<std::complex<double>> p;
    for (auto z : r) p.push_back ((z - 1.0) / (G * (z + 1.0)));
    return p;
}

/** The closed form: roots of C4(q) = -k, p = q - 1 (units of W). */
static std::vector<std::complex<double>> closedPoles (double k)
{
    std::vector<std::complex<double>> p;
    const std::complex<double> root = std::sqrt (std::complex<double> (1.0 - 0.5 * (1.0 + k), 0.0));
    for (int b = 0; b < 2; ++b)
    {
        const std::complex<double> qa = std::sqrt (0.5 * (1.0 + (b == 0 ? root : -root)));
        p.push_back (qa - 1.0);
        p.push_back (-qa - 1.0);
    }
    return p;
}

/** Largest distance from every measured pole to its nearest closed pole. */
static double poleError (const std::vector<std::complex<double>>& measured, const std::vector<std::complex<double>>& closed)
{
    double worst = 0.0;
    for (auto m : measured)
    {
        double best = 1e300;
        for (auto c : closed) best = std::fmin (best, std::abs (m - c));
        worst = std::fmax (worst, best);
    }
    return worst;
}

//==============================================================================================================
int main()
{
    using fmodel::DiodeLadder;
    char line[400];

    //==========================================================================================================
    // 0) The closed form: pole spread, critical feedback, pitch at the threshold
    {
        std::printf ("0) Closed form of the linearised network (units of W, W = sqrt 2 * 2 pi fc)\n");
        // 0a. pole spread at k = 0 and with feedback, from the impulse response of the core at sat 0
        const double fs = 192000.0, fc = 10000.0, g = LadderFilter::coefficient (fc, fs), G = DiodeLadder::tuning * g;
        double worst = 0.0;
        for (double k : { 0.0, 4.0, 10.0, 16.0 })
        {
            DiodeLadder d;
            const double res = k / DiodeLadder::maxFeedback (0.0);
            std::vector<double> h (400);
            for (size_t n = 0; n < h.size(); ++n) { d.process (n == 0 ? 1.0 : 0.0, g, res, 0.0); h[n] = d.output (3); }
            const auto measured = polesFromImpulse (h, G), closed = closedPoles (k);
            std::printf ("   k = %4.1f: closed form", k);
            for (auto c : closed) std::printf (" (%+.4f %+.4fj)", c.real(), c.imag());
            const double e = poleError (measured, closed);
            std::printf (", measured from the impulse response of the core: largest distance %.1e\n", e);
            worst = std::fmax (worst, e);
        }
        std::snprintf (line, sizeof line, "0a. pole spread: the poles of the core (sat 0, 192 kHz, fc 10 kHz) lie on the closed form p = q - 1, C4(q) = -k, for k = 0, 4, 10, 16 (largest distance %.1e)", worst);
        check (worst < 1e-6, line);
        const auto p0 = closedPoles (0.0);
        bool spread = true;
        for (int m = 0; m < 4; ++m)
        {
            const double want = -1.0 + std::cos ((2 * m + 1) * PI / 8.0);
            double best = 1e300;
            for (auto c : p0) best = std::fmin (best, std::abs (c - want));
            spread = spread && best < 1e-12;
        }
        std::snprintf (line, sizeof line, "0b. at k = 0 the poles are -1 + cos((2m + 1) pi / 8): %.4f, %.4f, %.4f, %.4f, the slowest at %.4f fc (a buffered cascade: fourfold at -1)",
                       -1.0 + std::cos (PI / 8.0), -1.0 + std::cos (3.0 * PI / 8.0), -1.0 + std::cos (5.0 * PI / 8.0), -1.0 + std::cos (7.0 * PI / 8.0),
                       DiodeLadder::tuning * (1.0 - std::cos (PI / 8.0)));
        check (spread, line);

        // 0c. critical feedback: growth rate of a tiny oscillation (linear regime) at k around 17, zero by interpolation.
        //     Reference at sat 0, the core at sat 1 with a kick of 1e-9 (the cubic term is 1e-18 of the signal).
        auto crossing = [] (double k1, double g1, double k2, double g2) { return k1 - g1 * (k2 - k1) / (g2 - g1); };
        double kRef, kCore;
        {
            Ode a (refRate, 0.0), b (refRate, 0.0);
            const Osc oa = selfOscillation (a, refRate, 1000.0, 16.9, 0.6, 1e-9, 0.3), ob = selfOscillation (b, refRate, 1000.0, 17.1, 0.6, 1e-9, 0.3);
            kRef = crossing (16.9, oa.growth, 17.1, ob.growth);
            Diode c (192000.0, 1.0, 2), e (192000.0, 1.0, 2);
            const Osc oc = selfOscillation (c, 192000.0, 1000.0, 16.9, 0.6, 1e-9, 0.3), oe = selfOscillation (e, 192000.0, 1000.0, 17.1, 0.6, 1e-9, 0.3);
            kCore = crossing (16.9, oc.growth, 17.1, oe.growth);
            std::printf ("   growth of a tiny oscillation (dB/s) at k = 16.9 and 17.1: reference %+.2f %+.2f, core (192 kHz) %+.2f %+.2f\n",
                         oa.growth, ob.growth, oc.growth, oe.growth);
        }
        std::snprintf (line, sizeof line, "0c. critical feedback measured: reference %.4f, core %.4f (closed form 17, within 0.1 %%)", kRef, kCore);
        check (std::fabs (kRef / 17.0 - 1.0) < 1e-3 && std::fabs (kCore / 17.0 - 1.0) < 1e-3, line);

        // 0d. pitch at the threshold equals the cutoff (the calibration), every real rate up to 20 kHz
        double worstCents = 0.0;
        std::printf ("   pitch of a tiny oscillation at k = 17 (core, sat 1, kick 1e-9):");
        for (double rate : { 176400.0, 192000.0, 384000.0, 768000.0 })
            for (double f : { 20.0, 1000.0, 20000.0 })
            {
                Diode c (rate, 1.0, 2);
                const double seconds = std::fmax (0.3, 60.0 / f);
                const Osc o = selfOscillation (c, rate, f, 17.0, seconds + 0.2, 1e-9, seconds * 0.5);
                const double e = o.swings ? cents (o.hz, f) : 1e9;
                worstCents = std::fmax (worstCents, std::fabs (e));
                std::printf (" [%.1f kHz, %.0f Hz: %+.4f]", rate / 1000.0, f, e);
            }
        std::printf ("\n");
        std::snprintf (line, sizeof line, "0d. calibration: at the threshold the core rings exactly at the cutoff (176.4 to 768 kHz, 20 Hz to 20 kHz, largest %.4f cent)", worstCents);
        check (worstCents < 0.05, line);
    }

    //==========================================================================================================
    // 1) Small signal of both cells against magnitude(), input 1e-4
    {
        std::printf ("\n1) Small signal\n");
        double worst = 0.0; int whereSlope = 0; double whereHz = 0.0, whereRes = 0.0;
        int count = 0;
        for (double fs : { 192000.0, 384000.0 })
            for (double sat : { 1.0, 0.5 })
                for (double res : { 0.0, 0.7 })
                    for (int slope : { 2, 3 })
                        for (int j = 0; j < 8; ++j)
                        {
                            const double fc = 1000.0, f = fc * std::pow (2.0, -4.0 + 6.0 * j / 7.0);
                            DiodeLadder dl;
                            const double g = LadderFilter::coefficient (fc, fs);
                            const double settle = 0.1 + 12.0 * DiodeLadder::ringSeconds (fc, res, sat, fs);
                            const double got = sineGain ([&] (double x) { dl.process (x, g, res, sat); return dl.output (slope); }, f, fs, 1e-4, settle);
                            const double d = std::fabs (dB (got) - dB (DiodeLadder::magnitude (slope, f, fc, res, sat, fs)));
                            if (d > worst) { worst = d; whereSlope = slope; whereHz = f; whereRes = res; }
                            ++count;
                        }
        std::snprintf (line, sizeof line, "1a. small signal (1e-4), LP 18 and LP 24, res 0 and 0.7, sat 1 and 0.5, 192 and 384 kHz, 62 Hz to 4 kHz: %d gains on the formula, largest deviation %.1e dB (LP %d, res %.1f, %.0f Hz)",
                       count, worst, whereSlope == 3 ? 24 : 18, whereRes, whereHz);
        check (worst < 0.05, line);

        // DC: a constant input settles at exactly its own level on both taps (res 0), and at 1 / (1 + k) with feedback
        double dcWorst = 0.0;
        for (double res : { 0.0, 0.5, 0.9 })
        {
            DiodeLadder dl;
            const double g = LadderFilter::coefficient (1000.0, 192000.0), k = DiodeLadder::feedback (res, 1.0);
            for (int i = 0; i < 192000; ++i) dl.process (1e-4, g, res, 1.0);
            dcWorst = std::fmax (dcWorst, std::fmax (std::fabs (dB (dl.output (3) * (1.0 + k) / 1e-4)), std::fabs (dB (dl.output (2) * (1.0 + k) / 1e-4))));
        }
        std::snprintf (line, sizeof line, "1b. DC gain of both taps is 1 / (1 + k): unity at res 0, also at res 0.5 and 0.9 (largest deviation %.1e dB)", dcWorst);
        check (dcWorst < 1e-6, line);

        // The shape of the response, printed: -3 dB point and gain at the cutoff at res 0, peak at res 1 (display bound)
        const double fs = 192000.0, fc = 1000.0;
        for (int slope : { 2, 3 })
        {
            double f3 = 0.0;
            for (double f = 1.0; f < fc; f *= 1.0005)
                if (DiodeLadder::magnitude (slope, f, fc, 0.0, 1.0, fs) < std::sqrt (0.5)) { f3 = f; break; }
            double peak = 0.0, peakHz = 0.0;
            for (double f = 100.0; f < 10000.0; f *= 1.0005)
            {
                const double m = DiodeLadder::magnitude (slope, f, fc, 1.0, 1.0, fs);
                if (m > peak) { peak = m; peakHz = f; }
            }
            std::printf ("   LP %d, cutoff 1 kHz: res 0: -3 dB at %.1f Hz (%.4f fc), %.2f dB at fc; res 1 (display bound k = 16.575): peak %+.2f dB at %.1f Hz, DC %.2f dB\n",
                         slope == 3 ? 24 : 18, f3, f3 / fc, dB (DiodeLadder::magnitude (slope, fc, fc, 0.0, 1.0, fs)), dB (peak), peakHz,
                         dB (DiodeLadder::magnitude (slope, 1e-3, fc, 1.0, 1.0, fs)));
        }
        std::printf ("   transistor ladder at res 0 for comparison: %.2f dB at fc, -3 dB at %.4f fc\n", dB (1.0 / 4.0), std::sqrt (std::sqrt (2.0) - 1.0));
        std::snprintf (line, sizeof line, "1c. at res 0 the response at the cutoff is 1 / 17 (%.2f dB) for LP 24 by construction", dB (DiodeLadder::magnitude (3, fc, fc, 0.0, 1.0, fs)));
        check (std::fabs (DiodeLadder::magnitude (3, fc, fc, 0.0, 1.0, fs) * 17.0 - 1.0) < 1e-9, line);

        std::snprintf (line, sizeof line, "1d. maxFeedback: %.3f at sat 0, %.3f at 0.4, %.3f at 1, feedback(0.5, 1) = %.4f",
                       DiodeLadder::maxFeedback (0.0), DiodeLadder::maxFeedback (0.4), DiodeLadder::maxFeedback (1.0), DiodeLadder::feedback (0.5, 1.0));
        check (DiodeLadder::maxFeedback (0.0) < 17.0 && std::fabs (DiodeLadder::maxFeedback (0.4) - 17.0) < 1e-12
               && DiodeLadder::maxFeedback (1.0) > 17.0 && std::fabs (DiodeLadder::feedback (0.5, 1.0) - 9.1375) < 1e-12, line);
        check (std::isinf (DiodeLadder::ringSeconds (1000.0, 1.0, 1.0, 192000.0)) && std::isfinite (DiodeLadder::ringSeconds (1000.0, 1.0, 0.3, 192000.0)),
               "1e. ringSeconds is infinite where the filter self oscillates (res 1, sat 1) and finite at res 1, sat 0.3 (k = 16.79)");
    }

    //==========================================================================================================
    // 2) Self oscillation of the model equation (reference only): bounded and tunable above k = 17
    {
        std::printf ("\n2) Self oscillation of the model equation (Runge-Kutta at %.3f MHz, cutoff 1 kHz, kick 0.5 for 0.2 ms)\n", refRate / 1.0e6);
        bool bounded = true, steady = true, scales = true, monotone = true;
        double atOne[3] = {}, pitchOne[3] = {}, prevCents = 1.0;
        for (double sat : { 1.0, 0.5, 0.1 })
        {
            std::printf ("   sat %.1f\n", sat);
            const std::vector<double> ks = sat == 1.0 ? std::vector<double> { 17.1, 17.5, 18.0, 18.275, 19.0, 20.0, 25.0, 30.0 } : std::vector<double> { 17.5, 18.275, 25.0 };
            for (double k : ks)
            {
                Ode ode (refRate, sat);
                const Osc o = selfOscillation (ode, refRate, 1000.0, k, 1.5);
                if (! o.finite || ! o.swings) { std::printf ("     k %6.3f: %s\n", k, o.finite ? "no oscillation" : "UNBOUNDED"); bounded = false; continue; }
                std::printf ("     k %6.3f: amplitude LP 24 %.4f, %+8.2f cent, spread %.1e dB, settles in %.3f s, largest capacitor voltage %.3f\n",
                             k, o.amp, cents (o.hz, 1000.0), o.spread, o.settle, ode.biggest);
                steady = steady && o.spread < 0.01;
                const int ki = k == 17.5 ? 0 : (k == 18.275 ? 1 : (k == 25.0 ? 2 : -1));
                if (sat == 1.0)
                {
                    monotone = monotone && cents (o.hz, 1000.0) < prevCents;
                    prevCents = cents (o.hz, 1000.0);
                    if (ki >= 0) { atOne[ki] = o.amp; pitchOne[ki] = o.hz; }
                }
                else if (ki >= 0)
                    scales = scales && std::fabs (dB (o.amp * std::sqrt (sat) / atOne[ki])) < 0.05 && std::fabs (cents (o.hz, pitchOne[ki])) < 0.1;
            }
        }
        check (bounded, "2a. above kcrit the limit cycle is bounded for every k from 17.1 to 30 (sat 1) and at sat 0.5 and 0.1");
        check (steady, "2b. every limit cycle is steady: the period peaks of the last part differ by less than 0.01 dB");
        check (scales, "2c. the limit cycle scales with the saturation: amplitude times sqrt(sat) and pitch as at sat 1 (0.05 dB, 0.1 cent)");
        check (monotone, "2d. tunable: the pitch falls monotonically with k (it does not jump to another mode)");

        Ode a (refRate, 1.0), b (2.0 * refRate, 1.0);
        const Osc oa = selfOscillation (a, refRate, 5000.0, 18.275, 0.5), ob = selfOscillation (b, 2.0 * refRate, 5000.0, 18.275, 0.5);
        std::snprintf (line, sizeof line, "2e. reference at 1.536 and 3.072 MHz agree (5 kHz, k = 18.275): %.4f cent, %.5f dB", cents (oa.hz, ob.hz), dB (oa.amp / ob.amp));
        check (std::fabs (cents (oa.hz, ob.hz)) < 0.05 && std::fabs (dB (oa.amp / ob.amp)) < 0.005, line);
    }

    //==========================================================================================================
    // 3) The core against the reference at 192 kHz: self oscillation and drive, 1, 2 and 3 passes
    {
        std::printf ("\n3) DiodeLadder against the reference of its equation, 192 kHz\n");
        const double fs = 192000.0;
        double oscCents = 0.0, oscDb = 0.0;
        bool finite = true;
        for (double sat : { 1.0, 0.5 })
            for (double fc : { 200.0, 1000.0, 5000.0 })
            {
                const double k = DiodeLadder::maxFeedback (sat);   // res 1
                Ode ode (refRate, sat);
                const Osc r = selfOscillation (ode, refRate, fc, k, 0.4 + 300.0 / fc);
                std::printf ("   self oscillation, res 1, sat %.1f (k = %.3f), cutoff %4.0f Hz: reference %+7.2f cent, amplitude %.4f |", sat, k, fc, cents (r.hz, fc), r.amp);
                for (int passes = 1; passes <= 3; ++passes)
                {
                    Diode d (fs, sat, passes);
                    const Osc o = selfOscillation (d, fs, fc, k, 0.4 + 300.0 / fc);
                    if (! o.finite || ! o.swings) { std::printf (" %d: %s", passes, o.finite ? "no oscillation" : "unbounded"); finite = false; continue; }
                    std::printf (" %d pass%s %+.3f cent %+.4f dB", passes, passes > 1 ? "es" : "  ", cents (o.hz, r.hz), dB (o.amp / r.amp));
                    if (passes == 2) { oscCents = std::fmax (oscCents, std::fabs (cents (o.hz, r.hz))); oscDb = std::fmax (oscDb, std::fabs (dB (o.amp / r.amp))); }
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "3a. self oscillation at 200 Hz, 1 kHz, 5 kHz (2 passes): %.3f cent, %.4f dB from the reference", oscCents, oscDb);
        check (finite && oscCents < 2.0 && oscDb < 0.2, line);

        double toneDb = 0.0, tonePp = 0.0;
        const double k = DiodeLadder::feedback (0.3, 1.0);
        for (int tap : { 3, 2 })
            for (double level : { 1.0, 4.0, 16.0 })
            {
                Ode ode (refRate, 1.0); ode.tap = tap;
                const Tone r = driveTone (ode, refRate, 220.0, 1000.0, k, level);
                std::printf ("   LP %d, sine 220 Hz, level %4.1f, cutoff 1 kHz, res 0.3 (k = %.2f): reference %+.3f dB, THD %.3f %% |", tap == 3 ? 24 : 18, level, k, r.gainDb, r.thd);
                for (int passes = 1; passes <= 3; ++passes)
                {
                    Diode d (fs, 1.0, passes); d.tap = tap;
                    const Tone t = driveTone (d, fs, 220.0, 1000.0, k, level);
                    std::printf (" %d: %+.4f dB %+.4f pp", passes, t.gainDb - r.gainDb, t.thd - r.thd);
                    if (passes == 2) { toneDb = std::fmax (toneDb, std::fabs (t.gainDb - r.gainDb)); tonePp = std::fmax (tonePp, std::fabs (t.thd - r.thd)); }
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "3b. drive 1, 4, 16, both taps (2 passes): fundamental %.4f dB, distortion %.4f percentage points from the reference", toneDb, tonePp);
        check (toneDb < 0.05 && tonePp < 0.1, line);

        // The rates the filter really runs at, up to a 20 kHz cutoff
        bool high = true;
        double highCents = 0.0, highDb = 0.0;
        for (double rate : { 176400.0, 768000.0 })
        {
            std::printf ("   %.1f kHz, res 1, sat 1, 2 passes, against the reference:", rate / 1000.0);
            for (double fc : { 1000.0, 10000.0, 15000.0, 20000.0 })
            {
                Ode ode (refRate, 1.0);
                const Osc r = selfOscillation (ode, refRate, fc, DiodeLadder::maxFeedback (1.0), 0.35);
                Diode d (rate, 1.0, 2);
                const Osc o = selfOscillation (d, rate, fc, DiodeLadder::maxFeedback (1.0), 0.35);
                if (! o.finite || ! o.swings) { std::printf (" [%.0f Hz: %s]", fc, o.finite ? "no oscillation" : "unbounded"); high = false; continue; }
                std::printf (" [%.0f Hz: %+.2f cent, %+.3f dB]", fc, cents (o.hz, r.hz), dB (o.amp / r.amp));
                high = high && o.amp < 0.05;
                if (rate > 700000.0) { highCents = std::fmax (highCents, std::fabs (cents (o.hz, r.hz))); highDb = std::fmax (highDb, std::fabs (dB (o.amp / r.amp))); }
            }
            std::printf ("\n");
        }
        std::snprintf (line, sizeof line, "3c. at 176.4 and 768 kHz the self oscillation up to a 20 kHz cutoff is bounded (amplitude below 0.05), at 768 kHz within %.2f cent and %.3f dB of the reference", highCents, highDb);
        check (high && highCents < 2.0 && highDb < 0.2, line);

        // Self oscillation along maxFeedback: res 1 while the saturation goes from 0 to 1
        std::printf ("   res 1 along the saturation (192 kHz, cutoff 1 kHz, 2 passes):");
        bool along = true;
        double top = 0.0;
        {
            Diode d (fs, 1.0, 2);
            top = selfOscillation (d, fs, 1000.0, DiodeLadder::maxFeedback (1.0), 3.0).amp;
        }
        for (double sat : { 0.0, 0.2, 0.38, 0.42, 0.5, 0.6, 0.8, 1.0 })
        {
            Diode d (fs, sat, 2);
            const Osc o = selfOscillation (d, fs, 1000.0, DiodeLadder::maxFeedback (sat), 3.0);
            if (! o.finite) { along = false; std::printf (" [sat %.2f unbounded]", sat); continue; }
            const bool rings = o.swings && o.amp > 1e-6;
            if (! rings) std::printf (" [sat %.2f: k %.2f, decays]", sat, DiodeLadder::maxFeedback (sat));
            else         std::printf (" [sat %.2f: k %.2f, %.4f, %+.1f cent]", sat, DiodeLadder::maxFeedback (sat), o.amp, cents (o.hz, 1000.0));
            along = along && (sat < 0.4 ? ! rings : (rings && o.amp <= top * 1.001));
        }
        std::printf ("\n");
        std::snprintf (line, sizeof line, "3d. res 1: no oscillation below sat 0.4 (k < 17), above it the amplitude stays at or below the one at sat 1 (%.4f)", top);
        check (along, line);

        // The oscillation dies when the resonance goes back, and nothing keeps ringing below kcrit after a hard burst
        {
            Diode d (fs, 1.0, 2);
            d.set (1000.0, DiodeLadder::maxFeedback (1.0));
            for (int i = 0; i < (int) (0.5 * fs); ++i) d.tick (i < 40 ? 0.5 : 0.0);
            d.set (1000.0, DiodeLadder::feedback (0.9, 1.0));
            double tail = 0.0;
            for (int i = 0; i < (int) (1.0 * fs); ++i) { const double y = d.tick (0.0); if (i > (int) (0.9 * fs)) tail = std::fmax (tail, std::fabs (y)); }
            Diode near (fs, 1.0, 2);
            near.set (1000.0, 16.9);
            Noise nz;
            for (int i = 0; i < (int) (0.2 * fs); ++i) near.tick (8.0 * nz.next());
            double tail2 = 0.0;
            for (int i = 0; i < (int) (8.0 * fs); ++i) { const double y = near.tick (0.0); if (i > (int) (7.9 * fs)) tail2 = std::fmax (tail2, std::fabs (y)); }
            std::snprintf (line, sizeof line, "3e. back to res 0.9 the oscillation dies (%.1e after 1 s), after a burst of noise at level 8 with k = 16.9 nothing keeps ringing (%.1e after 8 s)", tail, tail2);
            check (tail < 1e-6 && tail2 < 1e-6, line);
        }
    }

    //==========================================================================================================
    // 3L) Large signal at high cutoff: the fundamental of a driven sine (at a quarter of the cutoff) through LP 24
    //     against the reference, at the lowest and the highest real rate. For context the transistor ladder against
    //     the reference of its own equation at the same res. The small signal row (level 1e-3) shows the part that
    //     is the frequency warping of the trapezoidal rule alone (the reference uses the analog W).
    {
        std::printf ("\n3L) Large signal at high cutoff: LP 24, sine at fc / 4, sat 1, error of the fundamental against the reference in dB\n");
        double worst176[3] = { 0.0, 0.0, 0.0 }, worst768[3] = { 0.0, 0.0, 0.0 }, worstLadder176 = 0.0, worstLadder768 = 0.0;
        bool ok = true;
        for (double fc : { 10000.0, 20000.0 })
            for (double res : { 0.5, 0.9 })
                for (double level : { 1e-3, 4.0, 16.0, 64.0 })
                {
                    const double k = DiodeLadder::feedback (res, 1.0), kl = LadderFilter::maxFeedback (1.0) * res, f = 0.25 * fc, settle = 0.05;
                    Ode dRef (refRate, 1.0); LadderOde lRef (refRate);
                    dRef.set (fc, k); lRef.set (fc, kl);
                    const double dR = sineGain ([&] (double x) { return dRef.tick (x); }, f, refRate, level, settle);
                    const double lR = sineGain ([&] (double x) { return lRef.tick (x); }, f, refRate, level, settle);
                    std::printf ("   fc %5.0f, res %.1f (k %5.2f), level %6.3f: reference diode %+7.2f, ladder %+7.2f dB |", fc, res, k, level, dB (dR), dB (lR));
                    for (double rate : { 176400.0, 768000.0 })
                    {
                        const bool low = rate < 200000.0;
                        std::printf (" %.1f kHz: diode", rate / 1000.0);
                        for (int passes = 1; passes <= 3; ++passes)
                        {
                            Diode d (rate, 1.0, passes); d.set (fc, k);
                            const double e = dB (sineGain ([&] (double x) { return d.tick (x); }, f, rate, level, settle)) - dB (dR);
                            std::printf (" %+.3f", e);
                            if (level < 1.0) continue;   // the small signal row is context only
                            double& w = (low ? worst176 : worst768)[passes - 1];
                            w = std::fmax (w, std::fabs (e));
                        }
                        Ladder lad (rate, 2); lad.set (fc, kl);
                        const double ls = dB (sineGain ([&] (double x) { return lad.tick (x); }, f, rate, level, settle)) - dB (lR);
                        std::printf (", ladder (2) %+.3f |", ls);
                        if (level < 1.0) continue;
                        double& wl = low ? worstLadder176 : worstLadder768;
                        wl = std::fmax (wl, std::fabs (ls));
                    }
                    std::printf ("\n");
                }
        // Absolute bounds near the measurement: 0.5 dB at 176.4 kHz, 0.03 dB at 768 kHz, for 1, 2 and 3 passes alike
        // (1 pass holds the same bound here: the error at large level is the time discretisation, not the solver)
        const double bound176 = 0.5, bound768 = 0.03;
        for (int p = 0; p < 3; ++p)
            ok = ok && worst176[p] <= bound176 && worst768[p] <= bound768;
        std::snprintf (line, sizeof line, "3f. large signal at high cutoff, levels 4 to 64: diode at most %.3f / %.3f / %.3f dB at 176.4 kHz (1 / 2 / 3 passes, bound %.2f, ladder %.3f), "
                       "%.3f / %.3f / %.3f dB at 768 kHz (bound %.2f, ladder %.3f)",
                       worst176[0], worst176[1], worst176[2], bound176, worstLadder176, worst768[0], worst768[1], worst768[2], bound768, worstLadder768);
        check (ok, line);
    }

    //==========================================================================================================
    // 3R) Convergence of Newton: the residual of the implicit system after 1, 2, 3, 4 passes, sample by sample.
    //     R_i = v_i - z_i - G_i (I_in - I_out) with the currents of the header, the largest |R| of the four.
    //     The states z before each call are tracked outside from the outputs (z' = 2 v - z, the arithmetic of the header).
    {
        std::printf ("\n3R) Newton residual after each pass (largest |R| of the four equations)\n");
        struct Run { double rate, fc, level, res; bool noise; };
        std::vector<Run> runs;
        for (double rate : { 176400.0, 384000.0, 768000.0 })
        {
            for (double fc : { 5000.0, 10000.0, 20000.0 })
                for (double level : { 4.0, 16.0, 64.0 })
                    for (double res : { 0.5, 1.0 })
                        runs.push_back ({ rate, fc, level, res, false });
            runs.push_back ({ rate, 20000.0, 64.0, 1.0, true });
        }
        long growths = 0, samples = 0;
        double worstRatio = 0.0, worst2 = 0.0, relative[5] = { 0.0, 0.0, 0.0, 0.0, 0.0 };
        for (const Run& r : runs)
        {
            DiodeLadder f;
            Noise nz;
            double z[4] = { 0.0, 0.0, 0.0, 0.0 };
            const double k = DiodeLadder::feedback (r.res, 1.0);
            double g = LadderFilter::coefficient (r.fc, r.rate);
            double maxR[5] = { 0.0, 0.0, 0.0, 0.0, 0.0 }, atWorst[5] = { 0.0, 0.0, 0.0, 0.0, 0.0 };
            const int n = (int) (0.05 * r.rate);
            for (int i = 0; i < n; ++i)
            {
                if (r.noise && i % 64 == 0) g = LadderFilter::coefficient (20.0 * std::pow (1000.0, 0.5 + 0.5 * nz.next()), r.rate);
                const double x = r.noise ? r.level * nz.next() : r.level * std::sin (2.0 * PI * 0.25 * r.fc * i / r.rate);
                const double G1 = DiodeLadder::tuning * g, G = 0.5 * G1;
                double res[5];
                for (int p = 1; p <= 4; ++p)
                {
                    DiodeLadder c = f; c.setIterations (p);
                    c.process (x, g, r.res, 1.0);
                    const double v1 = c.stage (0), v2 = c.stage (1), v3 = c.stage (2), v4 = c.stage (3);
                    const double i0 = std::tanh (x - k * v4), i1 = std::tanh (v1 - v2), i2 = std::tanh (v2 - v3), i3 = std::tanh (v3 - v4), i4 = std::tanh (v4);
                    double worst = std::fabs (v1 - z[0] - G1 * (i0 - i1));
                    worst = std::fmax (worst, std::fabs (v2 - z[1] - G * (i1 - i2)));
                    worst = std::fmax (worst, std::fabs (v3 - z[2] - G * (i2 - i3)));
                    worst = std::fmax (worst, std::fabs (v4 - z[3] - G * (i3 - i4)));
                    res[p] = worst;
                    maxR[p] = std::fmax (maxR[p], worst);
                }
                if (res[1] >= atWorst[1]) for (int p = 1; p <= 4; ++p) atWorst[p] = res[p];
                for (int p = 1; p < 4; ++p)
                    if (res[p + 1] > res[p] && res[p + 1] > 1e-13 * (1.0 + std::fabs (x)))
                    {
                        ++growths;
                        worstRatio = std::fmax (worstRatio, res[p + 1] / std::fmax (res[p], 1e-300));
                    }
                ++samples;
                f.process (x, g, r.res, 1.0);
                for (int j = 0; j < 4; ++j) z[j] = 2.0 * f.stage (j) - z[j];
            }
            worst2 = std::fmax (worst2, maxR[2]);
            for (int p = 1; p <= 4; ++p) relative[p] = std::fmax (relative[p], maxR[p] / r.level);
            const bool hardest = r.rate == 176400.0 && r.fc == 20000.0 && r.level == 64.0 && r.res == 1.0;
            if (hardest || r.noise)
                std::printf ("   %.1f kHz, %s, level %.0f, res %.1f: largest residual over 50 ms after pass 1..4: %.2e %.2e %.2e %.2e;"
                             " at the sample with the largest pass 1 residual: %.2e %.2e %.2e %.2e\n",
                             r.rate / 1000.0, r.noise ? "noise, cutoff jumps 20 Hz to 20 kHz" : "fc 20 kHz, sine 5 kHz", r.level, r.res,
                             maxR[1], maxR[2], maxR[3], maxR[4], atWorst[1], atWorst[2], atWorst[3], atWorst[4]);
        }
        std::snprintf (line, sizeof line, "3g. Newton never grows the residual from one pass to the next above the rounding floor (%ld of %ld samples did, largest ratio %.2f, %zu runs, largest residual after 2 passes %.1e)",
                       growths, samples, worstRatio, runs.size(), worst2);
        check (growths == 0, line);

        // Absolute bound: the largest residual relative to the input level after 1 to 4 passes (every released pass
        // count), against bounds of 4.5 to 5 times the measured worst case (3.27e-2, 3.35e-4, 3.20e-7, 2.91e-13). A solver that stalls at a poor residual fails.
        const double bounds[5] = { 0.0, 1.5e-1, 1.5e-3, 1.5e-6, 1.5e-12 };
        bool within = true;
        for (int p = 1; p <= 4; ++p) within = within && relative[p] <= bounds[p];
        std::snprintf (line, sizeof line, "3h. residual relative to the input level, worst over all runs: %.2e / %.2e / %.2e / %.2e after 1 / 2 / 3 / 4 passes (bounds %.1e / %.1e / %.1e / %.1e)",
                       relative[1], relative[2], relative[3], relative[4], bounds[1], bounds[2], bounds[3], bounds[4]);
        check (within, line);
    }

    //==========================================================================================================
    // 4) sat 0 and the path into the characteristic
    {
        double near = 0.0;
        for (double tiny : { 1e-12, 1e-9, 1e-6 })
        {
            DiodeLadder a, b; Noise nz;
            double diff = 0.0, scale = 0.0;
            const double g = LadderFilter::coefficient (1000.0, 192000.0);
            for (int i = 0; i < 100000; ++i)
            {
                const double x = 4.0 * nz.next();
                a.process (x, g, 1.0, 0.0); b.process (x, g, 1.0, tiny);
                diff = std::fmax (diff, std::fabs (a.output (3) - b.output (3)));
                scale = std::fmax (scale, std::fabs (a.output (3)));
            }
            std::printf ("sat %.0e against sat 0 (LP 24, res 1, noise at level 4): largest difference %.1e of the peak\n", tiny, diff / scale);
            if (tiny == 1e-9) near = diff / scale;
        }
        std::snprintf (line, sizeof line, "4a. no step at sat 0: sat 1e-9 differs from sat 0 by %.1e of the peak", near);
        check (near < 1e-6, line);
    }

    //==========================================================================================================
    // 5) Difference to the transistor ladder (printed): both at 192 kHz, 2 passes, saturation 1, the same res
    {
        std::printf ("\n5) Diode ladder against transistor ladder (192 kHz, 2 passes, sat 1, the same res)\n");
        const double fs = 192000.0;
        for (double res : { 0.5, 0.9, 1.0 })
        {
            const double k = DiodeLadder::feedback (res, 1.0), kl = LadderFilter::maxFeedback (1.0) * res;
            std::printf ("   LP 24 pass band at 50 Hz, cutoff 1 kHz, res %.1f: DC small signal 1 / (1 + k) diode %.2f dB (k %.2f), ladder %.2f dB (k %.2f) |",
                         res, dB (1.0 / (1.0 + k)), k, dB (1.0 / (1.0 + kl)), kl);
            for (double level : { 0.1, 1.0, 4.0 })
            {
                Diode d (fs, 1.0, 2); Ladder lad (fs, 2);
                d.set (1000.0, k); lad.set (1000.0, kl);
                const double a = sineGain ([&] (double x) { return d.tick (x); }, 50.0, fs, level, 0.5);
                const double b = sineGain ([&] (double x) { return lad.tick (x); }, 50.0, fs, level, 0.5);
                std::printf (" level %.1f: diode %+.2f, ladder %+.2f dB |", level, dB (a), dB (b));
            }
            std::printf ("\n");
        }
        for (int tap : { 3, 2 })
        {
            struct Case { double level, offset; };
            for (const Case cs : { Case { 1.0, 0.0 }, Case { 4.0, 0.0 }, Case { 16.0, 0.0 }, Case { 4.0, 0.25 } })
            {
                Diode d (fs, 1.0, 2); d.tap = tap; Ladder lad (fs, 2);
                const Tone a = driveTone (d, fs, 220.0, 1000.0, DiodeLadder::feedback (0.3, 1.0), cs.level, cs.offset);
                const Tone b = driveTone (lad, fs, 220.0, 1000.0, LadderFilter::maxFeedback (1.0) * 0.3, cs.level, cs.offset);
                std::printf ("   sine 220 Hz, level %4.1f%s, cutoff 1 kHz, res 0.3: harmonics H2..H7 in dB below the fundamental\n", cs.level, cs.offset > 0.0 ? " plus DC offset 0.25 of the level" : "");
                for (int j = 0; j < 2; ++j)
                {
                    const Tone& t = j == 0 ? a : b;
                    std::printf ("     %-12s fundamental %+6.2f dB, THD %6.3f %%:", j == 0 ? (tap == 3 ? "diode LP 24" : "diode LP 18") : "ladder LP 24", t.gainDb, t.thd);
                    for (int h = 2; h <= 7; ++h) std::printf (" %7.1f", dB (t.h[h] / t.h[1]));
                    std::printf ("\n");
                }
            }
        }
        for (double res : { 0.95, 1.0 })
        {
            const double k = DiodeLadder::feedback (res, 1.0), kl = LadderFilter::maxFeedback (1.0) * res;
            Diode d (fs, 1.0, 2); Ladder lad (fs, 2);
            const Osc a = selfOscillation (d, fs, 1000.0, k, 1.5), b = selfOscillation (lad, fs, 1000.0, kl, 1.5);
            std::printf ("   self oscillation k / kcrit = %.4f (diode) and %.4f (ladder), cutoff 1 kHz: diode amplitude %.4f at %+.2f cent, ladder %.4f at %+.2f cent\n",
                         k / 17.0, kl / 4.0, a.amp, cents (a.hz, 1000.0), b.amp, cents (b.hz, 1000.0));
        }
    }

    //==========================================================================================================
    // 6) Stress: noise at level 4, cutoff jumps every 64 samples, saturation jumps every 997 samples, res 1
    {
        bool finite = true;
        double overall = 0.0;
        for (double fs : { 176400.0, 192000.0, 768000.0 })
            for (int passes : { 1, 2, 3 })
            {
                std::printf ("stress res 1, %.1f kHz, %d pass%s, peaks:", fs / 1000.0, passes, passes > 1 ? "es" : "");
                for (int tap : { 2, 3 })
                {
                    DiodeLadder dl; dl.setIterations (passes); Noise nz;
                    double peak = 0.0, g = 0.0, sat = 1.0;
                    const int n = (int) (1.0 * fs);
                    for (int i = 0; i < n; ++i)
                    {
                        if (i % 64 == 0)
                        {
                            const double fc = i < n / 2 ? ((i / 64) % 2 ? 20000.0 : 20.0) : 20.0 * std::pow (1000.0, 0.5 + 0.5 * nz.next());
                            g = LadderFilter::coefficient (fc, fs);
                        }
                        if (i % 997 == 0)
                        {
                            const int pick = (i / 997) % 4;
                            sat = pick == 0 ? 0.0 : (pick == 1 ? 1.0 : (pick == 2 ? 1e-6 : std::fabs (nz.next())));
                        }
                        dl.process (4.0 * nz.next(), g, 1.0, sat);
                        const double y = dl.output (tap);
                        if (! std::isfinite (y)) { finite = false; break; }
                        peak = std::fmax (peak, std::fabs (y));
                    }
                    std::printf (" [LP %d %.2f]", tap == 3 ? 24 : 18, peak);
                    overall = std::fmax (overall, peak);
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "6a. stress test (176.4, 192, 768 kHz, sat jumping between 0, 1e-6, 1 and random): both taps stay finite (largest peak %.2f)", overall);
        check (finite, line);

        // A NaN or an infinite input does not poison the states: the next outputs are finite and fall to zero
        bool healed = true;
        double after = 0.0;
        for (double bad : { std::nan (""), HUGE_VAL, -HUGE_VAL })
            for (double sat : { 1.0, 0.0 })
            {
                DiodeLadder dl;
                const double g = LadderFilter::coefficient (1000.0, 192000.0);
                for (int i = 0; i < 1000; ++i) dl.process (std::sin (0.03 * i), g, 1.0, sat);
                dl.process (bad, g, 1.0, sat);
                if (! (dl.output (3) == 0.0 && dl.output (2) == 0.0)) healed = false;
                double tail = 0.0;
                for (int i = 0; i < 192000; ++i)
                {
                    dl.process (0.0, g, 1.0, sat);
                    if (! std::isfinite (dl.output (3)) || ! std::isfinite (dl.output (2))) healed = false;
                    if (i >= 191000) tail = std::fmax (tail, std::fabs (dl.output (3)) + std::fabs (dl.output (2)));
                }
                after = std::fmax (after, tail);
            }
        std::snprintf (line, sizeof line, "6b. NaN, +inf or -inf in (sat 1 and 0, res 1): that sample gives 0 on both taps, every later output finite, %.1e after 1 s", after);
        check (healed && after == 0.0, line);
    }

    //==========================================================================================================
    // 7) Silence after the input stops (res 0.9, cutoff 1 kHz): below 1e-12 within twice the predicted time, where the
    //    prediction is ringSeconds times (dB from the level at the stop down to 1e-12) / 60
    {
        bool ok = true; double worstRatio = 0.0;
        for (double fs : { 192000.0, 384000.0 })
            for (double sat : { 1.0, 0.5 })
            {
                const double ring = DiodeLadder::ringSeconds (1000.0, 0.9, sat, fs);
                std::printf ("silence res 0.9, sat %.1f, %.0f kHz, ringSeconds %.2f ms, time to 1e-12 (prediction):", sat, fs / 1000.0, 1000.0 * ring);
                for (int tap : { 2, 3 })
                {
                    DiodeLadder dl; Noise nz;
                    const double g = LadderFilter::coefficient (1000.0, fs);
                    const int on = (int) (0.25 * fs), total = on + (int) (1.0 * fs);
                    double level = 0.0; int last = on;
                    for (int i = 0; i < total; ++i)
                    {
                        dl.process (i < on ? nz.next() : 0.0, g, 0.9, sat);
                        const double y = dl.output (tap);
                        if (i >= on - (int) (0.01 * fs) && i < on) level = std::fmax (level, std::fabs (y));
                        if (i >= on && std::fabs (y) >= 1e-12) last = i;
                    }
                    const double t = (last + 1 - on) / fs, predicted = ring * dB (level / 1e-12) / 60.0;
                    std::printf (" [LP %d %.1f (%.1f)]", tap == 3 ? 24 : 18, 1000.0 * t, 1000.0 * predicted);
                    ok = ok && t <= 2.0 * predicted;
                    worstRatio = std::fmax (worstRatio, t / predicted);
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "7a. both taps fall below 1e-12 within twice the predicted time (largest ratio %.2f)", worstRatio);
        check (ok, line);

        // ringSeconds against the decay of a small impulse response (straight line through the local maxima in dB
        // between 10 and 70 dB below the largest)
        double worst = 0.0;
        for (double res : { 0.5, 0.9 })
        {
            DiodeLadder dl;
            const double fs = 192000.0, g = LadderFilter::coefficient (1000.0, fs);
            const int n = (int) (0.5 * fs);
            std::vector<double> y ((size_t) n);
            for (int i = 0; i < n; ++i) { dl.process (i == 0 ? 1e-3 : 0.0, g, res, 1.0); y[(size_t) i] = std::fabs (dl.output (3)); }
            double top = 0.0; int topAt = 0;
            for (int i = 0; i < n; ++i) if (y[(size_t) i] > top) { top = y[(size_t) i]; topAt = i; }
            double sx = 0, sy = 0, sxx = 0, sxy = 0; int cnt = 0;
            for (int i = topAt + 1; i < n - 1; ++i)
            {
                if (! (y[(size_t) i] >= y[(size_t) i - 1] && y[(size_t) i] > y[(size_t) i + 1])) continue;
                const double lv = dB (y[(size_t) i] / top);
                if (lv > -10.0 || lv < -70.0) continue;
                const double t = i / fs;
                sx += t; sy += lv; sxx += t * t; sxy += t * lv; ++cnt;
            }
            const double slope = (cnt * sxy - sx * sy) / (cnt * sxx - sx * sx);
            const double measured = -60.0 / slope, predicted = DiodeLadder::ringSeconds (1000.0, res, 1.0, fs);
            std::printf ("ringing LP 24 res %.1f (k %.2f), sat 1: measured T60 %.3f ms, predicted %.3f ms\n", res, DiodeLadder::feedback (res, 1.0), 1000.0 * measured, 1000.0 * predicted);
            worst = std::fmax (worst, std::fabs (measured / predicted - 1.0));
        }
        std::snprintf (line, sizeof line, "7b. ringSeconds agrees with the decay of a small impulse within 15 %% (largest deviation %.2f %%)", 100.0 * worst);
        check (worst < 0.15, line);

        // stageSaturation, all four indices on every sample of a 200 Hz sine (0.25 s): exactly 0 when linear, below
        // 1e-10 for a tiny signal (1e-6, where 1 - tanh(x) / x ~ x^2 / 3), in [0, 1) under drive (levels 4 and 1000)
        {
            DiodeLadder lin, tiny, loud, deep;
            const double g = LadderFilter::coefficient (1000.0, 192000.0);
            double linMax = 0.0, tinyMax = 0.0, loudMin[4] = { 1, 1, 1, 1 }, loudMax[4] = {}, deepMin = 1.0, deepMax = 0.0;
            for (int i = 0; i < 48000; ++i)
            {
                const double x = std::sin (2.0 * PI * 200.0 * i / 192000.0);
                lin.process (4.0 * x, g, 0.5, 0.0); tiny.process (1e-6 * x, g, 0.5, 1.0); loud.process (4.0 * x, g, 0.5, 1.0); deep.process (1000.0 * x, g, 1.0, 1.0);
                for (int j = 0; j < 4; ++j)
                {
                    linMax  = std::fmax (linMax, std::fabs (lin.stageSaturation (j)));
                    tinyMax = std::fmax (tinyMax, std::fabs (tiny.stageSaturation (j)));
                    loudMin[j] = std::fmin (loudMin[j], loud.stageSaturation (j));
                    loudMax[j] = std::fmax (loudMax[j], loud.stageSaturation (j));
                    deepMin = std::fmin (deepMin, deep.stageSaturation (j));
                    deepMax = std::fmax (deepMax, deep.stageSaturation (j));
                }
            }
            bool range = deepMin >= 0.0 && deepMax < 1.0;
            for (int j = 0; j < 4; ++j) range = range && loudMin[j] >= 0.0 && loudMax[j] < 1.0;
            std::snprintf (line, sizeof line, "7c. stageSaturation, all four: linear %.1e, tiny signal at most %.1e (epsilon 1e-10), level 4 largest %.3f %.3f %.3f %.3f, level 1000 in [%.3f, %.6f], all in [0, 1)",
                           linMax, tinyMax, loudMax[0], loudMax[1], loudMax[2], loudMax[3], deepMin, deepMax);
            check (linMax == 0.0 && tinyMax < 1e-10 && range && loudMax[0] > 0.1, line);
        }

        // Silence ends at exactly 0: a kick, then 2 s of zero input. The output and every capacitor voltage are exactly
        // 0, and stay so for another second (a state z left over would show up there), and the speed in that silence
        // is that of a normal sample (no denormals).
        {
            bool exact = true;
            double latest = 0.0;
            for (double sat : { 1.0, 0.0 })
                for (double res : { 0.0, 0.5, 0.9 })
                {
                    DiodeLadder dl;
                    const double fs = 192000.0, g = LadderFilter::coefficient (1000.0, fs);
                    int lastNonZero = 0;
                    for (int i = 0; i < (int) (2.0 * fs); ++i)
                    {
                        dl.process (i < 40 ? 0.5 : 0.0, g, res, sat);
                        if (dl.output (3) != 0.0 || dl.output (2) != 0.0) lastNonZero = i;
                    }
                    for (int j = 0; j < 4; ++j) exact = exact && dl.stage (j) == 0.0;
                    for (int i = 0; i < (int) fs; ++i)
                    {
                        dl.process (0.0, g, res, sat);
                        for (int j = 0; j < 4; ++j) exact = exact && dl.stage (j) == 0.0;
                    }
                    latest = std::fmax (latest, lastNonZero / fs);
                }
            DiodeLadder dl;
            const double fs = 192000.0, g = LadderFilter::coefficient (1000.0, fs);
            for (int i = 0; i < (int) (2.0 * fs); ++i) dl.process (i < 40 ? 0.5 : 0.0, g, 0.9, 1.0);
            double sink = 0.0;
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < (int) (2.0 * fs); ++i) { dl.process (0.0, g, 0.9, 1.0); sink += dl.output (3); }
            const auto stop = std::chrono::steady_clock::now();
            const double ns = std::chrono::duration<double, std::nano> (stop - start).count() / (2.0 * fs);
            std::snprintf (line, sizeof line, "7d. after a kick and 2 s of silence (cutoff 1 kHz, res 0, 0.5, 0.9, sat 1 and 0) output and states are exactly 0 (last nonzero output at %.3f s), speed in that silence %.1f ns per sample%s",
                           latest, ns, sink == 0.0 ? "" : " (nonzero sum)");
            check (exact && sink == 0.0, line);
        }
    }

    //==========================================================================================================
    // 8) Speed
    {
        std::printf ("speed (192 kHz, LP 24, res 0.6, sat 1, noise):");
        for (int passes = 1; passes <= 3; ++passes)
        {
            Diode d (192000.0, 1.0, passes);
            std::printf (" %d pass%s %.1f ns per sample%s", passes, passes > 1 ? "es" : "", nanosecondsPerSample (d, 192000.0, DiodeLadder::feedback (0.6, 1.0)), passes < 3 ? "," : "");
        }
        Ladder lad (192000.0, 2);
        std::printf ("  (transistor ladder, 2 passes: %.1f ns)\n", nanosecondsPerSample (lad, 192000.0, 0.6 * 4.3));
    }

    std::printf (fails ? "\n%d test(s) failed\n" : "\nAll tests passed\n", fails);
    return fails ? 1 : 0;
}
