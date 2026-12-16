// Vergleich des Filterkerns mit zwei fremden Implementierungen und mit der genau geloesten Modellgleichung.
//   g++ -O2 -std=c++17 tests/compare_test.cpp -o compare_test && ./compare_test
//
// Verglichen werden:
//   Labor      unser Filter (Source/LadderFilter.h) mit 1, 2 und 3 Loeserdurchlaeufen (Fast, Fine, Precise)
//   Improved   D'Angelo und Valimaki 2013, Fassung aus tests/reference/ImprovedModel.h
//   RK         Runge-Kutta-Simulation von Miller Puckette, Fassung aus tests/reference/RKSimulationModel.h
//   Referenz   dieselbe Differentialgleichung, mit Runge-Kutta bei 1,536 MHz geloest. Das ist der Massstab:
//              was das Modell selbst tut, ohne die Fehler eines Verfahrens bei normaler Abtastrate.
//
// Alle Modelle sind auf dieselbe Skala gebracht: Kleinsignal-Verstaerkung 1, Saettigung wie tanh(x),
// Rueckkopplung k von 0 bis 4 (Selbstoszillation ab 4). RK saettigt mit einer kubischen Kennlinie statt tanh,
// deshalb gibt es dafuer eine eigene Referenz.
#include "../Source/LadderFilter.h"
#include "reference/ImprovedModel.h"
#include "reference/RKSimulationModel.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

static const double PI = 3.14159265358979323846;
static const double refRate = 1536000.0;

//==============================================================================
struct Model
{
    virtual ~Model() = default;
    virtual void set (double cutoffHz, double k) = 0;
    virtual double tick (double in) = 0;
};

struct Lab final : Model
{
    Lab (double sampleRate, int iterations) : fs (sampleRate)       { f.setIterations (iterations); }
    void set (double fc, double kk) override                         { g = LadderFilter::coefficient (fc, fs); k = kk; }
    double tick (double in) override                                 { return f.process (in, g, k); }

    LadderFilter f;
    double fs, g = 0.0, k = 0.0;
};

/** Rechnet in Volt (Saettigung bei 2 VT) und kehrt das Vorzeichen um. */
struct Improved final : Model
{
    explicit Improved (double fs) : f ((float) fs) {}
    void set (double fc, double k) override         { f.SetCutoff ((float) fc); f.SetResonance ((float) k); }
    double tick (double in) override                { float s = (float) (in * scale); f.Process (&s, 1); return -(double) s / scale; }

    ImprovedMoog f;
    static constexpr double scale = 2.0 * VT;
};

/** Kubische Kennlinie mit Knick bei 3: dreifacher Pegel ergibt dieselbe Kruemmung wie tanh um den Nullpunkt. */
struct Rk final : Model
{
    explicit Rk (double fs) : f ((float) fs) {}
    void set (double fc, double k) override         { f.SetCutoff ((float) fc); f.SetResonance ((float) k); }
    double tick (double in) override                { float s = (float) (in * scale); f.Process (&s, 1); return (double) s / scale; }

    RKSimulationMoog f;
    static constexpr double scale = 3.0;
};

/** Die Modellgleichung selbst, mit Runge-Kutta 4 bei sehr hoher Abtastrate. */
struct Ode final : Model
{
    Ode (double fs, bool cubicCurve) : h (1.0 / fs), cubic (cubicCurve) {}
    void set (double fc, double kk) override        { wc = 2.0 * PI * fc; k = kk; }

    double tick (double in) override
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

private:
    double curve (double v) const
    {
        if (! cubic)
            return std::tanh (v);
        const double c = v < -1.0 ? -1.0 : (v > 1.0 ? 1.0 : v);
        return c - c * c * c / 3.0;
    }

    void derivative (const double* s, double in, double* d) const
    {
        const double c0 = curve (s[0]), c1 = curve (s[1]), c2 = curve (s[2]), c3 = curve (s[3]);
        d[0] = wc * (curve (in - k * s[3]) - c0);
        d[1] = wc * (c0 - c1);
        d[2] = wc * (c1 - c2);
        d[3] = wc * (c2 - c3);
    }

    double y[4] = { 0.0, 0.0, 0.0, 0.0 };
    double h, wc = 0.0, k = 0.0, last = 0.0;
    bool cubic;
};

enum Kind { labFast, labFine, labPrecise, improved, rk, numKinds };
static const char* const names[numKinds] = { "Labor Fast", "Labor Fine", "Labor Prec.", "Improved", "RK" };

static std::unique_ptr<Model> make (int kind, double fs)
{
    switch (kind)
    {
        case labFast:     return std::make_unique<Lab> (fs, 1);
        case labFine:     return std::make_unique<Lab> (fs, 2);
        case labPrecise:  return std::make_unique<Lab> (fs, 3);
        case improved:    return std::make_unique<Improved> (fs);
        default:          return std::make_unique<Rk> (fs);
    }
}

//==============================================================================
// Kleinsignal: Impulsantwort, daraus der Betrag bei beliebigen Frequenzen

static std::vector<double> impulseResponse (Model& m, double fs, double fc, double k)
{
    m.set (fc, k);
    std::vector<double> h ((size_t) (0.12 * fs));
    for (size_t i = 0; i < h.size(); ++i)
        h[i] = m.tick (i == 0 ? 1.0e-3 : 0.0) * 1.0e3;
    return h;
}

/** Klingt die Impulsantwort nicht ab, schwingt das Modell bei dieser Einstellung schon von selbst. */
static bool rings (const std::vector<double>& h)
{
    double all = 0.0, tail = 0.0;
    for (size_t i = 0; i < h.size(); ++i)
    {
        all = std::fmax (all, std::fabs (h[i]));
        if (i >= h.size() - h.size() / 10)
            tail = std::fmax (tail, std::fabs (h[i]));
    }
    return ! (tail < 1.0e-4 * all);
}

static double magnitude (const std::vector<double>& h, double f, double fs)
{
    const std::complex<double> w = std::polar (1.0, -2.0 * PI * f / fs);
    std::complex<double> p (1.0, 0.0), sum (0.0, 0.0);
    for (double v : h)
    {
        sum += v * p;
        p *= w;
    }
    return std::abs (sum);
}

static double theory (double f, double fc, double k)
{
    const std::complex<double> s (1.0, f / fc);
    return 1.0 / std::abs (s * s * s * s + k);
}

struct Peak { double hz = 0.0, db = 0.0; };

template <typename Function>
static Peak findPeak (Function&& mag, double fc, double limitHz)
{
    double best = 0.0, bestF = fc;
    const double lo = 0.5 * fc, hi = std::fmin (1.5 * fc, limitHz);
    for (int i = 0; i <= 200; ++i)
    {
        const double f = lo * std::pow (hi / lo, i / 200.0);
        const double v = mag (f);
        if (v > best) { best = v; bestF = f; }
    }

    double a = bestF * std::pow (hi / lo, -1.0 / 200.0), b = bestF * std::pow (hi / lo, 1.0 / 200.0);
    for (int i = 0; i < 40; ++i)
    {
        const double m1 = a + (b - a) / 3.0, m2 = b - (b - a) / 3.0;
        if (mag (m1) < mag (m2)) a = m1; else b = m2;
    }
    const double f = 0.5 * (a + b);
    return { f, 20.0 * std::log10 (mag (f)) };
}

//==============================================================================
// Selbstoszillation: kurzer Anstoss, einschwingen lassen, Frequenz ueber die Nulldurchgaenge

struct Osc { double hz = 0.0, amp = 0.0; bool finite = true, swings = false; };

static Osc selfOscillation (Model& m, double fs, double fc, double k)
{
    m.set (fc, k);
    const long kick = (long) (0.0002 * fs);
    const long settle = (long) ((150.0 / fc + 0.05) * fs);
    const long measure = (long) (std::fmax (40.0 / fc, 0.25) * fs);

    Osc r;
    double prev = 0.0, first = -1.0, last = -1.0;
    long count = 0;
    for (long i = 0; i < settle + measure; ++i)
    {
        const double y = m.tick (i < kick ? 0.5 : 0.0);
        if (! std::isfinite (y) || std::fabs (y) > 1.0e6) { r.finite = false; return r; }
        if (i >= settle)
        {
            r.amp = std::fmax (r.amp, std::fabs (y));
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

    r.swings = count >= 3 && r.amp > 1.0e-3;
    if (r.swings)
        r.hz = (double) (count - 1) * fs / (last - first);
    return r;
}

//==============================================================================
// Drive: Sinus mit festem Pegel, gemessen werden Grundton und Klirr im eingeschwungenen Zustand

struct Tone { double gainDb = 0.0, thd = 0.0; bool finite = true; };

static Tone driveTone (Model& m, double fs, double f, double fc, double k, double level)
{
    m.set (fc, k);
    const long period = std::lround (fs / f);
    const long settle = period * std::lround (0.3 * f), n = period * std::lround (0.2 * f);
    const int harmonics = std::min (40, (int) (20000.0 / f));

    std::vector<double> re ((size_t) harmonics + 1, 0.0), im ((size_t) harmonics + 1, 0.0);
    Tone r;
    for (long i = 0; i < settle + n; ++i)
    {
        const double phase = 2.0 * PI * (double) (i % period) / (double) period;
        const double y = m.tick (level * std::sin (phase));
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
        if (h == 1) fundamental = a; else rest += a * a;
    }
    r.gainDb = 20.0 * std::log10 (std::fmax (fundamental, 1.0e-12) / level);
    r.thd = 100.0 * std::sqrt (rest) / std::fmax (fundamental, 1.0e-12);
    return r;
}

//==============================================================================
static double nanosecondsPerSample (Model& m, double fs)
{
    m.set (1000.0, 2.0);
    std::mt19937 rng (7);
    std::uniform_real_distribution<double> noise (-1.0, 1.0);
    std::vector<double> in ((size_t) fs);
    for (auto& v : in) v = noise (rng);

    double sink = 0.0;
    const auto start = std::chrono::steady_clock::now();
    for (int pass = 0; pass < 3; ++pass)
        for (double v : in)
            sink += m.tick (v);
    const auto stop = std::chrono::steady_clock::now();
    if (! std::isfinite (sink)) return -1.0;
    return std::chrono::duration<double, std::nano> (stop - start).count() / (3.0 * (double) in.size());
}

static double cents (double f, double reference)     { return 1200.0 * std::log2 (f / reference); }

//==============================================================================
int main()
{
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; };

    const double oscCutoffs[] = { 55.0, 110.0, 440.0, 1000.0, 2500.0, 5000.0, 10000.0 };
    const double oscK[] = { 4.05, 4.3 };
    const double levels[] = { 0.25, 1.0, 4.0, 16.0 };
    struct DriveCase { double f, fc, k; };
    const DriveCase driveCases[] = { { 100.0, 1000.0, 0.0 }, { 100.0, 1000.0, 3.0 }, { 1000.0, 1000.0, 0.0 }, { 1000.0, 1000.0, 3.0 } };

    // --- Referenz: einmal rechnen, sie haengt nicht von der Abtastrate der Modelle ab
    std::printf ("Rechne die Referenz (Modellgleichung bei %.3f MHz) ...\n", refRate / 1.0e6);
    Osc refOsc[2][2][7];                // [Kennlinie][k][Cutoff]
    Tone refTone[2][4][4];              // [Kennlinie][Fall][Pegel]
    for (int curve = 0; curve < 2; ++curve)
    {
        for (int ki = 0; ki < 2; ++ki)
            for (int c = 0; c < 7; ++c)
            {
                Ode ode (refRate, curve == 1);
                refOsc[curve][ki][c] = selfOscillation (ode, refRate, oscCutoffs[c], oscK[ki]);
            }
        for (int d = 0; d < 4; ++d)
            for (int l = 0; l < 4; ++l)
            {
                Ode ode (refRate, curve == 1);
                refTone[curve][d][l] = driveTone (ode, refRate, driveCases[d].f, driveCases[d].fc, driveCases[d].k, levels[l]);
            }
    }

    // Abweichungen unseres Filters (Fine) bei 192 kHz, fuer die Pruefungen am Ende
    double labResponseError = 0.0, labPeakCents = 0.0, labPeakDb = 0.0, labOscCents = 0.0, labGainError = 0.0, labThdError = 0.0;
    bool labFinite = true;

    for (double fs : { 192000.0, 48000.0 })
    {
        const bool home = fs == 192000.0;
        std::printf ("\n================================================================================\n");
        std::printf ("Abtastrate %.0f kHz%s\n", fs / 1000.0, home ? "  (so laeuft das Filter im Plugin: 4-fach bei 48 kHz)" : "  (ohne Oversampling, zum Vergleich)");
        std::printf ("================================================================================\n");

        // --- 1) Frequenzgang im Kleinsignal
        std::printf ("\n1) Frequenzgang im Kleinsignal: Abweichung von der Theorie in dB\n");
        struct ResponseCase { double fc, k; };
        for (const auto rc : { ResponseCase { 1000.0, 0.0 }, ResponseCase { 1000.0, 3.5 }, ResponseCase { 8000.0, 3.5 } })
        {
            const int kinds[] = { labFine, improved, rk };
            std::vector<double> h[3];
            bool ringing[3];
            for (int j = 0; j < 3; ++j)
            {
                h[j] = impulseResponse (*make (kinds[j], fs), fs, rc.fc, rc.k);
                ringing[j] = rings (h[j]);
                if (home && j == 0 && ringing[j]) labFinite = false;
            }

            std::printf ("\n   Cutoff %.0f Hz, k = %.1f\n", rc.fc, rc.k);
            std::printf ("   %9s %10s %12s %12s %12s\n", "Frequenz", "Theorie", "Labor", "Improved", "RK");
            for (double f : { 100.0, 300.0, 1000.0, 3000.0, 8000.0, 16000.0 })
            {
                const double t = 20.0 * std::log10 (theory (f, rc.fc, rc.k));
                std::printf ("   %6.0f Hz %7.2f dB", f, t);
                for (int j = 0; j < 3; ++j)
                {
                    if (ringing[j]) { std::printf (" %12s", "schwingt"); continue; }
                    const double d = 20.0 * std::log10 (magnitude (h[j], f, fs)) - t;
                    std::printf (" %+9.2f dB", d);
                    if (home && j == 0) labResponseError = std::fmax (labResponseError, std::fabs (d));
                }
                std::printf ("\n");
            }

            if (rc.k > 0.0)
            {
                const auto ideal = findPeak ([&] (double f) { return theory (f, rc.fc, rc.k); }, rc.fc, 0.49 * fs);
                std::printf ("   Resonanzgipfel laut Theorie bei %.1f Hz mit %+.2f dB. Abweichung:", ideal.hz, ideal.db);
                for (int j = 0; j < 3; ++j)
                {
                    if (ringing[j]) { std::printf ("  %s schwingt schon von selbst%s", names[kinds[j]], j < 2 ? "," : "\n"); continue; }
                    const auto p = findPeak ([&] (double f) { return magnitude (h[j], f, fs); }, rc.fc, 0.49 * fs);
                    std::printf ("  %s %+.1f Cent, %+.2f dB%s", names[kinds[j]], cents (p.hz, ideal.hz), p.db - ideal.db, j < 2 ? "," : "\n");
                    if (home && j == 0)
                    {
                        labPeakCents = std::fmax (labPeakCents, std::fabs (cents (p.hz, ideal.hz)));
                        labPeakDb = std::fmax (labPeakDb, std::fabs (p.db - ideal.db));
                    }
                }
            }
        }

        // --- 2) Selbstoszillation
        std::printf ("\n2) Selbstoszillation: Abstand zum eingestellten Cutoff in Cent, dahinter die Amplitude\n");
        std::printf ("   Die Referenz zeigt, wohin das Modell selbst driftet. Gut ist, wer nah an seiner Referenz liegt.\n");
        for (int ki = 0; ki < 2; ++ki)
        {
            std::printf ("\n   k = %.2f\n", oscK[ki]);
            std::printf ("   %8s | %14s %14s %14s %14s %14s | %14s %14s\n", "Cutoff", "Referenz tanh", names[0], names[1], names[2], names[3], "Referenz kub.", names[4]);
            for (int c = 0; c < 7; ++c)
            {
                auto cell = [&] (const Osc& o)
                {
                    if (! o.finite)      std::printf (" %14s", "instabil");
                    else if (! o.swings) std::printf (" %14s", "schwingt nicht");
                    else                 std::printf (" %+8.1f %5.2f", cents (o.hz, oscCutoffs[c]), o.amp);
                };

                std::printf ("   %5.0f Hz |", oscCutoffs[c]);
                cell (refOsc[0][ki][c]);
                for (int kind = labFast; kind <= improved; ++kind)
                {
                    const auto o = selfOscillation (*make (kind, fs), fs, oscCutoffs[c], oscK[ki]);
                    cell (o);
                    if (home && kind == labFine)
                    {
                        if (! o.finite || ! o.swings) labFinite = false;
                        else labOscCents = std::fmax (labOscCents, std::fabs (cents (o.hz, refOsc[0][ki][c].hz)));
                    }
                }
                std::printf (" |");
                cell (refOsc[1][ki][c]);
                cell (selfOscillation (*make (rk, fs), fs, oscCutoffs[c], oscK[ki]));
                std::printf ("\n");
            }
        }

        // --- 3) Drive
        std::printf ("\n3) Drive: Sinus durch das Filter. Je Zelle Verstaerkung des Grundtons in dB und Klirr in Prozent\n");
        for (int d = 0; d < 4; ++d)
        {
            const auto& dc = driveCases[d];
            std::printf ("\n   Sinus %.0f Hz, Cutoff %.0f Hz, k = %.1f\n", dc.f, dc.fc, dc.k);
            std::printf ("   %6s | %15s %15s %15s %15s %15s | %15s %15s\n", "Pegel", "Referenz tanh", names[0], names[1], names[2], names[3], "Referenz kub.", names[4]);
            for (int l = 0; l < 4; ++l)
            {
                auto cell = [] (const Tone& t)
                {
                    if (! t.finite) std::printf (" %15s", "instabil");
                    else            std::printf (" %+7.2f %6.2f%%", t.gainDb, t.thd);
                };

                std::printf ("   %6.2f |", levels[l]);
                cell (refTone[0][d][l]);
                for (int kind = labFast; kind <= improved; ++kind)
                {
                    const auto t = driveTone (*make (kind, fs), fs, dc.f, dc.fc, dc.k, levels[l]);
                    cell (t);
                    if (home && kind == labFine)
                    {
                        if (! t.finite) labFinite = false;
                        labGainError = std::fmax (labGainError, std::fabs (t.gainDb - refTone[0][d][l].gainDb));
                        labThdError = std::fmax (labThdError, std::fabs (t.thd - refTone[0][d][l].thd));
                    }
                }
                std::printf (" |");
                cell (refTone[1][d][l]);
                cell (driveTone (*make (rk, fs), fs, dc.f, dc.fc, dc.k, levels[l]));
                std::printf ("\n");
            }
        }

        // --- 4) Rechenzeit
        std::printf ("\n4) Rechenzeit je Sample (Rauschen, Cutoff 1 kHz, k = 2), grobe Messung\n  ");
        for (int kind = 0; kind < numKinds; ++kind)
            std::printf ("  %s %.0f ns%s", names[kind], nanosecondsPerSample (*make (kind, fs), fs), kind + 1 < numKinds ? "," : "\n");
    }

    // --- Pruefungen: nur unser Filter in der Standardeinstellung (Fine) bei 192 kHz
    std::printf ("\n================================================================================\n");
    std::printf ("Unser Filter (Fine, 192 kHz) gegen Theorie und Referenz\n");
    std::printf ("Frequenzgang: groesste Abweichung %.2f dB.  Resonanzgipfel: %.1f Cent, %.2f dB.\n", labResponseError, labPeakCents, labPeakDb);
    std::printf ("Selbstoszillation: groesste Abweichung von der Referenz %.1f Cent.\n", labOscCents);
    std::printf ("Drive: groesste Abweichung beim Grundton %.3f dB, beim Klirr %.3f Prozentpunkte.\n\n", labGainError, labThdError);

    check (labFinite, "bleibt in allen Messungen endlich und schwingt, wo es schwingen soll");
    check (labResponseError < 1.0, "Frequenzgang folgt der Theorie (bis 16 kHz auf 1 dB)");
    check (labPeakCents < 2.0 && labPeakDb < 0.05, "Resonanzgipfel sitzt an der richtigen Stelle (2 Cent, 0,05 dB)");
    check (labOscCents < 2.0, "Selbstoszillation folgt der Modellgleichung (2 Cent)");
    check (labGainError < 0.05 && labThdError < 0.1, "Verhalten bei Drive folgt der Modellgleichung (0,05 dB, 0,1 Prozentpunkte Klirr)");

    std::printf (fails ? "\n%d Pruefung(en) fehlgeschlagen\n" : "\nAlle Pruefungen bestanden\n", fails);
    return fails ? 1 : 0;
}
