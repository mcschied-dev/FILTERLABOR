// Test of the low pass gate (Source/LowPassGate.h).
//   clang++ -std=c++20 -O2 -Wall -Wextra -I Source tests/lpg_test.cpp -o build/filter/lpg_test && ./build/filter/lpg_test
//
// References (review docs/codex-filtermodelle-2026-12-22.md, section 5.1):
//   A  the closed steady state formula with the warping of the trapezoidal rule (LowPassGate::magnitude),
//   C  the differential equations of element and audio path together, solved with Runge-Kutta 4 at 8 times the
//      rate of the core (class Ode below, itself checked against 16 times).
// The core is linear in the audio (no solver, no residual: both cells are solved exactly per sample). The element is
// integrated with a linearly implicit rule, its error is measured against reference C.
// The gate runs at 4 times the host rate: 176.4, 192, 384 and 768 kHz are measured.
#include "../Source/LowPassGate.h"
#include "../Source/StateVariable.h"
#include <chrono>
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

using namespace fmodel;
using LPG = LowPassGate;

static const double PI = 3.14159265358979323846;
static const double rates[4] = { 176400.0, 192000.0, 384000.0, 768000.0 };
static int fails = 0;
static char line[512];

static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (! ok) ++fails;
}

/** True when this file runs with the toolchain the fixed checksums of section 9 (f) were recorded with: Apple clang
    (it defines __apple_build_version__) for arm64, and contraction of a * b + c into a fused multiply add on. No
    macro tells the contraction, so it is tested: 1 + 2^-30 times 1 - 2^-30 is 1 - 2^-60, which rounds to 1, so the
    sum with -1 is 0 when the product is rounded first and -2^-60 when it is fused. volatile keeps the compiler from
    folding the constants; the expression itself is compiled with this file's flags. */
static bool recordedToolchain()
{
#if defined (__clang__) && defined (__apple_build_version__) && (defined (__aarch64__) || defined (__arm64__))
    volatile double va = 1.0 + 0x1p-30, vb = 1.0 - 0x1p-30, vc = -1.0;
    const double a = va, b = vb, c = vc;
    return a * b + c != 0.0;
#else
    return false;
#endif
}

static double dB (double x)                    { return 20.0 * std::log10 (std::fabs (x) + 1e-300); }
static double gOf (double hz, double fs)       { return std::tan (PI * hz / fs); }

struct Noise
{
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    double next() noexcept
    {
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        return (double) (state >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;
    }
};

// Makeup gains as in the header (private there), from the public constants.
static const double topGamma = LPG::darkHz + LPG::spanHz;
static const double aTop = topGamma / (topGamma + LPG::loadHz);
static const double bTop = topGamma / (topGamma + LPG::dividerHz);
static const double m6 = 1.0 / (aTop * bTop), m12 = 1.0 / (aTop * aTop * bTop);

//==============================================================================================================
// Reference C: element and both audio cells as one ODE (analog, w = 2 pi fc, no warping), Runge-Kutta 4.
struct Ode
{
    double y[5] = { 0, 0, 0, 0, 0 };   // n, T, y6, y1, y2
    double br = 0.0;

    void derivative (const double* s, double I, double x, double* d) const
    {
        const double n = s[0], T = s[1];
        const double q = LPG::capture * n * (1.0 - T / LPG::trapSpace);
        d[0] = I - LPG::recombine * n - LPG::direct * n * n - q + LPG::release * T;
        d[1] = q - LPG::release * T;
        const double gam = LPG::darkHz + LPG::spanHz * n, fc = LPG::loadHz + gam, w = 2.0 * PI * fc, a = gam / fc;
        d[2] = w * (a * x - s[2]);
        d[3] = w * (a * x - (1.0 - br * a) * s[3] - br * s[4]);
        d[4] = w * (a * s[3] - s[4]);
    }
    /** One step of length h from t, input function x(t), generation I constant over the step. */
    template <typename F> void step (double t, double h, double I, F x)
    {
        double k1[5], k2[5], k3[5], k4[5], s[5];
        derivative (y, I, x (t), k1);
        for (int i = 0; i < 5; ++i) s[i] = y[i] + 0.5 * h * k1[i];
        derivative (s, I, x (t + 0.5 * h), k2);
        for (int i = 0; i < 5; ++i) s[i] = y[i] + 0.5 * h * k2[i];
        derivative (s, I, x (t + 0.5 * h), k3);
        for (int i = 0; i < 5; ++i) s[i] = y[i] + h * k3[i];
        derivative (s, I, x (t + h), k4);
        for (int i = 0; i < 5; ++i) y[i] += h / 6.0 * (k1[i] + 2.0 * k2[i] + 2.0 * k3[i] + k4[i]);
    }
    double fc() const   { return LPG::loadHz + LPG::darkHz + LPG::spanHz * y[0]; }
    double out (int slope) const
    {
        const double gam = LPG::darkHz + LPG::spanHz * y[0], b = gam / (gam + LPG::dividerHz);
        return slope == 0 ? y[2] * b * m6 : y[4] * b * m12;
    }
};

//==============================================================================================================
// Rise and fall of the element at one rate, read from level() (pass band level of the 6 dB output).
struct Times { double rise90, riseCut90, fallPluck20, fallPluck60, fallLong20, fallLong60; };

static Times measureTimes (double fs)
{
    Times r {};
    const double gOpen = gOf (20000.0, fs), gClosed = gOf (20.0, fs);
    {
        LPG lpg; lpg.prepare (fs);
        r.rise90 = r.riseCut90 = -1.0;
        const double octaves = std::log2 (20000.0 / 20.0);
        for (long i = 1; i <= (long) (0.5 * fs); ++i)
        {
            lpg.process (0.0, gOpen, 0.0, 0.0);
            if (r.rise90 < 0.0 && lpg.level() >= 0.9) r.rise90 = i / fs;
            if (r.riseCut90 < 0.0 && std::log2 (lpg.cutoffHz() / 20.0) >= 0.9 * octaves) r.riseCut90 = i / fs;
        }
    }
    for (int k = 0; k < 2; ++k)
    {
        const double hold = k == 0 ? 0.005 : 2.0;
        LPG lpg; lpg.prepare (fs);
        for (long i = 0; i < (long) std::lround (hold * fs); ++i)
            lpg.process (0.0, gOpen, 0.0, 0.0);
        const double l0 = lpg.level();
        double t20 = -1.0, t60 = -1.0;
        for (long i = 1; i <= (long) (10.0 * fs) && t60 < 0.0; ++i)
        {
            lpg.process (0.0, gClosed, 0.0, 0.0);
            const double d = dB (lpg.level() / l0);
            if (t20 < 0.0 && d <= -20.0) t20 = i / fs;
            if (t60 < 0.0 && d <= -60.0) t60 = i / fs;
        }
        (k == 0 ? r.fallPluck20 : r.fallLong20) = t20;
        (k == 0 ? r.fallPluck60 : r.fallLong60) = t60;
    }
    return r;
}

//==============================================================================================================
// Steady state gain of a settled gate, measured with a sine (complex quotient over whole periods).
static double measureGain (double fs, int slope, double hz, double cutoffHz, double res)
{
    LPG lpg; lpg.prepare (fs);
    const double g = gOf (cutoffHz, fs);
    lpg.settle (g);
    const double w = 2.0 * PI * hz / fs;
    const long settleN = (long) (std::fmax (0.3, 12.0 / (2.0 * PI * cutoffHz)) * fs);
    const long periods = (long) std::ceil (0.1 * hz) + 4;
    const long measureN = (long) std::lround (periods * fs / hz);
    double re = 0.0, im = 0.0;
    for (long i = 0; i < settleN + measureN; ++i)
    {
        lpg.process (std::sin (w * i), g, res, 0.0);
        if (i >= settleN)
        {
            const double y = lpg.output (slope);
            re += y * std::sin (w * i);
            im += y * std::cos (w * i);
        }
    }
    return 2.0 * std::sqrt (re * re + im * im) / measureN;
}

int main()
{
    std::printf ("Low pass gate (Source/LowPassGate.h)\n\n");

    //----------------------------------------------------------------------------------------------------------
    std::printf ("0) Coefficient: tangent series against std::tan\n");
    {
        double worst = 0.0;
        for (int i = 1; i <= 400000; ++i)
        {
            const double x = 0.4 * i / 400000.0 * 0.9999999;
            const double e = std::fabs (LPG::tanFast (x) / std::tan (x) - 1.0);
            worst = std::fmax (worst, e);
        }
        std::printf ("   largest relative error on 0 < x < 0.4: %.2e (x = pi 20 kHz / 176.4 kHz = %.4f)\n", worst, PI * 20000.0 / 176400.0);
        check (worst < 1e-13, "tangent series within 1e-13 of std::tan below 0.4");
        check (LPG::tanFast (0.5) == std::tan (0.5), "std::tan above 0.4");
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n1) Level law in steady state (pass band level, DC, from magnitude)\n");
    {
        std::printf ("   cutoff     6 dB out    12 dB out\n");
        for (double fc : { 20000.0, 5000.0, 1000.0, 500.0, 200.0, 100.0, 50.0, 30.0, 20.0 })
            std::printf ("   %7.0f Hz  %8.2f dB  %8.2f dB\n", fc, dB (LPG::magnitude (0, 0.0, fc, 0.0, 192000.0)),
                         dB (LPG::magnitude (1, 0.0, fc, 0.0, 192000.0)));
        check (std::fabs (dB (LPG::magnitude (0, 0.0, 20000.0, 0.0, 192000.0))) < 1e-9
               && std::fabs (dB (LPG::magnitude (1, 0.0, 20000.0, 1.0, 192000.0))) < 1e-9, "unity pass band at 20 kHz (both slopes, any res)");
        bool mono = true;
        double prev = 2.0;
        for (double fc = 20000.0; fc >= 20.0; fc /= 1.05)
        {
            const double l = LPG::magnitude (0, 0.0, fc, 0.0, 192000.0);
            mono = mono && l < prev;
            prev = l;
        }
        check (mono, "pass band level falls monotonically as the cutoff closes");
        std::printf ("   peak of the 12 dB cell, res 0 / 0.5 / 1 at 20 kHz cutoff (192 kHz):");
        for (double res : { 0.0, 0.5, 1.0 })
        {
            double best = 0.0;
            for (double f = 1000.0; f < 40000.0; f *= 1.001)
                best = std::fmax (best, LPG::magnitude (1, f, 20000.0, res, 192000.0));
            std::printf ("  %+.2f dB", dB (best));
        }
        std::printf ("\n   peak of the 12 dB cell at res 1, cutoff 1 kHz / 200 Hz / 50 Hz (above its own pass band):");
        for (double fc : { 1000.0, 200.0, 50.0 })
        {
            double best = 0.0;
            for (double f = 1.0; f < 4.0 * fc; f *= 1.001)
                best = std::fmax (best, LPG::magnitude (1, f, fc, 1.0, 192000.0) / LPG::magnitude (1, 0.0, fc, 1.0, 192000.0));
            std::printf ("  %+.2f dB", dB (best));
        }
        std::printf ("\n");
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n2) Steady state against magnitude (sine, settled element)\n");
    {
        double worst = 0.0;
        int cases = 0;
        for (double fs : rates)
            for (double fc : { 20.0, 50.0, 200.0, 1000.0, 5000.0, 20000.0 })
                for (double res : { 0.0, 1.0 })
                    for (int slope = 0; slope < 2; ++slope)
                        for (double rel : { 0.5, 1.0, 2.0, 8.0 })
                        {
                            const double hz = fc * rel;
                            if (hz > 0.45 * fs || hz < 10.0)
                                continue;
                            const double m = measureGain (fs, slope, hz, fc, res);
                            const double e = std::fabs (dB (m) - dB (LPG::magnitude (slope, hz, fc, res, fs)));
                            worst = std::fmax (worst, e);
                            ++cases;
                        }
        std::snprintf (line, sizeof line, "%d cases (4 rates, cutoff 20 Hz to 20 kHz, res 0 and 1, 6 and 12 dB): largest deviation %.5f dB (limit 0.005)", cases, worst);
        check (worst < 0.005, line);
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n3) Rise and fall of the element (level = pass band level of the 6 dB output)\n");
    Times t[4];
    for (int i = 0; i < 4; ++i)
    {
        t[i] = measureTimes (rates[i]);
        std::printf ("   %6.1f kHz: rise to 90 %% level %.3f ms (cutoff to 90 %% of its octaves %.2f ms),\n"
                     "               fall after a 5 ms pluck: -20 dB %.1f ms, -60 dB %.1f ms,\n"
                     "               fall after 2 s open:     -20 dB %.1f ms, -60 dB %.1f ms\n",
                     rates[i] / 1000.0, t[i].rise90 * 1e3, t[i].riseCut90 * 1e3, t[i].fallPluck20 * 1e3, t[i].fallPluck60 * 1e3,
                     t[i].fallLong20 * 1e3, t[i].fallLong60 * 1e3);
    }
    {
        auto rel = [] (double x, double y) { return std::fabs (x / y - 1.0); };
        double worst = 0.0;
        for (int i = 1; i < 4; ++i)
            worst = std::max ({ worst, rel (t[i].rise90, t[0].rise90), rel (t[i].riseCut90, t[0].riseCut90),
                                 rel (t[i].fallPluck20, t[0].fallPluck20), rel (t[i].fallPluck60, t[0].fallPluck60),
                                 rel (t[i].fallLong20, t[0].fallLong20), rel (t[i].fallLong60, t[0].fallLong60) });
        std::snprintf (line, sizeof line, "rate independence 176.4 to 768 kHz: largest difference of the six times %.3f %% (limit 2 %%)", 100.0 * worst);
        check (worst < 0.02, line);
        check (t[0].rise90 > 0.001 && t[0].rise90 < 0.008, "rise to 90 % level in a few milliseconds (1 to 8 ms)");
        check (t[0].fallPluck20 > 0.05 && t[0].fallPluck20 < 0.4, "fall to -20 dB in the order of a hundred milliseconds (50 to 400 ms)");
        check (t[0].fallLong60 > 2.0 * t[0].fallPluck60, "memory: after 2 s open the tail to -60 dB is more than twice as long as after a 5 ms pluck");
    }
    {
        // The tail slows down in the dark: relative rate of the cutoff fall (octaves per second) along the fall.
        const double fs = 192000.0;
        LPG lpg; lpg.prepare (fs);
        lpg.settle (gOf (20000.0, fs));
        std::printf ("\n   path of the fall after a long open phase (192 kHz): cutoff against level\n");
        std::printf ("        t      cutoff    level 6 dB   level 12 dB   octaves/s   trapped\n");
        double lastOct = std::log2 (lpg.cutoffHz()), nextPrint = 0.0;
        double fastRate = 0.0, slowRate = 1e9;
        const long step = (long) (0.005 * fs);
        for (long i = 0; i <= (long) (2.5 * fs); ++i)
        {
            if (i > 0) lpg.process (0.0, gOf (20.0, fs), 0.0, 0.0);
            if (i % step == 0 && i > 0)
            {
                const double oct = std::log2 (lpg.cutoffHz());
                const double rate = (lastOct - oct) / 0.005;
                lastOct = oct;
                const double tt = i / fs;
                if (tt <= 0.0251) fastRate = std::fmax (fastRate, rate);
                if (tt > 0.3 && lpg.cutoffHz() > 25.0) slowRate = std::fmin (slowRate, rate);
                if (tt + 1e-9 >= nextPrint)
                {
                    std::printf ("   %6.3f s  %8.1f Hz  %8.2f dB   %8.2f dB   %8.2f    %.5f\n", tt, lpg.cutoffHz(), dB (lpg.level()),
                                 dB (LPG::magnitude (1, 0.0, lpg.cutoffHz(), 0.0, fs)), rate, lpg.trapped());
                    nextPrint += tt < 0.3 ? 0.025 : 0.25;
                }
            }
        }
        std::snprintf (line, sizeof line, "the fall slows down in the dark: %.1f octaves/s in the first 25 ms, %.2f octaves/s at its slowest after 300 ms", fastRate, slowRate);
        check (fastRate > 5.0 * slowRate, line);
        check (std::fabs (LPG::magnitude (0, 0.0, lpg.cutoffHz(), 0.0, fs) / lpg.level() - 1.0) < 1e-12, "level() equals magnitude at DC of the present cutoff");
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n4) Element and audio path against Runge-Kutta 4 at 8 times the rate (sine 110 Hz, res 0.7)\n");
    {
        const double res = 0.7;
        for (double fs : { 176400.0, 768000.0 })
            for (int scenario = 0; scenario < 2; ++scenario)
            {
                // scenario 0: pluck (5 ms open, then closed). scenario 1: open 1 s, closed 1 s, half open 0.5 s, closed.
                auto controlHz = [&] (double tt)
                {
                    if (scenario == 0) return tt < 0.005 ? 20000.0 : 20.0;
                    return tt < 1.0 ? 20000.0 : (tt < 2.0 ? 20.0 : (tt < 2.5 ? 632.0 : 20.0));
                };
                const double dur = scenario == 0 ? 1.0 : 3.5;
                auto runRef = [&] (int sub, std::vector<double>& o6, std::vector<double>& o12, std::vector<double>& cut)
                {
                    Ode ode; ode.br = LPG::feedbackMax * res;
                    const double h = 1.0 / (fs * sub);
                    auto x = [] (double tt) { return std::sin (2.0 * PI * 110.0 * tt); };
                    const long n = (long) (dur * fs);
                    for (long i = 1; i <= n; ++i)
                    {
                        const double I = LPG::driveFor (controlHz (i / fs));
                        for (int k = 0; k < sub; ++k)
                            ode.step ((i - 1) / fs + k * h, h, I, x);
                        o6.push_back (ode.out (0)); o12.push_back (ode.out (1)); cut.push_back (ode.fc());
                    }
                };
                std::vector<double> r6, r12, rc, q6, q12, qc;
                runRef (8, r6, r12, rc);
                LPG lpg; lpg.prepare (fs);
                double e6 = 0.0, e12 = 0.0, ec = 0.0, p6 = 0.0, p12 = 0.0;
                for (long i = 1; i <= (long) r6.size(); ++i)
                {
                    lpg.process (std::sin (2.0 * PI * 110.0 * i / fs), gOf (controlHz (i / fs), fs), res, 0.0);
                    e6 = std::fmax (e6, std::fabs (lpg.output (0) - r6[i - 1]));
                    e12 = std::fmax (e12, std::fabs (lpg.output (1) - r12[i - 1]));
                    ec = std::fmax (ec, std::fabs (1200.0 * std::log2 (lpg.cutoffHz() / rc[i - 1])));
                    p6 = std::fmax (p6, std::fabs (r6[i - 1])); p12 = std::fmax (p12, std::fabs (r12[i - 1]));
                }
                double refCheck = 0.0;
                if (fs == 176400.0)
                {
                    runRef (16, q6, q12, qc);
                    for (size_t i = 0; i < q6.size(); ++i)
                        refCheck = std::fmax (refCheck, std::fabs (q12[i] - r12[i]) / p12);
                }
                std::printf ("   %6.1f kHz, %s: cutoff %.2e cents, 6 dB out %.2e, 12 dB out %.2e of the peak", fs / 1000.0,
                             scenario == 0 ? "pluck      " : "long phases", ec, e6 / p6, e12 / p12);
                if (fs == 176400.0) std::printf (" (reference 8x against 16x: %.1e)", refCheck);
                std::printf ("\n");
                std::snprintf (line, sizeof line, "%.1f kHz %s: within 0.1 cent and 1e-3 of the peak", fs / 1000.0, scenario == 0 ? "pluck" : "long phases");
                check (ec < 0.1 && e6 / p6 < 1e-3 && e12 / p12 < 1e-3, line);
            }
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n5) Plucked control with a tone (envelope from a sine and a cosine gate, 220 Hz, 192 kHz)\n");
    {
        const double fs = 192000.0, w = 2.0 * PI * 220.0 / fs;
        for (double hold : { 0.005, 0.05, 2.0 })
            for (int slope = 0; slope < 2; ++slope)
            {
                LPG s, c; s.prepare (fs); c.prepare (fs);
                double peak = 0.0, t20 = -1.0, t60 = -1.0, tPeak = 0.0;
                const long holdN = std::lround (hold * fs);
                for (long i = 1; i <= (long) (6.0 * fs) && t60 < 0.0; ++i)
                {
                    const double g = gOf (i <= holdN ? 20000.0 : 20.0, fs);
                    s.process (std::sin (w * i), g, 0.0, 0.0);
                    c.process (std::cos (w * i), g, 0.0, 0.0);
                    const double env = std::hypot (s.output (slope), c.output (slope));
                    if (env > peak) { peak = env; tPeak = i / fs; }
                    if (i > holdN)
                    {
                        const double d = dB (env / peak);
                        if (t20 < 0.0 && d <= -20.0) t20 = (i - holdN) / fs;
                        if (t60 < 0.0 && d <= -60.0) t60 = (i - holdN) / fs;
                    }
                }
                std::printf ("   open %5.3f s, %2d dB: peak %.2f dB at %.1f ms, after closing -20 dB at %.1f ms, -60 dB at %.1f ms\n", hold,
                             slope == 0 ? 6 : 12, dB (peak), tPeak * 1e3, t20 * 1e3, t60 * 1e3);
            }
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n6) Control moved by a 2 Hz sine over two octaves (250 Hz to 1 kHz), sawtooth 128 Hz, 192 kHz,\n"
                 "   against StateVariable LP 12 (res 0, sat 0) with the same control\n");
    {
        const double fs = 192000.0;
        const int period = 1500;   // one period of 128 Hz at 192 kHz
        std::vector<double> saw (period, 0.0);
        for (int k = 1; 128.0 * k < 20000.0; ++k)
            for (int i = 0; i < period; ++i)
                saw[i] += 0.5 * (2.0 / PI) * std::sin (2.0 * PI * k * i / period) / k;
        LPG gate; gate.prepare (fs);
        StateVariable svf; svf.reset();
        const double total = 4.0;
        const long N = (long) (total * fs);
        const int windows = (int) (N / period);
        std::vector<double> e6 (windows, 0.0), e12 (windows, 0.0), es (windows, 0.0), cut (windows, 0.0), ctl (windows, 0.0);
        gate.settle (gOf (500.0, fs));
        for (long i = 0; i < N; ++i)
        {
            const double tt = i / fs, oct = std::sin (2.0 * PI * 2.0 * tt);
            const double g = gOf (500.0 * std::exp2 (oct), fs);
            gate.process (saw[i % period], g, 0.0, 0.0);
            svf.process (saw[i % period], g, 0.0, 0.0);
            const int wdx = (int) (i / period);
            if (wdx >= windows) break;
            e6[wdx] += gate.output (0) * gate.output (0);
            e12[wdx] += gate.output (1) * gate.output (1);
            es[wdx] += svf.output (lowPass, 1) * svf.output (lowPass, 1);
            cut[wdx] += std::log2 (gate.cutoffHz() / 500.0);
            ctl[wdx] += oct;
        }
        // analyse the last 2 s (4 cycles = 256 windows): swing (max - min) and lag of the 2 Hz component
        auto analyse = [&] (const std::vector<double>& v, bool isDb, double& swing, double& lagMs, double& mean)
        {
            const int from = windows - 256;
            double lo = 1e300, hi = -1e300, re = 0.0, im = 0.0, cre = 0.0, cim = 0.0, sum = 0.0;
            for (int k = from; k < windows; ++k)
            {
                const double val = isDb ? 10.0 * std::log10 (v[k] / period + 1e-300) : v[k] / period;
                const double tc = (k + 0.5) * period / fs;
                lo = std::fmin (lo, val); hi = std::fmax (hi, val); sum += val;
                re += val * std::cos (2.0 * PI * 2.0 * tc); im -= val * std::sin (2.0 * PI * 2.0 * tc);
                const double c = ctl[k] / period;
                cre += c * std::cos (2.0 * PI * 2.0 * tc); cim -= c * std::sin (2.0 * PI * 2.0 * tc);
            }
            double dphi = std::atan2 (cim, cre) - std::atan2 (im, re);
            while (dphi > PI) dphi -= 2.0 * PI;
            while (dphi <= -PI) dphi += 2.0 * PI;
            swing = hi - lo; lagMs = 1000.0 * dphi / (2.0 * PI * 2.0); mean = sum / 256.0;
        };
        double sw6, lag6, mean6, sw12, lag12, mean12, sws, lags, means, swc, lagc, meanc;
        analyse (e6, true, sw6, lag6, mean6);
        analyse (e12, true, sw12, lag12, mean12);
        analyse (es, true, sws, lags, means);
        analyse (cut, false, swc, lagc, meanc);
        std::printf ("   control:            swing 2.00 octaves, lag 0 ms\n");
        std::printf ("   gate cutoff:        swing %.2f octaves, lag %.1f ms, mean %+.2f octaves around 500 Hz\n", swc, lagc, meanc);
        std::printf ("   gate 6 dB level:    swing %.2f dB, lag %.1f ms, mean %.2f dB\n", sw6, lag6, mean6);
        std::printf ("   gate 12 dB level:   swing %.2f dB, lag %.1f ms, mean %.2f dB\n", sw12, lag12, mean12);
        std::printf ("   StateVariable LP12: swing %.2f dB, lag %.1f ms, mean %.2f dB\n", sws, lags, means);
        std::snprintf (line, sizeof line, "the gate swings more in level than the plain low pass (%.2f against %.2f dB) and lags behind the control (%.1f ms)", sw12, sws, lag12);
        check (sw12 > sws + 1.0 && lag12 > 5.0 && std::fabs (lags) < 5.0, line);
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n7) No zipper noise: 1 kHz sine 0.5 through the gate while the control jumps closed and open every 50 ms\n");
    {
        for (double fs : { 176400.0, 768000.0 })
        {
            // The continuous model (reference C, 8 times the rate) gets the same control and tone. A zipper would show
            // as a larger step or a deviation in the core only. The 12 dB cell at res 1 overshoots its steady
            // resonance peak while it sweeps through 1 kHz in under a millisecond: that is the model, not the solver.
            LPG lpg; lpg.prepare (fs);
            Ode ode; ode.br = LPG::feedbackMax * 1.0;
            const double w = 2.0 * PI * 1000.0 / fs;
            auto x = [&] (double tt) { return 0.5 * std::sin (2.0 * PI * 1000.0 * tt); };
            double prev6 = 0.0, prev12 = 0.0, step6 = 0.0, step12 = 0.0, rprev6 = 0.0, rprev12 = 0.0, rstep6 = 0.0, rstep12 = 0.0;
            double dev = 0.0, peak = 0.0;
            const long seg = (long) (0.05 * fs);
            for (long i = 1; i <= 40 * seg; ++i)
            {
                const double hz = (i / seg) % 2 == 0 ? 20000.0 : 20.0;
                lpg.process (0.5 * std::sin (w * i), gOf (hz, fs), 1.0, 0.0);
                const double I = LPG::driveFor (hz), hh = 1.0 / (8.0 * fs);
                for (int k = 0; k < 8; ++k)
                    ode.step ((i - 1) / fs + k * hh, hh, I, x);
                step6 = std::fmax (step6, std::fabs (lpg.output (0) - prev6));
                step12 = std::fmax (step12, std::fabs (lpg.output (1) - prev12));
                rstep6 = std::fmax (rstep6, std::fabs (ode.out (0) - rprev6));
                rstep12 = std::fmax (rstep12, std::fabs (ode.out (1) - rprev12));
                dev = std::fmax (dev, std::fmax (std::fabs (lpg.output (0) - ode.out (0)), std::fabs (lpg.output (1) - ode.out (1))));
                peak = std::fmax (peak, std::fabs (ode.out (1)));
                prev6 = lpg.output (0); prev12 = lpg.output (1); rprev6 = ode.out (0); rprev12 = ode.out (1);
            }
            const double own = 0.5 * 2.0 * std::sin (0.5 * w);
            std::snprintf (line, sizeof line, "%.1f kHz: largest step 6 dB %.5f (continuous model %.5f), 12 dB %.5f (%.5f), tone alone %.5f, deviation %.1e of the peak",
                           fs / 1000.0, step6, rstep6, step12, rstep12, own, dev / peak);
            // deviation limit 3e-3: the reference is the unwarped analog model, the core is prewarped at the cutoff, at
            // 20 kHz and 176.4 kHz that moves the response at 1 kHz by about 1e-3
            check (step6 < 1.01 * rstep6 && step12 < 1.01 * rstep12 && dev / peak < 3e-3, line);
        }
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n8) Stress, NaN, silence, ring time, speed\n");
    {
        for (double fs : { 176400.0, 768000.0 })
        {
            LPG lpg; lpg.prepare (fs);
            Noise rnd;
            double peak = 0.0, nMax = 0.0, tMax = 0.0;
            bool finite = true;
            double g = 0.0, res = 0.0;
            for (long i = 0; i < (long) (10.0 * fs); ++i)
            {
                if (i % 64 == 0)
                {
                    g = gOf (20.0 * std::pow (1000.0, 0.5 + 0.5 * rnd.next()), fs);
                    res = 0.5 + 0.5 * rnd.next();
                }
                lpg.process (rnd.next(), g, res, 1.0);
                const double y = std::fmax (std::fabs (lpg.output (0)), std::fabs (lpg.output (1)));
                finite = finite && std::isfinite (y);
                peak = std::fmax (peak, y);
                nMax = std::fmax (nMax, lpg.carriers());
                tMax = std::fmax (tMax, lpg.trapped());
            }
            const double bound = fs == 176400.0 ? 0.76 : 0.37;   // measured 0.688 and 0.330, about 10 % margin
            std::snprintf (line, sizeof line, "%.1f kHz, control jumping every 64 samples for 10 s, noise 1: finite, peak %.3f (bound %.2f), carriers <= %.6f, traps <= %.5f",
                           fs / 1000.0, peak, bound, nMax, tMax);
            check (finite && peak < bound && nMax <= 1.0 + 1e-9 && tMax <= LPG::trapSpace, line);
        }
        {
            LPG lpg; lpg.prepare (192000.0);
            const double gOpen = gOf (20000.0, 192000.0);
            for (int i = 0; i < 19200; ++i) lpg.process (0.3, gOpen, 0.5, 0.0);
            lpg.process (std::numeric_limits<double>::quiet_NaN(), gOpen, 0.5, 0.0);
            const bool cleared = lpg.output (0) == 0.0 && lpg.output (1) == 0.0 && lpg.carriers() == 0.0 && lpg.trapped() == 0.0;
            lpg.process (std::numeric_limits<double>::infinity(), gOpen, 0.5, 0.0);
            const bool cleared2 = lpg.output (0) == 0.0 && lpg.carriers() == 0.0;
            lpg.process (0.3, std::numeric_limits<double>::quiet_NaN(), 0.5, 0.0);
            const bool cleared3 = lpg.output (1) == 0.0 && lpg.carriers() == 0.0;
            bool back = true;
            for (int i = 0; i < 19200; ++i) { lpg.process (0.3, gOpen, 0.5, 0.0); back = back && std::isfinite (lpg.output (1)); }
            check (cleared && cleared2 && cleared3 && back && lpg.output (0) > 0.2,
                   "NaN or infinity in the input or the control: audio and element cleared, output 0, then it works again");
        }
        {
            LPG lpg; lpg.prepare (192000.0);
            const double o0 = lpg.openness();
            lpg.settle (gOf (20000.0, 192000.0));
            const double o1 = lpg.openness();
            lpg.settle (gOf (std::sqrt (20.0 * 20000.0), 192000.0));
            const double oh = lpg.openness();
            std::snprintf (line, sizeof line, "openness: dark %.6f, settled at 20 kHz %.6f, at 632 Hz %.6f (0, 1, 0.5)", o0, o1, oh);
            check (o0 == 0.0 && std::fabs (o1 - 1.0) < 1e-9 && std::fabs (oh - 0.5) < 1e-9, line);
        }
        {
            // silence: closed gate, 1 kHz tone of amplitude 1
            for (int slope = 0; slope < 2; ++slope)
            {
                const double m = measureGain (192000.0, slope, 1000.0, 20.0, 1.0);
                std::snprintf (line, sizeof line, "closed gate, %d dB: 1 kHz tone at %.1f dB (magnitude %.1f dB, limit -80 dB)", slope == 0 ? 6 : 12, dB (m),
                               dB (LPG::magnitude (slope, 1000.0, 20.0, 1.0, 192000.0)));
                check (dB (m) < -80.0, line);
            }
        }
        {
            // ring time: the dark part against per sample stepping of the element, and the tone after that time
            const double fs = 192000.0;
            std::printf ("   ringSeconds (s), res 1:");
            for (double fc : { 20.0, 200.0, 1000.0, 20000.0 }) std::printf ("  %g Hz %.3f", fc, LPG::ringSeconds (fc, 1.0, fs));
            std::printf ("\n");
            double worst = 0.0;
            for (double fc : { 200.0, 1000.0, 5000.0, 20000.0 })
            {
                LPG lpg; lpg.prepare (fs);
                lpg.settle (gOf (fc, fs));
                long i = 0;
                while (lpg.level() >= 1e-3) { lpg.process (0.0, gOf (20.0, fs), 1.0, 0.0); ++i; }
                const double dark = LPG::ringSeconds (fc, 1.0, fs) - LPG::ringSeconds (20.0, 1.0, fs);
                worst = std::fmax (worst, std::fabs (dark - i / fs));
            }
            std::snprintf (line, sizeof line, "dark part of ringSeconds (1 ms steps) against per sample stepping: largest difference %.2f ms (limit 2 ms)", worst * 1e3);
            check (worst < 0.002, line);

            LPG s, c; s.prepare (fs); c.prepare (fs);
            s.settle (gOf (20000.0, fs)); c.settle (gOf (20000.0, fs));
            const double w = 2.0 * PI * 100.0 / fs;
            const long ringN = (long) (LPG::ringSeconds (20000.0, 1.0, fs) * fs);
            double after = 0.0;
            for (long i = 0; i <= ringN + (long) (0.5 * fs); ++i)
            {
                s.process (std::sin (w * i), gOf (20.0, fs), 1.0, 0.0);
                c.process (std::cos (w * i), gOf (20.0, fs), 1.0, 0.0);
                if (i >= ringN) after = std::fmax (after, std::hypot (s.output (0), c.output (0)));
            }
            std::snprintf (line, sizeof line, "after ringSeconds (%.3f s from fully open) a 100 Hz tone of amplitude 1 is at %.1f dB and below from then on (limit -60 dB)",
                           LPG::ringSeconds (20000.0, 1.0, fs), dB (after));
            check (dB (after) < -60.0, line);

            const auto t0 = std::chrono::steady_clock::now();
            double acc = 0.0;
            for (int k = 0; k < 2000; ++k) acc += LPG::ringSeconds (20.0 * std::pow (1000.0, k / 2000.0), 0.5, fs);
            std::printf ("   ringSeconds costs %.1f us per call (checksum %.1f)\n",
                         std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - t0).count() / 2000.0, acc);
        }
        {
            // speed
            const double fs = 192000.0;
            const long n = 20000000;
            std::vector<double> gs (4096);
            for (int i = 0; i < 4096; ++i) gs[i] = gOf (500.0 * std::exp2 (std::sin (2.0 * PI * i / 4096.0)), fs);
            for (int mode = 0; mode < 3; ++mode)
            {
                LPG lpg; lpg.prepare (fs);
                StateVariable svf; svf.reset();
                Noise rnd;
                double acc = 0.0;
                const auto t0 = std::chrono::steady_clock::now();
                for (long i = 0; i < n; ++i)
                {
                    const double g = mode == 1 ? gs[i & 4095] : gs[0];
                    if (mode < 2) { lpg.process (rnd.next(), g, 0.5, 0.0); acc += lpg.output (0) + lpg.output (1); }
                    else          { svf.process (rnd.next(), g, 0.5, 0.0); acc += svf.output (lowPass, 1); }
                }
                const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / n;
                std::printf ("   speed, %s: %.2f ns per sample (checksum %.3f)\n",
                             mode == 0 ? "gate, control held (no atan)      " : (mode == 1 ? "gate, control moving every sample " : "StateVariable LP 12 for comparison"), ns, acc);
            }
            {
                double acc = 0.0, nn = 0.5, tt = 0.02;
                const auto t0 = std::chrono::steady_clock::now();
                for (long i = 0; i < n; ++i) { LPG::stepLight (nn, tt, (i & 1023) < 512 ? 60.0 : 0.0, 1.0 / fs); acc += nn; }
                const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / n;
                std::printf ("   speed, element step alone: %.2f ns per sample (checksum %.3f)\n", ns, acc);
            }
        }
    }

    //----------------------------------------------------------------------------------------------------------
    std::printf ("\n9) Silence, open end stress, long hold, repeated plucks, low rates, bit identity\n");
    {
        // (a) silence: a burst with an open gate, then the control closed and zero input
        const double statedSeconds = 30.0;
        for (double fs : rates)
        {
            LPG lpg; lpg.prepare (fs);
            Noise rnd;
            const double gOpen = gOf (20000.0, fs), gClosed = gOf (20.0, fs);
            for (long i = 0; i < (long) (0.2 * fs); ++i)
                lpg.process (0.5 * rnd.next(), gOpen, 1.0, 0.0);
            long first = -1;
            const long total = (long) (statedSeconds * fs);
            for (long i = 1; i <= total; ++i)
            {
                lpg.process (0.0, gClosed, 1.0, 0.0);
                if (first < 0 && lpg.isSilent()) first = i;
            }
            bool stays = lpg.isSilent();
            const long more = (long) (5.0 * fs);
            const auto t0 = std::chrono::steady_clock::now();
            for (long i = 0; i < more; ++i)
            {
                lpg.process (0.0, gClosed, 1.0, 0.0);
                stays = stays && lpg.isSilent() && lpg.output (0) == 0.0 && lpg.output (1) == 0.0;
            }
            const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / more;
            std::snprintf (line, sizeof line, "%.1f kHz: after a 0.2 s burst, closed with zero input: exactly silent (outputs, audio states, element) after %.2f s (limit %.0f s), still after 5 s more; %.2f ns per sample in silence",
                           fs / 1000.0, first / fs, statedSeconds, ns);
            check (first > 0 && stays, line);
        }

        // (b) open end stress: noise 1, res 1
        for (double fs : { 176400.0, 768000.0 })
            for (int mode = 0; mode < 3; ++mode)
            {
                LPG lpg; lpg.prepare (fs);
                Noise rnd;
                const double gOpen = gOf (20000.0, fs), gHalf = gOf (std::sqrt (20.0 * 20000.0), fs), gClosed = gOf (20.0, fs);
                if (mode == 0) lpg.settle (gOpen);
                if (mode == 1) lpg.settle (gHalf);
                double peak = 0.0;
                bool finite = true;
                for (long i = 0; i < (long) (5.0 * fs); ++i)
                {
                    const double g = mode == 0 ? gOpen : (mode == 1 ? gHalf : ((i & 1) ? gOpen : gClosed));
                    lpg.process (rnd.next(), g, 1.0, 0.0);
                    const double y = std::fmax (std::fabs (lpg.output (0)), std::fabs (lpg.output (1)));
                    finite = finite && std::isfinite (y);
                    peak = std::fmax (peak, y);
                }
                // bounds: measured value plus about 10 % (measured 1.631, 0.198, 1.407 at 176.4 kHz and 1.004, 0.089, 0.795 at 768 kHz)
                static const double bounds[2][3] = { { 1.80, 0.22, 1.55 }, { 1.11, 0.10, 0.88 } };
                const double bound = bounds[fs == 176400.0 ? 0 : 1][mode];
                std::snprintf (line, sizeof line, "%.1f kHz, noise 1, res 1, %s for 5 s: finite, peak %.3f (bound %.2f)", fs / 1000.0,
                               mode == 0 ? "held fully open  " : (mode == 1 ? "held half open   " : "jumping 20 Hz <> 20 kHz every sample"), peak, bound);
                check (finite && peak < bound, line);
            }

        // (c) long hold: the element alone, fully open for 120 s, then the fall; against 2 s
        {
            const double fs = 192000.0, h = 1.0 / fs;
            auto fall = [&] (double holdSeconds, double& t20, double& t60, double& nEnd, double& tEnd, double& drift, bool& bounded)
            {
                double nn = 0.0, tt = 0.0, n10 = 0.0, t10 = 0.0;
                bounded = true;
                const long holdN = (long) (holdSeconds * fs);
                for (long i = 1; i <= holdN; ++i)
                {
                    LPG::stepLight (nn, tt, LPG::driveFor (20000.0), h);
                    bounded = bounded && nn <= 1.0 + 1e-12 && tt <= LPG::trapSpace && nn >= 0.0 && tt >= 0.0;
                    if (i == holdN - (long) (10.0 * fs)) { n10 = nn; t10 = tt; }
                }
                nEnd = nn; tEnd = tt;
                drift = holdSeconds > 20.0 ? std::fmax (std::fabs (nn - n10), std::fabs (tt - t10)) : -1.0;
                const double l0 = LPG::levelOf (nn);
                t20 = t60 = -1.0;
                for (long i = 1; i <= (long) (20.0 * fs) && t60 < 0.0; ++i)
                {
                    LPG::stepLight (nn, tt, 0.0, h);
                    const double d = dB (LPG::levelOf (nn) / l0);
                    if (t20 < 0.0 && d <= -20.0) t20 = i / fs;
                    if (t60 < 0.0 && d <= -60.0) t60 = i / fs;
                }
            };
            double a20, a60, an, at, ad, b20, b60, bn, bt, bd;
            bool ab, bb;
            fall (120.0, a20, a60, an, at, ad, ab);
            fall (2.0, b20, b60, bn, bt, bd, bb);
            std::printf ("   long hold 120 s: carriers %.12f, traps %.12f (equilibrium %.12f), change over the last 10 s %.1e\n", an, at,
                         LPG::trapEquilibrium (1.0), ad);
            std::printf ("   fall after 120 s: -20 dB %.1f ms, -60 dB %.1f ms; after 2 s: -20 dB %.1f ms, -60 dB %.1f ms\n", a20 * 1e3, a60 * 1e3, b20 * 1e3, b60 * 1e3);
            check (ab && ad < 1e-12 && std::fabs (an - 1.0) < 1e-9, "120 s fully open: element bounded and stationary (change below 1e-12 over the last 10 s, carriers at 1)");
            std::snprintf (line, sizeof line, "fall after 120 s not shorter than after 2 s, and bounded (-20 dB %.1f ms below 0.3 s, -60 dB %.1f ms below 2.5 s)", a20 * 1e3, a60 * 1e3);
            check (a20 >= b20 && a60 >= b60 && a20 < 0.3 && a60 < 2.5, line);
        }

        // (d) repeated plucks: 5 ms open every 250 ms for 20 s
        {
            const double fs = 192000.0;
            LPG lpg; lpg.prepare (fs);
            const long period = (long) (0.25 * fs), open = (long) (0.005 * fs);
            std::vector<double> peaks, troughs;
            double pk = 0.0, tr = 1.0;
            for (long i = 0; i < (long) (20.0 * fs); ++i)
            {
                const long k = i % period;
                if (k == 0 && i > 0) { peaks.push_back (pk); troughs.push_back (tr); pk = 0.0; }
                if (k == 0) tr = lpg.level();
                lpg.process (0.0, gOf (k < open ? 20000.0 : 20.0, fs), 0.0, 0.0);
                pk = std::fmax (pk, lpg.level());
            }
            peaks.push_back (pk); troughs.push_back (tr);
            const size_t last = peaks.size() - 1;
            std::printf ("   %zu plucks: peak level first %.4f dB, tenth %.4f dB, last %.4f dB; level just before the pluck first %.2f dB, tenth %.2f dB, last %.2f dB; traps at the end %.5f\n",
                         peaks.size(), dB (peaks[0]), dB (peaks[9]), dB (peaks[last]), dB (troughs[0] + 1e-300), dB (troughs[9]), dB (troughs[last]), lpg.trapped());
            double maxPeak = 0.0;
            for (double p : peaks) maxPeak = std::fmax (maxPeak, p);
            const double change = std::fabs (dB (peaks[last]) - dB (peaks[last - 20]));
            std::snprintf (line, sizeof line, "repeated plucks converge (last 20 plucks change %.2e dB) and stay bounded (largest peak %.4f dB, at most 0 dB)", change, dB (maxPeak));
            check (change < 0.01 && maxPeak <= 1.0 + 1e-12, line);
        }

        // (e) low rates: the core is designed for 176.4 kHz and above, it must stay safe at 44.1 and 48 kHz
        for (double fs : { 32000.0, 44100.0, 48000.0 })
        {
            LPG lpg; lpg.prepare (fs);
            Noise rnd;
            bool finite = true;
            double peak = 0.0;
            for (long i = 0; i < (long) (5.0 * fs); ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, 0.5 + 0.5 * std::sin (2.0 * PI * 0.7 * i / fs));
                lpg.process (rnd.next(), gOf (std::fmin (hz, 0.499 * fs), fs), 1.0, 0.0);
                finite = finite && std::isfinite (lpg.output (0)) && std::isfinite (lpg.output (1));
                peak = std::fmax (peak, std::fmax (std::fabs (lpg.output (0)), std::fabs (lpg.output (1))));
            }
            double worst = 0.0, cutErr = 0.0;
            if (fs > 40000.0)
                for (double fc : { 1000.0, 5000.0, 15000.0, 20000.0 })
                {
                    LPG s; s.prepare (fs);
                    s.settle (gOf (fc, fs));
                    cutErr = std::fmax (cutErr, std::fabs (s.cutoffHz() / fc - 1.0));
                    for (int slope = 0; slope < 2; ++slope)
                        for (double rel : { 0.5, 1.0 })
                            worst = std::fmax (worst, std::fabs (dB (measureGain (fs, slope, rel * fc, fc, 1.0)) - dB (LPG::magnitude (slope, rel * fc, fc, 1.0, fs))));
                }
            if (fs > 40000.0)
                std::snprintf (line, sizeof line, "%.1f kHz: noise with the control sweeping 20 Hz to 20 kHz finite (peak %.3f), cutoff of a held control within %.1e (limit 1e-9), steady state within %.5f dB of magnitude (limit 0.005)",
                               fs / 1000.0, peak, cutErr, worst);
            else
                std::snprintf (line, sizeof line, "%.1f kHz (below the supported range, corner held at 0.49 fs): finite (peak %.3f)", fs / 1000.0, peak);
            check (finite && cutErr < 1e-9 && worst < 0.005, line);
        }

        // (f) bit identity with the stand before fix round 1 (snap, flush, coefficient clamp must not touch a normal signal)
        //     Recorded on 2026-12-22 from Source/LowPassGate.h of that stand with this same loop, compiled with
        //     /usr/bin/c++ (Apple clang 21.0.0, clang-2100.5.3.3) -O3 -std=gnu++20 -arch arm64 (the flags of
        //     build/filter), against the macOS libm. The values depend on that toolchain: on std::exp2, std::sin and
        //     std::tan of the system libm and on the default contraction into fused multiply add (with
        //     -ffp-contract=off they differ: 6a18c2020501f7e6 342e26339659a882 2f602d445980caba 3afe7526e6ee1820). So the
        //     check is judged only on Apple clang for arm64 with contraction on (tested at run time below) and
        //     printed, not judged, elsewhere. The same form as the checksum in tests/filtermodels_test.cpp, section 6.
        {
            static const std::uint64_t expected[4] = { 0x33aefef4073d800bull, 0x3ab68a78123cd29bull, 0x43ce3281f1e9f141ull, 0xe292546636078ed3ull };
            bool same = true;
            std::printf ("   checksum, noise with a moving control (50 Hz to 3.2 kHz), 5 s:");
            for (int r = 0; r < 4; ++r)
            {
                const double fs = rates[r];
                LPG lpg; lpg.prepare (fs);
                std::uint64_t s = 0x9E3779B97F4A7C15ull, hash = 1469598103934665603ull;
                for (long i = 0; i < (long) (5.0 * fs); ++i)
                {
                    s ^= s << 13; s ^= s >> 7; s ^= s << 17;
                    const double x = (double) (s >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;
                    const double tt = i / fs;
                    const double hz = 400.0 * std::exp2 (3.0 * std::sin (2.0 * PI * 1.3 * tt));
                    lpg.process (x, std::tan (PI * hz / fs), 0.5 + 0.5 * std::sin (tt), 0.0);
                    for (int k = 0; k < 2; ++k)
                    {
                        const double y = lpg.output (k);
                        std::uint64_t bits; std::memcpy (&bits, &y, 8);
                        hash = (hash ^ bits) * 1099511628211ull;
                    }
                }
                std::printf (" %016llx", (unsigned long long) hash);
                same = same && hash == expected[r];
            }
            std::printf ("\n");
            if (recordedToolchain())
                check (same, "bit identical to the stand before fix round 1 at all four rates (Apple clang, arm64, contraction on)");
            else
                std::printf ("   printed, not judged: bit identity with the stand before fix round 1 (%s; the recorded values "
                             "hold only for Apple clang on arm64 with contraction into fused multiply add)\n",
                             same ? "equal anyway" : "different");
        }
    }

    std::printf ("\n%s: %d failure%s\n", fails ? "FAILED" : "PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
