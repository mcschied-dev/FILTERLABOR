// Test des Halls:  g++ -O2 -std=c++17 tests/reverb_test.cpp -o reverb_test && ./reverb_test
// Gemessen wird, was sich ohne Ohren pruefen laesst: Nachhallzeit, Daempfung, Pegel, Stabilitaet, Stereo, Halten, Shimmer.
#include "../Source/Reverb.h"
#include <chrono>
#include <cstdio>
#include <vector>

int main()
{
    const double fs = 48000.0;
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; };

    uint32_t seed = 12345u;
    auto white = [&] { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return (float) (seed >> 8) * (2.0f / 16777216.0f) - 1.0f; };

    struct Run { std::vector<float> l, r; bool finite = true; double peak = 0.0; };
    // input (n, links/rechts) liefert den Eingang, change (n, Parameter) darf die Parameter im Lauf aendern
    auto render = [&] (ReverbParams p, double seconds, auto&& input, auto&& change) {
        Reverb rev; rev.prepare (fs);
        Run out; const long total = (long) (seconds * fs);
        out.l.resize ((size_t) total); out.r.resize ((size_t) total);
        std::vector<float> l (256), r (256);
        for (long pos = 0; pos < total; pos += 256)
        {
            const int len = (int) std::min<long> (256, total - pos);
            change (pos, p);
            for (int i = 0; i < len; ++i) input (pos + i, l[(size_t) i], r[(size_t) i]);
            rev.process (l.data(), r.data(), len, p);
            for (int i = 0; i < len; ++i)
            {
                out.l[(size_t) (pos + i)] = l[(size_t) i]; out.r[(size_t) (pos + i)] = r[(size_t) i];
                if (! std::isfinite (l[(size_t) i]) || ! std::isfinite (r[(size_t) i])) out.finite = false;
                out.peak = std::fmax (out.peak, std::fmax (std::fabs ((double) l[(size_t) i]), std::fabs ((double) r[(size_t) i])));
            }
        }
        return out;
    };
    auto keep = [] (long, ReverbParams&) {};
    auto rms = [] (const std::vector<float>& x, double from, double to, double rate) {
        double s = 0; long n = 0;
        for (long i = (long) (from * rate); i < (long) (to * rate) && i < (long) x.size(); ++i) { s += (double) x[(size_t) i] * x[(size_t) i]; ++n; }
        return std::sqrt (s / (double) std::max<long> (1, n));
    };
    auto dB = [] (double v) { return 20.0 * std::log10 (std::fmax (v, 1e-12)); };

    // Nachhallzeit aus der rueckwaerts aufsummierten Energie (Schroeder), Gerade zwischen -5 und -35 dB
    auto measureT60 = [&] (const std::vector<float>& x, double startSeconds, double span = 30.0) {
        const long start = (long) (startSeconds * fs), n = (long) x.size();
        std::vector<double> energy ((size_t) (n - start + 1), 0.0);
        for (long i = n - 1; i >= start; --i) energy[(size_t) (i - start)] = energy[(size_t) (i - start + 1)] + (double) x[(size_t) i] * x[(size_t) i];
        const double e0 = energy[0];
        double t5 = -1, t35 = -1;
        for (long i = 0; i < n - start; ++i)
        {
            const double level = 10.0 * std::log10 (energy[(size_t) i] / e0 + 1e-30);
            if (t5 < 0 && level <= -5.0) t5 = (double) i / fs;
            if (t35 < 0 && level <= -5.0 - span) { t35 = (double) i / fs; break; }
        }
        return (t5 >= 0 && t35 > t5) ? (60.0 / span) * (t35 - t5) : -1.0;
    };

    ReverbParams base;
    base.mix = 1.0f; base.mode = Reverb::hall; base.decay = 4.0f; base.size = 1.0f; base.preDelayMs = 0.0f;
    base.dampHz = 20000.0f; base.lowCutHz = 5.0f; base.mod = 0.0f; base.shimmer = 0.0f;

    // 1. Mix 0: das Signal laeuft bitgenau durch
    {
        ReverbParams p = base; p.mix = 0.0f;
        std::vector<float> ref;
        auto out = render (p, 2.0, [&] (long, float& l, float& r) { l = white(); r = white(); ref.push_back (l); ref.push_back (r); }, keep);
        bool same = true;
        for (size_t i = 0; i < out.l.size(); ++i) if (out.l[i] != ref[2 * i] || out.r[i] != ref[2 * i + 1]) same = false;
        check (same, "Mix 0: bitgenau durchgereicht");
    }

    // 2. Nachhallzeit: Rauschstoss von 50 ms, dann den Abfall messen
    auto burst = [&] (long n, float& l, float& r) { l = r = 0.0f; if (n < (long) (0.05 * fs)) { l = white(); r = white(); } };
    {
        bool ok = true;
        static const char* modes[] = { "Raum", "Halle", "Platte", "Weite" };
        for (int mode = 0; mode < Reverb::numModes; ++mode)
            for (float t : { 1.5f, 6.0f })
            {
                ReverbParams p = base; p.mode = mode; p.decay = t;
                auto out = render (p, t * 1.6 + 1.0, burst, keep);
                const double got = measureT60 (out.l, 0.3);
                std::printf ("%-7s Nachhallzeit eingestellt %4.1f s, gemessen %5.2f s (%+.0f %%)\n", modes[mode], t, got, 100.0 * (got / t - 1.0));
                if (got < 0.9 * t || got > 1.1 * t) ok = false;
            }
        check (ok, "Nachhallzeit: die gemessene stimmt auf 10 % mit der eingestellten");
    }

    // 3. Daempfung: Hoehen klingen schneller ab, und zwar so schnell wie berechnet
    {
        ReverbParams p = base; p.decay = 6.0f; p.dampHz = 2000.0f; p.lowCutHz = 5.0f;
        // Tonstoss von 0,2 s mit weichen Flanken, gemessen wird direkt ab seinem Ende ueber 20 dB
        auto shapedTone = [&] (double hz, long n) {
            const double t = (double) n / (0.2 * fs);
            return t >= 1.0 ? 0.0f : (float) (0.5 * std::sin (3.141592653589793 * t) * std::sin (3.141592653589793 * t) * std::sin (6.283185307179586 * hz * (double) n / fs));
        };
        auto toneBurst = [&] (const ReverbParams& q, double hz) {
            return render (q, 10.0, [&, hz] (long n, float& l, float& r) { l = r = shapedTone (hz, n); }, keep);
        };
        const double low = measureT60 (toneBurst (p, 400.0).l, 0.2, 20.0), high = measureT60 (toneBurst (p, 5000.0).l, 0.2, 20.0);
        const double lowCalc = Reverb::decayAt (p, 400.0, fs), highCalc = Reverb::decayAt (p, 5000.0, fs);
        std::printf ("Daempfung ab 2 kHz: 400 Hz klingt %.2f s (berechnet %.2f), 5 kHz klingt %.2f s (berechnet %.2f)\n", low, lowCalc, high, highCalc);
        check (high < 0.5 * low, "Daempfung: Hoehen klingen deutlich schneller ab");
        check (std::fabs (low / lowCalc - 1.0) < 0.2 && std::fabs (high / highCalc - 1.0) < 0.3, "Daempfung: gemessen wie berechnet (Kurve der Anzeige stimmt)");

        ReverbParams q = base; q.decay = 6.0f; q.lowCutHz = 300.0f;
        const double bassTime = measureT60 (toneBurst (q, 60.0).l, 0.2, 20.0), bassCalc = Reverb::decayAt (q, 60.0, fs);
        std::printf ("Tiefen ab 300 Hz gedaempft: 60 Hz klingt %.2f s (berechnet %.2f)\n", bassTime, bassCalc);
        // so kurze Zeiten liegen in der Groessenordnung des Tonstosses selbst, deshalb nur die Groessenordnung
        check (bassTime > 0.0 && bassTime < 0.6 && bassTime / bassCalc > 0.5 && bassTime / bassCalc < 2.0, "Daempfung: Tiefen klingen schneller ab, wie berechnet");
    }

    // 4. Pegel bei stehendem Eingang: der Hall ist bei kurzer und langer Nachhallzeit etwa gleich laut
    {
        auto noise = [&] (long, float& l, float& r) { l = 0.25f * white(); r = 0.25f * white(); };
        const double dry = 0.25 / std::sqrt (3.0);
        ReverbParams a = base; a.decay = 1.0f;
        ReverbParams b = base; b.decay = 30.0f;
        const double shortLevel = rms (render (a, 12.0, noise, keep).l, 8.0, 12.0, fs), longLevel = rms (render (b, 90.0, noise, keep).l, 80.0, 90.0, fs);
        std::printf ("Stehendes Rauschen: Hall bei 1 s %.1f dB, bei 30 s %.1f dB (trocken %.1f dB)\n", dB (shortLevel), dB (longLevel), dB (dry));
        check (std::fabs (dB (shortLevel) - dB (dry)) < 1.5 && std::fabs (dB (longLevel) - dB (dry)) < 1.5, "Pegel: Hall bleibt bei jeder Nachhallzeit auf 1,5 dB am Eingangspegel");
    }

    // 5. Stabilitaet: alles auf Anschlag, lange Laufzeit
    {
        bool ok = true; double worst = 0.0;
        for (int mode = 0; mode < Reverb::numModes; ++mode)
            for (int pitch = 0; pitch < Reverb::numPitches; ++pitch)
            {
                ReverbParams p = base; p.mode = mode; p.pitch = pitch; p.decay = 60.0f; p.size = 2.5f; p.mod = 1.0f; p.shimmer = 1.0f; p.dampHz = 16000.0f; p.mix = 0.5f;
                auto out = render (p, 40.0, [&] (long n, float& l, float& r) {
                    l = 0.25f * white() + 0.25f * (float) std::sin (6.283185307179586 * 110.0 * (double) n / fs); r = 0.25f * white(); }, keep);
                worst = std::fmax (worst, out.peak);
                if (! out.finite || out.peak > 4.0) ok = false;
            }
        std::printf ("Anschlag (60 s, Shimmer 100 %%, alle Arten und Intervalle): hoechste Spitze %.2f bei Eingang bis 0,5\n", worst);
        check (ok, "Stabilitaet: bleibt bei Extremwerten endlich und begrenzt");
    }

    // 6. Halten: der Hall bleibt stehen, neuer Eingang kommt nicht hinein
    {
        ReverbParams p = base; p.decay = 3.0f; p.dampHz = 5000.0f; p.lowCutHz = 100.0f; p.mod = 0.5f;
        auto out = render (p, 40.0,
            [&] (long n, float& l, float& r) { l = r = 0.0f; if (n < (long) (4.0 * fs)) { l = 0.3f * white(); r = 0.3f * white(); } else if (n > (long) (25.0 * fs)) l = r = 0.0f; },
            [&] (long n, ReverbParams& q) { q.freeze = n >= (long) (4.0 * fs); });
        const double early = rms (out.l, 6.0, 8.0, fs), late = rms (out.l, 36.0, 38.0, fs);
        std::printf ("Halten: Pegel nach 2 s %.1f dB, nach 32 s %.1f dB\n", dB (early), dB (late));
        check (early > 0.01 && std::fabs (dB (late) - dB (early)) < 1.5, "Halten: der Hall steht (Abweichung unter 1,5 dB in 30 s)");

        auto shut = render (p, 16.0,
            [&] (long n, float& l, float& r) { l = r = (n < (long) (4.0 * fs) || n > (long) (8.0 * fs)) ? 0.3f * white() : 0.0f; },
            [&] (long n, ReverbParams& q) { q.freeze = n >= (long) (4.0 * fs); });
        const double before = rms (shut.l, 6.0, 8.0, fs), during = rms (shut.l, 12.0, 16.0, fs);
        std::printf ("Halten: Pegel ohne neuen Eingang %.1f dB, mit neuem Eingang %.1f dB\n", dB (before), dB (during));
        check (std::fabs (dB (during) - dB (before)) < 1.0, "Halten: neuer Eingang kommt nicht in den stehenden Hall");
    }

    // 7. Stereo: aus einem Mono-Eingang wird ein breiter Hall, bei Breite 0 bleibt er mono
    {
        auto monoNoise = [&] (long, float& l, float& r) { l = r = 0.25f * white(); };
        auto correlation = [] (const Run& o, long from) {
            double ll = 0, rr = 0, lr = 0;
            for (size_t i = (size_t) from; i < o.l.size(); ++i) { ll += (double) o.l[i] * o.l[i]; rr += (double) o.r[i] * o.r[i]; lr += (double) o.l[i] * o.r[i]; }
            return lr / std::sqrt (ll * rr + 1e-30);
        };
        ReverbParams p = base;
        const double wide = correlation (render (p, 10.0, monoNoise, keep), (long) (4.0 * fs));
        p.width = 0.0f;
        const double narrow = correlation (render (p, 10.0, monoNoise, keep), (long) (4.0 * fs));
        std::printf ("Stereo: Korrelation links/rechts bei Breite 1: %+.2f, bei Breite 0: %+.3f\n", wide, narrow);
        check (std::fabs (wide) < 0.3, "Stereo: bei voller Breite sind links und rechts unabhaengig");
        check (narrow > 0.999, "Stereo: Breite 0 ist mono");
    }

    // 8. Shimmer: aus 220 Hz wird die Oktave 440 Hz, bei Quinte 329,6 Hz
    {
        auto toneAt = [&] (const std::vector<float>& x, double hz, double from) {
            double re = 0, im = 0, wsum = 0; const long start = (long) (from * fs), n = (long) x.size() - start;
            for (long i = 0; i < n; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) i / (double) n), ph = 6.283185307179586 * hz * (double) i / fs;
                re += w * x[(size_t) (start + i)] * std::cos (ph); im -= w * x[(size_t) (start + i)] * std::sin (ph); wsum += w;
            }
            return 2.0 * std::sqrt (re * re + im * im) / wsum;
        };
        auto sine = [&] (long n, float& l, float& r) { l = r = (float) (0.3 * std::sin (6.283185307179586 * 220.0 * (double) n / fs)); };
        ReverbParams p = base; p.decay = 8.0f; p.dampHz = 8000.0f;
        const double plain = toneAt (render (p, 20.0, sine, keep).l, 440.0, 12.0);
        p.shimmer = 0.7f;
        const double octave = toneAt (render (p, 20.0, sine, keep).l, 440.0, 12.0);
        p.pitch = Reverb::fifthUp;
        const double fifth = toneAt (render (p, 20.0, sine, keep).l, 220.0 * Reverb::pitchRatio (Reverb::fifthUp), 12.0);
        p.pitch = Reverb::octaveDown;
        const double below = toneAt (render (p, 20.0, sine, keep).l, 110.0, 12.0);
        std::printf ("Shimmer aus 220 Hz: bei 440 Hz ohne %.5f, mit Oktave %.4f, Quinte bei 329,6 Hz %.4f, Oktave tiefer bei 110 Hz %.4f\n", plain, octave, fifth, below);
        check (octave > 20.0 * plain + 0.002 && fifth > 0.002 && below > 0.002, "Shimmer: der versetzte Ton entsteht im Hall");
    }

    // 9. Ausklang: nach dem Ende wirklich still, und danach wieder bitgenau
    {
        ReverbParams p = base; p.decay = 1.0f; p.mix = 0.5f;
        auto out = render (p, 30.0, burst, [&] (long n, ReverbParams& q) { q.mix = n < (long) (20.0 * fs) ? 0.5f : 0.0f; });
        const double rest = rms (out.l, 15.0, 20.0, fs);
        bool exact = true;
        for (size_t i = (size_t) (25.0 * fs); i < out.l.size(); ++i) if (out.l[i] != 0.0f || out.r[i] != 0.0f) exact = false;
        std::printf ("Ausklang bei 1 s Nachhallzeit: Rest nach 15 s %.1f dB\n", dB (rest));
        check (rest < 1e-6 && exact, "Ausklang: der Hall verstummt, danach ist der Ausgang exakt still");
    }

    // 10. Gleichanteil: ein Versatz am Eingang bleibt nicht im Hall stehen
    {
        ReverbParams p = base; p.lowCutHz = 80.0f;
        auto out = render (p, 12.0, [&] (long, float& l, float& r) { l = r = 0.5f; }, keep);
        double mean = 0; long n = 0;
        for (size_t i = (size_t) (8.0 * fs); i < out.l.size(); ++i) { mean += out.l[i] + out.r[i]; n += 2; }
        mean /= (double) n;
        std::printf ("Gleichanteil 0,5 am Eingang: im Hall bleiben %.5f\n", mean);
        check (std::fabs (mean) < 0.01, "Gleichanteil: wird nicht aufgeschaukelt");
    }

    // 11. Rechenzeit
    {
        Reverb rev; rev.prepare (fs);
        ReverbParams p = base; p.shimmer = 0.5f; p.mod = 0.5f; p.mode = Reverb::wide;
        std::vector<float> l (512), r (512);
        const auto t0 = std::chrono::steady_clock::now();
        const long total = (long) (20.0 * fs);
        for (long pos = 0; pos < total; pos += 512)
        {
            for (auto& v : l) v = 0.2f * white();
            for (auto& v : r) v = 0.2f * white();
            rev.process (l.data(), r.data(), 512, p);
        }
        const double ns = std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / (double) total;
        std::printf ("Rechenzeit (Weite, Shimmer): %.0f ns je Sample bei 48 kHz, das sind %.2f %% eines Kerns\n", ns, ns * fs * 1e-7);
        check (ns * fs * 1e-9 < 0.1, "Rechenzeit: unter 10 % eines Kerns");
    }

    // 12. Zweites Signal mit eigenem Hallanteil (die Fundklaenge)
    {
        struct Both { std::vector<float> l, r; };
        // input (n, Klang links/rechts, zweites Signal links/rechts), share (n) ist der Hallanteil des zweiten Signals
        auto renderBoth = [&] (ReverbParams p, double seconds, auto&& input, auto&& share) {
            Reverb rev; rev.prepare (fs);
            Both out; const long total = (long) (seconds * fs);
            out.l.resize ((size_t) total); out.r.resize ((size_t) total);
            std::vector<float> l (256), r (256), el (256), er (256);
            for (long pos = 0; pos < total; pos += 256)
            {
                const int len = (int) std::min<long> (256, total - pos);
                for (int i = 0; i < len; ++i) input (pos + i, l[(size_t) i], r[(size_t) i], el[(size_t) i], er[(size_t) i]);
                rev.process (l.data(), r.data(), el.data(), er.data(), share (pos), len, p);
                for (int i = 0; i < len; ++i) { out.l[(size_t) (pos + i)] = l[(size_t) i]; out.r[(size_t) (pos + i)] = r[(size_t) i]; }
            }
            return out;
        };
        auto maxDiff = [] (const std::vector<float>& a, const std::vector<float>& b, double from, double rate) {
            double d = 0.0;
            for (size_t i = (size_t) (from * rate); i < a.size() && i < b.size(); ++i) d = std::fmax (d, std::fabs ((double) a[i] - (double) b[i]));
            return d;
        };
        auto burst = [&] (long n) { return n >= (long) fs && n < (long) (1.5 * fs) ? 0.3f * white() : 0.0f; };       // Rauschen von 1,0 bis 1,5 s

        // a) beide Anteile 0: Klang plus zweites Signal, bitgenau
        {
            ReverbParams p = base; p.mix = 0.0f;
            std::vector<float> ref;
            auto out = renderBoth (p, 1.0, [&] (long, float& l, float& r, float& el, float& er) { l = white(); r = white(); el = white(); er = white(); ref.push_back (l + el); ref.push_back (r + er); },
                                   [] (long) { return 0.0f; });
            bool same = true;
            for (size_t i = 0; i < out.l.size(); ++i) if (out.l[i] != ref[2 * i] || out.r[i] != ref[2 * i + 1]) same = false;
            check (same, "zweites Signal: bei Mix 0 und Anteil 0 kommt es bitgenau trocken dazu");
        }

        // b) Mix 0, Anteil 100 %, das zweite Signal schweigt: der Klang bleibt unberuehrt
        {
            ReverbParams p = base; p.mix = 0.0f;
            std::vector<float> ref;
            auto out = renderBoth (p, 2.0, [&] (long, float& l, float& r, float& el, float& er) { l = white(); r = white(); el = er = 0.0f; ref.push_back (l); },
                                   [] (long) { return 1.0f; });
            double d = 0.0;
            for (size_t i = 0; i < out.l.size(); ++i) d = std::fmax (d, std::fabs ((double) out.l[i] - (double) ref[i]));
            std::printf ("Mix 0, Anteil 100 %%, zweites Signal still: groesste Abweichung des Klangs %.2e\n", d);
            check (d < 1e-7, "zweites Signal: der Klang selbst laeuft bei Mix 0 nicht in den Hall");
        }

        // c) Mix 0: der Nachhall des zweiten Signals haengt nur an seinem Anteil
        double tail50 = 0.0;
        {
            ReverbParams p = base; p.mix = 0.0f;
            auto in = [&] (long n, float& l, float& r, float& el, float& er) { l = r = 0.0f; el = er = burst (n); };
            seed = 777u; auto dry  = renderBoth (p, 4.0, in, [] (long) { return 0.0f; });
            seed = 777u; auto half = renderBoth (p, 4.0, in, [] (long) { return 0.5f; });
            seed = 777u; auto quarter = renderBoth (p, 4.0, in, [] (long) { return 0.25f; });
            const double tailDry = rms (dry.l, 1.6, 2.6, fs);
            tail50 = rms (half.l, 1.6, 2.6, fs);
            const double tail25 = rms (quarter.l, 1.6, 2.6, fs);
            const double during0 = rms (dry.l, 1.1, 1.5, fs), during50 = rms (half.l, 1.1, 1.3, fs);
            std::printf ("Rauschen von 0,5 s als zweites Signal, Mix 0: Nachhall bei Anteil 0 %.1f dB, 25 %% %.1f dB, 50 %% %.1f dB (waehrend: %.1f und %.1f dB)\n",
                         dB (tailDry), dB (tail25), dB (tail50), dB (during0), dB (during50));
            check (tailDry == 0.0, "zweites Signal: Anteil 0 hinterlaesst keinen Nachhall");
            check (tail50 > 1e-3, "zweites Signal: mit Anteil klingt es nach, auch wenn der Hall-Mix auf Aus steht");
            check (std::fabs (dB (tail50) - dB (tail25) - 6.02) < 0.3, "zweites Signal: halber Anteil, halber Nachhall (6 dB)");
        }

        // d) der Hall-Mix des Klangs aendert den Nachhall des zweiten Signals nicht
        {
            auto in = [&] (long n, float& l, float& r, float& el, float& er) { l = r = 0.0f; el = er = burst (n); };
            ReverbParams low = base; low.mix = 0.1f;
            ReverbParams high = base; high.mix = 0.9f;
            seed = 777u; auto a = renderBoth (low, 4.0, in, [] (long) { return 0.5f; });
            seed = 777u; auto b = renderBoth (high, 4.0, in, [] (long) { return 0.5f; });
            const double ta = rms (a.l, 1.6, 2.6, fs), tb = rms (b.l, 1.6, 2.6, fs);
            std::printf ("Anteil 50 %% bei Hall-Mix 10 %% und 90 %%: Nachhall %.2f und %.2f dB (bei Mix 0: %.2f dB)\n", dB (ta), dB (tb), dB (tail50));
            check (std::fabs (dB (ta) - dB (tail50)) < 0.3 && std::fabs (dB (tb) - dB (tail50)) < 0.3, "zweites Signal: sein Nachhall haengt nicht am Hall-Mix des Klangs");
        }

        // e) und umgekehrt: der Anteil des zweiten Signals aendert den Hall des Klangs nicht
        {
            auto in = [&] (long n, float& l, float& r, float& el, float& er) { l = r = burst (n); el = er = 0.0f; };
            ReverbParams p = base; p.mix = 0.3f;
            seed = 777u; auto plain = render (p, 4.0, [&] (long n, float& l, float& r) { l = r = burst (n); }, keep);
            seed = 777u; auto with = renderBoth (p, 4.0, in, [] (long) { return 0.8f; });
            const double d = maxDiff (plain.l, with.l, 1.0, fs);
            std::printf ("Klang mit Mix 30 %%, zweites Signal still mit Anteil 80 %%: Abweichung vom Hall ohne zweites Signal %.2e\n", d);
            check (d < 2e-4, "zweites Signal: der Hall des Klangs bleibt, wie er ohne es waere");
        }

        // f) gleicher Anteil fuer beide: dasselbe, als liefe die Summe durch den Hall
        {
            ReverbParams p = base; p.mix = 0.4f;
            seed = 4242u; auto sum = render (p, 3.0, [&] (long, float& l, float& r) { l = 0.2f * white() + 0.2f * white(); r = l; }, keep);
            seed = 4242u; auto split = renderBoth (p, 3.0, [&] (long, float& l, float& r, float& el, float& er) { l = r = 0.2f * white(); el = er = 0.2f * white(); },
                                                   [] (long) { return 0.4f; });
            const double d = maxDiff (sum.l, split.l, 1.0, fs);
            std::printf ("Mix 40 %% und Anteil 40 %%: Abweichung von der Summe durch den Hall %.2e\n", d);
            check (d < 2e-4, "zweites Signal: gleicher Anteil wie der Klang ergibt den Hall der Summe");
        }

        // g) Anteil 100 %: vom zweiten Signal kommt nichts mehr trocken (Knack bei 1 s, Vorverzoegerung 80 ms)
        {
            ReverbParams p = base; p.mix = 0.0f; p.preDelayMs = 80.0f;
            auto in = [&] (long n, float& l, float& r, float& el, float& er) { l = r = 0.0f; el = er = n == (long) fs ? 1.0f : 0.0f; };
            auto wet = renderBoth (p, 2.0, in, [] (long) { return 1.0f; });
            auto dry = renderBoth (p, 2.0, in, [] (long) { return 0.0f; });
            double early = 0.0, late = 0.0;
            for (long i = (long) fs; i < (long) (1.06 * fs); ++i) early = std::fmax (early, std::fabs ((double) wet.l[(size_t) i]));
            for (long i = (long) (1.08 * fs); i < (long) (2.0 * fs); ++i) late = std::fmax (late, std::fabs ((double) wet.l[(size_t) i]));
            std::printf ("Knack als zweites Signal: bei Anteil 0 kommt er mit %.2f an, bei 100 %% in den ersten 60 ms %.5f, danach bis %.4f\n",
                         (double) dry.l[(size_t) fs], early, late);
            check (dry.l[(size_t) fs] == 1.0f && early < 1e-3 && late > 1e-3, "zweites Signal: bei Anteil 100 % ist nur noch sein Hall zu hoeren");
        }

        // i) das zweite Signal faellt weg (kein Zeiger mehr), sein Anteil gilt weiter: der Nachhall klingt aus wie mit Zeiger,
        //    danach ruht der Hall, und der Klang laeuft wieder bitgenau durch
        {
            ReverbParams p = base; p.mix = 0.0f; p.decay = 1.5f;
            Reverb rev; rev.prepare (fs);
            Reverb ref; ref.prepare (fs);
            std::vector<float> l (256), r (256), el (256), er (256), l2 (256), r2 (256), dry (256);
            double tail = 0.0, tailRef = 0.0, lateDiff = 0.0; long count = 0;
            bool exact = true;
            seed = 99u;
            for (long pos = 0; pos < (long) (20.0 * fs); pos += 256)
            {
                for (int i = 0; i < 256; ++i)
                {
                    dry[(size_t) i] = l[(size_t) i] = r[(size_t) i] = l2[(size_t) i] = r2[(size_t) i] = 0.1f * white();
                    el[(size_t) i] = er[(size_t) i] = pos < (long) fs ? 0.3f * white() : 0.0f;
                }
                const bool live = pos < (long) fs;
                rev.process (l.data(), r.data(), live ? el.data() : nullptr, live ? er.data() : nullptr, 0.5f, 256, p);
                ref.process (l2.data(), r2.data(), el.data(), er.data(), 0.5f, 256, p);
                for (int i = 0; i < 256; ++i)
                {
                    const double a = (double) l[(size_t) i] - (double) dry[(size_t) i], b = (double) l2[(size_t) i] - (double) dry[(size_t) i];
                    if (pos >= (long) (1.1 * fs) && pos < (long) (2.1 * fs)) { tail += a * a; tailRef += b * b; ++count; }
                    if (pos >= (long) (1.1 * fs)) lateDiff = std::fmax (lateDiff, std::fabs (a - b));
                    if (pos >= (long) (15.0 * fs) && (l[(size_t) i] != dry[(size_t) i] || r[(size_t) i] != dry[(size_t) i])) exact = false;
                }
            }
            tail = std::sqrt (tail / (double) count); tailRef = std::sqrt (tailRef / (double) count);
            std::printf ("zweites Signal faellt nach 1 s weg, Anteil 50 %%: Nachhall danach %.2f dB, mit Zeiger %.2f dB, groesste Abweichung %.2e\n", dB (tail), dB (tailRef), lateDiff);
            check (tail > 1e-3 && lateDiff < 1e-6, "zweites Signal: faellt es weg, klingt sein Nachhall unveraendert aus");
            check (exact, "zweites Signal: ist der Nachhall verklungen, laeuft der Klang wieder bitgenau durch");
        }

        // h) Anteil im Lauf verstellen: kein Sprung, und nach dem Zudrehen endet der Hall in exakter Stille
        {
            ReverbParams p = base; p.mix = 0.0f; p.decay = 1.0f;
            auto in = [&] (long n, float& l, float& r, float& el, float& er) { l = r = 0.0f; el = er = n < (long) (3.0 * fs) ? 0.3f * std::sin (6.283185307f * 220.0f * (float) n / (float) fs) : 0.0f; };
            auto out = renderBoth (p, 30.0, in, [&] (long n) { return n < (long) fs ? 0.0f : (n < (long) (2.0 * fs) ? 1.0f : (n < (long) (3.0 * fs) ? 0.3f : 0.0f)); });
            double step = 0.0;
            for (size_t i = 1; i < (size_t) (2.9 * fs); ++i) step = std::fmax (step, std::fabs ((double) out.l[i] - (double) out.l[i - 1]));
            bool silent = true;
            for (size_t i = (size_t) (25.0 * fs); i < out.l.size(); ++i) if (out.l[i] != 0.0f || out.r[i] != 0.0f) silent = false;
            std::printf ("Sinus 220 Hz mit Amplitude 0,3, Anteil 0, 100 %%, 30 %%: groesster Schritt %.4f (der Sinus allein: 0,0086)\n", step);
            check (step < 0.02, "zweites Signal: Verstellen des Anteils knackt nicht");
            check (silent, "zweites Signal: nach dem Zudrehen endet der Hall in exakter Stille");
        }
    }

    // 13. Review vom 14.12.2026: nach verklungenem Hall kommt beim Umschalten nichts Altes zurueck,
    //     und der erste Block uebernimmt den Mix ohne Anlauf
    {
        std::printf ("\nUmschalten nach verklungenem Hall\n");
        auto burst = [&] (long n, float& l, float& r) { l = r = n < (long) fs ? 0.4f * (float) std::sin (6.283185307179586 * 330.0 * (double) n / fs) : 0.0f; };
        const long away = (long) (1.1 * fs), back = (long) (11.1 * fs);
        double worstMode = 0.0; int worstFrom = 0, worstVia = 0;
        for (int from = 0; from < Reverb::numModes; ++from)
            for (int via = 0; via < Reverb::numModes; ++via)
            {
                if (from == via) continue;
                ReverbParams p; p.mix = 1.0f; p.decay = 0.5f; p.mode = from;
                const auto out = render (p, 13.0, burst, [&] (long pos, ReverbParams& q) { q.mode = pos < away || pos >= back ? from : via; });
                double peak = 0.0;
                for (size_t i = (size_t) back; i < out.l.size(); ++i)
                    peak = std::fmax (peak, std::fmax (std::fabs ((double) out.l[i]), std::fabs ((double) out.r[i])));
                if (peak > worstMode) { worstMode = peak; worstFrom = from; worstVia = via; }
            }
        std::printf ("alle zwoelf Paare von Hallarten, 10 s Stille dazwischen: groesste Spitze nach dem Zurueckschalten %.2e (Art %d ueber %d)\n", worstMode, worstFrom, worstVia);
        check (worstMode < 1.0e-6, "Zurueckschalten auf eine Hallart bringt kein altes Audio wieder");

        ReverbParams s; s.mix = 1.0f; s.decay = 0.5f; s.shimmer = 0.6f;
        const auto shim = render (s, 13.0, burst, [&] (long pos, ReverbParams& q) { q.shimmer = pos < away || pos >= back ? 0.6f : 0.0f; });
        double peak = 0.0;
        for (size_t i = (size_t) back; i < shim.l.size(); ++i)
            peak = std::fmax (peak, std::fabs ((double) shim.l[i]));
        std::printf ("Shimmer aus und nach 10 s Stille wieder an: Spitze %.2e\n", peak);
        check (peak < 1.0e-6, "Shimmer wieder einschalten bringt kein altes Audio wieder");

        ReverbParams f; f.mix = 1.0f; f.preDelayMs = 250.0f;
        const auto start = render (f, 2.0, burst, keep);
        double early = 0.0, late = 0.0;
        for (size_t i = 0; i < (size_t) (0.2 * fs); ++i) early = std::fmax (early, std::fabs ((double) start.l[i]));
        for (size_t i = (size_t) (0.3 * fs); i < start.l.size(); ++i) late = std::fmax (late, std::fabs ((double) start.l[i]));
        std::printf ("Mix 100 %% und Vorverzoegerung 250 ms ab dem ersten Sample: Spitze in den ersten 200 ms %.2e, danach %.3f\n", early, late);
        check (early == 0.0 && late > 0.01, "erster Block: bei Mix 100 % kommt nichts Trockenes durch");
    }

    // --- 14. Platte mit voller Diffusion: der Speicher der Eingangs-Allpaesse darf nicht wachsen ---
    // Bei einem Koeffizienten von genau 1 sammelt der Allpass jeden Gleichanteil ohne Grenze. Nach zwei Minuten ist sein
    // Speicher so gross, dass ein leiser Ton nur noch in groben Stufen durchkommt. Verglichen wird deshalb die zehnte
    // Sekunde mit der letzten: ein eingeschwungener Hall gibt in beiden dasselbe aus (220 Hz, ganze Perioden je Sekunde).
    {
        ReverbParams p; p.mix = 1.0f; p.mode = Reverb::plate; p.diffusion = 1.0f; p.mod = 0.0f; p.decay = 1.0f;
        auto dc = [&] (long n, float& l, float& r) { l = r = 0.25f + 0.002f * (float) std::sin (6.283185307179586 * 220.0 * (double) n / fs); };
        const auto out = render (p, 120.0, dc, keep);
        const size_t second = (size_t) fs, end = out.l.size();
        double diff = 0.0, level = 0.0;
        for (size_t i = 0; i < second; ++i)
        {
            const double a = out.l[end - second + i], b = out.l[9 * second + i];
            diff = std::fmax (diff, std::fabs (a - b));
            level = std::fmax (level, std::fabs (a));
        }
        std::printf ("Platte, Diffusion 100 %%, zwei Minuten leiser Ton mit Gleichanteil: Pegel %.4f, groesster Unterschied zwischen Sekunde 10 und Sekunde 120: %.2e\n", level, diff);
        check (level > 0.0005 && diff < 2.0e-6, "Platte mit voller Diffusion: der Hall bleibt eingeschwungen, kein wachsender Speicher");
    }

    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
