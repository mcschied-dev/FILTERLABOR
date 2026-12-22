// Test of the OTA cascade (Source/OtaCascade.h) against its closed small signal formula, the linear cascade and a
// Runge-Kutta reference of its own differential equation.
//   clang++ -std=c++20 -O2 -Wall -Wextra -I Source tests/ota_test.cpp -o build/filter/ota_test && ./build/filter/ota_test
//
// The reference (as in tests/compare_test.cpp) solves the model equation with classic Runge-Kutta at 1.536 MHz,
// with the analog cutoff wc = 2 pi fc and the input interpolated linearly between samples. It knows two variants
// of the feedback (review docs/codex-filtermodelle-2026-12-22.md, section 2.3):
//   A: u = x - k v4                 (linear feedback)
//   B: u = x - A T_s(k v4 / A)      (saturating feedback amplifier with headroom A, the header uses A = 1)
// Every gain of a sine is its fundamental, demodulated at its own frequency with a Hann window.
#include "OtaCascade.h"
#include <chrono>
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
    settle seconds are discarded, then at least 20 periods (and at least 0.25 s) are demodulated with a Hann window.
    rmsRatio (optional) gets the RMS of the output over the RMS of the input in the measured part (all harmonics). */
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

//==============================================================================================================
// The models behind one interface: set (cutoff, k) and tick (in) -> v4

/** The model equation, classic Runge-Kutta. headroom 0 means variant A, otherwise variant B with that A. */
struct Ode
{
    Ode (double rate, double saturation, double headroom) : h (1.0 / rate), s (saturation), root (std::sqrt (saturation)), A (headroom) {}
    void set (double fc, double kk)  { wc = 2.0 * PI * fc; k = kk; }

    double T (double x) const        { return s > 0.0 ? std::tanh (root * x) / root : x; }
    double F (double q) const        { return A > 0.0 ? A * T (q / A) : q; }

    void derivative (const double* v, double in, double* dv) const
    {
        const double u = in - F (k * v[3]);
        dv[0] = wc * T (u - v[0]);
        dv[1] = wc * T (v[0] - v[1]);
        dv[2] = wc * T (v[1] - v[2]);
        dv[3] = wc * T (v[2] - v[3]);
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
        biggest = std::fmax (biggest, std::fabs (in - F (k * y[3])));
        return y[3];
    }

    double y[4] = { 0.0, 0.0, 0.0, 0.0 };
    double h, s, root, A, wc = 0.0, k = 0.0, last = 0.0, biggest = 0.0;
};

/** OtaCascade at a given saturation, LP 24, k set directly through res = k / maxFeedback(sat). */
struct Ota
{
    Ota (double rate, double saturation, int passes) : fs (rate), s (saturation)   { f.setIterations (passes); }
    void set (double fc, double kk)   { g = LadderFilter::coefficient (fc, fs); res = kk / fmodel::OtaCascade::maxFeedback (s); }
    double tick (double in)           { return f.process (in, g, res, s, lp24); }

    fmodel::OtaCascade f;
    fmodel::Mix lp24 = fmodel::poleMix (fmodel::lowPass, 3);
    double fs, s, g = 0.0, res = 0.0;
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

/** The equation of the transistor ladder (header of Source/LadderFilter.h, saturation 1) with the same Runge-Kutta
    scheme: dv_i/dt = wc (tanh(v_{i-1}) - tanh(v_i)), v_0 = in - k v4 (as the reference in tests/compare_test.cpp). */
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
// Self oscillation: a kick of 0.5 for 0.2 ms, then silence. Frequency from the zero crossings of the last part,
// amplitude as the largest peak there, the per period peaks tell whether the cycle is steady, and the settling
// time is the last moment a period peak was more than 0.1 dB away from the final amplitude.

struct Osc { double hz = 0.0, amp = 0.0, spread = 0.0, settle = 0.0; bool finite = true, swings = false; };

template <class M>
static Osc selfOscillation (M& m, double fs, double fc, double k, double seconds)
{
    m.set (fc, k);
    const long kick = (long) (0.0002 * fs), total = (long) (seconds * fs), measureFrom = total - (long) (std::fmax (40.0 / fc, 0.25) * fs);
    std::vector<double> peaks, times;
    Osc r;
    double prev = 0.0, first = -1.0, last = -1.0, cur = 0.0, lo = 1e300, hi = 0.0;
    long count = 0;
    for (long i = 0; i < total; ++i)
    {
        const double y = m.tick (i < kick ? 0.5 : 0.0);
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
            }
        }
        prev = y;
    }
    r.swings = count >= 3 && hi > 1.0e-4;
    if (! r.swings)
        return r;
    r.hz = (double) (count - 1) * fs / (last - first);
    r.amp = hi;
    r.spread = dB (hi / lo);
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
static double nanosecondsPerSample (M& m, double fs)
{
    m.set (1500.0, 2.6);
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
int main()
{
    using namespace fmodel;
    char line[320];

    std::vector<Cell> cells;
    for (int t = 0; t < numTypes; ++t)
        for (int s = 0; s < 4; ++s)
            if (has (linear, t, s))     // every mix of the pole mixer, also the two notches the matrix does not offer for this model
                cells.push_back ({ otaCascade, t, s });

    //==========================================================================================================
    // 0) Self oscillation of the model equation, variant A against variant B (reference only, cutoff 1 kHz)
    {
        std::printf ("0) Self oscillation of the model equation (Runge-Kutta at %.3f MHz, cutoff 1 kHz, kick 0.5 for 0.2 ms)\n", refRate / 1.0e6);
        std::printf ("   per case: amplitude of v4, pitch against the cutoff, spread of the period peaks in the last part,\n");
        std::printf ("   settling time to 0.1 dB, largest internal voltage (|u| and |v1..v4|) over the run\n");
        struct Row { double headroom, sat; std::vector<double> ks; };
        const Row rows[] = {
            { 0.0, 1.0, { 4.01, 4.05, 4.3, 5.0, 8.0, 12.0 } },
            { 0.0, 0.5, { 4.05, 4.3, 8.0 } },
            { 0.0, 0.1, { 4.05, 4.3, 8.0 } },
            { 1.0, 1.0, { 4.01, 4.05, 4.3, 5.0, 8.0, 12.0 } },
            { 1.0, 0.5, { 4.05, 4.3, 8.0 } },
            { 1.0, 0.1, { 4.05, 4.3, 8.0 } },
            { 0.5, 1.0, { 4.05, 4.3 } },
            { 2.0, 1.0, { 4.05, 4.3 } },
        };
        bool allBounded = true, steady = true, scalesA = true, scalesB = true, boundB = true;
        double atOne[2][3] = {};   // [variant][k 4.05, 4.3, 8] amplitude and pitch at sat 1, for the scaling check
        double pitchOne[2][3] = {};
        for (const Row& row : rows)
        {
            std::printf ("   variant %s%s, sat %.1f\n", row.headroom > 0.0 ? "B, A = " : "A", row.headroom > 0.0 ? (row.headroom == 1.0 ? "1" : (row.headroom == 0.5 ? "0.5" : "2")) : "", row.sat);
            for (double k : row.ks)
            {
                Ode ode (refRate, row.sat, row.headroom);
                const double seconds = k < 4.02 ? 3.0 : 1.5;
                const Osc o = selfOscillation (ode, refRate, 1000.0, k, seconds);
                if (! o.finite || ! o.swings)
                {
                    std::printf ("     k %5.2f: %s\n", k, o.finite ? "no oscillation" : "UNBOUNDED");
                    allBounded = false;
                    continue;
                }
                std::printf ("     k %5.2f: amplitude %.4f, %+8.2f cent, spread %.1e dB, settles in %.3f s, largest voltage %.3f\n",
                             k, o.amp, cents (o.hz, 1000.0), o.spread, o.settle, ode.biggest);
                steady = steady && o.spread < 0.01;
                const int v = row.headroom > 0.0 ? 1 : 0, ki = k == 4.05 ? 0 : (k == 4.3 ? 1 : (k == 8.0 ? 2 : -1));
                if (ki >= 0 && (row.headroom == 0.0 || row.headroom == 1.0))
                {
                    if (row.sat == 1.0) { atOne[v][ki] = o.amp; pitchOne[v][ki] = o.hz; }
                    else
                    {
                        const bool ok = std::fabs (dB (o.amp * std::sqrt (row.sat) / atOne[v][ki])) < 0.05 && std::fabs (cents (o.hz, pitchOne[v][ki])) < 0.1;
                        (v == 0 ? scalesA : scalesB) = (v == 0 ? scalesA : scalesB) && ok;
                    }
                }
                if (row.headroom > 0.0)
                    boundB = boundB && ode.biggest <= row.headroom / std::sqrt (row.sat) + 0.5;   // + the kick
            }
        }
        check (allBounded, "0a. both variants have a bounded limit cycle for every k from 4.01 to 12 (sat 1) and at sat 0.5 and 0.1");
        check (steady, "0b. every limit cycle is steady: the period peaks of the last part differ by less than 0.01 dB");
        check (scalesA && scalesB, "0c. both variants scale with the saturation: amplitude times sqrt(sat) and pitch as at sat 1 (0.05 dB, 0.1 cent)");
        check (boundB, "0d. variant B: every internal voltage stays below A / sqrt(sat) plus the kick");
        std::snprintf (line, sizeof line, "0e. variant B (A = 1) stays near the cutoff, variant A does not: at k = 4.3 %+.1f against %+.1f cent",
                       cents (pitchOne[1][1], 1000.0), cents (pitchOne[0][1], 1000.0));
        check (std::fabs (cents (pitchOne[1][1], 1000.0)) < 35.0 && std::fabs (cents (pitchOne[0][1], 1000.0)) > 200.0, line);

        // The reference itself at twice its rate (review, section 5.1)
        Ode a (refRate, 1.0, 1.0), b (2.0 * refRate, 1.0, 1.0);
        const Osc oa = selfOscillation (a, refRate, 5000.0, 4.3, 0.5), ob = selfOscillation (b, 2.0 * refRate, 5000.0, 4.3, 0.5);
        std::snprintf (line, sizeof line, "0f. reference at 1.536 and 3.072 MHz agree (variant B, 5 kHz, k = 4.3): %.4f cent, %.5f dB",
                       cents (oa.hz, ob.hz), dB (oa.amp / ob.amp));
        check (std::fabs (cents (oa.hz, ob.hz)) < 0.05 && std::fabs (dB (oa.amp / ob.amp)) < 0.005, line);
    }

    //==========================================================================================================
    // 1) Small signal gain of every cell against magnitude(), input 1e-4
    {
        const double rates[2] = { 192000.0, 384000.0 };
        double worst = 0.0; const char* where = ""; double whereHz = 0.0;
        int count = 0;
        for (double fs : rates)
            for (double sat : { 1.0, 0.5 })
                for (double res : { 0.0, 0.7 })
                    for (const Cell& c : cells)
                    {
                        const Mix m = poleMix (c.type, c.slope);
                        for (int j = 0; j < 8; ++j)
                        {
                            const double fc = 1000.0, f = fc * std::pow (2.0, -2.0 + 4.0 * j / 7.0);
                            if (c.type == notch && std::fabs (f / fc - 1.0) < 0.2) continue;
                            OtaCascade ota;
                            const double g = LadderFilter::coefficient (fc, fs);
                            const double settle = 0.1 + 12.0 * OtaCascade::ringSeconds (fc, res, sat, fs);
                            const double got = sineGain ([&] (double x) { return ota.process (x, g, res, sat, m); }, f, fs, 1e-4, settle);
                            const double d = std::fabs (dB (got) - dB (OtaCascade::magnitude (c.type, c.slope, f, fc, res, sat, fs)));
                            if (d > worst) { worst = d; where = responseName (c.type, c.slope); whereHz = f; }
                            ++count;
                        }
                    }
        std::snprintf (line, sizeof line, "1a. small signal (1e-4), 14 cells, res 0 and 0.7, sat 1 and 0.5, 192 and 384 kHz: %d gains on the formula, largest deviation %.1e dB (%s at %.0f Hz)",
                       count, worst, where, whereHz);
        check (worst < 0.05, line);

        double lpWorst = 0.0;
        for (int s = 0; s < 4; ++s)
        {
            OtaCascade ota; const Mix m = poleMix (lowPass, s);
            const double g = LadderFilter::coefficient (1000.0, 192000.0);
            lpWorst = std::fmax (lpWorst, std::fabs (dB (sineGain ([&] (double x) { return ota.process (x, g, 0.0, 1.0, m); }, 2.0, 192000.0, 1e-4, 0.1))));
        }
        // (at fc / 500 the formula itself gives LP 24 a loss of 40 log10 (1 + 0.002^2) = 7e-5 dB)
        std::snprintf (line, sizeof line, "1b. res 0: every low pass cell has gain 1 at fc / 500 (largest deviation %.5f dB)", lpWorst);
        check (lpWorst < 0.001, line);

        std::snprintf (line, sizeof line, "1c. maxFeedback: %.2f at sat 0, %.2f at 0.4, %.2f at 1, feedback(0.5, 1) = %.3f",
                       OtaCascade::maxFeedback (0.0), OtaCascade::maxFeedback (0.4), OtaCascade::maxFeedback (1.0), OtaCascade::feedback (0.5, 1.0));
        check (OtaCascade::maxFeedback (0.0) == LinearCascade::maxFeedback() && std::fabs (OtaCascade::maxFeedback (0.4) - 4.0) < 1e-12
               && OtaCascade::maxFeedback (1.0) == 4.3 && std::fabs (OtaCascade::feedback (0.5, 1.0) - 2.15) < 1e-12, line);
        check (std::isinf (OtaCascade::ringSeconds (1000.0, 1.0, 1.0, 192000.0)) && std::isfinite (OtaCascade::ringSeconds (1000.0, 1.0, 0.3, 192000.0)),
               "1d. ringSeconds is infinite where the filter self oscillates (res 1, sat 1) and finite at res 1, sat 0.3 (k = 3.95)");

        // 1e. Display bound: magnitude holds k at 3.9. The drawn curve is (1 + bass k) magnitude for the low pass
        //     cells (k unbounded, as fmodel::inputGain gives it, bass 1 as the worst case) and magnitude for the others.
        //     Over every cell, res 0 to 1 and sat 0 to 1 it stays finite and below the ceiling; below k = 3.9 it equals
        //     the formula without the bound (written out here). The highest point, found with a finer grid in a
        //     scratch run, is +46.5 dB (LP 6 at res 1, sat 1, 994 Hz: 1 + 4.3 times the bounded peak); ceiling 50 dB.
        {
            const double fs = 192000.0, fc = 1000.0, ceilingDb = 50.0;
            double highest = -1e300, unchanged = 0.0;
            const char* highCell = ""; double highRes = 0.0, highSat = 0.0;
            bool finite = true;
            for (const Cell& c : cells)
                for (int si = 0; si <= 10; ++si)
                    for (int ri = 0; ri <= 200; ++ri)
                    {
                        const double sat = si / 10.0, res = ri / 200.0, k = OtaCascade::feedback (res, sat);
                        const double gain = c.type == lowPass ? 1.0 + k : 1.0;
                        for (int j = 0; j < 642; ++j)
                        {
                            // 20 Hz to 20 kHz in 241 steps, then 401 steps from 0.8 to 1.25 times the cutoff (the peaks)
                            const double f = j < 241 ? 20.0 * std::pow (1000.0, j / 240.0) : 0.8 * fc * std::pow (1.5625, (j - 241) / 400.0);
                            const double mag = OtaCascade::magnitude (c.type, c.slope, f, fc, res, sat, fs);
                            finite = finite && std::isfinite (mag);
                            const double drawn = dB (gain * mag);
                            if (drawn > highest) { highest = drawn; highCell = responseName (c.type, c.slope); highRes = res; highSat = sat; }
                            if (k < OtaCascade::displayFeedback)
                            {
                                const double w = std::tan (PI * f / fs) / LadderFilter::coefficient (fc, fs);
                                const Mix m = poleMix (c.type, c.slope);
                                const std::complex<double> L = 1.0 / std::complex<double> (1.0, w), L2 = L * L;
                                std::complex<double> num = m.c[4];
                                for (int i = 3; i >= 0; --i) num = num * L + m.c[i];
                                const double plain = std::abs (num / (1.0 + k * L2 * L2));
                                unchanged = std::fmax (unchanged, std::fabs (mag - plain) / plain);
                            }
                        }
                    }
            std::snprintf (line, sizeof line, "1e. display bound: over 14 cells, res 0 to 1, sat 0 to 1, 20 Hz to 20 kHz (fine around the cutoff) the drawn curve is "
                           "finite (%s) and at most %+.1f dB (%s, res %.3f, sat %.1f; ceiling %+.0f dB), below k = 3.9 equal to the "
                           "unbounded formula (largest relative difference %.1e)", finite ? "yes" : "no", highest, highCell, highRes,
                           highSat, ceilingDb, unchanged);
            check (finite && highest <= ceilingDb && unchanged == 0.0, line);
        }
    }

    //==========================================================================================================
    // 2) Against the reference (variant B, A = 1) at 192 kHz: self oscillation and drive, 1, 2 and 3 passes
    {
        std::printf ("\n2) OtaCascade against the reference of its equation, 192 kHz\n");
        const double fs = 192000.0;
        double oscCents = 0.0, oscDb = 0.0;
        bool finite = true;
        for (double sat : { 1.0, 0.5 })
            for (double fc : { 200.0, 1000.0, 5000.0 })
            {
                const double k = OtaCascade::maxFeedback (sat);   // res 1
                Ode ode (refRate, sat, 1.0);
                const Osc r = selfOscillation (ode, refRate, fc, k, 0.4 + 300.0 / fc);
                std::printf ("   self oscillation, res 1, sat %.1f (k = %.2f), cutoff %4.0f Hz: reference %+7.2f cent, amplitude %.4f |", sat, k, fc, cents (r.hz, fc), r.amp);
                for (int passes = 1; passes <= 3; ++passes)
                {
                    Ota ota (fs, sat, passes);
                    const Osc o = selfOscillation (ota, fs, fc, k, 0.4 + 300.0 / fc);
                    if (! o.finite || ! o.swings) { std::printf (" %d: %s", passes, o.finite ? "no oscillation" : "unbounded"); finite = false; continue; }
                    std::printf (" %d pass%s %+.3f cent %+.4f dB", passes, passes > 1 ? "es" : "  ", cents (o.hz, r.hz), dB (o.amp / r.amp));
                    if (passes == 2) { oscCents = std::fmax (oscCents, std::fabs (cents (o.hz, r.hz))); oscDb = std::fmax (oscDb, std::fabs (dB (o.amp / r.amp))); }
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "2a. self oscillation at 200 Hz, 1 kHz, 5 kHz (2 passes): %.3f cent, %.4f dB from the reference", oscCents, oscDb);
        check (finite && oscCents < 2.0 && oscDb < 0.2, line);

        double toneDb = 0.0, tonePp = 0.0;
        const double k = OtaCascade::feedback (0.3, 1.0);
        for (double level : { 1.0, 4.0, 16.0 })
        {
            Ode ode (refRate, 1.0, 1.0);
            const Tone r = driveTone (ode, refRate, 220.0, 1000.0, k, level);
            std::printf ("   sine 220 Hz, level %4.1f, cutoff 1 kHz, res 0.3 (k = %.2f): reference %+.3f dB, THD %.3f %% |", level, k, r.gainDb, r.thd);
            for (int passes = 1; passes <= 3; ++passes)
            {
                Ota ota (fs, 1.0, passes);
                const Tone t = driveTone (ota, fs, 220.0, 1000.0, k, level);
                std::printf (" %d: %+.4f dB %+.4f pp", passes, t.gainDb - r.gainDb, t.thd - r.thd);
                if (passes == 2) { toneDb = std::fmax (toneDb, std::fabs (t.gainDb - r.gainDb)); tonePp = std::fmax (tonePp, std::fabs (t.thd - r.thd)); }
            }
            std::printf ("\n");
        }
        std::snprintf (line, sizeof line, "2b. drive (2 passes): fundamental %.4f dB, distortion %.4f percentage points from the reference", toneDb, tonePp);
        check (toneDb < 0.05 && tonePp < 0.1, line);

        // The rates the filter really runs at, up to a 20 kHz cutoff (printed, judged only for staying bounded)
        bool high = true;
        for (double rate : { 176400.0, 768000.0 })
        {
            std::printf ("   %.1f kHz, res 1, sat 1, 2 passes:", rate / 1000.0);
            for (double fc : { 1000.0, 10000.0, 15000.0, 20000.0 })
            {
                Ode ode (refRate, 1.0, 1.0);
                const Osc r = selfOscillation (ode, refRate, fc, 4.3, 0.35);
                Ota ota (rate, 1.0, 2);
                const Osc o = selfOscillation (ota, rate, fc, 4.3, 0.35);
                if (! o.finite || ! o.swings) { std::printf (" [%.0f Hz: %s]", fc, o.finite ? "no oscillation" : "unbounded"); high = false; continue; }
                std::printf (" [%.0f Hz: %+.2f cent, %+.3f dB]", fc, cents (o.hz, r.hz), dB (o.amp / r.amp));
                high = high && o.amp < 0.2;
            }
            std::printf ("\n");
        }
        check (high, "2c. at 176.4 and 768 kHz the self oscillation up to a 20 kHz cutoff is bounded (amplitude below 0.2)");

        // Self oscillation along maxFeedback: res 1 while the saturation goes from 0 to 1
        std::printf ("   res 1 along the saturation (192 kHz, cutoff 1 kHz, 2 passes):");
        bool along = true;
        for (double sat : { 0.0, 0.2, 0.38, 0.42, 0.5, 0.6, 0.8, 1.0 })
        {
            Ota ota (fs, sat, 2);
            const Osc o = selfOscillation (ota, fs, 1000.0, OtaCascade::maxFeedback (sat), 3.0);
            if (! o.finite) { along = false; std::printf (" [sat %.2f unbounded]", sat); continue; }
            if (! o.swings) std::printf (" [sat %.2f: k %.2f, decays]", sat, OtaCascade::maxFeedback (sat));
            else            std::printf (" [sat %.2f: k %.2f, %.4f, %+.1f cent]", sat, OtaCascade::maxFeedback (sat), o.amp, cents (o.hz, 1000.0));
            along = along && (sat < 0.4 ? ! o.swings : (o.swings && o.amp < 0.135));
        }
        std::printf ("\n");
        check (along, "2d. res 1: no oscillation below sat 0.4 (k < 4), above it the amplitude stays below 0.135");

        // The oscillation dies when the resonance goes back, and there is no oscillation below k = 4 after a hard burst
        {
            Ota ota (fs, 1.0, 2);
            ota.set (1000.0, 4.3);
            for (int i = 0; i < (int) (0.5 * fs); ++i) ota.tick (i < 40 ? 0.5 : 0.0);
            ota.set (1000.0, OtaCascade::feedback (0.9, 1.0));
            double tail = 0.0;
            for (int i = 0; i < (int) (1.0 * fs); ++i) { const double y = ota.tick (0.0); if (i > (int) (0.9 * fs)) tail = std::fmax (tail, std::fabs (y)); }
            Ota near (fs, 1.0, 2);
            near.set (1000.0, 3.98);
            Noise nz;
            for (int i = 0; i < (int) (0.2 * fs); ++i) near.tick (8.0 * nz.next());
            double tail2 = 0.0;
            for (int i = 0; i < (int) (8.0 * fs); ++i) { const double y = near.tick (0.0); if (i > (int) (7.9 * fs)) tail2 = std::fmax (tail2, std::fabs (y)); }
            std::snprintf (line, sizeof line, "2e. back to res 0.9 the oscillation dies (%.1e after 1 s), after a burst of noise at level 8 with k = 3.98 nothing keeps ringing (%.1e after 8 s)", tail, tail2);
            check (tail < 1e-6 && tail2 < 1e-6, line);
        }
    }

    //==========================================================================================================
    // 2L) Large signal at high cutoff: the fundamental of a driven sine (at a quarter of the cutoff) through LP 24
    //     against the reference, at the lowest and the highest real rate. For context the transistor ladder against
    //     the reference of its own equation at the same k. The small signal column (level 1e-3) shows the part that
    //     is the frequency warping of the trapezoidal rule alone (the reference uses the analog wc = 2 pi fc).
    {
        std::printf ("\n2L) Large signal at high cutoff: LP 24, sine at fc / 4, sat 1, error of the fundamental against the reference in dB\n");
        double worst176 = 0.0, worst768 = 0.0, worstLadder176 = 0.0, worstLadder768 = 0.0;
        bool ok = true;
        for (double fc : { 10000.0, 20000.0 })
            for (double res : { 0.5, 1.0 })
                for (double level : { 1e-3, 4.0, 16.0, 64.0 })
                {
                    const double k = OtaCascade::feedback (res, 1.0), f = 0.25 * fc, settle = 0.05;
                    Ode oRef (refRate, 1.0, 1.0); LadderOde lRef (refRate);
                    oRef.set (fc, k); lRef.set (fc, k);
                    const double oR = sineGain ([&] (double x) { return oRef.tick (x); }, f, refRate, level, settle);
                    const double lR = sineGain ([&] (double x) { return lRef.tick (x); }, f, refRate, level, settle);
                    std::printf ("   fc %5.0f, res %.1f (k %.2f), level %6.3f: reference OTA %+7.2f, ladder %+7.2f dB |", fc, res, k, level, dB (oR), dB (lR));
                    for (double rate : { 176400.0, 768000.0 })
                    {
                        std::printf (" %.1f kHz: OTA", rate / 1000.0);
                        double ota2 = 0.0;
                        for (int passes = 1; passes <= 3; ++passes)
                        {
                            Ota ota (rate, 1.0, passes); ota.set (fc, k);
                            const double e = dB (sineGain ([&] (double x) { return ota.tick (x); }, f, rate, level, settle)) - dB (oR);
                            std::printf (" %+.3f", e);
                            if (passes == 2) ota2 = std::fabs (e);
                        }
                        Ladder lad (rate, 2); lad.set (fc, k);
                        const double ls = dB (sineGain ([&] (double x) { return lad.tick (x); }, f, rate, level, settle)) - dB (lR);
                        const double le = std::fabs (ls);
                        std::printf (", ladder (2) %+.3f |", ls);
                        if (level < 1.0) continue;   // the small signal row is context only
                        const double bound = rate < 200000.0 ? 0.6 : 0.1;
                        ok = ok && (ota2 <= bound || ota2 <= le + 0.1);
                        if (rate < 200000.0) { worst176 = std::fmax (worst176, ota2); worstLadder176 = std::fmax (worstLadder176, le); }
                        else                 { worst768 = std::fmax (worst768, ota2); worstLadder768 = std::fmax (worstLadder768, le); }
                    }
                    std::printf ("\n");
                }
        std::snprintf (line, sizeof line, "2f. large signal at high cutoff (2 passes): OTA at most %.3f dB at 176.4 kHz (ladder %.3f), %.3f dB at 768 kHz (ladder %.3f); bound 0.6 / 0.1 dB or ladder + 0.1",
                       worst176, worstLadder176, worst768, worstLadder768);
        check (ok, line);
    }

    //==========================================================================================================
    // 2R) Convergence of Newton: the residual of the implicit system after 1, 2, 3, 4 passes, sample by sample.
    //     R_0 = u - (x - T(k v4)), R_i = v_i - z_i - g T(v_{i-1} - v_i), the largest |R|. The states z before each
    //     call are tracked outside from the outputs (z' = 2 v - z, the arithmetic of the header).
    {
        std::printf ("\n2R) Newton residual after each pass (largest |R| of the five equations)\n");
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
        double worstRatio = 0.0;
        for (const Run& r : runs)
        {
            OtaCascade f; const Mix m = poleMix (lowPass, 3);
            Noise nz;
            double z[4] = { 0.0, 0.0, 0.0, 0.0 };
            const double k = OtaCascade::feedback (r.res, 1.0);
            double g = LadderFilter::coefficient (r.fc, r.rate);
            double maxR[5] = { 0.0, 0.0, 0.0, 0.0, 0.0 }, atWorst[5] = { 0.0, 0.0, 0.0, 0.0, 0.0 };
            const int n = (int) (0.05 * r.rate);
            for (int i = 0; i < n; ++i)
            {
                if (r.noise && i % 64 == 0) g = LadderFilter::coefficient (20.0 * std::pow (1000.0, 0.5 + 0.5 * nz.next()), r.rate);
                const double x = r.noise ? r.level * nz.next() : r.level * std::sin (2.0 * PI * 0.25 * r.fc * i / r.rate);
                double res[5];
                for (int p = 1; p <= 4; ++p)
                {
                    OtaCascade c = f; c.setIterations (p);
                    c.process (x, g, r.res, 1.0, m);
                    double worst = std::fabs (c.input() - (x - std::tanh (k * c.stage (3))));
                    double prev = c.input();
                    for (int j = 0; j < 4; ++j)
                    {
                        worst = std::fmax (worst, std::fabs (c.stage (j) - z[j] - g * std::tanh (prev - c.stage (j))));
                        prev = c.stage (j);
                    }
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
                f.process (x, g, r.res, 1.0, m);
                for (int j = 0; j < 4; ++j) z[j] = 2.0 * f.stage (j) - z[j];
            }
            const bool hardest = r.rate == 176400.0 && r.fc == 20000.0 && r.level == 64.0 && r.res == 1.0;
            if (hardest || r.noise)
                std::printf ("   %.1f kHz, %s, level %.0f, res %.1f: largest residual over 50 ms after pass 1..4: %.2e %.2e %.2e %.2e;"
                             " at the sample with the largest pass 1 residual: %.2e %.2e %.2e %.2e\n",
                             r.rate / 1000.0, r.noise ? "noise, cutoff jumps 20 Hz to 20 kHz" : "fc 20 kHz, sine 5 kHz", r.level, r.res,
                             maxR[1], maxR[2], maxR[3], maxR[4], atWorst[1], atWorst[2], atWorst[3], atWorst[4]);
        }
        std::snprintf (line, sizeof line, "2g. Newton never grows the residual from one pass to the next above the rounding floor (%ld of %ld samples did, largest ratio %.2f, %zu runs)",
                       growths, samples, worstRatio, runs.size());
        check (growths == 0, line);
    }

    //==========================================================================================================
    // 3) sat = 0 is the linear cascade
    {
        double worst = 0.0;
        for (const Cell& c : cells)
            for (double res : { 0.5, 1.0 })
            {
                OtaCascade ota; LinearCascade lin; Noise nz; const Mix m = poleMix (c.type, c.slope);
                double diff = 0.0, scale = 0.0, g = 0.0;
                for (int i = 0; i < 200000; ++i)
                {
                    if (i % 64 == 0) g = LadderFilter::coefficient (20.0 * std::pow (1000.0, 0.5 + 0.5 * nz.next()), 192000.0);
                    const double x = 3.0 * nz.next();
                    const double a = ota.process (x, g, res, 0.0, m), b = lin.process (x, g, res, m);
                    diff = std::fmax (diff, std::fabs (a - b));
                    scale = std::fmax (scale, std::fabs (b));
                }
                worst = std::fmax (worst, diff / scale);
            }
        std::snprintf (line, sizeof line, "3a. sat 0 equals LinearCascade for every cell at res 0.5 and 1 with cutoff jumps (largest difference %.1e of the peak)", worst);
        check (worst < 1e-9, line);

        // No step at sat 0: the linear path (one exact pass) and the Newton path with a tiny saturation agree
        double near = 0.0;
        for (double tiny : { 1e-12, 1e-9, 1e-6 })
        {
            OtaCascade a, b; Noise nz; const Mix m = poleMix (highPass, 3);
            double diff = 0.0, scale = 0.0;
            const double g = LadderFilter::coefficient (1000.0, 192000.0);
            for (int i = 0; i < 100000; ++i)
            {
                const double x = 4.0 * nz.next();
                const double ya = a.process (x, g, 1.0, 0.0, m), yb = b.process (x, g, 1.0, tiny, m);
                diff = std::fmax (diff, std::fabs (ya - yb));
                scale = std::fmax (scale, std::fabs (ya));
            }
            std::printf ("   sat %.0e against sat 0 (HP 24, res 1, noise at level 4): largest difference %.1e of the peak\n", tiny, diff / scale);
            if (tiny == 1e-9) near = diff / scale;
        }
        std::snprintf (line, sizeof line, "3b. no step at sat 0: sat 1e-9 differs from sat 0 by %.1e of the peak", near);
        check (near < 1e-6, line);
    }

    //==========================================================================================================
    // 4) Difference to the transistor ladder (printed): both at 192 kHz, 2 passes, saturation 1, the same k
    {
        std::printf ("\n4) OTA cascade against transistor ladder (192 kHz, 2 passes, sat 1, same k)\n");
        const double fs = 192000.0;
        for (double res : { 0.9, 1.0 })
        {
            const double k = OtaCascade::feedback (res, 1.0);
            std::printf ("   LP 24 pass band at 50 Hz, cutoff 1 kHz, res %.1f (k = %.2f), small signal %.2f dB:", res, k, dB (1.0 / (1.0 + k)));
            for (double level : { 0.1, 1.0, 4.0 })
            {
                Ota ota (fs, 1.0, 2); Ladder lad (fs, 2);
                ota.set (1000.0, k); lad.set (1000.0, k);
                const double a = sineGain ([&] (double x) { return ota.tick (x); }, 50.0, fs, level, 0.5);
                const double b = sineGain ([&] (double x) { return lad.tick (x); }, 50.0, fs, level, 0.5);
                std::printf (" level %.1f: OTA %+.2f, ladder %+.2f dB |", level, dB (a), dB (b));
            }
            std::printf ("\n");
        }
        const double k = OtaCascade::feedback (0.3, 1.0);
        struct Case { double level, offset; };
        for (const Case cs : { Case { 1.0, 0.0 }, Case { 4.0, 0.0 }, Case { 16.0, 0.0 }, Case { 4.0, 0.25 } })
        {
            Ota ota (fs, 1.0, 2); Ladder lad (fs, 2);
            const Tone a = driveTone (ota, fs, 220.0, 1000.0, k, cs.level, cs.offset);
            const Tone b = driveTone (lad, fs, 220.0, 1000.0, k, cs.level, cs.offset);
            std::printf ("   sine 220 Hz, level %4.1f%s, cutoff 1 kHz, res 0.3: harmonics H2..H7 in dB below the fundamental\n", cs.level, cs.offset > 0.0 ? " plus DC offset 0.25 of the level" : "");
            for (int j = 0; j < 2; ++j)
            {
                const Tone& t = j == 0 ? a : b;
                std::printf ("     %-7s fundamental %+6.2f dB, THD %6.3f %%:", j == 0 ? "OTA" : "ladder", t.gainDb, t.thd);
                for (int h = 2; h <= 7; ++h) std::printf (" %7.1f", dB (t.h[h] / t.h[1]));
                std::printf ("\n");
            }
        }
        for (double kk : { 4.05, 4.3 })
        {
            Ota ota (fs, 1.0, 2); Ladder lad (fs, 2);
            const Osc a = selfOscillation (ota, fs, 1000.0, kk, 1.5), b = selfOscillation (lad, fs, 1000.0, kk, 1.5);
            std::printf ("   self oscillation k = %.2f, cutoff 1 kHz: OTA amplitude %.4f at %+.2f cent, ladder %.4f at %+.2f cent\n",
                         kk, a.amp, cents (a.hz, 1000.0), b.amp, cents (b.hz, 1000.0));
        }

        // Large signal of the pole mixer: notch depth at its centre and the leak of a low sine through HP 18 and HP 24
        const double fc = 2000.0, g = LadderFilter::coefficient (fc, fs);
        for (double res : { 0.0, 0.7 })
        {
            const double kr = OtaCascade::feedback (res, 1.0);
            std::printf ("   pole mixer, large signal, res %.1f (k = %.2f), cutoff 2 kHz, sat 1: fundamental (all harmonics) in dB, ladder at the same k\n", res, kr);
            struct Probe { int type, slope; double hz; double levels[3]; };
            const Probe probes[4] = { { highPass, 2, 55.0, { 1.0, 4.0, 16.0 } }, { highPass, 3, 55.0, { 1.0, 4.0, 16.0 } },
                                      { notch, 1, fc, { 0.25, 1.0, 4.0 } }, { notch, 3, fc, { 0.25, 1.0, 4.0 } } };
            for (const Probe& p : probes)
            {
                const Mix m = poleMix (p.type, p.slope);
                std::printf ("     %-8s at %4.0f Hz, small signal %7.1f dB:", responseName (p.type, p.slope), p.hz, dB (OtaCascade::magnitude (p.type, p.slope, p.hz, fc, res, 1.0, fs)));
                for (double level : p.levels)
                {
                    OtaCascade ota; LadderFilter lad; lad.setIterations (2); lad.setSaturation (1.0);
                    double ra = 0.0, rb = 0.0;
                    const double a = sineGain ([&] (double x) { return ota.process (x, g, res, 1.0, m); }, p.hz, fs, level, 0.5, &ra);
                    const double b = sineGain ([&] (double x) { lad.process (x, g, kr); return lad.mixed (m.c); }, p.hz, fs, level, 0.5, &rb);
                    std::printf (" | level %5.2f: OTA %6.1f (%6.1f), ladder %6.1f (%6.1f)", level, dB (a), dB (ra), dB (b), dB (rb));
                }
                std::printf ("\n");
            }
        }
    }

    //==========================================================================================================
    // 5) Stress: noise at level 4, cutoff jumps every 64 samples, saturation jumps every 997 samples, res 1
    {
        bool finite = true;
        double overall = 0.0;
        for (double fs : { 176400.0, 192000.0, 768000.0 })
            for (int passes : { 1, 2, 3 })
            {
                std::printf ("stress res 1, %.1f kHz, %d pass%s, peaks:", fs / 1000.0, passes, passes > 1 ? "es" : "");
                for (const Cell& c : cells)
                {
                    if (passes != 2 && ! (c.type == lowPass && c.slope == 3) && ! (c.type == highPass && c.slope == 3)) continue;
                    OtaCascade ota; ota.setIterations (passes); Noise nz; const Mix m = poleMix (c.type, c.slope);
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
                        const double y = ota.process (4.0 * nz.next(), g, 1.0, sat, m);
                        if (! std::isfinite (y)) { finite = false; break; }
                        peak = std::fmax (peak, std::fabs (y));
                    }
                    std::printf (" [%s %.1f]", responseName (c.type, c.slope), peak);
                    overall = std::fmax (overall, peak);
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "5a. stress test (176.4, 192, 768 kHz, sat jumping between 0, 1e-6, 1 and random): every cell stays finite (largest peak %.1f)", overall);
        check (finite, line);

        // A NaN or an infinite input does not poison the states: the next outputs are finite and fall to zero
        bool healed = true;
        double after = 0.0;
        for (double bad : { std::nan (""), HUGE_VAL, -HUGE_VAL })
            for (double sat : { 1.0, 0.0 })
            {
                OtaCascade ota; const Mix m = poleMix (bandPass, 1);
                const double g = LadderFilter::coefficient (1000.0, 192000.0);
                for (int i = 0; i < 1000; ++i) ota.process (std::sin (0.03 * i), g, 1.0, sat, m);
                ota.process (bad, g, 1.0, sat, m);
                double tail = 0.0;
                for (int i = 0; i < 192000; ++i)
                {
                    const double y = ota.process (0.0, g, 1.0, sat, m);
                    if (! std::isfinite (y)) healed = false;
                    if (i >= 191000) tail = std::fmax (tail, std::fabs (y));
                }
                after = std::fmax (after, tail);
            }
        std::snprintf (line, sizeof line, "5b. NaN, +inf or -inf in, then silence (sat 1 and 0, res 1): every output finite, %.1e after 1 s", after);
        check (healed && after == 0.0, line);
    }

    //==========================================================================================================
    // 6) Silence after the input stops (res 0.9, cutoff 1 kHz): below 1e-12 within twice the predicted time, where the
    //    prediction is ringSeconds times (dB from the level at the stop down to 1e-12) / 60
    {
        bool ok = true; double worstRatio = 0.0;
        for (double fs : { 192000.0, 384000.0 })
            for (double sat : { 1.0, 0.5 })
            {
                const double ring = OtaCascade::ringSeconds (1000.0, 0.9, sat, fs);
                std::printf ("silence res 0.9, sat %.1f, %.0f kHz, ringSeconds %.2f ms, time to 1e-12 (prediction):", sat, fs / 1000.0, 1000.0 * ring);
                for (const Cell& c : cells)
                {
                    OtaCascade ota; Noise nz; const Mix m = poleMix (c.type, c.slope);
                    const double g = LadderFilter::coefficient (1000.0, fs);
                    const int on = (int) (0.25 * fs), total = on + (int) (1.0 * fs);
                    double level = 0.0; int last = on;
                    for (int i = 0; i < total; ++i)
                    {
                        const double y = ota.process (i < on ? nz.next() : 0.0, g, 0.9, sat, m);
                        if (i >= on - (int) (0.01 * fs) && i < on) level = std::fmax (level, std::fabs (y));
                        if (i >= on && std::fabs (y) >= 1e-12) last = i;
                    }
                    const double t = (last + 1 - on) / fs, predicted = ring * dB (level / 1e-12) / 60.0;
                    std::printf (" [%s %.1f (%.1f)]", responseName (c.type, c.slope), 1000.0 * t, 1000.0 * predicted);
                    ok = ok && t <= 2.0 * predicted;
                    worstRatio = std::fmax (worstRatio, t / predicted);
                }
                std::printf ("\n");
            }
        std::snprintf (line, sizeof line, "6a. every cell falls below 1e-12 within twice the predicted time (largest ratio %.2f)", worstRatio);
        check (ok, line);

        // ringSeconds against the decay of a small impulse response (straight line through the local maxima in dB
        // between 10 and 70 dB below the largest)
        double worst = 0.0;
        for (double res : { 0.5, 0.9 })
        {
            OtaCascade ota; const Mix m = poleMix (lowPass, 3);
            const double fs = 192000.0, g = LadderFilter::coefficient (1000.0, fs);
            const int n = (int) (0.5 * fs);
            std::vector<double> y ((size_t) n);
            for (int i = 0; i < n; ++i) y[(size_t) i] = std::fabs (ota.process (i == 0 ? 1e-3 : 0.0, g, res, 1.0, m));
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
            const double measured = -60.0 / slope, predicted = OtaCascade::ringSeconds (1000.0, res, 1.0, fs);
            std::printf ("ringing LP 24 res %.1f, sat 1: measured T60 %.3f ms, predicted %.3f ms\n", res, 1000.0 * measured, 1000.0 * predicted);
            worst = std::fmax (worst, std::fabs (measured / predicted - 1.0));
        }
        std::snprintf (line, sizeof line, "6b. ringSeconds agrees with the decay of a small impulse within 15 %% (largest deviation %.2f %%)", 100.0 * worst);
        check (worst < 0.15, line);

        // stageSaturation: 0 when linear, grows with the level, stays below 1
        OtaCascade lin, quiet, loud;
        const Mix m = poleMix (lowPass, 3);
        const double g = LadderFilter::coefficient (1000.0, 192000.0);
        for (int i = 0; i < 2000; ++i)
        {
            const double x = std::sin (2.0 * PI * 200.0 * i / 192000.0);
            lin.process (4.0 * x, g, 0.5, 0.0, m); quiet.process (0.01 * x, g, 0.5, 1.0, m); loud.process (4.0 * x, g, 0.5, 1.0, m);
        }
        std::snprintf (line, sizeof line, "6c. stageSaturation of stage 1: %.4f linear, %.2e at level 0.01, %.3f at level 4 (in [0, 1))",
                       lin.stageSaturation (0), quiet.stageSaturation (0), loud.stageSaturation (0));
        check (lin.stageSaturation (0) == 0.0 && quiet.stageSaturation (0) < 1e-3 && loud.stageSaturation (0) > 0.1 && loud.stageSaturation (0) < 1.0, line);
    }

    //==========================================================================================================
    // 7) Speed
    {
        std::printf ("speed (192 kHz, LP 24, res 0.6, sat 1, noise):");
        for (int passes = 1; passes <= 3; ++passes)
        {
            Ota ota (192000.0, 1.0, passes);
            std::printf (" %d pass%s %.1f ns per sample%s", passes, passes > 1 ? "es" : "", nanosecondsPerSample (ota, 192000.0), passes < 3 ? "," : "");
        }
        Ladder lad (192000.0, 2);
        std::printf ("  (transistor ladder, 2 passes: %.1f ns)\n", nanosecondsPerSample (lad, 192000.0));
    }

    std::printf (fails ? "\n%d test(s) failed\n" : "\nAll tests passed\n", fails);
    return fails ? 1 : 0;
}
