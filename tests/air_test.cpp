#include <ctime>
// Test of the air layer: c++ -O2 -std=c++20 tests/air_test.cpp -o air_test && ./air_test Levels are measured at three
// sampling rates, position of the noise band, relationship of the channels, the high lines, the behavior at air 0,
// when changing the root note and when the drone is silenced.
#include "../Source/AirLayer.h"
#include <complex>
#include <cstdio>
#include <vector>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }
double dB (double v) { return 20.0 * std::log10 (v > 1.0e-12 ? v : 1.0e-12); }

void fft (std::vector<std::complex<double>>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -6.283185307179586 / (double) len;
        const std::complex<double> wl (std::cos (ang), std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl;
            }
        }
    }
}

/**
    Power per frequency line (Hann, averaged) scaled so that the sum of all lines is equal to the mean square.
*/
std::vector<double> spectrum (const std::vector<float>& x, size_t n = 65536)
{
    std::vector<double> power (n / 2, 0.0);
    int frames = 0;
    for (size_t start = 0; start + n <= x.size(); start += n / 2, ++frames)
    {
        std::vector<std::complex<double>> a (n);
        for (size_t i = 0; i < n; ++i)
            a[i] = (double) x[start + i] * (0.5 - 0.5 * std::cos (6.283185307179586 * (double) i / (double) n));
        fft (a);
        for (size_t k = 0; k < n / 2; ++k) power[k] += std::norm (a[k]);
    }
    const double scale = 2.0 / (0.375 * (double) n * (double) n * (double) (frames > 0 ? frames : 1));
    for (auto& p : power) p *= scale;
    return power;
}

struct Run { std::vector<float> l, r; bool touched = false; };

Run render (double fs, double seconds, AirParams p, const std::vector<float>* base = nullptr,
            double changeAt = -1.0, const AirParams* later = nullptr)
{
    AirLayer air; air.prepare (fs);
    Run out;
    std::vector<float> l (256), r (256);
    for (long pos = 0; pos < (long) (seconds * fs); pos += 256)
    {
        if (later != nullptr && pos >= (long) (changeAt * fs)) p = *later;
        for (int i = 0; i < 256; ++i) l[(size_t) i] = r[(size_t) i] = base != nullptr ? (*base)[(size_t) ((pos + i) % (long) base->size())] : 0.0f;
        out.touched = air.process (l.data(), r.data(), 256, p) || out.touched;
        out.l.insert (out.l.end(), l.begin(), l.end()); out.r.insert (out.r.end(), r.begin(), r.end());
    }
    return out;
}

double rms (const std::vector<float>& v, size_t from = 0)
{
    double s = 0; for (size_t i = from; i < v.size(); ++i) s += (double) v[i] * v[i];
    return std::sqrt (s / (double) (v.size() - from));
}
}

int main()
{
    // Air 0: the buffer remains unaffected
    {
        std::vector<float> base (1000);
        for (size_t i = 0; i < base.size(); ++i) base[i] = 0.3f * (float) std::sin (0.05 * (double) i);
        AirParams off; off.amount = 0.0f; off.drive = 0.2f; off.baseHz = 146.83;
        const auto a = render (48000.0, 2.0, off, &base);
        bool same = ! a.touched;
        for (size_t i = 0; i < a.l.size(); ++i) same = same && a.l[i] == base[i % base.size()] && a.r[i] == base[i % base.size()];
        check (same, "Luft 0: der Puffer bleibt bitgenau, wie er war");
        AirParams silent; silent.amount = 1.0f; silent.drive = 0.0f; silent.baseHz = 146.83;
        check (! render (48000.0, 2.0, silent, &base).touched, "Luft 100 % ohne Drone: nichts kommt dazu");
    }

    // Level of noise at three sampling rates (without lines): 26 dB under the drone
    {
        bool level = true;
        for (double fs : { 44100.0, 48000.0, 96000.0 })
        {
            AirParams p; p.amount = 1.0f; p.drive = 0.1f; p.baseHz = 0.0;
            const auto a = render (fs, 120.0, p);
            const double rel = dB (rms (a.l, (size_t) fs) / 0.1);
            std::printf ("%.1f kHz: Rauschen %.1f dB unter dem Drone\n", fs / 1000.0, -rel);
            if (std::fabs (rel + 26.0) > 0.5) level = false;
        }
        check (level, "Rauschen: bei Luft 100 % rund 26 dB unter dem Drone, unabhaengig von der Abtastrate");

        AirParams half; half.amount = 0.5f; half.drive = 0.1f;
        const double rel = dB (rms (render (48000.0, 120.0, half).l, 48000) / 0.1);
        std::printf ("Luft 50 %%: %.1f dB unter dem Drone\n", -rel);
        check (std::fabs (rel + 32.0) < 0.5, "Rauschen: halbe Luft ist 6 dB leiser");
    }

    // Location of the belt and relatedness of the channels
    {
        const double fs = 48000.0;
        AirParams p; p.amount = 1.0f; p.drive = 0.1f; p.baseHz = 0.0; p.width = 1.0f;
        const auto a = render (fs, 60.0, p);
        const auto s = spectrum (a.l);
        double all = 0, low = 0, band = 0, peakHz = 0, peak = 0;
        for (size_t k = 1; k < s.size(); ++k)
        {
            const double f = (double) k * fs / 65536.0;
            all += s[k];
            if (f < 2000.0) low += s[k];
            if (f >= 4000.0 && f <= 14000.0) band += s[k];
        }
        // Focus of the band sought in thirds width
        for (double f = 1000.0; f < 20000.0; f *= 1.06)
        {
            double e = 0;
            for (size_t k = (size_t) (f / 1.12 * 65536.0 / fs); k < (size_t) (f * 1.12 * 65536.0 / fs) && k < s.size(); ++k) e += s[k];
            if (e > peak) { peak = e; peakHz = f; }
        }
        std::printf ("Rauschband: %.1f %% der Energie zwischen 4 und 14 kHz, %.3f %% unter 2 kHz, am staerksten um %.1f kHz\n",
                     100.0 * band / all, 100.0 * low / all, peakHz / 1000.0);
        check (band / all > 0.85 && low / all < 0.01 && peakHz > 5000.0 && peakHz < 12000.0, "Rauschen: liegt zwischen 5 und 12 kHz, darunter fast nichts");

        auto corr = [] (const Run& x) {
            double ab = 0, aa = 0, bb = 0;
            for (size_t i = 48000; i < x.l.size(); ++i) { ab += (double) x.l[i] * x.r[i]; aa += (double) x.l[i] * x.l[i]; bb += (double) x.r[i] * x.r[i]; }
            return ab / std::sqrt (aa * bb);
        };
        AirParams narrow = p; narrow.width = 0.0f;
        const double wide = corr (a), mono = corr (render (fs, 30.0, narrow));
        std::printf ("Verwandtschaft links zu rechts: %.2f bei Breite 1, %.2f bei Breite 0\n", wide, mono);
        check (wide > 0.15 && wide < 0.45 && mono > 0.99, "Rauschen: breit, aber nicht voellig getrennt, bei Breite 0 mono");
    }

    // The High Lines: Octaves and Fifths of the Root Tone
    {
        const double fs = 48000.0, base = 146.83;
        AirParams p; p.amount = 1.0f; p.drive = 0.1f; p.baseHz = base;
        const auto a = render (fs, 240.0, p);
        std::vector<float> mid (a.l.size());
        for (size_t i = 0; i < mid.size(); ++i) mid[i] = 0.5f * (a.l[i] + a.r[i]);
        const auto s = spectrum (a.l), sr = spectrum (a.r);
        auto lineDb = [&] (double f) {
            double e = 0, around = 0;
            const size_t k = (size_t) std::lround (f * 65536.0 / fs);
            for (size_t j = k - 3; j <= k + 3; ++j) e += s[j] + sr[j];
            for (size_t j = k + 20; j <= k + 26; ++j) around += s[j] + sr[j];
            return std::pair<double, double> { 10.0 * std::log10 (0.5 * e / 0.01 + 1e-30), 10.0 * std::log10 (0.5 * around / 0.01 + 1e-30) };
        };
        bool present = true; double total = 0;
        for (int m : { 12, 16, 24, 32, 48 })
        {
            const auto v = lineDb (base * m);
            std::printf ("Linie bei %.0f Hz (das %d-fache): %.1f dB unter dem Drone, daneben %.1f dB\n", base * m, m, -v.first, -v.second);
            if (v.first < v.second + 10.0) present = false;
            total += std::pow (10.0, v.first / 10.0);
        }
        const auto none = lineDb (base * 10.0);
        std::printf ("zusammen %.1f dB unter dem Drone, bei %.0f Hz (kein Vielfaches aus der Liste) %.1f dB\n", -10.0 * std::log10 (total), base * 10.0, -none.first);
        check (present, "Linien: Oktaven und Quinten des Grundtons zwischen 1,7 und 7,2 kHz sind da");
        check (10.0 * std::log10 (total) < -27.0 && 10.0 * std::log10 (total) > -40.0, "Linien: zusammen 27 bis 40 dB unter dem Drone");
    }

    // Changing the root note and silencing the drone
    {
        const double fs = 48000.0;
        AirParams p; p.amount = 1.0f; p.drive = 0.1f; p.baseHz = 146.83;
        AirParams other = p; other.baseHz = 110.0;
        const auto a = render (fs, 40.0, p, nullptr, 20.0, &other);
        double before = 0, during = 0;
        for (size_t i = (size_t) (10 * fs); i < (size_t) (20 * fs); ++i) before = std::fmax (before, std::fabs ((double) a.l[i]));
        for (size_t i = (size_t) (20 * fs); i < (size_t) (21 * fs); ++i) during = std::fmax (during, std::fabs ((double) a.l[i]));
        std::printf ("Grundton wechselt: Spitze vorher %.4f, in der Sekunde danach %.4f\n", before, during);
        check (during < 1.3 * before, "Grundtonwechsel: keine Spitze beim Umschalten der Linien");

        AirParams gone = p; gone.drive = 0.0f;
        AirLayer air; air.prepare (fs);
        std::vector<float> l (256), r (256);
        bool touched = true; double rest = 1.0; long silentAt = -1;
        for (long pos = 0; pos < (long) (12.0 * fs); pos += 256)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            touched = air.process (l.data(), r.data(), 256, pos < (long) (5.0 * fs) ? p : gone);
            rest = 0; for (float v : l) rest = std::fmax (rest, std::fabs ((double) v));
            if (! touched && silentAt < 0) silentAt = pos;
        }
        std::printf ("Drone verstummt nach 5 s: die Luft ist %.2f s spaeter ganz aus\n", silentAt < 0 ? -1.0 : (double) silentAt / fs - 5.0);
        check (! touched && rest == 0.0 && silentAt > 0, "ohne Drone endet die Luft in exakter Stille und ruht dann");
    }

    // 6 Calculation time roughly
    {
        const double fs = 48000.0;
        AirParams p; p.amount = 1.0f; p.drive = 0.1f; p.baseHz = 146.83;
        const auto t0 = std::clock();
        const auto a = render (fs, 60.0, p);
        const double ns = 1.0e9 * (double) (std::clock() - t0) / CLOCKS_PER_SEC / (60.0 * fs);
        std::printf ("Rechenzeit: %.0f ns je Sample bei 48 kHz (RMS %.4f)\n", ns, rms (a.l));
        check (ns < 400.0, "Rechenzeit unter 400 ns je Sample");
    }

    // Review of 14.12.2026: same instance delivers the same after the same preparation (the phases of the lines start
    // again)
    {
        AirLayer air;
        AirParams p; p.amount = 1.0f; p.drive = 0.1f; p.baseHz = 110.0; p.width = 0.7f;
        std::vector<float> first, second, l (256), r (256);
        for (int round = 0; round < 2; ++round)
        {
            air.prepare (48000.0);
            auto& out = round == 0 ? first : second;
            for (long pos = 0; pos < 7 * 48000; pos += 256)
            {
                std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                air.process (l.data(), r.data(), 256, p);
                out.insert (out.end(), l.begin(), l.end());
            }
        }
        double diff = 0.0;
        for (size_t i = 0; i < first.size(); ++i) diff = std::fmax (diff, std::fabs ((double) first[i] - (double) second[i]));
        std::printf ("zwei Durchlaeufe von 7 s auf derselben Instanz nach gleichem prepare: groesste Abweichung %.2e (Pegel %.5f)\n", diff, rms (first, 48000));
        check (diff == 0.0 && rms (first, 48000) > 1.0e-4, "gleiche Vorbereitung, gleiches Ergebnis");
    }

    // Sparkle (14.12.2026): own level of the lines. "follows" is as before, Sparkle equals air gives the same thing,
    // Air 0 with Sparkle brings only lines, Air with Sparkle 0 only the noise band.
    {
        const double fs = 48000.0;
        AirParams follow; follow.amount = 0.6f; follow.drive = 0.1f; follow.baseHz = 110.0; follow.width = 0.7f;
        AirParams same = follow; same.lines = 0.6f;
        const auto a = render (fs, 20.0, follow), b = render (fs, 20.0, same);
        bool equal = a.l.size() == b.l.size();
        for (size_t i = 0; i < a.l.size() && equal; ++i) equal = a.l[i] == b.l[i] && a.r[i] == b.r[i];
        check (equal, "Glanz gleich Luft: bitgenau dasselbe wie \"folgt\"");

        // Energy in narrow windows around the three lowest lines (1760, 2640, 3520 Hz at root 110 Hz) and in the
        // noise band between 8 and 11 kHz where no line lies
        auto shares = [fs] (const std::vector<float>& x, double& atLines, double& inBand) {
            const auto p = spectrum (std::vector<float> (x.begin() + (long) (4 * fs), x.end()));
            atLines = inBand = 0.0;
            for (size_t k = 1; k < p.size(); ++k)
            {
                const double hz = (double) k * fs / (2.0 * (double) p.size());
                if (std::fabs (hz - 1760.0) < 20.0 || std::fabs (hz - 2640.0) < 20.0 || std::fabs (hz - 3520.0) < 20.0) atLines += p[k];
                if (hz > 8000.0 && hz < 11000.0) inBand += p[k];
            }
        };
        AirParams onlyLines = follow; onlyLines.amount = 0.0f; onlyLines.lines = 1.0f;
        AirParams onlyNoise = follow; onlyNoise.amount = 1.0f; onlyNoise.lines = 0.0f;
        AirParams both = follow; both.amount = 1.0f; both.lines = 1.0f;
        const auto lines = render (fs, 60.0, onlyLines), noise = render (fs, 60.0, onlyNoise), full = render (fs, 60.0, both);
        double lineAt, lineBand, noiseAt, noiseBand, fullAt, fullBand;
        shares (lines.l, lineAt, lineBand); shares (noise.l, noiseAt, noiseBand); shares (full.l, fullAt, fullBand);
        std::printf ("Glanz: nur Linien %.1f dB an den Linien und %.1f dB im Rauschband, nur Rauschen %.1f und %.1f dB, beides %.1f und %.1f dB\n",
                     0.5 * dB (lineAt), 0.5 * dB (lineBand), 0.5 * dB (noiseAt), 0.5 * dB (noiseBand), 0.5 * dB (fullAt), 0.5 * dB (fullBand));
        check (lines.touched && lineBand < 1.0e-4 * noiseBand && lineAt > 1.0e-8, "Luft 0 mit Glanz 100 %: nur die Linien, kein Rauschband");
        check (noiseAt < 0.01 * lineAt, "Luft 100 % mit Glanz 0: nur das Rauschband, keine Linien");
        check (std::fabs (0.5 * dB (fullAt / lineAt)) < 0.5 && std::fabs (0.5 * dB (fullBand / noiseBand)) < 0.5,
               "beide zusammen: Linien und Rauschen so laut wie einzeln");

        // both to 0: fades out and then rests (the buffer remains unaffected again)
        AirLayer air; air.prepare (fs);
        std::vector<float> l (256), r (256);
        bool touchedLate = false;
        for (long pos = 0; pos < (long) (12 * fs); pos += 256)
        {
            AirParams p = pos < (long) (4 * fs) ? onlyLines : follow;
            if (pos >= (long) (4 * fs)) { p.amount = 0.0f; p.lines = 0.0f; }
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            const bool touched = air.process (l.data(), r.data(), 256, p);
            if (pos > (long) (10 * fs)) touchedLate = touchedLate || touched;
        }
        check (! touchedLate, "Luft 0 und Glanz 0: nach dem Ausklingen ruht die Schicht");
    }

    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
