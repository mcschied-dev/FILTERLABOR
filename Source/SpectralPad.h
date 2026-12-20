#pragma once

// Renderer of the sound surface ("Klangflaeche"): turns a field recording into one seamless stereo loop in the
// key of the drone by spectral cross synthesis. Offline, allocates, runs in a background thread, never on the
// audio thread. JUCE-free.
//
// The recording passes slowly (stretch) through overlapping frames of a Hann window. Per frame the power of both
// channels and their cross spectrum are measured. These arrays keep what makes the recording: its course over
// time (frame by frame), its colour (power per band) and its stereo image (cross spectrum). The fine structure is
// replaced: the tonal part gathers the energy of each auditory territory onto one harmonic of the chord, the rest
// keeps the measured spectrum, and every frame is synthesised with fresh random phases. The frames are added
// around a circle of the loop length, so the end of the loop runs into its start by construction.

#include "Fft.h"
#include "PadLoop.h"
#include "SincResampler.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace pad
{

struct Settings
{
    double sampleRate = 48000.0;      // rate of the loop
    double seconds = 40.0;            // wanted loop length, clamped to 4 .. 120 s
    double stretch = 8.0;             // 1 .. 64: how much slower the recording passes
    float tonal = 0.7f;               // 0 = stretched recording, 1 = only chord harmonics
    float widthCents = 25.0f;         // 3 .. 100: full width at half maximum of every harmonic
    std::vector<double> noteHz;       // chord tones, any order, 1 .. 8 entries, 20 .. 4000 Hz
    uint32_t seed = 1;
};

namespace detail
{
constexpr double twoPi = 6.283185307179586476925286766559;

/** Equivalent rectangular bandwidth of the auditory filter at f (Glasberg and Moore). */
inline double erb (double f) { return 24.7 * (4.37 * f / 1000.0 + 1.0); }

/** Highest frequency of the tonal part for a loop at this rate. */
inline double maxHzFor (double sampleRate) { return std::min (16000.0, 0.45 * sampleRate); }

/** xorshift64* generator for the random phases, own state so the result depends only on the seed. */
struct Random
{
    uint64_t state;
    explicit Random (uint32_t seed)
    {
        // splitmix64 of the seed, never zero
        uint64_t z = (uint64_t) seed + 0x9E3779B97F4A7C15ull;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        state = (z ^ (z >> 31)) | 1u;
    }
    double phase() noexcept
    {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        const uint64_t r = state * 0x2545F4914F6CDD1Dull;
        return (double) (r >> 11) * (twoPi / 9007199254740992.0);
    }
};

/** The three bin arrays of one frame: power left, power right, cross spectrum R conj (L). Bins 0 .. N / 2. */
struct FrameArrays
{
    std::vector<double> pl, pr;
    std::vector<std::complex<double>> c;
    void resize (size_t bins) { pl.assign (bins, 0.0); pr.assign (bins, 0.0); c.assign (bins, 0.0); }
};
} // namespace detail

/** Accepted harmonics for these chord tones up to maxHz, sorted by frequency.

    Candidates are h * note for every chord tone and h = 1, 2, ..., taken in the order of the harmonic number,
    then of the note frequency. Every chord tone itself (h = 1) is accepted, only a chord tone within 5 cents of
    another one is dropped as a duplicate: the chord is the identity of the pad, a low fifth is the musician's
    choice. A harmonic of order 2 or more is accepted when no accepted line (chord tones included) lies closer
    than 0.9 ERB of the candidate, and dropped as a duplicate within 5 cents of an accepted one. So the chord
    shapes the list and the upper range is thinned to about one line per auditory band.
*/
inline std::vector<double> partials (const std::vector<double>& noteHz, double maxHz)
{
    std::vector<double> notes;
    for (double n : noteHz)
        if (std::isfinite (n) && n > 0.0 && n <= maxHz)
            notes.push_back (n);
    std::sort (notes.begin(), notes.end());

    struct Candidate { int h; double f; };
    std::vector<Candidate> candidates;
    for (double n : notes)
        for (int h = 1; (double) h * n <= maxHz; ++h)
            candidates.push_back ({ h, (double) h * n });
    // Stable sort by harmonic number keeps the note order inside each number.
    std::stable_sort (candidates.begin(), candidates.end(), [] (const Candidate& a, const Candidate& b) { return a.h < b.h; });

    std::vector<double> accepted;
    for (const auto& c : candidates)
    {
        const auto it = std::lower_bound (accepted.begin(), accepted.end(), c.f);
        double nearest = 1.0e300;
        double nearestCents = 1.0e300;
        if (it != accepted.end())
        {
            nearest = std::min (nearest, *it - c.f);
            nearestCents = std::min (nearestCents, std::abs (1200.0 * std::log2 (*it / c.f)));
        }
        if (it != accepted.begin())
        {
            nearest = std::min (nearest, c.f - *(it - 1));
            nearestCents = std::min (nearestCents, std::abs (1200.0 * std::log2 (c.f / *(it - 1))));
        }
        if (nearestCents <= 5.0)
            continue; // duplicate
        if (c.h >= 2 && nearest < 0.9 * detail::erb (c.f))
            continue; // would share an auditory band with an accepted harmonic
        accepted.insert (it, c.f);
    }
    return accepted;
}

/** Renders the loop. Returns nullptr for an empty or silent source, for invalid settings and when *cancel
    becomes true. Offline: allocates (the loop, a copy of the source and a few frame buffers, no frame history).
    Measured: a 40 s loop at 48 kHz from a 60 s source in about 0.3 s.

    Reading position and the end of the source: frame f reads at p (f) = p0 + f * H / stretch. The closing frames
    (f >= 0.85 F) blend towards the frame at p (f - F), which lies before frame 0. When the source is long enough
    (length >= p0 + L / stretch + N) the whole reading window is shifted by p0 = ceil (0.15 F) * H / stretch
    (rounded up to a sample), so that p (f - F) is never negative and no frame straddles the junction between
    the end and the start of the source: a step there would become a broadband wash around the loop end. A
    shorter source keeps p0 = 0 and wrapping reads (it repeats anyway), measured: the wash at the loop end stays
    more than 60 dB below the loop level (pad_test check 2).

    Stopping: *cancel (an atomic flag) and *stale (a predicate) are polled at the same places, before each frame and
    around the resampling. The predicate runs on the rendering thread, so it may compare what is wanted now with what
    is being rendered; it should be cheap or limit its own rate. Either one being true returns nullptr. */
inline std::unique_ptr<Loop> render (const std::vector<float>& sourceLeft, const std::vector<float>& sourceRight,
                                     double sourceRate, const Settings& settings, const std::atomic<bool>* cancel = nullptr,
                                     const std::function<bool()>* stale = nullptr)
{
    using cplx = std::complex<double>;
    auto cancelled = [cancel, stale] { return (cancel != nullptr && cancel->load (std::memory_order_relaxed))
                                              || (stale != nullptr && *stale && (*stale)()); };

    // Settings
    const double rate = settings.sampleRate;
    if (! std::isfinite (rate) || rate < 8000.0 || rate > 400000.0) return nullptr;
    if (! std::isfinite (sourceRate) || sourceRate <= 0.0) return nullptr;
    if (! std::isfinite (settings.seconds) || ! std::isfinite (settings.stretch)
        || ! std::isfinite (settings.tonal) || ! std::isfinite (settings.widthCents)) return nullptr;
    const double seconds = std::clamp (settings.seconds, 4.0, 120.0);
    const double stretch = std::clamp (settings.stretch, 1.0, 64.0);
    const double tonal = std::clamp ((double) settings.tonal, 0.0, 1.0);
    const double widthCents = std::clamp ((double) settings.widthCents, 3.0, 100.0);
    if (settings.noteHz.size() > 8) return nullptr;
    for (double n : settings.noteHz)
        if (! std::isfinite (n) || n < 20.0 || n > 4000.0) return nullptr;
    if (tonal > 0.0 && settings.noteHz.empty()) return nullptr;
    if (cancelled()) return nullptr;

    // 1. Source: same length, resampled to the loop rate, mean removed, at most 180 s.
    size_t length = std::min (sourceLeft.size(), sourceRight.size());
    if (length == 0) return nullptr;
    length = std::min (length, (size_t) std::ceil (180.0 * sourceRate) + 1);
    std::vector<float> srcL (sourceLeft.begin(), sourceLeft.begin() + (long) length);
    std::vector<float> srcR (sourceRight.begin(), sourceRight.begin() + (long) length);
    for (size_t i = 0; i < length; ++i)
    {
        if (! std::isfinite (srcL[i])) srcL[i] = 0.0f;
        if (! std::isfinite (srcR[i])) srcR[i] = 0.0f;
    }
    if (sourceRate != rate)
    {
        srcL = spectral::resample (srcL, sourceRate, rate);
        if (cancelled()) return nullptr;
        srcR = spectral::resample (srcR, sourceRate, rate);
        if (cancelled()) return nullptr;
    }
    length = std::min ({ srcL.size(), srcR.size(), (size_t) std::floor (180.0 * rate) });
    if (length == 0) return nullptr;
    srcL.resize (length);
    srcR.resize (length);
    double sumSquares = 0.0;
    for (auto* ch : { &srcL, &srcR })
    {
        double mean = 0.0;
        for (float v : *ch) mean += v;
        mean /= (double) length;
        for (float& v : *ch)
        {
            v = (float) ((double) v - mean);
            sumSquares += (double) v * v;
        }
    }
    if (std::sqrt (sumSquares / (2.0 * (double) length)) < 1.0e-6) return nullptr;

    // 2. Frames
    const int order = rate > 50000.0 ? 17 : 16;
    const size_t N = (size_t) 1 << order;
    const size_t H = N / 4;
    const size_t bins = N / 2 + 1;
    const long long F = std::max (8LL, (long long) std::llround (seconds * rate / (double) H));
    const size_t L = (size_t) F * H;
    const double binHz = rate / (double) N;
    const double maxHz = detail::maxHzFor (rate);

    const spectral::Fft fft (order);
    std::vector<double> window (N);
    for (size_t n = 0; n < N; ++n)
        window[n] = 0.5 - 0.5 * std::cos (detail::twoPi * (double) n / (double) N);

    // 3. and 4. Analysis of the frame that starts at source position pos (any integer, wraps around the source).
    std::vector<cplx> work (N);
    auto analyse = [&] (long long pos, detail::FrameArrays& a)
    {
        const long long len = (long long) length;
        long long idx = ((pos % len) + len) % len;
        // Both channels in one complex transform: z = l + i r.
        for (size_t n = 0; n < N; ++n)
        {
            work[n] = cplx (window[n] * srcL[(size_t) idx], window[n] * srcR[(size_t) idx]);
            if (++idx == len) idx = 0;
        }
        fft.forward (work.data());
        for (size_t k = 0; k < bins; ++k)
        {
            const cplx z = work[k];
            const cplx zm = std::conj (work[(N - k) & (N - 1)]);
            const cplx xl = 0.5 * (z + zm);
            const cplx xr = cplx (0.0, -0.5) * (z - zm);
            a.pl[k] = std::norm (xl);
            a.pr[k] = std::norm (xr);
            a.c[k] = xr * std::conj (xl);
        }
    };
    // Shift of the reading window, see the comment of render.
    const long long closing = (long long) std::ceil (0.15 * (double) F);
    long long p0 = (long long) std::ceil ((double) closing * (double) H / stretch);
    if ((double) length < (double) p0 + (double) L / stretch + (double) N)
        p0 = 0;
    auto position = [&] (long long f) { return p0 + (long long) std::llround ((double) f * (double) H / stretch); };

    // 6. and 7. Harmonics, their territories (bin ranges) and their Gaussian spreads.
    struct Line
    {
        size_t from = 0, to = 0;          // territory: bins from .. to - 1
        size_t first = 0;                 // first bin of the spread
        std::vector<double> g;            // spread weights, sum 1
    };
    std::vector<Line> lines;
    if (tonal > 0.0)
    {
        const auto harmonics = partials (settings.noteHz, maxHz);
        const size_t M = harmonics.size();
        for (size_t i = 0; i < M; ++i)
        {
            const double f = harmonics[i];
            const double lo = i == 0 ? 25.0 : std::sqrt (harmonics[i - 1] * f);
            const double hi = i + 1 == M ? maxHz : std::sqrt (f * harmonics[i + 1]);
            Line line;
            line.from = std::min (bins, (size_t) std::ceil (std::max (lo, 25.0) / binHz));
            line.to = std::min (bins - 1, (size_t) std::ceil (hi / binHz)); // bins with frequency below hi
            if (i + 1 == M)
                line.to = std::min (bins - 1, (size_t) std::floor (maxHz / binHz) + 1); // up to and including maxHz
            line.to = std::max (line.to, line.from);

            const double fwhmBins = std::max (1.2, f * (std::pow (2.0, widthCents / 1200.0) - 1.0) / binHz);
            const double sigma = fwhmBins / (2.0 * std::sqrt (2.0 * std::log (2.0)));
            const double centre = f / binHz;
            const long long first = std::max (1LL, (long long) std::ceil (centre - 4.0 * sigma));
            const long long last = std::min ((long long) bins - 2, (long long) std::floor (centre + 4.0 * sigma));
            if (last < first) continue;
            line.first = (size_t) first;
            double sum = 0.0;
            for (long long k = first; k <= last; ++k)
            {
                const double d = ((double) k - centre) / sigma;
                line.g.push_back (std::exp (-0.5 * d * d));
                sum += line.g.back();
            }
            for (double& v : line.g) v /= sum;
            lines.push_back (std::move (line));
        }
    }

    // 10. Mono bass weights per bin.
    std::vector<double> mono (bins, 0.0);
    for (size_t k = 0; k < bins; ++k)
    {
        const double f = (double) k * binHz;
        mono[k] = f <= 120.0 ? 1.0 : f >= 180.0 ? 0.0 : (180.0 - f) / 60.0;
    }

    detail::FrameArrays cur, wrap;
    cur.resize (bins);
    wrap.resize (bins);
    std::vector<double> tl (bins), tr (bins);
    std::vector<cplx> tc (bins);
    // The loop itself is the accumulator (float: four additions per sample, error near -140 dB).
    auto loop = std::make_unique<Loop>();
    loop->sampleRate = rate;
    loop->left.assign (L, 0.0f);
    loop->right.assign (L, 0.0f);
    detail::Random random (settings.seed);
    const long long blendStart = (long long) std::ceil (0.85 * (double) F);

    for (long long f = 0; f < F; ++f)
    {
        if (cancelled()) return nullptr;

        analyse (position (f), cur);

        // 5. Close the loop: the last frames move towards the frames that precede frame 0.
        if (f >= blendStart)
        {
            const double w = blendStart >= F - 1 ? 1.0 : (double) (f - blendStart) / (double) (F - 1 - blendStart);
            analyse (position (f - F), wrap);
            for (size_t k = 0; k < bins; ++k)
            {
                cur.pl[k] = (1.0 - w) * cur.pl[k] + w * wrap.pl[k];
                cur.pr[k] = (1.0 - w) * cur.pr[k] + w * wrap.pr[k];
                cur.c[k] = (1.0 - w) * cur.c[k] + w * wrap.c[k];
            }
        }

        // 8. Tonal arrays: the energy of each territory gathered onto its harmonic.
        std::fill (tl.begin(), tl.end(), 0.0);
        std::fill (tr.begin(), tr.end(), 0.0);
        std::fill (tc.begin(), tc.end(), cplx (0.0));
        for (const auto& line : lines)
        {
            double bl = 0.0, br = 0.0;
            cplx bc (0.0);
            for (size_t k = line.from; k < line.to; ++k)
            {
                bl += cur.pl[k];
                br += cur.pr[k];
                bc += cur.c[k];
            }
            for (size_t j = 0; j < line.g.size(); ++j)
            {
                const size_t k = line.first + j;
                tl[k] += bl * line.g[j];
                tr[k] += br * line.g[j];
                tc[k] += bc * line.g[j];
            }
        }

        // 9. to 11. Mix in power, mono bass, synthesis with random phases (z = YL + i YR in one transform).
        work[0] = 0.0;
        work[N / 2] = 0.0;
        for (size_t k = 1; k < N / 2; ++k)
        {
            double ql = tonal * tl[k] + (1.0 - tonal) * cur.pl[k];
            double qr = tonal * tr[k] + (1.0 - tonal) * cur.pr[k];
            cplx qc = tonal * tc[k] + (1.0 - tonal) * cur.c[k];
            const double m = mono[k];
            if (m > 0.0)
            {
                const double mean = 0.5 * (ql + qr);
                ql = (1.0 - m) * ql + m * mean;
                qr = (1.0 - m) * qr + m * mean;
                qc = (1.0 - m) * qc + m * mean;
            }

            const cplx ea = std::polar (1.0, random.phase());
            const cplx eb = std::polar (1.0, random.phase());
            cplx yl (0.0), yr (0.0);
            if (ql > 0.0)
            {
                const double sl = std::sqrt (ql);
                yl = sl * ea;
                yr = (qc / sl) * ea + std::sqrt (std::max (0.0, qr - std::norm (qc) / ql)) * eb;
            }
            else
            {
                yr = std::sqrt (std::max (0.0, qr)) * eb;
            }
            // Spectrum of the real pair: Z(k) = YL(k) + i YR(k), Z(N - k) = conj (YL(k)) + i conj (YR(k)).
            work[k] = yl + cplx (0.0, 1.0) * yr;
            work[N - k] = std::conj (yl) + cplx (0.0, 1.0) * std::conj (yr);
        }
        fft.inverse (work.data());

        // 12. Window and add around the circle of the loop.
        size_t at = ((size_t) f * H) % L;
        for (size_t n = 0; n < N; ++n)
        {
            loop->left[at] += (float) (window[n] * work[n].real());
            loop->right[at] += (float) (window[n] * work[n].imag());
            if (++at == L) at = 0;
        }
    }

    // 12. and 13. Overlap gain of the squared Hann at a quarter hop (1.5), then the level. Both are one factor.
    double energy = 0.0, top = 0.0;
    for (const auto* ch : { &loop->left, &loop->right })
        for (float v : *ch)
        {
            energy += (double) v * v;
            top = std::max (top, (double) std::abs (v));
        }
    const double level = std::sqrt (energy / (2.0 * (double) L)) / 1.5;
    if (! (level > 0.0) || ! std::isfinite (level)) return nullptr;
    double gain = 0.1 / level;
    if (top / 1.5 * gain > 0.95) gain = 0.95 / (top / 1.5);
    const float factor = (float) (gain / 1.5);
    for (auto* ch : { &loop->left, &loop->right })
        for (float& v : *ch)
            v *= factor;
    return loop;
}

} // namespace pad
