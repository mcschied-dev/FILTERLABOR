// Test der Saettigungsstufe:  g++ -O2 -std=c++17 tests/fattener_test.cpp -o fattener_test && ./fattener_test
#include "../Source/Fattener.h"
#include <cstdio>
#include <vector>

int main()
{
    const double fs = 192000.0; const int n = (int) fs;
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; };

    // Testsignal: Saegezahn-Akkord mit an- und abschwellendem Pegel
    auto make = [&] (float level) {
        std::vector<float> v ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / fs;
            double s = 0; for (double f : { 110.0, 164.8, 220.0 }) s += 2.0 * (f * t - std::floor (f * t)) - 1.0;
            v[(size_t) i] = (float) (level * s / 3.0 * (0.5 + 0.5 * std::sin (6.283 * 2.0 * t)));
        }
        return v;
    };
    auto run = [&] (float fat, float color, float level, double& rms, double& peak, bool& finite, float* act = nullptr) {
        auto l = make (level), r = l; const auto dry = l;
        Fattener f; f.setParams (fat, color); f.prepare (fs);
        for (int pos = 0; pos < n; pos += 512) f.process (l.data() + pos, r.data() + pos, std::min (512, n - pos));
        rms = 0; peak = 0; finite = true; bool same = true;
        for (int i = n / 4; i < n; ++i) { const double y = l[(size_t) i]; if (! std::isfinite (y)) finite = false; rms += y * y; peak = std::fmax (peak, std::fabs (y)); same = same && l[(size_t) i] == dry[(size_t) i]; }
        rms = std::sqrt (rms / (n * 0.75));
        if (act) *act = f.activity();
        return same;
    };

    double rms, peak; bool finite;
    check (run (0.0f, 0.5f, 0.5f, rms, peak, finite), "Fett = 0 laesst das Signal bitgenau durch");

    double last = 0; bool rising = true, bounded = true, ok = true;
    for (float fat : { 0.0f, 0.1f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        float act = 0; run (fat, 0.3f, 0.4f, rms, peak, finite, &act);
        std::printf ("Fett %.2f: RMS %.3f  Spitze %.3f  Begrenzer %.2f\n", fat, rms, peak, act);
        rising = rising && rms > last * 1.02; last = rms; bounded = bounded && peak <= Fattener::ceiling + 1e-4; ok = ok && finite;
    }
    check (rising, "Lautheit steigt mit Fett");
    check (bounded, "Ausgang bleibt unter der Obergrenze");
    check (ok, "keine NaN");

    run (1.0f, 1.0f, 30.0f, rms, peak, finite);
    check (finite && peak <= Fattener::ceiling + 1e-4, "extremer Eingangspegel bleibt begrenzt");

    double rmsDark, rmsBright; run (0.6f, 0.0f, 0.4f, rmsDark, peak, finite); run (0.6f, 1.0f, 0.4f, rmsBright, peak, finite);
    std::printf ("Farbe 0: RMS %.3f, Farbe 1: RMS %.3f\n", rmsDark, rmsBright);
    check (std::fabs (rmsBright - rmsDark) > 0.002, "Farbe veraendert das Ergebnis");

    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
