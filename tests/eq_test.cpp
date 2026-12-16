// Test des Equalizers ohne JUCE: gemessener Frequenzgang gegen die Formel, Durchreichen, Umschalten ohne Knacken.
//   cmake --build build --target eq_test && ./build/eq_test
#include "../Source/Equalizer.h"
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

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

EqParams oneBand (int type, float freq, float gainDb, float q)
{
    EqParams p;
    p.on = true;
    p.bands[1] = { type, freq, gainDb, q };
    return p;
}

/** Verstaerkung bei einer Frequenz, gemessen mit einem Sinus im eingeschwungenen Zustand. */
double measure (const EqParams& p, double hz, double rate)
{
    Equalizer eq;
    eq.prepare (rate);
    const int settle = (int) (0.4 * rate), span = (int) (0.2 * rate);
    double inSum = 0.0, outSum = 0.0;
    for (int n = 0; n < settle + span; n += 64)
    {
        float l[64], r[64];
        for (int i = 0; i < 64; ++i)
            l[i] = r[i] = 0.25f * (float) std::sin (2.0 * pi * hz * (double) (n + i) / rate);
        float in[64];
        std::copy (l, l + 64, in);
        eq.process (l, r, 64, p);
        if (n >= settle)
            for (int i = 0; i < 64; ++i)
            {
                inSum += (double) in[i] * in[i];
                outSum += (double) l[i] * l[i];
            }
    }
    return db (std::sqrt (outSum / inSum));
}

uint32_t seed = 0x1234567u;
float noise()
{
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    return (float) (seed >> 8) * (2.0f / 16777216.0f) - 1.0f;
}
}

int main()
{
    const char* names[Equalizer::numTypes] = { "Off", "Low Cut", "Low Shelf", "Bell", "Notch", "Band Pass", "High Shelf", "High Cut" };

    // --- 1. Aus, und an ohne aktives Band: bitgenau durchgereicht ---
    {
        Equalizer eq;
        eq.prepare (48000.0);
        EqParams offParams;
        offParams.bands[0] = { Equalizer::bell, 1000.0f, 12.0f, 1.0f };       // eingestellt, aber der Equalizer ist aus
        EqParams emptyParams;
        emptyParams.on = true;
        bool same = true;
        for (int pass = 0; pass < 2; ++pass)
            for (int block = 0; block < 50; ++block)
            {
                float l[256], r[256], keepL[256], keepR[256];
                for (int i = 0; i < 256; ++i) { l[i] = keepL[i] = noise(); r[i] = keepR[i] = noise(); }
                eq.process (l, r, 256, pass == 0 ? offParams : emptyParams);
                for (int i = 0; i < 256; ++i)
                    same = same && l[i] == keepL[i] && r[i] == keepR[i];
            }
        check (same, "aus, und an ohne aktives Band: bitgenau durchgereicht");
    }

    // --- 2. Baender mit Gain 0 lassen das Signal unveraendert ---
    {
        Equalizer eq;
        eq.prepare (48000.0);
        EqParams p;
        p.on = true;
        p.bands[0] = { Equalizer::lowShelf, 120.0f, 0.0f, 0.71f };
        p.bands[1] = { Equalizer::bell, 500.0f, 0.0f, 1.0f };
        p.bands[2] = { Equalizer::bell, 3000.0f, 0.0f, 1.0f };
        p.bands[3] = { Equalizer::highShelf, 8000.0f, 0.0f, 0.71f };
        double worst = 0.0;
        for (int block = 0; block < 100; ++block)
        {
            float l[256], r[256], keep[256];
            for (int i = 0; i < 256; ++i) { l[i] = keep[i] = noise(); r[i] = noise(); }
            eq.process (l, r, 256, p);
            for (int i = 0; i < 256; ++i)
                worst = std::max (worst, (double) std::abs (l[i] - keep[i]));
        }
        check (worst < 1.0e-6, "Grundeinstellung (zwei Shelfs, zwei Bells, alle 0 dB): Abweichung vom Eingang " + num (worst * 1.0e6, 3) + " Millionstel");
    }

    // --- 3. Jede Art: gemessener Frequenzgang gegen die Formel, bei 48 und 96 kHz ---
    for (double rate : { 48000.0, 96000.0 })
    {
        double worstAll = 0.0;
        std::string worstName;
        for (int type = 1; type < Equalizer::numTypes; ++type)
        {
            const auto p = oneBand (type, 1000.0f, type == Equalizer::lowShelf ? -9.0f : 9.0f, 1.4f);
            double worst = 0.0;
            for (double hz : { 60.0, 250.0, 700.0, 1000.0, 1400.0, 4000.0, 12000.0 })
            {
                const double wanted = Equalizer::magnitudeDb (p, hz, rate);
                if (wanted < -60.0)
                    continue;                               // im Notch misst man nur noch das Einschwingen
                worst = std::max (worst, std::abs (measure (p, hz, rate) - wanted));
            }
            if (worst > worstAll)
            {
                worstAll = worst;
                worstName = names[type];
            }
        }
        check (worstAll < 0.05, "bei " + num (rate / 1000.0, 0) + " kHz: alle sieben Arten liegen auf der Formel, groesste Abweichung "
                                    + num (worstAll, 3) + " dB (" + worstName + ")");
    }

    // --- 4. Die Formel selbst: was die Arten tun sollen ---
    {
        const double rate = 48000.0;
        const auto bell = oneBand (Equalizer::bell, 1000.0f, 12.0f, 2.0f);
        const double peak = Equalizer::magnitudeDb (bell, 1000.0, rate), far = Equalizer::magnitudeDb (bell, 60.0, rate);
        check (std::abs (peak - 12.0) < 0.01 && std::abs (far) < 0.1, "Bell +12 dB bei 1 kHz: " + num (peak) + " dB am Gipfel, " + num (far) + " dB bei 60 Hz");

        const auto dip = oneBand (Equalizer::bell, 1000.0f, -12.0f, 2.0f);
        double mirror = 0.0;
        for (double hz : { 500.0, 800.0, 1000.0, 1250.0, 2000.0 })
            mirror = std::max (mirror, std::abs (Equalizer::magnitudeDb (bell, hz, rate) + Equalizer::magnitudeDb (dip, hz, rate)));
        check (mirror < 0.01, "Bell -12 dB ist das Spiegelbild von +12 dB (Summe hoechstens " + num (mirror, 4) + " dB)");

        const auto cut = oneBand (Equalizer::lowCut, 200.0f, 0.0f, 0.7071f);
        const double atCorner = Equalizer::magnitudeDb (cut, 200.0, rate);
        const double slope = Equalizer::magnitudeDb (cut, 50.0, rate) - Equalizer::magnitudeDb (cut, 25.0, rate);
        check (std::abs (atCorner + 3.01) < 0.05 && std::abs (slope - 12.04) < 0.2 && std::abs (Equalizer::magnitudeDb (cut, 5000.0, rate)) < 0.05,
               "Low Cut 200 Hz, Q 0,71: " + num (atCorner) + " dB an der Ecke, " + num (slope) + " dB je Oktave darunter, oben unveraendert");

        const auto high = oneBand (Equalizer::highCut, 2000.0f, 0.0f, 0.7071f);
        const double slopeHigh = Equalizer::magnitudeDb (high, 8000.0, rate) - Equalizer::magnitudeDb (high, 16000.0, rate);
        check (std::abs (Equalizer::magnitudeDb (high, 2000.0, rate) + 3.01) < 0.05 && slopeHigh > 12.0,
               "High Cut 2 kHz: " + num (Equalizer::magnitudeDb (high, 2000.0, rate)) + " dB an der Ecke, darueber " + num (slopeHigh) + " dB je Oktave (nahe der halben Abtastrate steiler)");

        const auto lowShelf = oneBand (Equalizer::lowShelf, 200.0f, 6.0f, 0.7071f);
        const auto highShelf = oneBand (Equalizer::highShelf, 4000.0f, -6.0f, 0.7071f);
        check (std::abs (Equalizer::magnitudeDb (lowShelf, 20.0, rate) - 6.0) < 0.1 && std::abs (Equalizer::magnitudeDb (lowShelf, 200.0, rate) - 3.0) < 0.1
                   && std::abs (Equalizer::magnitudeDb (lowShelf, 5000.0, rate)) < 0.05,
               "Low Shelf +6 dB bei 200 Hz: unten " + num (Equalizer::magnitudeDb (lowShelf, 20.0, rate)) + " dB, an der Ecke "
                   + num (Equalizer::magnitudeDb (lowShelf, 200.0, rate)) + " dB, oben " + num (Equalizer::magnitudeDb (lowShelf, 5000.0, rate)) + " dB");
        check (std::abs (Equalizer::magnitudeDb (highShelf, 20000.0, rate) + 6.0) < 0.1 && std::abs (Equalizer::magnitudeDb (highShelf, 100.0, rate)) < 0.05,
               "High Shelf -6 dB bei 4 kHz: oben " + num (Equalizer::magnitudeDb (highShelf, 20000.0, rate)) + " dB, unten " + num (Equalizer::magnitudeDb (highShelf, 100.0, rate)) + " dB");

        const auto band = oneBand (Equalizer::bandPass, 1000.0f, 0.0f, 4.0f);
        const auto notch = oneBand (Equalizer::notch, 1000.0f, 0.0f, 4.0f);
        check (std::abs (Equalizer::magnitudeDb (band, 1000.0, rate)) < 0.01 && Equalizer::magnitudeDb (band, 100.0, rate) < -25.0
                   && Equalizer::magnitudeDb (notch, 1000.0, rate) < -80.0 && std::abs (Equalizer::magnitudeDb (notch, 100.0, rate)) < 0.1,
               "Band Pass: 0 dB in der Mitte, " + num (Equalizer::magnitudeDb (band, 100.0, rate)) + " dB eine Dekade tiefer. Notch: "
                   + num (Equalizer::magnitudeDb (notch, 1000.0, rate), 0) + " dB in der Mitte, daneben unveraendert");
    }

    // --- 5. Ein- und Ausschalten, Wechsel der Art und bewegte Regler: kein Knacken ---
    {
        const double rate = 48000.0;
        Equalizer eq;
        eq.prepare (rate);
        EqParams p = oneBand (Equalizer::bell, 300.0f, 15.0f, 3.0f);
        double worstJump = 0.0, last = 0.0, peak = 0.0;
        bool finite = true;
        long n = 0;
        auto run = [&] (double seconds)
        {
            for (long end = n + (long) (seconds * rate); n < end; n += 32)
            {
                float l[32], r[32];
                for (int i = 0; i < 32; ++i)
                    l[i] = r[i] = 0.5f * (float) std::sin (2.0 * pi * 300.0 * (double) (n + i) / rate);
                eq.process (l, r, 32, p);
                for (int i = 0; i < 32; ++i)
                {
                    finite = finite && std::isfinite (l[i]);
                    worstJump = std::max (worstJump, std::abs ((double) l[i] - last));
                    peak = std::max (peak, (double) std::abs (l[i]));
                    last = l[i];
                }
            }
        };
        run (0.3);
        const double jumpSteady = worstJump;                // der Sinus selbst, um 15 dB angehoben
        std::string report;
        double worstOverall = 0.0;
        auto step = [&] (const char* what, double seconds = 0.2)
        {
            worstJump = 0.0;
            run (seconds);
            worstOverall = std::max (worstOverall, worstJump);
            report += std::string (report.empty() ? "" : ", ") + what + " " + num (worstJump, 3);
        };
        p.on = false;                                  step ("aus");
        p.on = true;                                   step ("an");
        p.bands[1].type = Equalizer::lowCut;           step ("Low Cut");
        p.bands[1].type = Equalizer::notch;            step ("Notch");
        p.bands[1].type = Equalizer::highShelf;        step ("High Shelf");
        p.bands[1].type = Equalizer::bell;             step ("Bell");
        p.bands[1].gainDb = -15.0f;                    step ("Gain -15");
        p.bands[1].freq = 6000.0f;                     step ("6 kHz");
        p.bands[1].q = 0.3f;                           step ("Q 0,3");
        // Ein Knacken waere ein Sprung in der Groessenordnung der Amplitude (hier bis 2,8). Erlaubt ist, was der Ton
        // selbst an Steigung hat, plus 25 % fuer das Einschwingen des Filters nach dem Umschalten.
        check (finite && worstOverall <= 1.25 * jumpSteady, "Umschalten ohne Knacken, groesster Schritt von Sample zu Sample je Aktion: " + report
                                                                + " (der Ton selbst macht " + num (jumpSteady, 3) + ")");
    }

    // --- 6. Stresstest: Rauschen, alle Baender, Regler springen in jedem Block ---
    {
        const double rate = 48000.0;
        Equalizer eq;
        eq.prepare (rate);
        EqParams p;
        p.on = true;
        bool finite = true;
        double peak = 0.0;
        for (int block = 0; block < 4000; ++block)
        {
            for (auto& b : p.bands)
            {
                b.type = (int) (0.5f * (noise() + 1.0f) * 7.99f);
                b.freq = 20.0f * std::pow (1000.0f, 0.5f * (noise() + 1.0f));
                b.gainDb = 18.0f * noise();
                b.q = 0.2f * std::pow (50.0f, 0.5f * (noise() + 1.0f));
            }
            float l[128], r[128];
            for (int i = 0; i < 128; ++i) { l[i] = 0.5f * noise(); r[i] = 0.5f * noise(); }
            eq.process (l, r, 128, p);
            for (int i = 0; i < 128; ++i)
            {
                finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
                peak = std::max (peak, (double) std::max (std::abs (l[i]), std::abs (r[i])));
            }
        }
        check (finite && peak < 200.0, "Stresstest mit Rauschen und springenden Reglern: endlich, Spitze " + num (peak, 1)
                                           + " (vier Baender mit bis zu +18 dB und Q 10 duerfen laut werden)");
    }

    // --- 7. Rechenzeit ---
    {
        const double rate = 48000.0;
        Equalizer eq;
        eq.prepare (rate);
        EqParams p;
        p.on = true;
        p.bands[0] = { Equalizer::lowCut, 40.0f, 0.0f, 0.71f };
        p.bands[1] = { Equalizer::bell, 400.0f, -4.0f, 1.0f };
        p.bands[2] = { Equalizer::bell, 3000.0f, 3.0f, 1.0f };
        p.bands[3] = { Equalizer::highShelf, 9000.0f, 4.0f, 0.71f };
        std::vector<float> l (512), r (512);
        const auto start = std::chrono::steady_clock::now();
        const int blocks = 4000;
        double sum = 0.0;
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i) { l[(size_t) i] = 0.3f * noise(); r[(size_t) i] = 0.3f * noise(); }
            eq.process (l.data(), r.data(), 512, p);
            sum += l[100];
        }
        const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - start).count() / (512.0 * blocks);
        check (ns < 400.0, "Rechenzeit mit vier Baendern in Stereo: " + num (ns, 0) + " ns je Sample (darin das Rauschen des Tests), Kontrollsumme " + num (sum, 3));
    }

    // --- Review vom 14.12.2026: der erste Block wird schon gefiltert (kein Einblenden nach der Vorbereitung) ---
    {
        EqParams p;
        p.on = true;
        p.bands[0].type = Equalizer::highCut;  p.bands[0].freq = 500.0f;
        auto firstMs = [&] (int warmBlocks)
        {
            Equalizer eq;
            eq.prepare (48000.0);
            float l[64], r[64];
            for (int b = 0; b < warmBlocks; ++b)
            {
                std::fill (l, l + 64, 0.0f); std::fill (r, r + 64, 0.0f);
                eq.process (l, r, 64, p);
            }
            double sum = 0.0;
            for (int n = 0; n < 480; n += 64)       // 10 ms eines Tons von 8 kHz, weit ueber der Ecke
            {
                for (int i = 0; i < 64; ++i) l[i] = r[i] = 0.25f * (float) std::sin (2.0 * pi * 8000.0 * (double) (n + i) / 48000.0);
                eq.process (l, r, 64, p);
                for (int i = 0; i < 64; ++i) sum += (double) l[i] * l[i];
            }
            return db (std::sqrt (sum / 512.0) / (0.25 / std::sqrt (2.0)));
        };
        const double cold = firstMs (0), warm = firstMs (200);
        check (std::abs (cold - warm) < 0.5 && cold < -30.0, "High Cut 500 Hz, Ton 8 kHz in den ersten 10 ms: " + num (cold, 1) + " dB ohne Vorlauf, " + num (warm, 1) + " dB mit Vorlauf");

        // spaeteres Einschalten blendet weiter (kein Sprung): gleich nach dem Einschalten ist der Ton noch fast voll da
        Equalizer eq;
        eq.prepare (48000.0);
        EqParams offP = p;  offP.on = false;
        float l[64], r[64];
        std::fill (l, l + 64, 0.0f); std::fill (r, r + 64, 0.0f);
        eq.process (l, r, 64, offP);
        for (int i = 0; i < 64; ++i) l[i] = r[i] = 0.25f * (float) std::sin (2.0 * pi * 8000.0 * (double) i / 48000.0);
        eq.process (l, r, 64, p);
        double early = 0.0;
        for (int i = 0; i < 32; ++i) early = std::max (early, (double) std::abs (l[i]));
        check (early > 0.2, "spaeteres Einschalten blendet wie bisher ueber 30 ms (Spitze in den ersten 32 Samples " + num (early, 3) + ")");
    }

    std::printf (failures == 0 ? "\nAlle Tests bestanden\n" : "\n%d Tests fehlgeschlagen\n", failures);
    return failures == 0 ? 0 : 1;
}
