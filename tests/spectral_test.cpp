// Test of the offline spectral tools: c++ -O2 -std=c++20 -Wall -Wextra tests/spectral_test.cpp -o build/spectral_test && ./build/spectral_test
// Checks the radix 2 FFT against a direct DFT, the round trip (also at 131072), Parseval, a pure bin, its speed and the order limits. Then the band limited
// resampler: amplitude and residual of fitted sines after up and down conversion, suppression of what would fold back (also just above the lower Nyquist frequency),
// passband edge, bit-exact copy at equal rates, a constant input, the speed for 30 s of audio and the output length.
#include "../Source/Fft.h"
#include "../Source/SincResampler.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <vector>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }
double dB (double v) { return 20.0 * std::log10 (v > 1.0e-30 ? v : 1.0e-30); }
constexpr double twoPi = 6.283185307179586476925286766559;

using cplx = std::complex<double>;

std::vector<cplx> randomComplex (size_t n, unsigned seed)
{
    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> dist (-1.0, 1.0);
    std::vector<cplx> v (n);
    for (auto& x : v) x = cplx (dist (rng), dist (rng));
    return v;
}

std::vector<float> sine (double freq, double rate, size_t n, double amp)
{
    std::vector<float> v (n);
    for (size_t i = 0; i < n; ++i)
        v[i] = (float) (amp * std::sin (twoPi * freq * (double) i / rate));
    return v;
}

struct Fit { double amp = 0.0, residualRms = 0.0; };

/** Least squares fit of a cos + b sin at a known frequency over the middle part, 4096 samples away from both ends. */
Fit fitSine (const std::vector<float>& y, double freq, double rate)
{
    const size_t lo = 4096, hi = y.size() - 4096;
    double cc = 0, ss = 0, cs = 0, yc = 0, ys = 0;
    for (size_t i = lo; i < hi; ++i)
    {
        const double ph = twoPi * freq * (double) i / rate, c = std::cos (ph), s = std::sin (ph);
        cc += c * c; ss += s * s; cs += c * s; yc += y[i] * c; ys += y[i] * s;
    }
    const double det = cc * ss - cs * cs;
    const double a = (yc * ss - ys * cs) / det, b = (ys * cc - yc * cs) / det;
    double r2 = 0;
    for (size_t i = lo; i < hi; ++i)
    {
        const double ph = twoPi * freq * (double) i / rate;
        const double e = y[i] - (a * std::cos (ph) + b * std::sin (ph));
        r2 += e * e;
    }
    return { std::sqrt (a * a + b * b), std::sqrt (r2 / (double) (hi - lo)) };
}

double rmsMiddle (const std::vector<float>& y)
{
    double s = 0;
    for (size_t i = 4096; i < y.size() - 4096; ++i) s += (double) y[i] * y[i];
    return std::sqrt (s / (double) (y.size() - 8192));
}

/** Converts a sine of amplitude 0.5 and prints amplitude error and residual relative to the sine. */
Fit sineThrough (double freq, double inRate, double outRate, double& ampErrDb, double& residualDb)
{
    const double amp = 0.5;
    const auto in = sine (freq, inRate, 65536, amp);
    const auto out = spectral::resample (in, inRate, outRate);
    const Fit f = fitSine (out, freq, outRate);
    ampErrDb = dB (f.amp / amp);
    residualDb = dB (f.residualRms / (f.amp / std::sqrt (2.0)));
    std::printf ("      %.0f Hz, %.0f to %.0f: amplitude %+.5f dB, residual %.1f dB below the sine\n",
                 freq, inRate, outRate, ampErrDb, -residualDb);
    return f;
}
} // namespace

int main()
{
    std::printf ("FFT\n");
    {
        const int n = 64;
        const spectral::Fft fft (6);
        auto x = randomComplex ((size_t) n, 1);
        std::vector<cplx> ref ((size_t) n);
        for (int k = 0; k < n; ++k)
        {
            cplx sum = 0;
            for (int i = 0; i < n; ++i)
            {
                const double ang = -twoPi * (double) ((k * i) % n) / (double) n;
                sum += x[(size_t) i] * cplx (std::cos (ang), std::sin (ang));
            }
            ref[(size_t) k] = sum;
        }
        fft.forward (x.data());
        double err = 0;
        for (int k = 0; k < n; ++k) err = std::max (err, std::abs (x[(size_t) k] - ref[(size_t) k]));
        std::printf ("      size 64 against direct DFT: largest error %.3g\n", err);
        check (fft.size() == 64 && err < 1.0e-10, "1. size 64 matches the direct DFT (error below 1e-10)");
    }
    {
        const spectral::Fft fft (16);
        const auto orig = randomComplex (65536, 2);
        auto x = orig;
        fft.forward (x.data());
        fft.inverse (x.data());
        double err = 0;
        for (size_t i = 0; i < x.size(); ++i) err = std::max (err, std::abs (x[i] - orig[i]));
        std::printf ("      size 65536 forward and inverse: largest error %.3g\n", err);
        check (err < 1.0e-9, "2. size 65536 forward then inverse returns the input (error below 1e-9)");
    }
    {
        const spectral::Fft fft (12);
        auto x = randomComplex (4096, 3);
        double et = 0, ef = 0;
        for (const auto& v : x) et += std::norm (v);
        fft.forward (x.data());
        for (const auto& v : x) ef += std::norm (v);
        ef /= 4096.0;
        const double rel = std::abs (et - ef) / et;
        std::printf ("      Parseval at 4096: relative error %.3g\n", rel);
        check (rel < 1.0e-12, "3. Parseval holds at size 4096 (relative error below 1e-12)");
    }
    {
        const int n = 1024;
        const spectral::Fft fft (10);
        std::vector<cplx> x ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double ang = twoPi * (double) ((37 * i) % n) / (double) n;
            x[(size_t) i] = cplx (std::cos (ang), std::sin (ang));
        }
        fft.forward (x.data());
        double other = 0;
        for (int k = 0; k < n; ++k) if (k != 37) other = std::max (other, std::abs (x[(size_t) k]));
        const double peak = std::abs (x[37]);
        std::printf ("      bin 37: magnitude %.12f, largest other bin %.3g\n", peak, other);
        check (std::abs (peak - 1024.0) < 1.0e-9 && other < 1.0e-9, "4. exponential at bin 37 gives 1024 there and below 1e-9 elsewhere");
    }
    {
        const spectral::Fft fft (16);
        auto x = randomComplex (65536, 4);
        fft.forward (x.data()); // warm up
        const auto t0 = std::chrono::steady_clock::now();
        for (int r = 0; r < 20; ++r) fft.forward (x.data());
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / 20.0;
        std::printf ("      forward size 65536: %.3f ms\n", ms);
        check (ms < 20.0, "5. forward transform of size 65536 below 20 ms");
    }

    {
        const spectral::Fft fft (17);
        const auto orig = randomComplex (131072, 7);
        auto x = orig;
        fft.forward (x.data());
        fft.inverse (x.data());
        double err = 0;
        for (size_t i = 0; i < x.size(); ++i) err = std::max (err, std::abs (x[i] - orig[i]));
        std::printf ("      size 131072 forward and inverse: largest error %.3g\n", err);
        check (fft.size() == 131072 && err < 1.0e-9, "5a. size 131072 forward then inverse returns the input (error below 1e-9)");
    }
    {
        // The constructor throws std::invalid_argument for orders outside 1 to 22.
        auto throws = [] (int order)
        {
            try { const spectral::Fft fft (order); return false; }
            catch (const std::invalid_argument&) { return true; }
        };
        check (throws (0) && throws (23) && ! throws (1) && ! throws (22), "5b. order 0 and 23 throw, order 1 and 22 do not");
    }

    std::printf ("Resampler\n");
    double ampDb = 0, resDb = 0;
    sineThrough (1000.0, 44100.0, 48000.0, ampDb, resDb);
    check (std::abs (ampDb) < 0.01 && resDb <= -100.0, "6. 1 kHz, 44100 to 48000: amplitude within 0.01 dB, residual 100 dB below");
    sineThrough (15000.0, 44100.0, 48000.0, ampDb, resDb);
    check (std::abs (ampDb) < 0.01 && resDb <= -100.0, "7. 15 kHz, 44100 to 48000: amplitude within 0.01 dB, residual 100 dB below");
    sineThrough (10000.0, 96000.0, 48000.0, ampDb, resDb);
    check (std::abs (ampDb) < 0.01, "8. 10 kHz, 96000 to 48000: amplitude within 0.01 dB");
    {
        const auto in = sine (30000.0, 96000.0, 65536, 0.5);
        const auto out = spectral::resample (in, 96000.0, 48000.0);
        const double rel = dB (rmsMiddle (out) / rmsMiddle (in));
        std::printf ("      30 kHz, 96000 to 48000: output RMS %.1f dB below the input\n", -rel);
        check (rel <= -100.0, "9. 30 kHz, 96000 to 48000: nothing folds back (100 dB below)");
    }
    {
        // Just above the Nyquist frequency of the lower rate: the stop band must already hold its full depth there.
        const size_t edge = 9600; // 0.1 s at 96 kHz
        for (const double freq : { 24100.0, 24300.0 })
        {
            const auto in = sine (freq, 96000.0, 96000, 0.5);
            const auto out = spectral::resample (in, 96000.0, 48000.0);
            double si = 0, so = 0;
            for (size_t i = edge; i < in.size() - edge; ++i) si += (double) in[i] * in[i];
            for (size_t i = edge / 2; i < out.size() - edge / 2; ++i) so += (double) out[i] * out[i];
            const double rmsIn = std::sqrt (si / (double) (in.size() - 2 * edge));
            const double rmsOut = std::sqrt (so / (double) (out.size() - edge));
            const double rel = dB (rmsOut / rmsIn);
            std::printf ("      %.1f kHz, 96000 to 48000: input RMS %.1f dB, output RMS %.1f dB, %.1f dB below the input\n",
                         freq / 1000.0, dB (rmsIn), dB (rmsOut), -rel);
            check (rel <= -110.0, freq < 24200.0 ? "9a. 24.1 kHz, 96000 to 48000: at least 110 dB below the input"
                                                 : "9b. 24.3 kHz, 96000 to 48000: at least 110 dB below the input");
        }
    }
    sineThrough (17600.0, 48000.0, 44100.0, ampDb, resDb);
    check (std::abs (ampDb) < 0.05, "10. 17.6 kHz, 48000 to 44100: amplitude within 0.05 dB");
    {
        std::mt19937 rng (5);
        std::uniform_real_distribution<float> dist (-1.0f, 1.0f);
        std::vector<float> in (10000);
        for (auto& v : in) v = dist (rng);
        const auto out = spectral::resample (in, 48000.0, 48000.0);
        check (out == in, "11. equal rates: output is a bit-exact copy");
    }
    {
        const std::vector<float> in (20000, 0.5f);
        const auto out = spectral::resample (in, 44100.0, 48000.0);
        double err = 0;
        for (size_t i = 4096; i < out.size() - 4096; ++i) err = std::max (err, std::abs ((double) out[i] - 0.5));
        std::printf ("      constant 0.5: largest deviation in the middle %.3g\n", err);
        check (err <= 1.0e-6, "12. constant 0.5, 44100 to 48000: middle part equals 0.5 within 1e-6");
    }
    {
        std::mt19937 rng (6);
        std::uniform_real_distribution<float> dist (-1.0f, 1.0f);
        std::vector<float> in (30 * 44100);
        for (auto& v : in) v = dist (rng);
        const auto t0 = std::chrono::steady_clock::now();
        const auto out = spectral::resample (in, 44100.0, 48000.0);
        const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("      30 s mono 44100 to 48000: %.3f s (%zu samples out)\n", s, out.size());
        check (s < 3.0, "13. 30 s of mono audio converted in less than 3 s");
    }
    {
        const std::vector<float> in (44100, 0.0f);
        const auto out = spectral::resample (in, 44100.0, 48000.0);
        std::printf ("      44100 samples give %zu\n", out.size());
        check (out.size() == 48000, "14. 44100 samples from 44100 to 48000 give exactly 48000");
    }

    {
        const std::vector<float> in (30 * 44100, 0.25f);
        const std::atomic<bool> stop { true };
        const auto t0 = std::chrono::steady_clock::now();
        const auto out = spectral::resample (in, 44100.0, 48000.0, &stop);
        const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("      cancel flag already set: %zu samples out in %.6f s\n", out.size(), s);
        check (out.empty() && s < 0.05, "15. a set cancel flag returns an empty vector in less than 50 ms");
    }

    std::printf ("%s\n", fails ? "FAILED" : "all OK");
    return fails ? 1 : 0;
}
