// Eigenstaendiger Test des Filterkerns:  g++ -O2 -std=c++17 tests/ladder_test.cpp -o ladder_test && ./ladder_test
#include "../Source/LadderFilter.h"
#include <cstdio>
#include <vector>
#include <random>

static const double PI = 3.14159265358979323846;

// Amplitude eines Sinus hinter dem Filter (eingeschwungen), kleiner Pegel = linearer Bereich
static double gainAt (double f, double fc, double k, double fs, double level, int tap = 3)
{
    LadderFilter lf; lf.setIterations (2);
    const double g = LadderFilter::coefficient (fc, fs);
    const int n = (int) fs;
    double s = 0, c = 0; int cnt = 0;
    for (int i = 0; i < n; ++i)
    {
        const double ph = 2 * PI * f * i / fs;
        lf.process (level * std::sin (ph), g, k);
        if (i >= n / 2) { const double y = lf.stage (tap); s += y * std::sin (ph); c += y * std::cos (ph); ++cnt; }
    }
    return 2.0 * std::sqrt (s * s + c * c) / cnt / level;
}

int main()
{
    const double fs = 192000.0;   // 4x Oversampling bei 48 kHz
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; };

    // 1) Linearer Bereich, k = 0: -12.04 dB am Cutoff (4 Pole je -3.01 dB), 24 dB/Oktave darueber
    {
        const double d1 = 20 * std::log10 (gainAt (1000, 1000, 0, fs, 1e-3));
        const double d2 = 20 * std::log10 (gainAt (8000, 1000, 0, fs, 1e-3));
        const double d3 = 20 * std::log10 (gainAt (16000, 1000, 0, fs, 1e-3));
        std::printf ("k=0: Pegel am Cutoff %.2f dB, Flanke 8k->16k %.2f dB/Okt\n", d1, d3 - d2);
        check (std::fabs (d1 + 12.04) < 0.1, "Cutoff liegt bei -12 dB");
        check (std::fabs ((d3 - d2) + 24.0) < 1.0, "Flankensteilheit 24 dB/Oktave");
        const double t1 = 20 * std::log10 (gainAt (1000, 1000, 0, fs, 1e-3, 0));
        check (std::fabs (t1 + 3.01) < 0.05, "Abgriff Stufe 1 hat -3 dB am Cutoff (6 dB/Okt)");
    }

    // 2) Bassverlust: Gleichanteil faellt mit 1/(1+k)
    {
        const double d = gainAt (20, 2000, 3.0, fs, 1e-3);
        std::printf ("k=3: Tiefenpegel %.3f (Theorie %.3f)\n", d, 1.0 / 4.0);
        check (std::fabs (d - 0.25) < 0.01, "Bassverlust entspricht 1/(1+k)");
    }

    // 3) Selbstoszillation: bei k > 4 schwingt das Filter ohne Eingang auf der Cutoff-Frequenz
    for (double fc : { 110.0, 1000.0, 5000.0, 12000.0 })
    {
        LadderFilter lf; lf.setIterations (2);
        const double g = LadderFilter::coefficient (fc, fs);
        const int n = (int) (fs * 2);
        double prev = 0, peak = 0; int crossings = 0;
        for (int i = 0; i < n; ++i)
        {
            const double y = lf.process (i == 0 ? 0.01 : 0.0, g, 4.3);
            if (i >= n / 2) { if (prev <= 0 && y > 0) ++crossings; peak = std::fmax (peak, std::fabs (y)); }
            prev = y;
        }
        const double f = crossings / 1.0;
        const double cents = 1200 * std::log2 (f / fc);
        std::printf ("Selbstoszillation fc=%.0f Hz: schwingt bei %.1f Hz (%+.1f Cent), Amplitude %.3f\n", fc, f, cents, peak);
        check (peak > 0.05 && peak < 5.0, "schwingt stabil mit begrenzter Amplitude");
        check (std::fabs (cents) < 35.0, "Stimmung der Selbstoszillation");
    }

    // 4) Stabilitaet: hartes Rauschen, extremer Drive, schnelle Cutoff-Spruenge, k bis 4.3
    {
        LadderFilter lf; lf.setIterations (1);
        std::mt19937 rng (42); std::uniform_real_distribution<double> d (-1.0, 1.0);
        bool finite = true; double peak = 0;
        for (int i = 0; i < 2000000; ++i)
        {
            const double fc = (i / 500) % 2 ? 18000.0 : 30.0 + 80000.0 * std::fabs (d (rng)) * ((i / 9000) % 2);
            const double y = lf.process (40.0 * d (rng), LadderFilter::coefficient (fc, fs), 4.3 * std::fabs (d (rng)));
            if (! std::isfinite (y)) { finite = false; break; }
            peak = std::fmax (peak, std::fabs (y));
        }
        std::printf ("Stresstest: Spitze %.2f\n", peak);
        check (finite && peak < 100.0, "bleibt unter Extrembedingungen endlich und begrenzt");
    }

    // 5) Saettigung: grosser Pegel wird komprimiert (Ausgang waechst weniger als Eingang)
    {
        const double small = gainAt (200, 2000, 0, fs, 0.01);
        const double big   = gainAt (200, 2000, 0, fs, 4.0);
        std::printf ("Verstaerkung klein %.3f, bei Pegel 4.0 nur %.3f\n", small, big);
        check (big < 0.6 * small, "Saettigung komprimiert hohe Pegel");
    }

    // 6) Regelbare Saettigung, s = 1: bitgenau die bisherige Rechnung (hier als Kopie der alten Fassung)
    {
        struct Old
        {
            static double sec (double x) { const double ax = std::fabs (x); return ax < 1.0e-4 ? 1.0 - x * x * (1.0 / 3.0) : std::tanh (ax) / ax; }
            double process (double in, double g, double k, int iterations)
            {
                for (int it = 0; it < iterations; ++it)
                {
                    const double a0 = sec (u);
                    double a[4], G[4], S[4];
                    for (int i = 0; i < 4; ++i) a[i] = sec (v[i]);
                    double aPrev = a0;
                    for (int i = 0; i < 4; ++i) { const double den = 1.0 / (1.0 + g * a[i]); G[i] = g * aPrev * den; S[i] = z[i] * den; aPrev = a[i]; }
                    const double Gtot = G[0] * G[1] * G[2] * G[3];
                    const double Stot = ((S[0] * G[1] + S[1]) * G[2] + S[2]) * G[3] + S[3];
                    const double v4 = (Gtot * in + Stot) / (1.0 + k * Gtot);
                    u = in - k * v4;
                    v[0] = G[0] * u + S[0]; v[1] = G[1] * v[0] + S[1]; v[2] = G[2] * v[1] + S[2]; v[3] = G[3] * v[2] + S[3];
                }
                for (int i = 0; i < 4; ++i) z[i] = 2.0 * v[i] - z[i];
                return v[3];
            }
            double z[4] = { 0, 0, 0, 0 }, v[4] = { 0, 0, 0, 0 }, u = 0;
        };
        bool same = true;
        for (int iterations = 1; iterations <= 3 && same; ++iterations)
        {
            LadderFilter lf; lf.setIterations (iterations); lf.setSaturation (1.0);
            Old old;
            std::mt19937 rng (7); std::uniform_real_distribution<double> d (-1.0, 1.0);
            for (int i = 0; i < 400000 && same; ++i)
            {
                const double g = LadderFilter::coefficient (40.0 + 15000.0 * std::fabs (d (rng)) * ((i / 3000) % 2 ? 1.0 : 0.05), fs);
                const double k = 4.3 * std::fabs (d (rng)), x = 6.0 * d (rng);
                same = lf.process (x, g, k) == old.process (x, g, k, iterations);
            }
        }
        check (same, "Saettigung 100 %: bitgenau wie die bisherige Rechnung (1 bis 3 Durchlaeufe, 400000 Samples)");
        check (LadderFilter::maxFeedback (1.0) == 4.3 && std::fabs (LadderFilter::maxFeedback (0.0) - 2.5) < 1e-12,
               "groesste Rueckkopplung: 4,3 mit Saettigung, 2,5 linear");
    }

    // Amplitude eines Sinus und Mischtoene bei waehlbarer Saettigung
    auto lineAt = [&] (double s, double k, double fc, double f1, double a1, double f2, double a2, double probe)
    {
        LadderFilter lf; lf.setIterations (2); lf.setSaturation (s);
        const double g = LadderFilter::coefficient (fc, fs);
        const int n = (int) fs;
        double re = 0, im = 0; int cnt = 0;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / fs;
            lf.process (a1 * std::sin (2 * PI * f1 * t) + a2 * std::sin (2 * PI * f2 * t), g, k);
            if (i >= n / 2) { const double y = lf.stage (3); re += y * std::sin (2 * PI * probe * t); im += y * std::cos (2 * PI * probe * t); ++cnt; }
        }
        return 2.0 * std::sqrt (re * re + im * im) / cnt;
    };

    // 7) s = 0: linear. Die Verstaerkung haengt nicht am Pegel, und zwei Toene erzeugen keinen Mischton
    {
        const double small = lineAt (0.0, 1.5, 2000, 200, 0.01, 0, 0, 200) / 0.01;
        const double big   = lineAt (0.0, 1.5, 2000, 200, 8.0, 0, 0, 200) / 8.0;
        std::printf ("linear: Verstaerkung bei Pegel 0,01: %.9f, bei Pegel 8: %.9f\n", small, big);
        check (std::fabs (big / small - 1.0) < 1e-9, "Saettigung 0: Verstaerkung unabhaengig vom Pegel");

        // 330 und 370 Hz, kraeftig angesteuert: Differenzton 40 Hz und der Mischton 2 f1 - f2 = 290 Hz
        const double lin40 = lineAt (0.0, 1.0, 3000, 330, 1.0, 370, 1.0, 40), lin290 = lineAt (0.0, 1.0, 3000, 330, 1.0, 370, 1.0, 290);
        const double sat290 = lineAt (1.0, 1.0, 3000, 330, 1.0, 370, 1.0, 290), half290 = lineAt (0.5, 1.0, 3000, 330, 1.0, 370, 1.0, 290);
        const double tone = lineAt (1.0, 1.0, 3000, 330, 1.0, 370, 1.0, 330);
        std::printf ("Mischton 290 Hz unter dem Ton: Saettigung 100 %%: %.1f dB, 50 %%: %.1f dB, 0 %%: %.1f dB (40 Hz: %.1f dB)\n",
                     20 * std::log10 (sat290 / tone), 20 * std::log10 (half290 / tone), 20 * std::log10 (lin290 / tone + 1e-30), 20 * std::log10 (lin40 / tone + 1e-30));
        check (lin290 < 1e-9 && lin40 < 1e-9, "Saettigung 0: zwei Toene erzeugen keine Mischtoene");
        check (sat290 > 1e-3 && half290 < sat290 && half290 > 1e-4, "mit Saettigung entsteht der Mischton, bei 50 % schwaecher als bei 100 %");
    }

    // 8) s = 0: Frequenzgang nach der Formel 1 / ((1 + j x)^4 + k), groesste Rueckkopplung 2,5
    {
        const double k = LadderFilter::maxFeedback (0.0);
        double worst = 0.0, top = 0.0;
        for (double f : { 100.0, 500.0, 800.0, 1000.0, 1200.0, 2000.0, 5000.0 })
        {
            const double x = std::tan (PI * f / fs) / std::tan (PI * 1000.0 / fs);
            const double re = 1 - 6 * x * x + x * x * x * x + k, im = 4 * x - 4 * x * x * x;
            const double want = 1.0 / std::sqrt (re * re + im * im), got = lineAt (0.0, k, 1000, f, 0.5, 0, 0, f) / 0.5;
            worst = std::fmax (worst, std::fabs (20 * std::log10 (got / want)));
            top = std::fmax (top, got * (1.0 + k));
        }
        std::printf ("linear, k = 2,5: Abweichung von der Formel hoechstens %.4f dB\n", worst);
        check (worst < 0.01, "Saettigung 0: Frequenzgang liegt auf der Formel");
        (void) top;

        // Der Gipfel liegt unter dem Cutoff, zwischen den sieben Frequenzen von oben (dort standen 9,6 dB: zu wenig,
        // Befund von Codex am 14.12.2026). Dichtes Raster ueber die Formel, alle vier Abgriffe, der vierte am Filter gemessen.
        double peakDb[4] = { 0, 0, 0, 0 }, peakHz[4] = { 0, 0, 0, 0 };
        for (double f = 300.0; f <= 1500.0; f += 0.25)
        {
            const double x = std::tan (PI * f / fs) / std::tan (PI * 1000.0 / fs);
            const double re = 1 - 6 * x * x + x * x * x * x + k, im = 4 * x - 4 * x * x * x;
            for (int pole = 0; pole < 4; ++pole)
            {
                const double db = 20 * std::log10 (std::pow (1 + x * x, 0.5 * (3 - pole)) / std::sqrt (re * re + im * im) * (1.0 + k));
                if (db > peakDb[pole]) { peakDb[pole] = db; peakHz[pole] = f; }
            }
        }
        const double measured = 20 * std::log10 (lineAt (0.0, k, 1000, peakHz[3], 0.5, 0, 0, peakHz[3]) / 0.5 * (1.0 + k));
        std::printf ("linear, k = 2,5: Gipfel ueber den Tiefen %.2f dB (6 dB), %.2f dB (12 dB), %.2f dB (18 dB), %.2f dB (24 dB, bei %.0f Hz, am Filter gemessen %.2f dB)\n",
                     peakDb[0], peakDb[1], peakDb[2], peakDb[3], peakHz[3], measured);
        check (peakDb[3] > 11.0 && peakDb[3] < 11.4 && std::fabs (measured - peakDb[3]) < 0.05, "Saettigung 0: der Resonanzgipfel am 24-dB-Abgriff liegt bei 11,2 dB");
        check (peakDb[0] < 19.0 && peakDb[0] > peakDb[1] && peakDb[1] > peakDb[2] && peakDb[2] > peakDb[3], "Saettigung 0: an den flacheren Abgriffen ist der Gipfel hoeher, hoechstens 18,8 dB");
    }

    // 9) s = 0: ein Durchlauf des Loesers ist schon exakt (drei Durchlaeufe ergeben dasselbe)
    {
        LadderFilter one, three; one.setIterations (1); three.setIterations (3); one.setSaturation (0.0); three.setSaturation (0.0);
        std::mt19937 rng (11); std::uniform_real_distribution<double> d (-1.0, 1.0);
        bool same = true;
        for (int i = 0; i < 100000 && same; ++i)
        {
            const double x = 3.0 * d (rng), g = LadderFilter::coefficient (2500.0, fs);
            same = one.process (x, g, 2.2) == three.process (x, g, 2.2);
        }
        check (same, "Saettigung 0: Solver Fast und Precise liefern dasselbe");
    }

    // 10) jede Saettigung mit ihrer groessten Rueckkopplung: nach einem kraeftigen Stoss bleibt die Amplitude begrenzt,
    //     und unterhalb der Schwelle (k < 4) klingt das Filter aus
    {
        bool bounded = true, decays = true;
        for (double s : { 0.0, 0.25, 0.5, 0.75, 0.83, 0.85, 0.9, 0.95, 0.99, 1.0 })
            for (double fc : { 200.0, 3000.0, 15000.0 })
            {
                LadderFilter lf; lf.setIterations (2); lf.setSaturation (s);
                const double k = LadderFilter::maxFeedback (s), g = LadderFilter::coefficient (fc, fs);
                double peak = 0.0, tail = 0.0;
                const int n = (int) (3 * fs);
                for (int i = 0; i < n; ++i)
                {
                    const double y = lf.process (i < 200 ? 20.0 : 0.0, g, k);
                    if (! std::isfinite (y)) { bounded = false; break; }
                    if (i > 400) peak = std::fmax (peak, std::fabs (y));
                    if (i > n - (int) (0.2 * fs)) tail = std::fmax (tail, std::fabs (y));
                }
                if (peak > 30.0) bounded = false;
                if (k < 3.99 && tail > 1e-6) decays = false;
                if (fc == 3000.0)
                    std::printf ("Saettigung %3.0f %%, k = %.2f: Spitze nach dem Stoss %.3f, am Ende %.2e\n", 100 * s, k, peak, tail);
            }
        check (bounded, "groesste Rueckkopplung jeder Saettigung: Amplitude bleibt begrenzt");
        check (decays, "unterhalb der Schwelle klingt das Filter aus");
    }

    // 11) Saettigung im laufenden Ton verstellen (in 20 ms von 100 auf 0 % und zurueck): kein Sprung
    {
        LadderFilter lf; lf.setIterations (2);
        const double g = LadderFilter::coefficient (1500.0, fs);
        double s = 1.0, prev = 0.0, worst = 0.0, ownStep = 0.0;
        for (int i = 0; i < (int) fs; ++i)
        {
            const double target = (i / (int) (0.1 * fs)) % 2 ? 0.0 : 1.0;
            s += (target - s) / (0.005 * fs);
            lf.setSaturation (s);
            const double y = lf.process (1.5 * std::sin (2 * PI * 220.0 * i / fs), g, LadderFilter::maxFeedback (s) * 0.6);
            if (i > 100) worst = std::fmax (worst, std::fabs (y - prev));
            prev = y;
        }
        {
            LadderFilter ref; ref.setIterations (2); ref.setSaturation (0.0);
            double p2 = 0.0;
            for (int i = 0; i < (int) fs; ++i)
            {
                const double y = ref.process (1.5 * std::sin (2 * PI * 220.0 * i / fs), g, 1.5);
                if (i > 1000) ownStep = std::fmax (ownStep, std::fabs (y - p2));
                p2 = y;
            }
        }
        std::printf ("Saettigung verstellen: groesster Schritt %.5f (der Ton selbst linear: %.5f)\n", worst, ownStep);
        check (worst < 3.0 * ownStep, "Saettigung verstellen im laufenden Ton: kein Knacken");
    }

    // 12) Stresstest mit wechselnder Saettigung, alle Loeserdurchlaeufe, Pegel 40 (Drive am Anschlag sind rund 32)
    {
        bool finite = true; double peak = 0;
        for (int passes = 1; passes <= 3 && finite; ++passes)
        {
            LadderFilter lf; lf.setIterations (passes);
            std::mt19937 rng (43); std::uniform_real_distribution<double> d (-1.0, 1.0);
            for (int i = 0; i < 2000000; ++i)
            {
                const double s = (i / 7000) % 3 == 0 ? 0.0 : std::fabs (d (rng));
                lf.setSaturation (s);
                const double fc = (i / 500) % 2 ? 18000.0 : 30.0 + 80000.0 * std::fabs (d (rng)) * ((i / 9000) % 2);
                const double y = lf.process (40.0 * d (rng), LadderFilter::coefficient (fc, fs), LadderFilter::maxFeedback (s) * std::fabs (d (rng)));
                if (! std::isfinite (y)) { finite = false; break; }
                peak = std::fmax (peak, std::fabs (y));
            }
        }
        std::printf ("Stresstest mit wechselnder Saettigung (1 bis 3 Durchlaeufe): Spitze %.2f\n", peak);
        check (finite && peak < 400.0, "bleibt auch linear unter Extrembedingungen endlich und begrenzt");
    }

    // 13) die Kennlinie begrenzt bei jeder Saettigung ueber 0: volle Rueckkopplung 4,3 (mehr, als der Regler zulaesst)
    //     und ein Dauerton mit Pegel 30 bleiben begrenzt. Das Filter mit s ist das volle Filter bei kleinerem Pegel:
    //     ein Ton mit Pegel 1 bei s = 0,25 ergibt dasselbe wie Pegel 0,5 bei s = 1, mal 2.
    {
        bool bounded = true; double worstPeak = 0.0;
        for (double s : { 0.02, 0.1, 0.5, 0.84, 0.9, 0.99 })
            for (double fc : { 150.0, 2000.0, 12000.0 })
            {
                LadderFilter lf; lf.setIterations (2); lf.setSaturation (s);
                const double g = LadderFilter::coefficient (fc, fs);
                double peak = 0.0;
                for (int i = 0; i < (int) (2 * fs); ++i)
                {
                    const double y = lf.process (30.0 * std::sin (2 * PI * 0.31 * fc * i / fs), g, 4.3);
                    if (! std::isfinite (y)) { bounded = false; break; }
                    peak = std::fmax (peak, std::fabs (y));
                }
                worstPeak = std::fmax (worstPeak, peak * std::sqrt (s));
            }
        std::printf ("Rueckkopplung 4,3 bei jeder Saettigung, Pegel 30: groesste Spitze mal Wurzel(s) %.2f\n", worstPeak);
        check (bounded && worstPeak < 40.0, "die Kennlinie begrenzt bei jeder Saettigung ueber 0");

        LadderFilter a, b; a.setIterations (2); b.setIterations (2); a.setSaturation (0.25);
        const double g = LadderFilter::coefficient (900.0, fs);
        double diff = 0.0;
        for (int i = 0; i < 100000; ++i)
        {
            const double x = std::sin (2 * PI * 300.0 * i / fs);
            diff = std::fmax (diff, std::fabs (a.process (x, g, 3.0) - 2.0 * b.process (0.5 * x, g, 3.0)));
        }
        std::printf ("Saettigung 25 %% gegen volles Filter mit halbem Pegel: Abweichung %.2e\n", diff);
        check (diff < 1e-12, "Saettigung s entspricht dem vollen Filter mit Pegel mal Wurzel(s)");
    }

    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
