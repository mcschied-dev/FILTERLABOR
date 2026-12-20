// Test of the sound surface renderer (spectral cross synthesis):
// c++ -O2 -std=c++20 -Wall -Wextra tests/pad_test.cpp -o build/pad_test && ./build/pad_test
// Length and level, seamless loop end, energy on the harmonics, pitch of the lines, course over time, colour,
// stereo image, mono bass, seeds, the harmonic list, roughness guard, short and invalid sources, cancel,
// sampling rates, time and memory.
#include "../Source/SpectralPad.h"
#include <algorithm>
#include <chrono>
#include <functional>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }
double dB (double v) { return 10.0 * std::log10 (v > 1.0e-30 ? v : 1.0e-30); } // of a power
constexpr double twoPi = 6.283185307179586476925286766559;

struct Noise
{
    uint64_t s;
    explicit Noise (uint64_t seed) : s (seed * 0x9E3779B97F4A7C15ull + 1) {}
    double uniform()
    {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        return (double) (s >> 11) * (1.0 / 9007199254740992.0);
    }
    float white() { return (float) (2.0 * uniform() - 1.0); }
};

std::vector<float> white (size_t n, uint64_t seed)
{
    Noise r (seed);
    std::vector<float> x (n);
    for (auto& v : x) v = r.white();
    return x;
}

int orderFor (size_t n) { int o = 1; while (((size_t) 1 << o) < n) ++o; return o; }

/** Noise with a flat spectrum between lo and hi Hz and nothing outside, built in the frequency domain. */
std::vector<float> bandNoise (size_t n, double rate, double lo, double hi, uint64_t seed)
{
    const int order = orderFor (n);
    const size_t m = (size_t) 1 << order;
    const spectral::Fft fft (order);
    Noise r (seed);
    std::vector<std::complex<double>> a (m, 0.0);
    for (size_t k = 1; k < m / 2; ++k)
    {
        const double f = (double) k * rate / (double) m;
        const double phase = twoPi * r.uniform();
        if (f >= lo && f <= hi)
        {
            a[k] = std::polar (1.0, phase);
            a[m - k] = std::conj (a[k]);
        }
    }
    fft.inverse (a.data());
    std::vector<float> x (n);
    double sum = 0.0;
    for (size_t i = 0; i < n; ++i) sum += a[i].real() * a[i].real();
    const double g = 0.3 / std::sqrt (sum / (double) n);
    for (size_t i = 0; i < n; ++i) x[i] = (float) (a[i].real() * g);
    return x;
}

double rms (const std::vector<float>& x, size_t from = 0, size_t to = 0)
{
    if (to == 0 || to > x.size()) to = x.size();
    double s = 0.0;
    for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return to > from ? std::sqrt (s / (double) (to - from)) : 0.0;
}

double rmsBoth (const pad::Loop& l)
{
    double s = 0.0;
    for (int i = 0; i < l.length(); ++i) s += (double) l.left[(size_t) i] * l.left[(size_t) i] + (double) l.right[(size_t) i] * l.right[(size_t) i];
    return std::sqrt (s / (2.0 * l.length()));
}

bool allFinite (const pad::Loop& l)
{
    for (int i = 0; i < l.length(); ++i)
        if (! std::isfinite (l.left[(size_t) i]) || ! std::isfinite (l.right[(size_t) i])) return false;
    return true;
}

float peak (const pad::Loop& l)
{
    float p = 0.0f;
    for (int i = 0; i < l.length(); ++i) p = std::max ({ p, std::abs (l.left[(size_t) i]), std::abs (l.right[(size_t) i]) });
    return p;
}

/** Averaged spectra (Hann segments of n, overlap by hopDiv) of both channels and their cross spectrum. */
struct Spectra
{
    std::vector<double> pl, pr, cr; // cr = real part of L conj (R)
    double binHz = 0.0;
    double freq (size_t k) const { return (double) k * binHz; }
};

Spectra spectra (const pad::Loop& l, size_t n, int hopDiv = 2)
{
    const int order = orderFor (n);
    const spectral::Fft fft (order);
    Spectra s;
    s.pl.assign (n / 2, 0.0); s.pr.assign (n / 2, 0.0); s.cr.assign (n / 2, 0.0);
    s.binHz = l.sampleRate / (double) n;
    std::vector<std::complex<double>> a (n), b (n);
    for (size_t start = 0; start + n <= (size_t) l.length(); start += n / (size_t) hopDiv)
    {
        for (size_t i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (twoPi * (double) i / (double) n);
            a[i] = w * l.left[start + i];
            b[i] = w * l.right[start + i];
        }
        fft.forward (a.data());
        fft.forward (b.data());
        for (size_t k = 0; k < n / 2; ++k)
        {
            s.pl[k] += std::norm (a[k]);
            s.pr[k] += std::norm (b[k]);
            s.cr[k] += (a[k] * std::conj (b[k])).real();
        }
    }
    return s;
}

double bandSum (const std::vector<double>& p, double binHz, double lo, double hi)
{
    double s = 0.0;
    for (size_t k = 1; k < p.size(); ++k)
        if ((double) k * binHz >= lo && (double) k * binHz < hi) s += p[k];
    return s;
}

double correlationAbove (const Spectra& s, double lo)
{
    double l = 0.0, r = 0.0, c = 0.0;
    for (size_t k = 1; k < s.pl.size(); ++k)
        if (s.freq (k) >= lo) { l += s.pl[k]; r += s.pr[k]; c += s.cr[k]; }
    return c / std::sqrt (l * r + 1.0e-300);
}

double correlation (const std::vector<float>& a, const std::vector<float>& b)
{
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (size_t i = 0; i < a.size(); ++i) { ab += (double) a[i] * b[i]; aa += (double) a[i] * a[i]; bb += (double) b[i] * b[i]; }
    return ab / std::sqrt (aa * bb + 1.0e-300);
}

double correlationOf (const std::vector<double>& a, const std::vector<double>& b)
{
    double ma = 0.0, mb = 0.0;
    for (size_t i = 0; i < a.size(); ++i) { ma += a[i]; mb += b[i]; }
    ma /= (double) a.size(); mb /= (double) b.size();
    double ab = 0.0, aa = 0.0, bb = 0.0;
    for (size_t i = 0; i < a.size(); ++i) { ab += (a[i] - ma) * (b[i] - mb); aa += (a[i] - ma) * (a[i] - ma); bb += (b[i] - mb) * (b[i] - mb); }
    return ab / std::sqrt (aa * bb + 1.0e-300);
}

double cents (double f, double ref) { return 1200.0 * std::log2 (f / ref); }

/** Share of the energy (both channels) that lies within maxCents of one of the harmonics. */
double shareNearHarmonics (const Spectra& s, const std::vector<double>& harmonics, double maxCents)
{
    double near = 0.0, all = 0.0;
    for (size_t k = 1; k < s.pl.size(); ++k)
    {
        const double p = s.pl[k] + s.pr[k];
        all += p;
        const double f = s.freq (k);
        const auto it = std::lower_bound (harmonics.begin(), harmonics.end(), f);
        double best = 1.0e9;
        if (it != harmonics.end()) best = std::min (best, std::abs (cents (f, *it)));
        if (it != harmonics.begin()) best = std::min (best, std::abs (cents (f, *(it - 1))));
        if (best <= maxCents) near += p;
    }
    return near / all;
}

/** Energy centroid (both channels) within +-30 cents of the note, in cents relative to the note. */
double centroidCents (const Spectra& s, double note)
{
    double sum = 0.0, weighted = 0.0;
    for (size_t k = 1; k < s.pl.size(); ++k)
    {
        const double c = cents (s.freq (k), note);
        if (std::abs (c) <= 30.0)
        {
            const double p = s.pl[k] + s.pr[k];
            sum += p;
            weighted += p * s.freq (k);
        }
    }
    return cents (weighted / sum, note);
}

/** Energy above 12 kHz of a window of 8192 samples centred on position centre (wrapping), both channels. */
double highEnergyAt (const pad::Loop& l, long long centre)
{
    const size_t n = 8192;
    static const spectral::Fft fft (13);
    std::vector<std::complex<double>> a (n), b (n);
    const long long len = l.length();
    for (size_t i = 0; i < n; ++i)
    {
        const long long idx = (((centre - (long long) n / 2 + (long long) i) % len) + len) % len;
        const double w = 0.5 - 0.5 * std::cos (twoPi * (double) i / (double) n);
        a[i] = w * l.left[(size_t) idx];
        b[i] = w * l.right[(size_t) idx];
    }
    fft.forward (a.data());
    fft.forward (b.data());
    double e = 0.0;
    for (size_t k = 1; k < n / 2; ++k)
        if ((double) k * l.sampleRate / (double) n >= 12000.0) e += std::norm (a[k]) + std::norm (b[k]);
    return e;
}

double largestStep (const std::vector<float>& x)
{
    double m = 0.0;
    for (size_t i = 1; i < x.size(); ++i) m = std::max (m, (double) std::abs (x[i] - x[i - 1]));
    return m;
}

const std::vector<double> chordD { 73.42, 110.0, 146.83, 185.0, 220.0 };
const std::vector<double> chordA { 55.0, 82.41, 110.0 };

pad::Settings settingsWith (double seconds, float tonal, const std::vector<double>& notes)
{
    pad::Settings s;
    s.sampleRate = 48000.0;
    s.seconds = seconds;
    s.tonal = tonal;
    s.noteHz = notes;
    return s;
}

std::unique_ptr<pad::Loop> renderTimed (const std::vector<float>& l, const std::vector<float>& r, double rate, const pad::Settings& s, double* seconds = nullptr)
{
    const auto t0 = std::chrono::steady_clock::now();
    auto loop = pad::render (l, r, rate, s);
    const double t = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    if (seconds != nullptr) *seconds = t;
    return loop;
}

/** Check 4: centroids at 73.42, 146.83 and 220 Hz within 3 cents. Returns the largest deviation. */
double pitchCheck (const std::vector<float>& l, const std::vector<float>& r, double sourceRate, double loopRate, const char* label)
{
    auto s = settingsWith (60.0, 1.0f, chordD);
    s.sampleRate = loopRate;
    s.widthCents = 10.0f;
    auto loop = pad::render (l, r, sourceRate, s);
    if (! loop) { check (false, "Tonhoehe: Schleife entsteht"); return 1.0e9; }
    const size_t n = loopRate > 50000.0 ? (size_t) 1 << 19 : (size_t) 1 << 18;
    const auto sp = spectra (*loop, n, 4);
    double worst = 0.0;
    for (double note : { 73.42, 146.83, 220.0 })
    {
        const double c = centroidCents (sp, note);
        std::printf ("      %s: Schwerpunkt um %.2f Hz bei %+.3f Cent\n", label, note, c);
        worst = std::max (worst, std::abs (c));
    }
    return worst;
}
} // namespace

int main()
{
    const double rate = 48000.0;
    const auto noiseL = white ((size_t) (30.0 * rate), 11);
    const auto noiseR = white ((size_t) (30.0 * rate), 12);

    // 1. Length, rate, level
    std::printf ("1. Laenge und Pegel\n");
    auto loop1 = pad::render (noiseL, noiseR, rate, settingsWith (12.0, 1.0f, chordD));
    check (loop1 != nullptr, "weisses Rauschen ergibt eine Schleife");
    if (! loop1) return 1;
    {
        const int hop = 65536 / 4;
        const int len = loop1->length();
        std::printf ("      Laenge %d Samples (%.3f s), %d Hops, Abweichung %d Samples, Rate %.0f Hz\n", len, len / rate, len / hop, len - (int) (12.0 * rate), loop1->sampleRate);
        check (len % hop == 0, "Laenge ist ein Vielfaches des Hops");
        check (std::abs (len - (int) (12.0 * rate)) <= hop, "Laenge liegt hoechstens einen Hop neben dem Wunsch");
        check ((int) loop1->right.size() == len, "beide Kanaele gleich lang");
        check (loop1->sampleRate == rate, "sampleRate gesetzt");
        check (allFinite (*loop1), "alle Samples endlich");
        const double level = 20.0 * std::log10 (rmsBoth (*loop1));
        std::printf ("      RMS %.4f dB, Spitze %.4f\n", level, peak (*loop1));
        check (std::abs (level + 20.0) <= 0.1, "RMS -20 dB auf 0,1 dB");
        check (peak (*loop1) <= 0.95f, "Spitze hoechstens 0,95");
    }

    // 2. Seamless loop end
    std::printf ("2. Nahtlos\n");
    {
        double inside = 0.0, across = 0.0;
        for (const auto* ch : { &loop1->left, &loop1->right })
        {
            inside = std::max (inside, largestStep (*ch));
            across = std::max (across, (double) std::abs (ch->front() - ch->back()));
        }
        std::printf ("      groesster Schritt ueber das Ende %.5f, innen %.5f, Verhaeltnis %.3f\n", across, inside, across / inside);
        check (across <= 1.5 * inside, "Schritt ueber das Ende hoechstens 1,5-mal der groesste innen");

        // Two sources low passed at 4 kHz, both cut out of a longer noise, so they have a step between their end and
        // their start. The 30 s source is long enough for the shifted reading window: no frame reads across the
        // step, the check of the brief applies. The 2.5 s source is too short for the shift and is read wrapping:
        // the step becomes a faint broadband wash, it must stay 60 dB below the level (limit set after measuring).
        for (int variant = 0; variant < 2; ++variant)
        {
            auto lowL = bandNoise ((size_t) 1 << 21, rate, 1.0, 4000.0, 21);
            auto lowR = bandNoise ((size_t) 1 << 21, rate, 1.0, 4000.0, 22);
            const double sourceSeconds = variant == 0 ? 30.0 : 2.5;
            lowL.resize ((size_t) (sourceSeconds * rate)); lowR.resize ((size_t) (sourceSeconds * rate));
            auto loop = pad::render (lowL, lowR, rate, settingsWith (12.0, 0.0f, chordD));
            check (loop != nullptr, "Tiefpass-Rauschen ergibt eine Schleife");
            if (! loop) continue;
            const double atEnd = highEnergyAt (*loop, 0);
            double mean = 0.0;
            for (int i = 0; i < 16; ++i)
                mean += highEnergyAt (*loop, (long long) loop->length() * (2 * i + 1) / 32) / 16.0;
            double total = 0.0; // the same measure over the whole band (one side, Parseval with the mean square of Hann 0.375)
            for (size_t i = 0; i < 8192; ++i) total += 0.5 * 0.375 *((double) loop->left[i] * loop->left[i] + (double) loop->right[i] * loop->right[i]) * 8192.0;
            std::printf ("      %s: Energie ueber 12 kHz am Ende %.3e, im Mittel an 16 Stellen %.3e, Verhaeltnis %.3f, am Ende %.1f dB unter dem Pegel\n",
                         variant == 0 ? "Quelle 30 s (lang genug, Fenster verschoben)" : "Quelle 2,5 s (zu kurz, liest ueber den Stoss)",
                         atEnd, mean, atEnd / mean, -dB (atEnd / total));
            std::printf ("      Sprung Ende zu Anfang der Quelle %.4f (typischer Schritt %.4f)\n", std::abs (lowR.back() - lowR.front()), std::abs (lowR[1001] - lowR[1000]));
            if (variant == 0)
                check (atEnd <= 2.0 * mean, "Energie ueber 12 kHz am Ende hoechstens 2-mal der Mittelwert an 16 Stellen");
            else
                check (-dB (atEnd / total) >= 60.0, "kurze Quelle: Energie ueber 12 kHz am Ende mindestens 60 dB unter dem Pegel");
        }
    }

    // 3. Energy on the harmonics
    std::printf ("3. Energie auf den Teiltoenen\n");
    {
        const auto harmonics = pad::partials (chordD, 16000.0);
        const double shareTonal = shareNearHarmonics (spectra (*loop1, 65536), harmonics, 60.0);
        auto loop0 = pad::render (noiseL, noiseR, rate, settingsWith (12.0, 0.0f, chordD));
        const double shareNoise = loop0 ? shareNearHarmonics (spectra (*loop0, 65536), harmonics, 60.0) : 1.0;
        std::printf ("      %zu Teiltoene, Anteil innerhalb 60 Cent: tonal 1 %.2f %%, tonal 0 %.2f %%\n", harmonics.size(), 100.0 * shareTonal, 100.0 * shareNoise);
        check (shareTonal >= 0.97, "tonal 1: mindestens 97 % auf den Teiltoenen");
        check (shareNoise < 0.60, "tonal 0: weniger als 60 % auf den Teiltoenen");
    }

    // 4. Pitch
    std::printf ("4. Tonhoehe\n");
    {
        const double worst = pitchCheck (noiseL, noiseR, rate, rate, "48 kHz");
        check (worst <= 3.0, "Schwerpunkt bei 73,42, 146,83 und 220 Hz auf 3 Cent am Ton");
    }

    // 5. Course over time
    std::printf ("5. Verlauf\n");
    {
        const size_t n = (size_t) (30.0 * rate);
        auto l = white (n, 31), r = white (n, 32);
        for (size_t i = 0; i < n; ++i)
        {
            const int section = (int) (i / (size_t) (5.0 * rate));
            const float g = section % 2 == 0 ? 1.0f : 0.0316227766f; // 0 dB and -30 dB
            l[i] *= g; r[i] *= g;
        }
        for (float tonal : { 0.0f, 1.0f })
        {
            auto s = settingsWith (60.0, tonal, chordD);
            s.stretch = 2.0;
            auto loop = pad::render (l, r, rate, s);
            if (! loop) { check (false, "Verlauf: Schleife entsteht"); continue; }
            // Loop time t belongs to source time p0 + t / stretch + (N / 2) (1 - 1 / stretch) (centres of the frames),
            // p0 is the shift of the reading window (the same rule as in render).
            const double frames = (double) (loop->length() / 16384);
            double p0 = std::ceil (std::ceil (0.15 * frames) * 16384.0 / s.stretch);
            if ((double) n < p0 + loop->length() / s.stretch + 65536.0) p0 = 0.0;
            std::printf ("      Verschiebung des Lesefensters %.0f Samples\n", p0);
            const double offset = (p0 + 0.5 * 65536.0 * (1.0 - 1.0 / s.stretch)) / rate;
            const double usable = 0.85 * loop->length() / rate;
            std::vector<double> a, b;
            for (double t = 0.0; t + 2.0 <= usable; t += 2.0)
            {
                const size_t from = (size_t) (t * rate), to = (size_t) ((t + 2.0) * rate);
                const double loopLevel = dB (0.5 * (rms (loop->left, from, to) * rms (loop->left, from, to) + rms (loop->right, from, to) * rms (loop->right, from, to)));
                const double sc = (t + 1.0) / s.stretch + offset;
                const size_t sFrom = (size_t) std::max (0.0, (sc - 0.5) * rate), sTo = std::min (n, (size_t) ((sc + 0.5) * rate));
                if (sTo <= sFrom) continue;
                const double srcLevel = dB (0.5 * (rms (l, sFrom, sTo) * rms (l, sFrom, sTo) + rms (r, sFrom, sTo) * rms (r, sFrom, sTo)));
                a.push_back (loopLevel); b.push_back (srcLevel);
            }
            const double c = correlationOf (a, b);
            std::printf ("      tonal %.0f: %zu Fenster, Korrelation der Pegel %.4f\n", tonal, a.size(), c);
            check (c > 0.85, tonal == 0.0f ? "tonal 0: Verlauf bleibt (Korrelation ueber 0,85)" : "tonal 1: Verlauf bleibt (Korrelation ueber 0,85)");
        }
    }

    // 6. Colour
    std::printf ("6. Farbe\n");
    {
        const auto l = bandNoise ((size_t) (30.0 * rate), rate, 300.0, 1200.0, 41);
        const auto r = bandNoise ((size_t) (30.0 * rate), rate, 300.0, 1200.0, 42);
        auto loop = pad::render (l, r, rate, settingsWith (12.0, 1.0f, chordD));
        if (loop)
        {
            const auto sp = spectra (*loop, 65536);
            const double in = bandSum (sp.pl, sp.binHz, 250.0, 1400.0) + bandSum (sp.pr, sp.binHz, 250.0, 1400.0);
            const double all = bandSum (sp.pl, sp.binHz, 0.0, 1.0e9) + bandSum (sp.pr, sp.binHz, 0.0, 1.0e9);
            std::printf ("      Anteil zwischen 250 und 1400 Hz %.2f %%\n", 100.0 * in / all);
            check (in / all >= 0.90, "tonal 1: mindestens 90 % zwischen 250 und 1400 Hz");
        }
        else check (false, "Farbe: Schleife entsteht");
    }

    // 7. Stereo
    std::printf ("7. Stereo\n");
    {
        std::vector<float> silent (noiseL.size(), 0.0f);
        for (float tonal : { 0.0f, 1.0f })
        {
            const auto s = settingsWith (12.0, tonal, chordD);
            auto same = pad::render (noiseL, noiseL, rate, s);
            auto indep = pad::render (noiseL, noiseR, rate, s);
            auto left = pad::render (noiseL, silent, rate, s);
            if (! same || ! indep || ! left) { check (false, "Stereo: Schleifen entstehen"); continue; }
            const double cSame = correlation (same->left, same->right);
            const double cIndep = correlationAbove (spectra (*indep, 65536), 200.0);
            const auto sl = spectra (*left, 65536);
            const double ratio = dB (bandSum (sl.pr, sl.binHz, 200.0, 1.0e9) / bandSum (sl.pl, sl.binHz, 200.0, 1.0e9));
            std::printf ("      tonal %.0f: gleiche Kanaele %.5f, unabhaengige ueber 200 Hz %+.4f, nur links: rechts %.1f dB\n", tonal, cSame, cIndep, ratio);
            check (cSame > 0.98, "gleiche Kanaele: Korrelation ueber 0,98");
            check (std::abs (cIndep) <= 0.15, "unabhaengige Kanaele: Korrelation ueber 200 Hz zwischen -0,15 und 0,15");
            check (ratio <= -40.0, "nur links: rechts ueber 200 Hz mindestens 40 dB leiser");
        }
    }

    // 8. Mono bass
    std::printf ("8. Bass mono\n");
    {
        const auto l = bandNoise ((size_t) (30.0 * rate), rate, 30.0, 100.0, 51);
        const auto r = bandNoise ((size_t) (30.0 * rate), rate, 30.0, 100.0, 52);
        for (float tonal : { 0.0f, 1.0f })
        {
            auto loop = pad::render (l, r, rate, settingsWith (12.0, tonal, chordD));
            const double c = loop ? correlation (loop->left, loop->right) : 0.0;
            std::printf ("      tonal %.0f: Korrelation %.5f (Quelle %.4f)\n", tonal, c, correlation (l, r));
            check (c > 0.95, "unabhaengiger Bass 30 bis 100 Hz: Korrelation ueber 0,95");
        }
    }

    // 9. Seeds
    std::printf ("9. Startwerte\n");
    {
        auto s = settingsWith (12.0, 0.7f, chordD);
        auto a = pad::render (noiseL, noiseR, rate, s);
        auto b = pad::render (noiseL, noiseR, rate, s);
        s.seed = 2;
        auto c = pad::render (noiseL, noiseR, rate, s);
        check (a && b && a->left == b->left && a->right == b->right, "gleicher Startwert: bitgleiche Schleife");
        check (a && c && a->left != c->left && a->right != c->right, "anderer Startwert: andere Schleife");
        if (a && c) std::printf ("      Korrelation zwischen Startwert 1 und 2: %.4f\n", correlation (a->left, c->left));
    }

    // 10. Harmonic list
    std::printf ("10. Teiltonliste\n");
    const auto harmonicsA = pad::partials (chordA, 16000.0);
    auto isChordTone = [] (double f, const std::vector<double>& chord)
    {
        return std::any_of (chord.begin(), chord.end(), [f] (double note) { return std::abs (f - note) <= 1.0e-9 * note; });
    };
    {
        // Spacing: every pair of neighbours with at least one harmonic of order 2 or more (not a chord tone) is at
        // least 0.9 ERB apart, measured with the ERB of the lower entry (the harmonic was tested with its own ERB,
        // which is at least that of the lower entry). Pairs of chord tones are free.
        bool spaced = true, multiples = true;
        double tightest = 1.0e9;
        for (size_t i = 1; i < harmonicsA.size(); ++i)
        {
            const double lo = harmonicsA[i - 1], gap = harmonicsA[i] - lo;
            if (isChordTone (lo, chordA) && isChordTone (harmonicsA[i], chordA)) continue;
            const double erb = 24.7 * (4.37 * lo / 1000.0 + 1.0);
            tightest = std::min (tightest, gap / erb);
            if (gap < 0.9 * erb * (1.0 - 1.0e-12)) spaced = false;
        }
        for (double f : harmonicsA)
        {
            bool ok = false;
            for (double note : chordA)
            {
                const double h = std::round (f / note);
                if (h >= 1.0 && std::abs (f - h * note) <= 1.0e-9 * f) ok = true;
            }
            if (! ok) multiples = false;
        }
        int above2k = 0;
        for (double f : harmonicsA) if (f > 2000.0) ++above2k;
        std::printf ("      %zu Teiltoene, engster Abstand mit einem Oberton %.4f ERB (des unteren), ueber 2 kHz %d, die ersten:", harmonicsA.size(), tightest, above2k);
        for (size_t i = 0; i < std::min<size_t> (8, harmonicsA.size()); ++i) std::printf (" %.2f", harmonicsA[i]);
        std::printf ("\n");
        check (spaced, "Nachbarn mit einem Oberton (Ordnung ab 2) mindestens 0,9 ERB auseinander");
        check (multiples, "jeder Eintrag ist ein ganzes Vielfaches eines Akkordtons (1e-9 relativ)");
        check (above2k < 40, "ueber 2 kHz weniger als 40 Eintraege");
        int chordIn = 0;
        for (double note : chordA)
            if (std::any_of (harmonicsA.begin(), harmonicsA.end(), [note] (double f) { return std::abs (f - note) <= 1.0e-9 * note; })) ++chordIn;
        check (chordIn == 3, "alle drei Akkordtoene stehen in der Liste");

        const auto harmonicsD = pad::partials (chordD, 16000.0);
        std::printf ("      D-Akkord bis 1 kHz:");
        for (double f : harmonicsD) if (f <= 1000.0) std::printf (" %.2f", f);
        std::printf ("\n");
        bool allD = true;
        for (double note : chordD)
            if (! std::any_of (harmonicsD.begin(), harmonicsD.end(), [note] (double f) { return std::abs (f - note) <= 1.0e-9 * note; })) allD = false;
        check (allD, "D-Akkord: alle fuenf Akkordtoene stehen in der Liste (auch Fis 185 Hz)");
    }

    // 11. Roughness guard
    std::printf ("11. Rauheit\n");
    {
        // All pairs, not only neighbours, except pairs of two chord tones (their distance is the musician's choice).
        double closest = 1.0e9;
        for (size_t i = 0; i < harmonicsA.size(); ++i)
            for (size_t j = i + 1; j < harmonicsA.size(); ++j)
                if (! (isChordTone (harmonicsA[i], chordA) && isChordTone (harmonicsA[j], chordA)))
                    closest = std::min (closest, harmonicsA[j] - harmonicsA[i]);
        std::printf ("      engster Abstand ausser zwischen zwei Akkordtoenen %.2f Hz\n", closest);
        check (closest >= 20.0, "keine zwei Teiltoene naeher als 20 Hz (ausser Paaren von Akkordtoenen)");
        auto loop = pad::render (noiseL, noiseR, rate, settingsWith (12.0, 1.0f, chordA));
        if (loop)
        {
            const auto sp = spectra (*loop, 65536);
            const double loopShare = (bandSum (sp.pl, sp.binHz, 2000.0, 16000.0) + bandSum (sp.pr, sp.binHz, 2000.0, 16000.0))
                                   / (bandSum (sp.pl, sp.binHz, 0.0, 1.0e9) + bandSum (sp.pr, sp.binHz, 0.0, 1.0e9));
            pad::Loop src;
            src.left = noiseL; src.right = noiseR; src.sampleRate = rate;
            const auto ss = spectra (src, 65536);
            const double srcShare = (bandSum (ss.pl, ss.binHz, 2000.0, 16000.0) + bandSum (ss.pr, ss.binHz, 2000.0, 16000.0))
                                  / (bandSum (ss.pl, ss.binHz, 0.0, 1.0e9) + bandSum (ss.pr, ss.binHz, 0.0, 1.0e9));
            const double diff = dB (loopShare / srcShare);
            std::printf ("      Anteil 2 bis 16 kHz: Schleife %.2f %%, Quelle %.2f %%, Unterschied %+.2f dB\n", 100.0 * loopShare, 100.0 * srcShare, diff);
            check (std::abs (diff) <= 3.0, "Anteil der Hoehen wie in der Quelle auf 3 dB");
        }
        else check (false, "Rauheit: Schleife entsteht");
    }

    // 12. Short and invalid sources
    std::printf ("12. Kurze und ungueltige Quellen\n");
    {
        const std::vector<float> shortL (noiseL.begin(), noiseL.begin() + (long) (0.3 * rate));
        const std::vector<float> shortR (noiseR.begin(), noiseR.begin() + (long) (0.3 * rate));
        auto loop = pad::render (shortL, shortR, rate, settingsWith (12.0, 0.7f, chordD));
        check (loop != nullptr, "Quelle von 0,3 s ergibt eine Schleife");
        if (loop)
        {
            const double level = 20.0 * std::log10 (rmsBoth (*loop));
            std::printf ("      Laenge %d, RMS %.4f dB\n", loop->length(), level);
            check (allFinite (*loop), "0,3 s: endlich");
            check (std::abs (loop->length() - (int) (12.0 * rate)) <= 16384 && loop->length() % 16384 == 0, "0,3 s: richtige Laenge");
            check (std::abs (level + 20.0) <= 0.1, "0,3 s: RMS -20 dB");
        }
        const std::vector<float> none, zeros ((size_t) rate, 0.0f);
        check (pad::render (none, none, rate, settingsWith (12.0, 0.7f, chordD)) == nullptr, "leere Quelle: nullptr");
        check (pad::render (zeros, zeros, rate, settingsWith (12.0, 0.7f, chordD)) == nullptr, "stille Quelle: nullptr");
        check (pad::render (noiseL, noiseR, rate, settingsWith (12.0, 0.7f, {})) == nullptr, "keine Toene bei tonal ueber 0: nullptr");
        auto s = settingsWith (12.0, 0.7f, chordD);
        s.sampleRate = 0.0;
        check (pad::render (noiseL, noiseR, rate, s) == nullptr, "Rate 0 der Schleife: nullptr");
        check (pad::render (noiseL, noiseR, 0.0, settingsWith (12.0, 0.7f, chordD)) == nullptr, "Rate 0 der Quelle: nullptr");
    }

    // 13. Cancel
    std::printf ("13. Abbruch\n");
    {
        const std::atomic<bool> cancel { true };
        const auto t0 = std::chrono::steady_clock::now();
        auto loop = pad::render (noiseL, noiseR, 44100.0, settingsWith (120.0, 0.7f, chordD), &cancel);
        const double t = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("      Abbruch nach %.4f s\n", t);
        check (loop == nullptr && t < 0.2, "Abbruch vorab: nullptr in weniger als 0,2 s");

        // the predicate: asked before each frame, true after the tenth question stops the render; always false
        // changes nothing (same samples as without)
        int asked = 0;
        const std::function<bool()> late = [&asked] { return ++asked > 10; };
        auto stopped = pad::render (noiseL, noiseR, rate, settingsWith (12.0, 0.7f, chordD), nullptr, &late);
        const std::function<bool()> never = [] { return false; };
        auto with = pad::render (noiseL, noiseR, rate, settingsWith (12.0, 0.7f, chordD), nullptr, &never);
        auto without = pad::render (noiseL, noiseR, rate, settingsWith (12.0, 0.7f, chordD));
        std::printf ("      Praedikat %d Mal gefragt\n", asked);
        check (stopped == nullptr && asked == 11, "Praedikat wird wahr: nullptr, nach der elften Frage");
        check (with != nullptr && without != nullptr && with->left == without->left && with->right == without->right,
               "Praedikat immer falsch: dieselbe Schleife wie ohne");
    }

    // 14. Rates
    std::printf ("14. Abtastraten\n");
    {
        const auto l = white ((size_t) (30.0 * 44100.0), 61), r = white ((size_t) (30.0 * 44100.0), 62);
        check (pitchCheck (l, r, 44100.0, 48000.0, "44,1 nach 48 kHz") <= 3.0, "44,1 kHz nach 48 kHz: Tonhoehe auf 3 Cent");
        check (pitchCheck (l, r, 44100.0, 96000.0, "44,1 nach 96 kHz") <= 3.0, "44,1 kHz nach 96 kHz: Tonhoehe auf 3 Cent");
    }

    // 15. Time
    std::printf ("15. Rechenzeit\n");
    {
        const auto l = white ((size_t) (60.0 * rate), 71), r = white ((size_t) (60.0 * rate), 72);
        double t = 0.0;
        auto loop = renderTimed (l, r, rate, settingsWith (40.0, 0.7f, chordD), &t);
        std::printf ("      40 s Schleife aus 60 s Quelle: %.3f s\n", t);
        check (loop != nullptr && t < 4.0, "40 s Schleife in weniger als 4 s");
    }

    loop1.reset();
    std::printf ("16. Speicher\n");
    std::printf ("      lebende Schleifen %d\n", pad::Loop::alive().load());
    check (pad::Loop::alive().load() == 0, "am Ende keine Schleife mehr im Speicher");

    std::printf ("%s: %d Fehler\n", fails == 0 ? "Alles bestanden" : "FEHLER", fails);
    return fails ? 1 : 0;
}
