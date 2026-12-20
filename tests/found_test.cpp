// Test of the mixer for found sounds, without JUCE and without files: a loader in the test discards artificial
// sounds.
//   cmake --build build --target found_test && ./build/found_test
#include "../Source/FoundSounds.h"
#include "../Source/FoundFollower.h"
#include "../Source/Fft.h"
#include <complex>
#include <limits>
#include <memory>
#include <thread>
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>

namespace
{
int failures = 0;
const double pi = 3.14159265358979323846;

void check (bool ok, const std::string& text)
{
    std::printf ("%s  %s\n", ok ? "OK    " : "FEHLER", text.c_str());
    if (! ok)
        ++failures;
}

std::string num (double v, int digits = 2)
{
    char text[64];
    std::snprintf (text, sizeof (text), "%.*f", digits, v);
    return text;
}

double db (double gain)    { return 20.0 * std::log10 (std::max (gain, 1.0e-10)); }

/** A sine as a source sound: length in seconds, frequency, sampling rate, category. */
found::Sample* makeTone (double seconds, double hz, double rate, int category, bool stereo, int token)
{
    auto* s = new found::Sample();
    s->sampleRate = rate;
    s->category = category;
    s->token = token;
    s->gain = 1.0f;
    s->left.resize ((size_t) (seconds * rate));
    for (size_t i = 0; i < s->left.size(); ++i)
        s->left[i] = 0.5f * (float) std::sin (2.0 * pi * hz * (double) i / rate);
    if (stereo)
        s->right = s->left;
    return s;
}

struct Rig
{
    explicit Rig (double rate = 48000.0) : sampleRate (rate)    { mixer.prepare (rate); }

    ~Rig()
    {
        for (int i = 0; i < found::Mixer::numSlots; ++i)
            delete mixer.collect (i);
    }

    /** What the loader does: Fuel out played extinguished, free places. */
    void serve()
    {
        for (int i = 0; i < found::Mixer::numSlots; ++i)
        {
            delete mixer.collect (i);
            if (make && mixer.active() && mixer.wants (i))
            {
                auto* s = make (++made);
                if (! mixer.offer (i, s))
                    delete s;
            }
        }
    }

    /** Renders and calls fn (left, right, time in samples) per sample. */
    void render (double seconds, const std::function<void (float, float, long)>& fn = {})
    {
        const int block = 256;
        std::array<float, 256> l, r;
        const long total = (long) (seconds * sampleRate);
        for (long done = 0; done < total; done += block)
        {
            serve();
            l.fill (0.0f);
            r.fill (0.0f);
            mixer.process (l.data(), r.data(), block, params);
            for (int i = 0; i < block; ++i)
            {
                const float a = l[(size_t) i], b = r[(size_t) i];
                if (! std::isfinite (a) || ! std::isfinite (b))
                    finite = false;
                peak = std::max (peak, std::max (std::abs (a), std::abs (b)));
                jump = std::max (jump, std::abs (a - lastL));
                lastL = a;
                if (fn)
                    fn (a, b, clock);
                ++clock;
            }
        }
    }

    found::Mixer mixer;
    found::MixParams params;
    std::function<found::Sample* (int)> make;
    double sampleRate;
    int made = 0;
    long clock = 0;
    float peak = 0.0f, jump = 0.0f, lastL = 0.0f;
    bool finite = true;
};

/** Averaged power spectrum (Kaiser window with beta 16, side lobes far below -120 dB, half overlap), bins 0 to
    N / 2, each bin scaled so that the bins of white noise with variance v sum to v. */
std::vector<double> powerSpectrum (const std::vector<float>& x, int order)
{
    const spectral::Fft fft (order);
    const size_t n = (size_t) fft.size();
    std::vector<double> window (n), sum (n / 2 + 1, 0.0);
    const double beta = 16.0, norm = 1.0 / spectral::sinc_detail::besselI0 (beta);
    double energy = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double r = 2.0 * (double) i / (double) (n - 1) - 1.0;
        window[i] = spectral::sinc_detail::besselI0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) * norm;
        energy += window[i] * window[i];
    }
    std::vector<std::complex<double>> data (n);
    int frames = 0;
    for (size_t start = 0; start + n <= x.size(); start += n / 2, ++frames)
    {
        for (size_t i = 0; i < n; ++i)
            data[i] = { window[i] * (double) x[start + i], 0.0 };
        fft.forward (data.data());
        for (size_t k = 0; k <= n / 2; ++k)
            sum[k] += std::norm (data[k]);
    }
    for (auto& v : sum)
        v *= 2.0 / ((double) n * energy * (double) std::max (1, frames));
    return sum;
}

struct Line { double spurDb = 0.0, hz = 0.0; };

/** Strongest bin that is not the line (above 100 Hz, more than 30 Hz away from it) relative to the line peak,
    and the line frequency from a parabola through the log power of the three top bins. */
Line measureLine (const std::vector<double>& p, double rate, double lineHz)
{
    const double binHz = rate / (double) (2 * (p.size() - 1));
    size_t top = (size_t) ((lineHz - 50.0) / binHz);
    for (size_t k = top; k < (size_t) ((lineHz + 50.0) / binHz); ++k)
        if (p[k] > p[top]) top = k;
    const double a = std::log (p[top - 1]), b = std::log (p[top]), c = std::log (p[top + 1]);
    Line line;
    line.hz = ((double) top + 0.5 * (a - c) / (a - 2.0 * b + c)) * binHz;
    double spur = 0.0;
    for (size_t k = 0; k < p.size(); ++k)
    {
        const double f = (double) k * binHz;
        if (f >= 100.0 && std::abs (f - lineHz) > 30.0)
            spur = std::max (spur, p[k]);
    }
    line.spurDb = 10.0 * std::log10 (std::max (spur, 1.0e-30) / p[top]);
    return line;
}

/** Power between lo and hi in dB from a spectrum of powerSpectrum. */
double bandDb (const std::vector<double>& p, double rate, double lo, double hi)
{
    const double binHz = rate / (double) (2 * (p.size() - 1));
    double sum = 0.0;
    for (size_t k = 0; k < p.size(); ++k)
        if ((double) k * binHz >= lo && (double) k * binHz < hi)
            sum += p[k];
    return 10.0 * std::log10 (sum);
}

/** White noise from a fixed seed (uniform, amplitude a). */
std::vector<float> noise (size_t length, float a, uint32_t seed)
{
    std::vector<float> v (length);
    for (auto& x : v)
    {
        seed = seed * 1664525u + 1013904223u;
        x = a * ((float) (seed >> 8) * (2.0f / 16777216.0f) - 1.0f);
    }
    return v;
}

/** Renders the left output of a mixer at rate that plays only the clip made first, from second from to to. */
std::vector<float> playLeft (double rate, const std::function<found::Sample* (int)>& make, double from, double to)
{
    Rig rig (rate);
    rig.make = make;
    rig.params.on = true;
    rig.params.level = 1.0f;
    rig.params.density = 1.0f;
    rig.params.toneHz = 20000.0f;
    std::vector<float> out;
    rig.render (to, [&] (float l, float, long t) { if (t >= (long) (from * rate)) out.push_back (l); });
    return out;
}
}

int main()
{
    // Individually supplied channel. The other two controls must not change it.
    {
        const auto mask = found::sources (found::hydrophone, found::ice, found::thunder);
        auto measure = [mask] (found::Strip strip, bool curated = true, int category = found::ice)
        {
            found::Mixer m;
            m.prepare (16000);
            found::MixParams p;
            p.on = p.linked = true;
            p.allowed = mask;
            p.strip[0].gain = p.strip[2].gain = 0;
            p.strip[1] = strip;
            auto* s = makeTone (20, 440, 16000, category, true, 1);
            s->curated = curated;
            if (! m.offer (1, s)) { delete s; ++failures; }
            std::array<double, 2> energy {};
            for (int i = 0; i < 800; ++i)
            {
                float l[256] {}, r[256] {}, wetL[256] {}, wetR[256] {};
                m.process (l, r, 256, p, wetL, wetR);
                if (i > 700)
                    for (int n = 0; n < 256; ++n)
                    {
                        energy[0] += l[n] * l[n] + r[n] * r[n];
                        energy[1] += wetL[n] * wetL[n] + wetR[n] * wetR[n];
                    }
            }
            return energy;
        };
        const auto full = measure ({});
        const auto dry = measure ({ 1, 0, 20000, 0 });
        const auto half = measure ({ 0.5f, 0, 20000, 0.5f });
        check (full[0] > 0 && full[0] == full[1] && dry[0] == full[0] && dry[1] == 0,
               "Hallanteil je Kanal von ganz trocken bis voller Send");
        check (std::abs (half[0] / full[0] - 0.25) < 0.001 && std::abs (half[1] / full[1] - 0.0625) < 0.001,
               "Pegel und Send wirken unabhängig auf die mittlere Spur");
        check (measure ({ 1, 3000, 20000 })[0] < full[0] * 0.1 && measure ({ 1, 0, 100 })[0] < full[0] * 0.1,
               "Hoch- und Tiefpass dämpfen den Testton separat");
        check (measure ({ 0 })[0] == 0 && measure ({}, false)[0] == 0 && measure ({}, true, found::thunder)[0] == 0,
               "Stumm, unkuratierte und vertauschte Quellen bleiben stumm");
    }

    // --- 1. Off: nothing is touched, nothing is loaded ---
    {
        Rig rig;
        rig.make = [] (int token) { return makeTone (30.0, 440.0, 48000.0, 0, false, token); };
        rig.params.on = false;
        bool touched = false;
        rig.render (5.0, [&] (float l, float r, long) { if (l != 0.0f || r != 0.0f) touched = true; });
        check (! touched && rig.made == 0, "aus: der Ausgang bleibt unberuehrt, kein Klang wird vorbereitet");
    }

    // --- 2nd An: Sounds blend softly, no jump, everything finally, everything is deleted again ---
    {
        const int before = found::Sample::alive.load();
        {
            Rig rig;
            rig.make = [] (int token) { return makeTone (24.0, 200.0 + 50.0 * (token % 5), 48000.0, token % 12, token % 2 == 0, token); };
            rig.params.on = true;
            rig.params.level = 1.0f;
            rig.params.density = 1.0f;
            rig.params.toneHz = 20000.0f;

            double early = 0.0, later = 0.0;
            long nEarly = 0, nLater = 0;
            rig.render (120.0, [&] (float l, float, long t)
            {
                if (t < 24000)                  { early += (double) l * l; ++nEarly; }      // First half a second
                else if (t > 480000)            { later += (double) l * l; ++nLater; }      // from 10 s
            });
            early = std::sqrt (early / (double) nEarly);
            later = std::sqrt (later / (double) nLater);
            // Maximum jump of a sine of 400 Hz with amplitude 0.5 per sample: 0.026.
            check (rig.finite && rig.jump < 0.1f && rig.peak < 1.6f,
                   "an, Dichte 1: endlich, groesster Sprung von Sample zu Sample " + num (rig.jump, 4) + ", Spitze " + num (rig.peak));
            check (early < 0.02 && later > 0.1, "weiches Einsetzen: erste halbe Sekunde " + num (db (early), 1) + " dB, spaeter " + num (db (later), 1) + " dB");
            check (rig.made >= 6, std::to_string (rig.made) + " Klaenge in 2 Minuten angefordert (jeder 24 s lang, drei Plaetze)");
        }
        check (found::Sample::alive.load() == before, "alle Klaenge wieder geloescht (" + std::to_string (found::Sample::alive.load() - before) + " uebrig)");
    }

    // --- 3. Turn off fades, then exactly silent.
    {
        Rig rig;
        rig.make = [] (int token) { return makeTone (60.0, 300.0, 48000.0, 1, false, token); };
        rig.params.on = true;
        rig.params.density = 1.0f;
        rig.render (20.0);
        rig.params.on = false;
        rig.jump = 0.0f;
        rig.render (3.5);
        const float fadeJump = rig.jump;
        float after = 0.0f;
        rig.render (2.0, [&] (float l, float r, long) { after = std::max (after, std::max (std::abs (l), std::abs (r))); });
        rig.params.on = true;
        float again = 0.0f;
        rig.render (8.0, [&] (float l, float, long) { again = std::max (again, std::abs (l)); });
        check (after == 0.0f && fadeJump < 0.05f && again > 0.05f,
               "ausschalten: Sprung beim Ausblenden " + num (fadeJump, 4) + ", danach Spitze " + num (after, 6) + ", nach dem Einschalten wieder " + num (again));
    }

    // --- 4 - De-select category: current sounds from the category fade out, new ones from the category do not come
    // ---
    {
        Rig rig;
        rig.make = [] (int token) { return makeTone (60.0, 300.0, 48000.0, 3, false, token); };
        rig.params.on = true;
        rig.params.density = 1.0f;
        rig.render (20.0);
        const int tokenBefore = rig.mixer.tokenNow[0].load() + rig.mixer.tokenNow[1].load() + rig.mixer.tokenNow[2].load();
        rig.params.allowed = 0xfffu & ~(1u << 3);
        rig.jump = 0.0f;
        rig.render (13.0);                              // longest diaphragm 12 s
        float after = 0.0f;
        rig.render (5.0, [&] (float l, float r, long) { after = std::max (after, std::max (std::abs (l), std::abs (r))); });
        check (tokenBefore > 0 && after < 1.0e-4f && rig.jump < 0.05f,
               "Topf abgewaehlt: nach hoechstens 13 s still (Spitze " + num (after, 6) + "), ohne Sprung (" + num (rig.jump, 4) + ")");
    }

    // --- 5th density: at 1 almost always sounds something, at 0 there are long pauses ---
    {
        auto sounding = [] (float density)
        {
            Rig rig;
            rig.make = [] (int token) { return makeTone (20.0, 300.0, 48000.0, 0, false, token); };
            rig.params.on = true;
            rig.params.density = density;
            long active = 0, total = 0;
            float window = 0.0f;
            rig.render (600.0, [&] (float l, float, long t)
            {
                window = std::max (window, std::abs (l));
                if (t % 4800 == 4799)
                {
                    if (window > 0.01f) ++active;
                    ++total;
                    window = 0.0f;
                }
            });
            return (double) active / (double) total;
        };
        const double dense = sounding (1.0f), sparse = sounding (0.0f);
        check (dense > 0.9 && sparse < 0.75 && sparse > 0.1,
               "Dichte: bei 1 klingt in " + num (100.0 * dense, 0) + " % der Zeit etwas, bei 0 in " + num (100.0 * sparse, 0) + " %");
    }

    // --- 6.Tone level is maintained at a different sampling rate, level follows the control ---
    {
        auto measure = [] (double sourceRate, double engineRate, float level, double& hz)
        {
            Rig rig (engineRate);
            // only the first sound toent, all others are empty and skipped: so nothing superimposes
            rig.make = [sourceRate] (int token) { return makeTone (token == 1 ? 40.0 : 0.0, 1000.0, sourceRate, 0, true, token); };
            rig.params.on = true;
            rig.params.level = level;
            rig.params.density = 1.0f;
            rig.params.toneHz = 20000.0f;
            rig.render (14.0);                          // One sound is fully blended in, the second one only sets in later
            double sum = 0.0;
            long crossings = 0, n = 0;
            float last = 0.0f;
            rig.render (2.0, [&] (float l, float, long)
            {
                if (last <= 0.0f && l > 0.0f) ++crossings;
                last = l;
                sum += (double) l * l;
                ++n;
            });
            hz = (double) crossings * engineRate / (double) n;
            return std::sqrt (sum / (double) n);
        };
        double hzA = 0.0, hzB = 0.0, hzC = 0.0;
        const double full = measure (44100.0, 48000.0, 1.0f, hzA);
        const double half = measure (44100.0, 48000.0, 0.5f, hzB);
        measure (48000.0, 96000.0, 1.0f, hzC);
        check (std::abs (hzA - 1000.0) < 1.0 && std::abs (hzC - 1000.0) < 1.0,
               "Tonhoehe: 1000 Hz aus 44,1 kHz bei 48 kHz ergibt " + num (hzA, 1) + " Hz, aus 48 kHz bei 96 kHz " + num (hzC, 1) + " Hz");
        check (std::abs (db (half / full) + 6.02) < 0.1 && std::abs (hzB - hzA) < 1.0, "Pegel halbiert: " + num (db (half / full)) + " dB");
    }

    // --- 7th color: the low pass dampens high tones, low tones below 60 Hz takes away the high pass --
    {
        auto level = [] (double hz, float tone)
        {
            Rig rig;
            rig.make = [hz] (int token) { return makeTone (token == 1 ? 60.0 : 0.0, hz, 48000.0, 0, false, token); };
            rig.params.on = true;
            rig.params.density = 1.0f;
            rig.params.toneHz = tone;
            rig.render (14.0);
            double sum = 0.0;
            long n = 0;
            rig.render (2.0, [&] (float l, float r, long) { sum += (double) l * l + (double) r * r; ++n; });
            return std::sqrt (sum / (double) n);
        };
        const double open = level (4000.0, 20000.0f), dark = level (4000.0, 500.0f);
        const double mid = level (600.0, 20000.0f), low = level (15.0, 20000.0f);
        // expected from the first-order filters: 4 kHz at cut-off frequency 500 Hz around -18 dB, 15 Hz on the high
        // pass at 60 Hz -12.3 dB
        check (std::abs (db (dark / open) + 18.0) < 1.5 && std::abs (db (low / mid) + 12.3) < 1.0,
               "Farbe 500 Hz daempft 4 kHz um " + num (-db (dark / open), 1) + " dB, der Hochpass daempft 15 Hz um " + num (-db (low / mid), 1) + " dB");
    }

    // --- 8. emptiness and very short sounds do not harm ---
    {
        const int before = found::Sample::alive.load();
        {
            Rig rig;
            rig.make = [] (int token) { return makeTone (token % 2 == 0 ? 0.0 : 0.0005, 300.0, 48000.0, 0, false, token); };
            rig.params.on = true;
            rig.params.density = 1.0f;
            rig.render (5.0);
            check (rig.finite && rig.peak == 0.0f && rig.made > 3, "leere und winzige Klaenge: uebersprungen, Ausgang still (" + std::to_string (rig.made) + " angeboten)");
        }
        check (found::Sample::alive.load() == before, "auch davon ist nichts uebrig");
    }

    // --- Review of 14.12.2026: a running sound retains its pitch when the sampling rate changes ---
    {
        Rig rig (48000.0);
        rig.make = [] (int token) { return makeTone (110.0, 440.0, 48000.0, 0, false, token); };
        rig.params.on = true;
        rig.params.level = 1.0f;
        rig.params.density = 1.0f;
        rig.params.toneHz = 20000.0f;
        auto pitch = [&] (double seconds)
        {
            long crossings = 0, n = 0;
            float last = 0.0f;
            rig.render (seconds, [&] (float l, float, long) { if (last <= 0.0f && l > 0.0f) ++crossings; last = l; ++n; });
            return (double) crossings * rig.sampleRate / (double) n;
        };
        rig.render (14.0);                      // All the places are displayed.
        const double before = pitch (2.0);
        rig.mixer.prepare (96000.0);            // The host changes the sampling rate
        rig.sampleRate = 96000.0;
        const double after = pitch (2.0);
        check (std::abs (before - 440.0) < 1.0 && std::abs (after - 440.0) < 1.0,
               "Wechsel von 48 auf 96 kHz im laufenden Klang: " + num (before, 1) + " Hz davor, " + num (after, 1) + " Hz danach (vorher 880 Hz)");
    }

    // Clips are converted to the host rate with the band limited resampler (found::toRate)
    std::printf ("\nAbtastrate\n");
    {
        const int aliveBefore = found::Sample::alive.load();
        const double source = 44100.0, host = 48000.0;
        auto sine = [] (double seconds, double hz, double rate, float amplitude, int token)
        {
            auto* s = new found::Sample();
            s->sampleRate = rate;
            s->token = token;
            s->left.resize ((size_t) (seconds * rate));
            for (size_t i = 0; i < s->left.size(); ++i)
                s->left[i] = amplitude * (float) std::sin (2.0 * pi * hz * (double) i / rate);
            s->right = s->left;
            return s;
        };
        // only the first clip sounds, the others are empty and skipped
        auto clip = [&] (bool convert, const std::function<found::Sample* (int)>& first)
        {
            return [=] (int token) {
                auto* s = token == 1 ? first (token) : makeTone (0.0, 1000.0, source, 0, false, token);
                if (convert) found::toRate (*s, host);
                return s;
            };
        };

        // 1. and 2. a 15 kHz line at 44.1 kHz, played at 48 kHz, steady part from 13.7 to 17.7 s (fades end by 12.2 s)
        {
            auto first = [&] (int token) { return sine (30.0, 15000.0, source, 0.25f, token); };
            const auto converted = measureLine (powerSpectrum (playLeft (host, clip (true, first), 13.7, 17.7), 16), host, 15000.0);
            const auto hermite = measureLine (powerSpectrum (playLeft (host, clip (false, first), 13.7, 17.7), 16), host, 15000.0);
            check (converted.spurDb <= -90.0 && std::abs (converted.hz - 15000.0) < 0.5,
                   "15 kHz aus 44,1 kHz, umgerechnet: alles andere " + num (-converted.spurDb, 1) + " dB unter der Linie, Linie bei " + num (converted.hz, 3) + " Hz");
            check (std::isfinite (hermite.spurDb), "dasselbe ueber die Hermite-Interpolation: " + num (-hermite.spurDb, 1) + " dB unter der Linie, Linie bei " + num (hermite.hz, 3) + " Hz");
            check (converted.spurDb <= hermite.spurDb - 30.0, "umgerechnet " + num (hermite.spurDb - converted.spurDb, 1) + " dB besser als Hermite (verlangt 30 dB)");
        }

        // 3. the highs of white noise: 16 to 20 kHz after toRate against the source, and the loss through Hermite
        {
            const auto source30 = noise ((size_t) (30.0 * source), 0.25f, 4711u);
            auto first = [&] (int token) {
                auto* s = new found::Sample();
                s->sampleRate = source;
                s->token = token;
                s->left = source30;
                return s;
            };
            std::unique_ptr<found::Sample> converted (first (1));
            found::toRate (*converted, host);
            const double before = bandDb (powerSpectrum (source30, 16), source, 16000.0, 20000.0);
            const double after = bandDb (powerSpectrum (converted->left, 16), host, 16000.0, 20000.0);
            // Through the mixer both paths share the same filters and gains, so their difference is the reading alone.
            const double mixConverted = bandDb (powerSpectrum (playLeft (host, clip (true, first), 13.7, 17.7), 16), host, 16000.0, 20000.0);
            const double mixHermite = bandDb (powerSpectrum (playLeft (host, clip (false, first), 13.7, 17.7), 16), host, 16000.0, 20000.0);
            check (std::abs (after - before) < 0.2, "Rauschen 16 bis 20 kHz nach toRate " + num (after - before, 3) + " dB gegen die Quelle");
            check (std::isfinite (mixHermite), "ueber die Hermite-Interpolation " + num (mixHermite - mixConverted + after - before, 2) + " dB gegen die Quelle (im Mischer gemessen)");
        }

        // 4. equal rates: nothing changes, the mixer plays bit-exact as before
        {
            std::unique_ptr<found::Sample> a (sine (20.0, 997.0, host, 0.25f, 1));
            const auto left = a->left;
            found::toRate (*a, host);
            found::toRate (*a, host + 0.005);
            found::toRate (*a, 0.0);
            check (a->left == left && a->right == left && a->sampleRate == host, "gleiche Rate (auch 0,005 Hz daneben) und unbekannte Rate: der Klang bleibt bitgleich");

            auto make = [&] (bool convert) {
                return [&, convert] (int token) {
                    auto* s = makeTone (token % 3 == 1 ? 20.0 : 0.0, 300.0 + 10.0 * token, host, 0, token % 2 == 0, token);
                    if (convert) found::toRate (*s, host);
                    return s;
                };
            };
            const auto plain = playLeft (host, make (false), 0.0, 40.0), through = playLeft (host, make (true), 0.0, 40.0);
            double energy = 0.0;
            for (float v : plain) energy += (double) v * v;
            check (plain == through && energy > 0.0, "gleiche Rate: der Mischer gibt mit und ohne toRate dieselben Samples aus (40 s)");
        }

        // 5. a step of exactly 1 reads the clip exactly. In front of the filters: the reader at whole positions.
        //    In the mixer the filters, the envelope and the random gain make a direct compare with the clip
        //    impossible, so the check is when a change of a single sample of the clip reaches the output.
        {
            std::vector<float> ramp ((size_t) (20.0 * host));
            for (size_t i = 0; i < ramp.size(); ++i)
                ramp[i] = -0.25f + 0.5f * (float) (i % 4801) / 4800.0f;
            bool exact = true;
            for (long i = 0; i < (long) ramp.size(); ++i)
                exact = exact && found::Mixer::hermite (ramp, i, 0.0f) == ramp[(size_t) i];
            check (exact, "Hermite an ganzen Stellen liefert genau das Sample (Rampe, " + std::to_string (ramp.size()) + " Stellen)");

            auto firstChange = [&] (double rate, long changed)
            {
                std::vector<float> data ((size_t) (20.0 * rate));
                for (size_t i = 0; i < data.size(); ++i)
                    data[i] = -0.25f + 0.5f * (float) (i % 4801) / 4800.0f;
                auto make = [&] (long at) {
                    return [&, at, rate] (int token) {
                        auto* s = new found::Sample();
                        s->sampleRate = rate;
                        s->token = token;
                        if (token == 1) { s->left = data; if (at >= 0) s->left[(size_t) at] += 0.125f; }
                        return s;
                    };
                };
                const auto a = playLeft (host, make (-1), 0.0, 4.0), b = playLeft (host, make (changed), 0.0, 4.0);
                long first = -1, sounding = -1;
                for (size_t i = 0; i < a.size(); ++i)
                {
                    if (first < 0 && a[i] != b[i]) first = (long) i;
                    if (sounding < 0 && a[i] != 0.0f) sounding = (long) i;
                }
                return std::pair<long, long> { first, sounding };
            };
            const auto [one, start] = firstChange (host, 12345);
            const auto [two, start2] = firstChange (host, 54321);
            // the clip starts at sample start - 1: its first read has envelope 0
            check (one - 12345 == start - 1 && two - 54321 == start - 1 && start2 == start && start > 0,
                   "Schritt 1: eine Aenderung an Sample 12345 und 54321 kommt genau " + std::to_string (one - 12345) + " Samples nach ihrem Platz im Klang an, der Klang beginnt bei Sample " + std::to_string (start - 1));
            const auto [hOne, hStart] = firstChange (source, 12345);
            std::printf ("        zum Vergleich Hermite (44,1 kHz): die Aenderung an Sample 12345 kommt bei Ausgang %ld an, genau gelesen waere %.1f\n",
                         hOne, (double) (hStart - 1) + 12345.0 * host / source);
        }

        // 6. lengths
        {
            std::unique_ptr<found::Sample> a (sine (1.0, 440.0, source, 0.25f, 1)), b (sine (1.0, 440.0, source, 0.25f, 1));
            const size_t original = a->left.size();
            found::toRate (*a, 48000.0);
            found::toRate (*b, 96000.0);
            check (original == 44100 && a->left.size() == 48000 && a->right.size() == 48000 && b->left.size() == 96000 && b->sampleRate == 96000.0,
                   "Laenge: 44100 Samples bei 44,1 kHz ergeben " + std::to_string (a->left.size()) + " bei 48 kHz und " + std::to_string (b->left.size()) + " bei 96 kHz");
        }

        // 7. time for a 45 s stereo excerpt
        {
            std::unique_ptr<found::Sample> a (new found::Sample());
            a->sampleRate = source;
            a->left = noise ((size_t) (45.0 * source), 0.25f, 99u);
            a->right = noise ((size_t) (45.0 * source), 0.25f, 101u);
            const auto t0 = std::chrono::steady_clock::now();
            found::toRate (*a, host);
            const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            check (seconds < 1.5 && a->left.size() == (size_t) (45.0 * host), "45 s Stereo von 44,1 auf 48 kHz in " + num (seconds, 3) + " s (verlangt unter 1,5 s)");
        }

        // 9. cancel: a set flag leaves the clip untouched, the worst case is timed, a flag set meanwhile stops it soon
        {
            std::unique_ptr<found::Sample> a (sine (30.0, 440.0, source, 0.25f, 1));
            const auto left = a->left, right = a->right;
            const std::atomic<bool> stop { true };
            const auto t0 = std::chrono::steady_clock::now();
            const bool done = found::toRate (*a, host, &stop);
            const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            check (! done && a->left == left && a->right == right && a->sampleRate == source && seconds < 0.05,
                   "Abbruch schon gesetzt: toRate meldet false nach " + num (seconds * 1000.0, 2) + " ms, Laenge, Rate und Daten unveraendert");

            auto worst = [&] {
                auto* s = new found::Sample();
                s->sampleRate = source;
                s->left = noise ((size_t) (120.0 * source), 0.25f, 7u);
                s->right = noise ((size_t) (120.0 * source), 0.25f, 8u);
                return std::unique_ptr<found::Sample> (s);
            };
            {
                auto w = worst();
                const auto t1 = std::chrono::steady_clock::now();
                found::toRate (*w, 192000.0);
                const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t1).count();
                const double mb = (double) (w->left.size() + w->right.size()) * sizeof (float) / (1024.0 * 1024.0);
                std::printf ("        schlimmster Fall, 120 s Stereo von 44,1 auf 192 kHz: %.3f s, umgerechneter Klang %.1f MB\n", s, mb);
            }
            {
                auto w = worst();
                const auto copy = w->left;
                std::atomic<bool> flag { false };
                std::chrono::steady_clock::time_point setAt;
                std::thread canceller ([&] {
                    std::this_thread::sleep_for (std::chrono::milliseconds (100));
                    setAt = std::chrono::steady_clock::now();
                    flag.store (true);
                });
                const bool finished = found::toRate (*w, 192000.0, &flag);
                const auto returned = std::chrono::steady_clock::now();
                canceller.join();
                const double late = std::chrono::duration<double> (returned - setAt).count();
                check (! finished && w->left == copy && w->sampleRate == source && late < 0.3,
                       "Abbruch 100 ms nach Beginn des schlimmsten Falls: toRate meldet false " + num (late * 1000.0, 1) + " ms nach dem Setzen, Klang unveraendert");
            }
        }

        check (found::Sample::alive.load() == aliveBefore, "Abtastrate: alle Klaenge wieder geloescht (" + std::to_string (found::Sample::alive.load() - aliveBefore) + " uebrig)");
    }

    // The follower that reports events in the Found Sounds (FoundFollower.h)
    std::printf ("\nFolger (Resonanz der Umgebung)\n");
    {
        const double rate = 48000.0;
        // level in dB over time, noise with a fixed seed, returns the drive after every block
        auto curve = [&] (const std::function<double (double)>& levelDb, double seconds, int block, double scale = 1.0)
        {
            found::Follower f;
            f.prepare (rate);
            std::vector<float> l ((size_t) block), r ((size_t) block), out;
            unsigned int seed = 12345u;
            auto noise = [&seed] { seed = seed * 1664525u + 1013904223u; return (float) ((seed >> 8) & 0xffffff) / 8388608.0f - 1.0f; };
            for (long pos = 0; pos < (long) (seconds * rate); pos += block)
            {
                for (int i = 0; i < block; ++i)
                {
                    const double db = levelDb ((double) (pos + i) / rate);
                    const float gain = db <= -200.0 ? 0.0f : (float) (scale * std::sqrt (3.0) * std::pow (10.0, db / 20.0));
                    l[(size_t) i] = gain * noise();
                    r[(size_t) i] = gain * noise();
                }
                out.push_back (f.process (l.data(), r.data(), block));
            }
            return out;
        };
        auto at = [&] (const std::vector<float>& c, double seconds, int block) { return c[std::min (c.size() - 1, (size_t) (seconds * rate / block))]; };
        auto maxIn = [&] (const std::vector<float>& c, double from, double to, int block)
        {
            float m = 0.0f;
            for (size_t i = (size_t) (from * rate / block); i < std::min (c.size(), (size_t) (to * rate / block)); ++i) m = std::max (m, c[i]);
            return m;
        };

        // 1) silence
        {
            const auto c = curve ([] (double) { return -300.0; }, 5.0, 512);
            check (maxIn (c, 0.0, 5.0, 512) == 0.0f, "Folger: Stille ergibt 0");
        }

        // 2) a steady noise is no event, a burst of 12 dB is one
        auto burst = [] (double t) { return t >= 60.0 && t < 62.0 ? -14.0 : -26.0; };
        const auto c = curve (burst, 90.0, 512);
        {
            const float steady = maxIn (c, 45.0, 60.0, 512);
            double reached = -1.0, gone = -1.0;
            for (size_t i = (size_t) (60.0 * rate / 512); i < c.size(); ++i)
            {
                const double t = (double) i * 512.0 / rate;
                if (reached < 0.0 && c[i] > 0.9f) reached = t - 60.0;
                if (reached >= 0.0 && gone < 0.0 && t > 62.0 && c[i] == 0.0f) gone = t - 62.0;
            }
            check (steady < 0.05f, "Folger: gleichmaessiges Rauschen ergibt " + num (steady, 3) + " (Sekunde 45 bis 60)");
            check (reached >= 0.0 && reached < 0.5, "Folger: ein Schlag von +12 dB steuert in " + num (reached, 2) + " s ueber 90 % aus");
            check (gone > 1.0 && gone < 10.0, "Folger: " + num (gone, 1) + " s nach dem Schlag wieder bei 0");
            check (maxIn (c, 75.0, 90.0, 512) < 0.05f, "Folger: danach bleibt es ruhig");
        }

        // 3) the level of the recordings does not matter
        {
            const auto quiet = curve (burst, 90.0, 512, 0.2);
            float diff = 0.0f;
            for (size_t i = (size_t) (2.0 * rate / 512); i < c.size(); ++i) diff = std::max (diff, std::abs (c[i] - quiet[i]));
            check (diff < 0.01f, "Folger: derselbe Verlauf 14 dB leiser, Abweichung " + num (diff, 4));
        }

        // 4) a recording fading in over 8 s after silence is an event, and becomes normal again
        {
            auto fade = [] (double t) { return t < 5.0 ? -300.0 : (t < 13.0 ? -26.0 + 40.0 * std::log10 (std::max (1.0e-6, (t - 5.0) / 8.0)) : -26.0); };
            const auto f = curve (fade, 80.0, 512);
            double gone = -1.0;
            for (size_t i = (size_t) (13.0 * rate / 512); i < f.size(); ++i)
                if (f[i] == 0.0f) { gone = (double) i * 512.0 / rate - 13.0; break; }
            check (maxIn (f, 5.0, 13.0, 512) > 0.9f, "Folger: ein einsetzender Klang steuert voll aus");
            check (gone > 5.0 && gone < 40.0, "Folger: " + num (gone, 1) + " s nach dem Einblenden ist der Klang das neue Normal");
        }

        // 5) the block size does not matter
        {
            const auto small = curve (burst, 70.0, 64), large = curve (burst, 70.0, 1024);
            float diff = 0.0f;
            // the rising edge itself is left out: a block of 1024 samples reports it up to 21 ms later
            for (double t = 59.0; t < 69.0; t += 0.05)
                if (t < 59.9 || t > 60.4) diff = std::max (diff, std::abs (at (small, t, 64) - at (large, t, 1024)));
            auto reach = [&] (const std::vector<float>& c, int block)
            {
                for (size_t i = (size_t) (60.0 * rate / block); i < c.size(); ++i)
                    if (c[i] > 0.9f) return (double) (i + 1) * block / rate - 60.0;
                return -1.0;
            };
            const double early = reach (small, 64), late = reach (large, 1024);
            check (diff < 0.03f, "Folger: Bloecke von 64 und 1024 Samples, Abweichung " + num (diff, 3));
            check (early > 0.0 && late > 0.0 && std::abs (early - late) < 0.03,
                   "Folger: der Schlag kommt mit beiden Blockgroessen gleich schnell an (" + num (early, 3) + " und " + num (late, 3) + " s)");
        }

        // 6) broken input
        {
            found::Follower f;
            f.prepare (rate);
            std::vector<float> l (256, std::numeric_limits<float>::quiet_NaN()), r (256, std::numeric_limits<float>::infinity());
            const float bad = f.process (l.data(), r.data(), 256);
            std::fill (l.begin(), l.end(), 0.1f); std::fill (r.begin(), r.end(), 0.1f);
            float last = 0.0f;
            for (int i = 0; i < 400; ++i) last = f.process (l.data(), r.data(), 256);
            check (std::isfinite (bad) && bad == 0.0f && std::isfinite (last) && last > 0.0f, "Folger: NaN am Eingang zaehlt als Stille, danach geht es weiter");
            check (f.process (nullptr, nullptr, 256) >= 0.0f, "Folger: ohne Puffer kein Absturz");
        }

        // 7) cost
        {
            found::Follower f;
            f.prepare (rate);
            std::vector<float> l (512), r (512);
            for (size_t i = 0; i < l.size(); ++i) { l[i] = 0.1f * (float) std::sin (0.05 * (double) i); r[i] = 0.07f * (float) std::cos (0.03 * (double) i); }
            const auto start = std::chrono::steady_clock::now();
            float keep = 0.0f;
            const int blocks = 60 * 48000 / 512;
            for (int b = 0; b < blocks; ++b) keep += f.process (l.data(), r.data(), 512);
            const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / (double) (blocks * 512);
            check (ns < 20.0 && std::isfinite (keep), "Folger: Rechenzeit " + num (ns, 1) + " ns je Sample");
        }
    }

    std::printf (failures == 0 ? "\nAlle Tests bestanden\n" : "\n%d Tests fehlgeschlagen\n", failures);
    return failures == 0 ? 0 : 1;
}
