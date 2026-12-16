// Test des Drone-Generators:  g++ -O2 -std=c++17 tests/drone_test.cpp -o drone_test && ./drone_test
#include "../Source/DroneEngine.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <vector>

int main()
{
    const double fs = 192000.0;
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; };

    // Ein langer Durchlauf im Steuertakt, auch für die langsamsten Übergänge.
    {
        drone::Ensemble e;
        bool smooth = true, held = true, base = true, score = true;
        int changes = 0;
        for (int mood = 0; mood < DroneEngine::numMoods; ++mood)
        {
            e.prepare (42u);
            drone::EnsembleParams p { true, 1.0f, 8.0f };
            const auto chord = DroneEngine::mood (mood);
            auto prev = chord;
            for (int i = 0; i < 60000; ++i)
            {
                auto notes = chord;
                const auto before = e.level;
                p.hold = i >= 1100 && i < 2300;
                e.advance (p, 0.005, mood, false, notes);
                if (p.hold) held &= notes == prev && e.level == before;
                for (int k = 0; k < 5; ++k)
                {
                    if (k < 3) base &= notes[k] == chord[k] && e.level[k] > 0;
                    if (notes[k] != prev[k])
                    {
                        ++changes;
                        smooth &= before[k] == 0 && e.level[k] == 0;
                    }
                    smooth &= e.level[k] >= 0 && e.level[k] <= 1
                           && (i == 0 || std::abs (e.level[k] - before[k]) < 0.01f);
                }
                prev = notes;
            }
            auto restored = chord;
            e.advance ({}, 0.01, mood, false, restored);
            base &= restored == chord && e.level == drone::Ensemble::Levels { 1, 1, 1, 1, 1 } && e.width == 1;
            for (int i = 0; i < 3000; ++i)
            {
                auto melody = chord;
                melody[4] = i % 20;
                auto before = melody;
                e.advance (p, 0.02, mood, true, melody);
                score &= melody == before;
            }
        }
        check (smooth && changes > 300, "Ensemble stimmt nur stumme Stimmen um und blendet kontinuierlich");
        check (held, "Halten friert Stimmenwechsel und Gewichtung ein");
        check (base && score, "Ensemble bewahrt Bordun, Fugen und Grundstellung");
        drone::Ensemble sparse, dense;
        auto notes = DroneEngine::mood (2);
        for (int i = 0; i < 400; ++i)
        {
            sparse.advance ({ true, 0, 8 }, 0.01, 2, false, notes);
            dense.advance ({ true, 1, 8 }, 0.01, 2, false, notes);
        }
        check (sparse.level[3] + sparse.level[4] < 0.001f && dense.level[3] > 0.6f && dense.level[4] > 0.6f,
               "Dichte bestimmt die Überlappung der beiden oberen Stimmen");
    }

    struct Result { double peak = 0, rms = 0, side = 0, rmsMin = 1e9, rmsMax = 0; bool finite = true; };
    auto run = [&] (DroneParams p, double seconds, double offAt = -1.0) {
        DroneEngine d; d.prepare (fs);
        std::vector<float> l (512), r (512);
        Result res; const long total = (long) (seconds * fs); double sum = 0, sumSide = 0, win = 0; long n = 0, winN = 0; double tail = 0;
        for (long pos = 0; pos < total; pos += 512)
        {
            if (offAt >= 0 && pos >= (long) (offAt * fs)) p.on = false;
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            d.process (l.data(), r.data(), 512, p);
            for (int i = 0; i < 512; ++i)
            {
                const double a = l[(size_t) i], b = r[(size_t) i];
                if (! std::isfinite (a) || ! std::isfinite (b)) res.finite = false;
                res.peak = std::fmax (res.peak, std::fmax (std::fabs (a), std::fabs (b)));
                if (pos > (long) (6 * fs) && (offAt < 0 || pos < (long) (offAt * fs)))
                {
                    sum += a * a; sumSide += (a - b) * (a - b); ++n; win += a * a; ++winN;
                    if (winN >= (long) fs) { const double w = std::sqrt (win / winN); res.rmsMin = std::fmin (res.rmsMin, w); res.rmsMax = std::fmax (res.rmsMax, w); win = 0; winN = 0; }
                }
                if (offAt >= 0 && pos > (long) ((offAt + 5.0) * fs)) tail = std::fmax (tail, std::fabs (a));
            }
        }
        res.rms = n ? std::sqrt (sum / n) : 0; res.side = n ? std::sqrt (sumSide / n) : 0;
        if (offAt >= 0) res.peak = tail;
        return res;
    };

    DroneParams p; p.on = true; p.cutoffHz = 900.0f; p.resonance = 0.5f;

    auto a = run (p, 40.0);
    std::printf ("Standard: Spitze %.3f  RMS %.3f  Seite %.3f  RMS je Sekunde %.3f bis %.3f\n", a.peak, a.rms, a.side, a.rmsMin, a.rmsMax);
    check (a.finite, "keine NaN");
    check (a.rms > 0.01 && a.peak < 1.0, "Pegel im sinnvollen Bereich");
    check (a.side > 0.1 * a.rms, "Stereobild vorhanden");
    check (a.rmsMax > 1.1 * a.rmsMin, "Pegel bewegt sich ueber die Zeit");

    DroneParams still = p; still.move = 0.0f;
    DroneParams wild = p; wild.move = 1.0f;
    auto s = run (still, 40.0), w = run (wild, 40.0);
    std::printf ("Bewegung 0: %.3f bis %.3f   Bewegung 1: %.3f bis %.3f\n", s.rmsMin, s.rmsMax, w.rmsMin, w.rmsMax);
    check (w.rmsMax / w.rmsMin > s.rmsMax / s.rmsMin, "mehr Bewegung ergibt mehr Schwankung");

    // Tempo: Weg, den der Pegel der Schicht "Grund" in 30 s zuruecklegt
    auto travel = [&] (float tempo) {
        DroneParams q = p; q.tempo = tempo;
        DroneEngine d; d.prepare (fs);
        std::vector<float> l (512), r (512);
        double path = 0, last = -1;
        for (long pos = 0; pos < (long) (30.0 * fs); pos += 512)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            d.process (l.data(), r.data(), 512, q);
            const double now = d.layerNow[1].load();
            if (last >= 0) path += std::fabs (now - last);
            last = now;
        }
        return path;
    };
    const double slow = travel (0.1f), normal = travel (1.0f), fast = travel (4.0f);
    std::printf ("Tempo 0.1: Weg %.4f   Tempo 1: %.4f   Tempo 4: %.4f\n", slow, normal, fast);
    check (slow > 0.0 && slow < 0.25 * normal && normal < 0.5 * fast, "Tempo macht die Bewegung langsamer und schneller");

    // sehr langsam: die Wanderer duerfen nicht stehen bleiben
    {
        DroneParams q = p; q.tempo = 0.1f; q.move = 0.0f;
        DroneEngine d; d.prepare (384000.0);
        std::vector<float> l (512), r (512);
        double first = -1, moved = 0;
        for (long pos = 0; pos < (long) (20.0 * 384000.0); pos += 512)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            d.process (l.data(), r.data(), 512, q);
            double sum = 0; for (auto& v : d.layerNow) sum += v.load();
            if (first < 0) first = sum;
            moved = std::fmax (moved, std::fabs (sum - first));
        }
        std::printf ("Tempo 0.1, Bewegung 0, 384 kHz: Pegelsumme aendert sich um %.6f\n", moved);
        check (moved > 1.0e-5, "auch beim langsamsten Tempo laeuft die Bewegung weiter");
    }

    // Schwebung: eine Schicht allein, alles andere steht still. Gemessen wird, wie stark der Pegel pulsiert
    auto flutter = [&] (float beat, float drift = 0.0f) {
        DroneParams q = p; q.beat = beat; q.move = 0.0f; q.tempo = drift > 0.0f ? 4.0f : 0.1f; q.driftCents = drift; q.noise = 0.0f; q.width = 0.0f;
        if (drift > 0.0f) q.layer = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
        q.filterMoveOct = 0.0f; q.cutoffHz = 6000.0f; q.resonance = 0.0f; q.layer = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
        DroneEngine d; d.prepare (fs);
        std::vector<float> l (512), r (512);
        const long window = (long) (0.1 * fs);
        double win = 0, lo = 1e9, hi = 0; long winN = 0;
        for (long pos = 0; pos < (long) (16.0 * fs); pos += 512)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            d.process (l.data(), r.data(), 512, q);
            if (pos < (long) (6.0 * fs)) continue;
            for (int i = 0; i < 512; ++i)
            {
                win += (double) l[(size_t) i] * l[(size_t) i];
                if (++winN >= window) { const double v = std::sqrt (win / winN); lo = std::fmin (lo, v); hi = std::fmax (hi, v); win = 0; winN = 0; }
            }
        }
        return hi / std::fmax (lo, 1e-9);
    };
    const double calm = flutter (0.0f), usual = flutter (1.0f), strong = flutter (3.0f);
    std::printf ("Schwebung 0: Pegel schwankt um Faktor %.3f   Schwebung 1: %.3f   Schwebung 3: %.3f\n", calm, usual, strong);
    check (calm < 1.1, "Schwebung 0: die beiden Oszillatoren einer Schicht stehen still zueinander");
    check (strong > 1.5 && usual > 1.2, "Schwebung laesst den Pegel pulsieren");
    const double drifting = flutter (0.0f, 30.0f);
    std::printf ("Schwebung 0 mit 30 Cent Drift und schnellem Tempo: Faktor %.3f\n", drifting);
    check (drifting < 1.25, "Schwebung 0: auch mit Drift bleiben die beiden Oszillatoren zusammen");

    // Bach: die Tabellen. Jeder Akkordton liegt in seiner Lage und gehoert zum Akkord
    {
        bool ranges = true, chordTones = true, melodyKept = true;
        for (const auto& f : bach::fugues)
            for (int mode : { (int) bach::chordsOnly, (int) bach::both })
                for (int u = 0; u < f.total; ++u)
                {
                    const double pos = u + 0.5;
                    const auto v = bach::voicing (f, pos, mode, DroneEngine::mood (1));
                    const auto& c = f.chords[bach::chordAt (f, pos)];
                    const unsigned all = bach::tones (c);
                    const int melody = 12 + f.melody[bach::noteAt (f, pos)].semitones;
                    if (v[0] < -16 || v[0] > -4 || v[1] != v[0] + 12 || bach::pitchClass (v[0]) != c.bass) ranges = false;
                    if (v[2] < 4 || v[2] > 16 || v[4] < 16 || v[4] > 28) ranges = false;
                    if (! (all & (1u << c.bass))) chordTones = false;
                    for (int i : { 2, 4 })
                        if (! (all & (1u << bach::pitchClass (v[(size_t) i])))) chordTones = false;
                    if (mode == bach::both) { if (v[3] != melody) melodyKept = false; }
                    else if (v[3] < 10 || v[3] > 22 || ! (all & (1u << bach::pitchClass (v[3])))) chordTones = false;
                }
        check (ranges, "Bach: Bass und Akkordtoene bleiben in ihrer Lage");
        check (chordTones, "Bach: alle Schichten spielen Toene des Akkords");
        check (melodyKept, "Bach: bei \"beides\" spielt die Schicht Hoch das Thema");
    }

    // Bach: die Schicht "Hoch" spielt das Thema der Kunst der Fuge in der richtigen Reihenfolge
    {
        const auto& f = bach::fugues[0];
        DroneParams q = p; q.fugue = 1; q.fugueMode = bach::melodyOnly; q.fugueCycle = 9.0f;
        DroneEngine d; d.prepare (fs);
        std::vector<float> l (512), r (512);
        std::vector<int> heard;
        int lastNote = 0;
        for (long pos = 0; pos < (long) (8.9 * fs); pos += 512)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            d.process (l.data(), r.data(), 512, q);
            const int note = d.fugueNoteNow.load();
            if (note != lastNote) { heard.push_back (d.intervalNow[3].load()); lastNote = note; }
        }
        bool same = (int) heard.size() == f.numNotes;
        for (int i = 0; same && i < f.numNotes; ++i)
            same = heard[(size_t) i] == 12 + f.melody[i].semitones;
        std::printf ("Kunst der Fuge: %d von %d Toenen gehoert, zuletzt Ton %d\n", (int) heard.size(), f.numNotes, lastNote);
        check (same, "Bach: Melodie folgt dem Thema Ton fuer Ton");
        check (d.intervalNow[0].load() == -12 && d.intervalNow[2].load() == 7, "Bach: unter der Melodie haelt die Stimmung den Bordun");
    }

    // Bach: der zweite Ton des Themas (Quinte, bei Grundton D das a mit 220 Hz) kommt auch wirklich so aus dem Ausgang
    {
        DroneParams q = p; q.fugue = 1; q.fugueMode = bach::melodyOnly; q.fugueCycle = 36.0f;      // eine Einheit je Sekunde
        q.wave = 3; q.beat = 0.0f; q.driftCents = 0.0f; q.move = 0.0f; q.noise = 0.0f; q.filterMoveOct = 0.0f;
        q.cutoffHz = 6000.0f; q.resonance = 0.0f; q.layer = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
        DroneEngine d; d.prepare (fs);
        std::vector<float> l (512), r (512);
        long crossings = 0, counted = 0; float before = 0.0f;
        for (long pos = 0; pos < (long) (7.5 * fs); pos += 512)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            d.process (l.data(), r.data(), 512, q);
            for (int i = 0; i < 512; ++i)
            {
                const long n = pos + i;
                if (n >= (long) (5.0 * fs) && n < (long) (7.0 * fs))
                {
                    if (before <= 0.0f && l[(size_t) i] > 0.0f) ++crossings;
                    ++counted;
                }
                before = l[(size_t) i];
            }
        }
        const double hz = (double) crossings * fs / (double) counted;
        std::printf ("Kunst der Fuge, zweiter Ton: gemessen %.1f Hz (erwartet 220)\n", hz);
        check (std::fabs (hz - 220.0) < 2.0, "Bach: Tonhoehe am Ausgang stimmt");
    }

    // Bach: alle Fugen mit Akkorden und Melodie, schneller Durchlauf
    {
        bool fine = true;
        for (int k = 1; k <= bach::numFugues; ++k)
        {
            DroneParams q = p; q.fugue = k; q.fugueMode = bach::both; q.fugueCycle = 8.0f;
            const auto res = run (q, 14.0);
            std::printf ("%-30s Spitze %.3f  RMS %.3f\n", bach::fugues[k - 1].name, res.peak, res.rms);
            if (! res.finite || res.peak >= 1.0 || res.rms < 0.01) fine = false;
        }
        check (fine, "Bach: alle Fugen laufen sauber durch");
    }

    // Binaural: nur das Sinuspaar, alle Schichten und das Rauschen stumm
    {
        const float delta = 6.0f;
        DroneParams q = p; q.binauralHz = delta; q.binauralGain = 0.25f; q.noise = 0.0f; q.layer = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        DroneEngine d; d.prepare (fs);
        std::vector<float> l (512), r (512);
        const long from = (long) (6.0 * fs), to = (long) (26.0 * fs), window = (long) (0.005 * fs);       // gut eine Periode je Fenster

        // Frequenz je Ohr ueber die Nulldurchgaenge, Pegel je Ohr, Pulsieren (Spitze je Fenster) je Ohr und in der Summe
        double prev[2] = { 0, 0 }, first[2] = { -1, -1 }, last[2] = { -1, -1 }, power[2] = { 0, 0 };
        long count[2] = { 0, 0 }, winN = 0;
        double win[3] = { 0, 0, 0 }, lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { 0, 0, 0 };
        for (long pos = 0; pos < to; pos += 512)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            d.process (l.data(), r.data(), 512, q);
            for (int i = 0; i < 512; ++i)
            {
                const long n = pos + i;
                const double y[2] = { l[(size_t) i], r[(size_t) i] };
                if (n >= from)
                {
                    for (int c = 0; c < 2; ++c)
                    {
                        if (prev[c] <= 0.0 && y[c] > 0.0)
                        {
                            const double t = (double) (n - 1) + prev[c] / (prev[c] - y[c]);
                            if (first[c] < 0.0) first[c] = t;
                            last[c] = t; ++count[c];
                        }
                        power[c] += y[c] * y[c];
                    }
                    win[0] = std::fmax (win[0], std::fabs (y[0])); win[1] = std::fmax (win[1], std::fabs (y[1])); win[2] = std::fmax (win[2], std::fabs (y[0] + y[1]));
                    if (++winN >= window)
                    {
                        for (int k = 0; k < 3; ++k) { lo[k] = std::fmin (lo[k], win[k]); hi[k] = std::fmax (hi[k], win[k]); win[k] = 0; }
                        winN = 0;
                    }
                }
                prev[0] = y[0]; prev[1] = y[1];
            }
        }
        const double fl = (double) (count[0] - 1) * fs / (last[0] - first[0]), fr = (double) (count[1] - 1) * fs / (last[1] - first[1]);
        const double carrier = DroneEngine::binauralCarrierHz (q.rootMidi);
        std::printf ("Binaural %.1f Hz: links %.4f Hz, rechts %.4f Hz, Differenz %.4f Hz, Traeger %.3f Hz\n", (double) delta, fl, fr, fr - fl, carrier);
        std::printf ("Binaural: Pegel links zu rechts %.3f dB, Pulsieren links %.3f, rechts %.3f, in der Summe beider Ohren %.1f\n",
                     10.0 * std::log10 (power[0] / power[1]), hi[0] / lo[0], hi[1] / lo[1], hi[2] / std::fmax (lo[2], 1e-9));
        check (std::fabs ((fr - fl) - delta) < 0.002, "Binaural: die Differenz der beiden Ohren stimmt auf 0,002 Hz");
        check (std::fabs (0.5 * (fl + fr) - carrier) < 0.002 && std::fabs (carrier - 293.665) < 0.01, "Binaural: der Traeger liegt mittig, bei Grundton D auf dem d' mit 293,66 Hz");
        check (std::fabs (10.0 * std::log10 (power[0] / power[1])) < 0.01, "Binaural: beide Ohren gleich laut");
        check (hi[0] / lo[0] < 1.005 && hi[1] / lo[1] < 1.005, "Binaural: je Ohr ein stehender Ton, keine Schwebung im einzelnen Kanal");
        check (hi[2] / std::fmax (lo[2], 1e-9) > 10.0, "Binaural: die Schwebung entsteht erst, wenn beide Ohren zusammenkommen");

        bool inRange = true;
        for (int midi = 24; midi <= 59; ++midi)
        {
            const double c = DroneEngine::binauralCarrierHz (midi);
            const double octaves = std::log2 (c / (440.0 * std::pow (2.0, (midi - 69) / 12.0)));
            if (c < 190.0 || c >= 380.0 || std::fabs (octaves - std::round (octaves)) > 1e-9) inRange = false;
        }
        check (inRange, "Binaural: der Traeger ist immer der Grundton, zwischen 190 und 380 Hz");

        DroneParams offParams = p; offParams.binauralHz = 0.3f; offParams.noise = 0.0f; offParams.layer = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        const auto silent = run (offParams, 8.0);
        check (silent.peak < 1e-6, "Binaural: unter 0,5 Hz ist das Paar aus");
    }

    // --- Tongeneratoren (DroneSources.h) ---
    {
        static const char* names[] = { "Klassisch", "Schwarm", "Obertoene", "Atem", "Chor", "Klangschale" };

        // rendert und behaelt die letzten Sekunden beider Kanaele; switchTo >= 0 schaltet bei switchAt die Quelle aller Schichten um
        auto capture = [&] (DroneParams q, double seconds, double keep, std::vector<float>& L, std::vector<float>& R,
                            int switchTo = -1, double switchAt = 0.0) {
            DroneEngine d; d.prepare (fs);
            std::vector<float> l (512), r (512);
            L.clear(); R.clear();
            for (long pos = 0; pos < (long) (seconds * fs); pos += 512)
            {
                if (switchTo >= 0 && pos >= (long) (switchAt * fs)) q.source = { switchTo, switchTo, switchTo, switchTo, switchTo };
                std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                d.process (l.data(), r.data(), 512, q);
                if (pos >= (long) ((seconds - keep) * fs)) { L.insert (L.end(), l.begin(), l.end()); R.insert (R.end(), r.begin(), r.end()); }
            }
        };
        // Amplitude einer Frequenz (Hann-Fenster ueber alles)
        auto tone = [&] (const std::vector<float>& x, double hz) {
            double re = 0, im = 0, wsum = 0; const double N = (double) x.size();
            for (size_t n = 0; n < x.size(); ++n)
            {
                const double w = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) n / N), ph = 6.283185307179586 * hz * (double) n / fs;
                re += w * x[n] * std::cos (ph); im -= w * x[n] * std::sin (ph); wsum += w;
            }
            return 2.0 * std::sqrt (re * re + im * im) / wsum;
        };
        auto rmsOf = [] (const std::vector<float>& x) { double s = 0; for (float v : x) s += (double) v * v; return std::sqrt (s / (double) x.size()); };

        // eine Schicht allein (Grund = Grundton), Filter weit offen, alles andere still
        DroneParams one = p; one.rootMidi = 45; one.mood = 0; one.noise = 0.0f; one.driftCents = 0.0f; one.move = 0.0f; one.tempo = 0.1f;
        one.cutoffHz = 9000.0f; one.resonance = 0.0f; one.filterMoveOct = 0.0f; one.layer = { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f };
        std::vector<float> L, R;

        bool clean = true;
        for (int s = 0; s < drone::numSources; ++s)
        {
            DroneParams q = p; q.source = { s, s, s, s, s };
            const auto res = run (q, 20.0);
            std::printf ("%-12s alle Schichten: Spitze %.3f  RMS %.3f  Seite %.3f\n", names[s], res.peak, res.rms, res.side);
            if (! res.finite || res.peak > 1.0 || res.rms < 0.01 || res.rms > 0.5) clean = false;
        }
        check (clean, "Quellen: alle sechs laufen sauber, Pegel im sinnvollen Bereich");

        // Obertoene: harmonische Reihe ueber 110 Hz
        {
            DroneParams q = one; q.source[1] = drone::overtones;
            capture (q, 9.0, 1.0, L, R);
            const double h1 = tone (L, 110.0), h2 = tone (L, 220.0), h3 = tone (L, 330.0), between = tone (L, 165.0) + tone (L, 275.0);
            std::printf ("Obertoene: 110 Hz %.4f, 220 Hz %.4f, 330 Hz %.4f, dazwischen %.6f\n", h1, h2, h3, between);
            check (h1 > 0.005 && h2 > 0.002 && h3 > 0.001 && between < 0.02 * h1, "Obertoene: Teiltoene liegen auf der harmonischen Reihe");
        }

        // Klangschale: unharmonische Moden (2,76-fach statt 2- oder 3-fach)
        {
            DroneParams q = one; q.source[1] = drone::bowl;
            capture (q, 9.0, 1.0, L, R);
            const double mode = tone (L, 110.0 * 2.76) + tone (R, 110.0 * 2.76), harmonic = tone (L, 220.0) + tone (R, 220.0) + tone (L, 330.0) + tone (R, 330.0);
            std::printf ("Klangschale: Mode bei 303,6 Hz %.4f, bei 220 und 330 Hz zusammen %.6f\n", mode, harmonic);
            check (mode > 0.002 && harmonic < 0.05 * mode, "Klangschale: die Moden sind unharmonisch");
        }

        // Atem: der Teilton schwindet und kommt wieder, bei Schwebung 0 steht er still
        {
            auto pulse = [&] (float beat) {
                DroneParams q = one; q.source[1] = drone::breath; q.beat = beat;
                capture (q, 30.0, 20.0, L, R);
                double lo = 1e9, hi = 0; const size_t win = (size_t) (0.1 * fs);
                for (size_t start = 0; start + win <= L.size(); start += win)
                {
                    double s = 0; for (size_t n = start; n < start + win; ++n) s += (double) L[n] * L[n];
                    lo = std::fmin (lo, std::sqrt (s / (double) win)); hi = std::fmax (hi, std::sqrt (s / (double) win));
                }
                return hi / (lo + 1e-12);
            };
            const double frozen = pulse (0.0f), alive = pulse (1.0f);
            std::printf ("Atem: Pegel schwankt bei Schwebung 0 um Faktor %.3f, bei Schwebung 1 um %.2f\n", frozen, alive);
            check (frozen < 1.1 && alive > 1.5, "Atem: Schwebung steuert, wie stark die Teiltoene schwinden");
        }

        // der Bass steht in der Mitte: Sub allein, volle Breite. Die Quelle selbst ist mono, ein kleiner Rest
        // kommt vom leicht versetzten Cutoff der beiden Filterkanaele (Grenze: 5 % = -26 dB)
        {
            bool centred = true; double worstSide = 0.0;
            for (int s = 0; s < drone::numSources; ++s)
            {
                DroneParams q = p; q.noise = 0.0f; q.width = 1.0f; q.layer = { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f }; q.source[0] = s;
                const auto res = run (q, 10.0);
                worstSide = std::fmax (worstSide, res.side / (res.rms + 1e-12));
                if (res.side > 0.05 * res.rms || res.rms < 0.005) { centred = false; std::printf ("   %s: Seite %.6f bei RMS %.4f\n", names[s], res.side, res.rms); }
            }
            std::printf ("Sub allein bei Breite 1: Seitenanteil hoechstens %.2f %% des Pegels\n", 100.0 * worstSide);
            check (centred, "Quellen: die Schicht Sub bleibt bei jeder Quelle in der Mitte");
        }

        // die oberen Schichten sind breit
        {
            bool wide = true;
            for (int s = 0; s < drone::numSources; ++s)
            {
                DroneParams q = p; q.noise = 0.0f; q.width = 1.0f; q.layer = { 0.0f, 0.0f, 1.0f, 1.0f, 1.0f }; q.source = { s, s, s, s, s };
                const auto res = run (q, 12.0);
                std::printf ("%-12s obere Schichten, Breite 1: Seite %.3f bei RMS %.3f\n", names[s], res.side, res.rms);
                if (res.side < 0.3 * res.rms) wide = false;
            }
            check (wide, "Quellen: die oberen Schichten fuellen das Stereobild");
        }

        // Umschalten der Quelle im Lauf: kein Sprung im Signal
        {
            auto steepest = [] (const std::vector<float>& x, size_t from, size_t to) {
                double worst = 0; for (size_t n = from + 1; n < to && n < x.size(); ++n) worst = std::fmax (worst, std::fabs ((double) x[n] - x[n - 1]));
                return worst;
            };
            bool smoothSwitch = true;
            for (int s = 1; s < drone::numSources; ++s)
            {
                DroneParams q = p; q.noise = 0.0f;
                capture (q, 12.0, 4.0, L, R, s, 9.0);                // Umschalten 1 s nach Beginn des behaltenen Stuecks
                const double before = steepest (L, 0, (size_t) fs), during = steepest (L, (size_t) fs, (size_t) (2.5 * fs));
                std::printf ("Umschalten auf %-12s steilster Schritt vorher %.5f, waehrenddessen %.5f\n", names[s], before, during);
                if (during > 2.0 * before + 1.0e-4) smoothSwitch = false;
            }
            check (smoothSwitch, "Quellen: Umschalten im Lauf ohne Sprung");
        }
    }

    DroneParams mono = p; mono.width = 0.0f; mono.noise = 0.0f;
    auto m = run (mono, 12.0);
    std::printf ("Breite 0: Seite %.4f bei RMS %.3f\n", m.side, m.rms);
    check (m.side < 0.02 * m.rms + 1e-4, "Breite 0 ist mono");

    DroneParams hot = p; hot.resonance = 1.0f; hot.driveGain = 16.0f; hot.cutoffHz = 3000.0f; hot.filterMoveOct = 3.0f; hot.move = 1.0f; hot.noise = 1.0f;
    for (auto& v : hot.layer) v = 1.0f;
    auto h = run (hot, 30.0);
    std::printf ("Extrem: Spitze %.3f  RMS %.3f\n", h.peak, h.rms);
    check (h.finite && h.peak < 4.0, "Extremeinstellung bleibt endlich und begrenzt");

    auto off = run (p, 20.0, 8.0);
    std::printf ("Nach dem Ausschalten: Rest %.6f\n", off.peak);
    check (off.peak < 1e-6, "blendet nach dem Ausschalten vollstaendig aus");

    DroneParams never; never.on = false;
    auto z = run (never, 2.0);
    check (z.peak == 0.0, "ausgeschaltet bleibt der Ausgang unberuehrt");

    // --- Lage und Glaette ---
    {
        std::printf ("\nLage und Glaette\n");
        auto capture = [&] (DroneParams q, double seconds, const std::function<void (double, DroneParams&)>& change = nullptr, std::array<int, 5>* tones = nullptr) {
            DroneEngine d; d.prepare (fs);
            std::vector<float> out, l (512), r (512);
            q.on = true;
            for (long pos = 0; pos < (long) (seconds * fs); pos += 512)
            {
                if (change) change ((double) pos / fs, q);
                std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                d.process (l.data(), r.data(), 512, q);
                out.insert (out.end(), l.begin(), l.end());
            }
            if (tones != nullptr) for (size_t i = 0; i < 5; ++i) (*tones)[i] = d.intervalNow[i].load();
            return out;
        };
        // Amplitude einer Frequenz (Goertzel ueber ganze Sekunden ab Sekunde 6)
        auto line = [&] (const std::vector<float>& v, double hz) {
            const size_t from = (size_t) (6.0 * fs), n = ((v.size() - from) / (size_t) fs) * (size_t) fs;
            double re = 0, im = 0;
            for (size_t i = 0; i < n; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (6.283185307179586 * (double) i / (double) n), ph = 6.283185307179586 * hz * (double) i / fs;
                re += w * v[from + i] * std::cos (ph); im += w * v[from + i] * std::sin (ph);
            }
            return 4.0 * std::sqrt (re * re + im * im) / (double) n;
        };
        auto dB = [] (double v) { return 20.0 * std::log10 (v > 1e-12 ? v : 1e-12); };
        // eine Schicht allein, Filter weit offen, nichts schwebt
        auto one = [] (int layerIndex, int source, int wave) {
            DroneParams q; q.layer = { 0, 0, 0, 0, 0 }; q.layer[(size_t) layerIndex] = 0.8f; q.source[(size_t) layerIndex] = source; q.wave = wave;
            q.noise = 0.0f; q.cutoffHz = 16000.0f; q.resonance = 0.0f; q.filterMoveOct = 0.0f; q.beat = 0.0f; q.driftCents = 0.0f; q.move = 0.0f; q.width = 0.0f;
            return q;
        };

        // Lage: die oberen drei Schichten ruecken um Oktaven, Sub und Grund bleiben
        std::array<int, 5> tones {};
        DroneParams lifted = p; lifted.lift = 1;
        capture (lifted, 1.0, nullptr, &tones);
        check (tones == std::array<int, 5> { -12, 0, 19, 24, 31 }, "Lage +1: Quinte wird zu -12, 0, 19, 24, 31 Halbtoenen");
        DroneParams high = one (3, 0, 3);
        const double f0 = 440.0 * std::pow (2.0, (38.0 + 12.0 - 69.0) / 12.0);
        high.lift = 2;
        const auto hv = capture (high, 10.0);
        std::printf ("Schicht Hoch bei Lage +2: Linie bei %.1f Hz %.4f, bei %.1f Hz (alte Lage) %.6f\n", 4.0 * f0, line (hv, 4.0 * f0), f0, line (hv, f0));
        check (line (hv, 4.0 * f0) > 0.05 && line (hv, f0) < 1.0e-4, "Lage +2: die Schicht klingt zwei Oktaven hoeher");

        // Glaette bei einem tiefen Saegezahn (Grund, 73 Hz): der Grundton bleibt, die hohen Teiltoene gehen
        const double g0 = 440.0 * std::pow (2.0, (38.0 - 69.0) / 12.0);
        DroneParams saw = one (1, 0, 0), sawSmooth = saw; sawSmooth.smooth = 1.0f;
        const auto a = capture (saw, 12.0), b = capture (sawSmooth, 12.0);
        const double base = dB (line (b, g0) / line (a, g0)), third = dB (line (b, 3.0 * g0) / line (a, 3.0 * g0)), top = dB (line (b, 20.0 * g0) / line (a, 20.0 * g0));
        std::printf ("Saegezahn 73 Hz, Glaette 100 %%: Grundton %+.1f dB, 3. Teilton %+.1f dB, 20. Teilton %+.1f dB (Ecke bei %.0f Hz)\n", base, third, top, drone::smoothCutoff (g0, 1.0f));
        check (std::fabs (base) < 1.0 && third > -4.0 && top < -20.0, "Glaette: tiefe Schicht verliert die hohen Teiltoene, der Grundton bleibt");

        DroneParams half = saw; half.smooth = 0.5f;
        const double mid = dB (line (capture (half, 12.0), 20.0 * g0) / line (a, 20.0 * g0));
        std::printf ("Glaette 50 %%: 20. Teilton %+.1f dB (Ecke bei %.0f Hz)\n", mid, drone::smoothCutoff (g0, 0.5f));
        check (mid > top + 6.0 && mid < -1.0, "Glaette: der Regler arbeitet stufenlos");

        // dasselbe bei der Teiltonbank (Obertoene): hohe Ordnungen fallen, der Pegel bleibt in der Naehe
        DroneParams bank = one (1, 2, 3), bankSmooth = bank; bankSmooth.smooth = 1.0f;
        const auto c = capture (bank, 12.0), e = capture (bankSmooth, 12.0);
        auto level = [&] (const std::vector<float>& v) { double s = 0; for (size_t i = (size_t) (6.0 * fs); i < v.size(); ++i) s += (double) v[i] * v[i]; return std::sqrt (s / (double) (v.size() - (size_t) (6.0 * fs))); };
        std::printf ("Obertoene 73 Hz, Glaette 100 %%: 1. Teilton %+.1f dB, 16. Teilton %+.1f dB, Pegel %+.1f dB\n",
                     dB (line (e, g0) / line (c, g0)), dB (line (e, 16.0 * g0) / line (c, 16.0 * g0)), dB (level (e) / level (c)));
        check (dB (line (e, 16.0 * g0) / line (c, 16.0 * g0)) < -15.0 && std::fabs (dB (level (e) / level (c))) < 3.5, "Glaette: auch die Teiltonbank duennt oben aus, ohne lauter zu werden");

        // eine hohe Schicht (Luft bei Lage +2, 880 Hz) bleibt praktisch offen
        DroneParams topSaw = one (4, 0, 0); topSaw.lift = 2;
        DroneParams topSmooth = topSaw; topSmooth.smooth = 1.0f;
        const double t0 = 440.0 * std::pow (2.0, (38.0 + 19.0 + 24.0 - 69.0) / 12.0);
        const double kept = dB (line (capture (topSmooth, 10.0), 4.0 * t0) / line (capture (topSaw, 10.0), 4.0 * t0));
        std::printf ("Saegezahn %.0f Hz, Glaette 100 %%: 4. Teilton (%.0f Hz) %+.1f dB\n", t0, 4.0 * t0, kept);
        check (kept > -1.5, "Glaette: hohe Schichten behalten ihre Teiltoene");

        // Regler im Lauf drehen: kein Sprung
        auto steepest = [&] (const std::vector<float>& v, double from, double to) {
            double m = 0; for (size_t i = (size_t) (from * fs) + 1; i < (size_t) (to * fs); ++i) m = std::fmax (m, std::fabs ((double) v[i] - (double) v[i - 1])); return m; };
        const auto swept = capture (p, 14.0, [] (double t, DroneParams& q) { q.smooth = t < 8.0 ? 0.0f : (t < 10.0 ? (float) ((t - 8.0) / 2.0) : (t < 11.0 ? 1.0f : 0.0f)); q.lift = t > 12.0 ? 1 : 0; });
        const double calm = steepest (swept, 6.0, 8.0), turning = steepest (swept, 8.0, 14.0);
        std::printf ("Glaette und Lage im Lauf verstellt: steilster Schritt vorher %.5f, waehrenddessen %.5f\n", calm, turning);
        check (turning < 2.0 * calm + 1.0e-4, "Glaette und Lage: Verstellen im Lauf ohne Sprung");
    }

    // --- Effekt: fremdes Audio durch das Filter des Drones ---
    {
        std::printf ("\nEffekt-Eingang\n");
        struct Stereo { std::vector<float> l, r; };
        // input (Sample, Kanal) liefert den Eingang, change (Sekunde, Parameter) darf unterwegs verstellen
        auto runIn = [&] (DroneParams q, double seconds, const std::function<float (long, int)>& input, bool withPointers = true,
                          const std::function<void (double, DroneParams&)>& change = nullptr) {
            DroneEngine d; d.prepare (fs);
            Stereo out; std::vector<float> l (512), r (512), a (512), b (512);
            for (long pos = 0; pos < (long) (seconds * fs); pos += 512)
            {
                if (change) change ((double) pos / fs, q);
                for (int i = 0; i < 512; ++i) { l[(size_t) i] = r[(size_t) i] = 0.0f; a[(size_t) i] = input (pos + i, 0); b[(size_t) i] = input (pos + i, 1); }
                if (withPointers) d.process (l.data(), r.data(), 512, q, a.data(), b.data());
                else              d.process (l.data(), r.data(), 512, q);
                out.l.insert (out.l.end(), l.begin(), l.end()); out.r.insert (out.r.end(), r.begin(), r.end());
            }
            return out;
        };
        auto rmsOf = [&] (const std::vector<float>& v, double from, double to) {
            double s = 0; long n = 0;
            for (size_t i = (size_t) (from * fs); i < (size_t) (to * fs) && i < v.size(); ++i) { s += (double) v[i] * v[i]; ++n; }
            return n ? std::sqrt (s / n) : 0.0;
        };
        auto dB = [] (double v) { return 20.0 * std::log10 (v > 1e-12 ? v : 1e-12); };
        auto sine = [&] (double hz, double amp) { return [=] (long n, int) { return (float) (amp * std::sin (6.283185307179586 * hz * (double) n / fs)); }; };

        DroneParams e;                      // Drone aus, Filter weit offen, nichts bewegt sich
        e.on = false; e.inputGain = 1.0f; e.cutoffHz = 12000.0f; e.resonance = 0.0f; e.driveGain = 1.0f; e.filterMoveOct = 0.0f; e.width = 0.0f; e.move = 0.0f;

        const auto open = runIn (e, 3.0, sine (220.0, 0.1));
        const double gain = dB (rmsOf (open.l, 1.0, 3.0) / (0.1 / std::sqrt (2.0)));
        std::printf ("Sinus 220 Hz mit 0,1 bei offenem Filter, Drone aus: Verstaerkung %+.3f dB\n", gain);
        check (std::fabs (gain) < 0.15, "Eingang: kleines Signal kommt bei offenem Filter mit Verstaerkung 1 heraus");

        DroneParams low = e; low.cutoffHz = 200.0f;
        const auto dark = runIn (low, 3.0, sine (2000.0, 0.1));
        const double cut = dB (rmsOf (dark.l, 1.0, 3.0) / (0.1 / std::sqrt (2.0)));
        std::printf ("Sinus 2 kHz bei Cutoff 200 Hz: %.1f dB\n", cut);
        check (cut < -60.0, "Eingang: das Filter greift (24 dB je Oktave)");

        DroneParams tap = low; tap.slope = 0;
        const double cut6 = dB (rmsOf (runIn (tap, 3.0, sine (2000.0, 0.1)).l, 1.0, 3.0) / (0.1 / std::sqrt (2.0)));
        std::printf ("derselbe Ton am 6-dB-Abgriff: %.1f dB\n", cut6);
        check (cut6 > -25.0 && cut6 < -15.0, "Eingang: der Abgriff gilt auch fuer den Eingang");

        // ohne Eingang aendert sich am Drone nichts
        DroneParams on = p; on.inputGain = 0.0f;
        const auto plain = runIn (on, 12.0, sine (220.0, 0.2), false), zeroGain = runIn (on, 12.0, sine (220.0, 0.2), true);
        check (plain.l == zeroGain.l && plain.r == zeroGain.r, "Eingang mit Pegel 0: der Drone ist bitgenau derselbe");

        // Drone und Eingang zusammen sind die Summe aus beiden einzeln (getrennte Filter, derselbe Cutoff)
        DroneParams both = p; both.inputGain = 1.0f;
        DroneParams only = both; only.on = false;
        const auto sum = runIn (both, 12.0, sine (220.0, 0.2)), alone = runIn (only, 12.0, sine (220.0, 0.2));
        double worst = 0;
        for (size_t i = (size_t) (6.0 * fs); i < sum.l.size(); ++i)
            worst = std::fmax (worst, std::fabs ((double) sum.l[i] - (double) plain.l[i] - (double) alone.l[i]));
        std::printf ("Drone plus Eingang gegen beide einzeln: groesste Abweichung %.2e (Eingang allein RMS %.4f)\n", worst, rmsOf (alone.l, 6.0, 12.0));
        check (worst < 1.0e-5 && rmsOf (alone.l, 6.0, 12.0) > 0.01, "Eingang und Drone stoeren sich nicht");

        // Ein- und Ausschalten des Eingangs ohne Sprung, danach exakte Stille
        const auto toggled = runIn (e, 6.0, sine (220.0, 0.5), true, [] (double t, DroneParams& q) { q.inputGain = (t > 1.0 && t < 2.0) || t > 3.0 ? 0.0f : 1.0f; if (t > 4.0) q.inputGain = 0.0f; });
        double step = 0, own = 0;
        for (size_t i = 1; i < toggled.l.size(); ++i)
        {
            const double dlt = std::fabs ((double) toggled.l[i] - (double) toggled.l[i - 1]);
            step = std::fmax (step, dlt);
        }
        own = 0.5 * 6.283185307179586 * 220.0 / fs;
        std::printf ("Eingang an, aus, an, aus: groesster Schritt %.5f (der Ton selbst %.5f)\n", step, own);
        check (step < 1.5 * own, "Eingang: Schalten ohne Knacken");
        double rest = 0;
        for (size_t i = (size_t) (5.0 * fs); i < toggled.l.size(); ++i) rest = std::fmax (rest, std::fabs ((double) toggled.l[i]));
        check (rest == 0.0, "Eingang aus und Drone aus: exakte Stille");

        // nur links hinein: rechts bleibt still
        const auto leftOnly = runIn (e, 2.0, [&] (long n, int ch) { return ch == 0 ? (float) (0.3 * std::sin (6.283185307179586 * 330.0 * (double) n / fs)) : 0.0f; });
        check (rmsOf (leftOnly.l, 1.0, 2.0) > 0.1 && rmsOf (leftOnly.r, 1.0, 2.0) < 1.0e-7, "Eingang: die Kanaele bleiben getrennt");

        // LFO auf dem Cutoff des Eingangs
        DroneParams wob = e; wob.cutoffHz = 500.0f; wob.inputLfoHz = 2.0f; wob.inputLfoOct = 2.0f;
        DroneParams calm = wob; calm.inputLfoOct = 0.0f;
        auto swing = [&] (const Stereo& s) {
            double lo = 1e9, hi = 0;
            for (double t = 1.0; t < 3.95; t += 0.05) { const double v = rmsOf (s.l, t, t + 0.05); lo = std::fmin (lo, v); hi = std::fmax (hi, v); }
            return dB (hi / lo);
        };
        const double wobble = swing (runIn (wob, 4.0, sine (1000.0, 0.1))), steady = swing (runIn (calm, 4.0, sine (1000.0, 0.1)));
        std::printf ("LFO 2 Hz, 2 Oktaven auf dem Cutoff: Pegel des Eingangs schwankt um %.1f dB, ohne LFO %.2f dB\n", wobble, steady);
        check (wobble > 20.0 && steady < 0.5, "Eingang: der LFO bewegt den Cutoff");

        // der wandernde Cutoff des Drones gilt auch fuer den Eingang (Drone aus)
        DroneParams moving = e; moving.cutoffHz = 600.0f; moving.filterMoveOct = 3.0f; moving.move = 1.0f; moving.tempo = 4.0f;
        const double wander = swing (runIn (moving, 40.0, sine (1200.0, 0.1)));
        std::printf ("Filterbewegung 3 Oktaven bei ausgeschaltetem Drone: Pegel des Eingangs schwankt in 3 s um %.1f dB\n", wander);
        check (wander > 3.0, "Eingang: die Filterbewegung laeuft auch ohne Drone");

        // alles auf Anschlag
        DroneParams wild2 = hot; wild2.inputGain = 4.0f; wild2.inputLfoOct = 6.0f; wild2.inputLfoHz = 20.0f;
        uint32_t seed = 12345u;
        const auto loud = runIn (wild2, 20.0, [&] (long, int) { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) * (2.0f / 16777216.0f) - 1.0f; });
        double peak = 0; bool finite = true;
        for (float v : loud.l) { if (! std::isfinite (v)) finite = false; peak = std::fmax (peak, std::fabs ((double) v)); }
        std::printf ("Rauschen mit vollem Pegel, Eingang +12 dB, Resonanz 1, Drive 24 dB, Drone an: Spitze %.2f\n", peak);
        check (finite && peak < 8.0, "Eingang: Extremeinstellung bleibt endlich und begrenzt");
    }

    // Review vom 14.12.2026: die Luft haengt allein am Drone, und ein schwingendes Eingangsfilter blendet beim Ausschalten aus
    {
        std::printf ("\nNachpruefung: Luft-Folger und Ausschalten des Eingangs\n");
        double left[2] = { 1.0, 1.0 };
        for (int withInput = 0; withInput < 2; ++withInput)
        {
            DroneEngine d; d.prepare (fs);
            DroneParams q; q.on = true; q.inputGain = withInput ? 1.0f : 0.0f;
            std::vector<float> l (512), r (512), zero (512, 0.0f);
            for (long pos = 0; pos < (long) (16.5 * fs); pos += 512)
            {
                if (pos >= (long) (8.0 * fs)) q.on = false;         // 4 s Ausblenden, dann noch 4,5 s
                std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                d.process (l.data(), r.data(), 512, q, zero.data(), zero.data());
            }
            left[withInput] = (double) d.airDrive();
        }
        std::printf ("Pegel fuer die Luft 4,5 s nach dem Ausblenden des Drones: ohne Eingang %.2e, mit laufendem Eingang %.2e\n", left[0], left[1]);
        check (left[0] == 0.0 && left[1] == 0.0, "Luft: ist der Drone aus, faellt ihr Pegel auch bei laufendem Eingang auf null");

        // Eingangsfilter schwingt von selbst (Resonance 100 %), dann wird der Eingang ausgeschaltet
        DroneEngine d; d.prepare (fs);
        DroneParams q; q.on = false; q.inputGain = 1.0f; q.cutoffHz = 1000.0f; q.resonance = 1.0f; q.filterMoveOct = 0.0f; q.move = 0.0f; q.width = 0.0f;
        std::vector<float> out, l (512), r (512), a (512), b (512);
        uint32_t seed = 99u;
        for (long pos = 0; pos < (long) (4.0 * fs); pos += 512)
        {
            if (pos >= (long) (2.5 * fs)) q.inputGain = 0.0f;
            for (int i = 0; i < 512; ++i)
            {
                seed = seed * 1664525u + 1013904223u;
                a[(size_t) i] = b[(size_t) i] = pos < (long) (0.2 * fs) ? 0.2f * ((float) (seed >> 8) * (2.0f / 16777216.0f) - 1.0f) : 0.0f;
                l[(size_t) i] = r[(size_t) i] = 0.0f;
            }
            d.process (l.data(), r.data(), 512, q, a.data(), b.data());
            out.insert (out.end(), l.begin(), l.end());
        }
        double ringing = 0, stepBefore = 0, stepAfter = 0, rest = 0;
        for (size_t i = (size_t) (2.0 * fs); i < out.size(); ++i)
        {
            const double v = std::fabs ((double) out[i]), dlt = std::fabs ((double) out[i] - (double) out[i - 1]);
            if (i < (size_t) (2.5 * fs)) { ringing = std::fmax (ringing, v); stepBefore = std::fmax (stepBefore, dlt); }
            else                         stepAfter = std::fmax (stepAfter, dlt);
            if (i >= (size_t) (3.8 * fs)) rest = std::fmax (rest, v);
        }
        std::printf ("Selbstoszillation des Eingangsfilters: Spitze %.3f, groesster Schritt %.5f, beim Ausschalten %.5f, danach %.2e\n", ringing, stepBefore, stepAfter, rest);
        check (ringing > 0.05 && stepAfter <= 1.02 * stepBefore && rest == 0.0, "Eingang aus: auch ein schwingendes Filter blendet aus, statt abzureissen");

        // der erste Block uebernimmt den Pegel des Eingangs ohne Anlauf: derselbe Impuls mit und ohne Vorlauf
        // (die Summe liegt unter 0,25, weil der Hochpass bei 12 Hz in 512 Samples schon etwas wegnimmt)
        DroneParams open; open.on = false; open.inputGain = 1.0f; open.cutoffHz = 18000.0f; open.resonance = 0.0f; open.filterMoveOct = 0.0f; open.move = 0.0f; open.width = 0.0f;
        double sums[2] = { 0.0, 0.0 };
        for (int warm = 0; warm < 2; ++warm)
        {
            DroneEngine first; first.prepare (fs);
            std::vector<float> click (512, 0.0f), ol (512, 0.0f), orr (512, 0.0f);
            for (int block = 0; warm == 1 && block < 400; ++block)
            {
                std::fill (ol.begin(), ol.end(), 0.0f); std::fill (orr.begin(), orr.end(), 0.0f);
                first.process (ol.data(), orr.data(), 512, open, click.data(), click.data());
            }
            click[0] = 0.25f;
            std::fill (ol.begin(), ol.end(), 0.0f); std::fill (orr.begin(), orr.end(), 0.0f);
            first.process (ol.data(), orr.data(), 512, open, click.data(), click.data());
            for (float v : ol) sums[warm] += (double) v;
        }
        std::printf ("Impuls 0,25 im allerersten Sample: Summe des Ausgangs %.4f, nach 1 s Vorlauf %.4f\n", sums[0], sums[1]);
        check (sums[0] > 0.15 && std::fabs (sums[0] - sums[1]) < 0.002, "Eingang: der erste Anschlag kommt ganz durch (kein Anlauf des Pegels)");
    }

    // --- Umbauten vom 14.12.2026: Saettigung des Ladders, Verstimmung, Schwinden, Entflechten ---
    {
        const double PI2 = 6.283185307179586;
        // rendert stereo verschachtelt, change darf die Parameter im Lauf aendern, depth sammelt die groesste Absenkung
        auto render = [&] (DroneParams q, double seconds, const std::function<void (DroneParams&, double)>& change = nullptr, float* depth = nullptr) {
            DroneEngine d; d.prepare (fs);
            std::vector<float> out; out.reserve ((size_t) (2.0 * seconds * fs) + 1024);
            std::vector<float> l (512), r (512);
            float deepest = 0.0f;
            for (long pos = 0; pos < (long) (seconds * fs); pos += 512)
            {
                if (change) change (q, (double) pos / fs);
                std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                d.process (l.data(), r.data(), 512, q);
                deepest = std::fmax (deepest, d.thinDepthNow.load());
                for (int i = 0; i < 512; ++i) { out.push_back (l[(size_t) i]); out.push_back (r[(size_t) i]); }
            }
            if (depth != nullptr) *depth = deepest;
            return out;
        };
        auto rmsOf = [&] (const std::vector<float>& x, double from, double to) {
            double s = 0; const size_t a = 2 * (size_t) (from * fs), b = std::min (x.size(), 2 * (size_t) (to * fs));
            for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i];
            return std::sqrt (s / (double) (b - a));
        };
        // Amplitude einer Linie im linken Kanal (Hann-Fenster)
        auto lineOf = [&] (const std::vector<float>& x, double hz, double from, double to) {
            double re = 0, im = 0, norm = 0; const long a = (long) (from * fs), b = (long) (to * fs);
            for (long i = a; i < b; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (PI2 * (double) (i - a) / (double) (b - a));
                re += w * x[(size_t) (2 * i)] * std::cos (PI2 * hz * (double) i / fs); im += w * x[(size_t) (2 * i)] * std::sin (PI2 * hz * (double) i / fs); norm += w;
            }
            return 2.0 * std::sqrt (re * re + im * im) / norm;
        };
        auto stepOf = [&] (const std::vector<float>& x, double from, double to) {
            double worst = 0; for (size_t i = 2 * (size_t) (from * fs) + 2; i < std::min (x.size(), 2 * (size_t) (to * fs)); ++i) worst = std::fmax (worst, std::fabs ((double) x[i] - (double) x[i - 2]));
            return worst;
        };

        // stiller Grundzustand: nichts bewegt sich, kein Rauschen, Filter weit offen
        DroneParams calm; calm.on = true; calm.move = 0.0f; calm.beat = 0.0f; calm.driftCents = 0.0f; calm.filterMoveOct = 0.0f;
        calm.width = 0.0f; calm.noise = 0.0f; calm.cutoffHz = 6000.0f; calm.resonance = 0.2f; calm.wave = Oscillator::sine;
        calm.layer = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };

        // 1) Saettigung: zwei Sinusschichten (E 329,63 und Fis 369,99 Hz) durch das Ladder, Mischton 2 f1 - f2 = 289,26 Hz
        {
            DroneParams q = calm; q.rootMidi = 50; q.mood = 11; q.layer = { 0.0f, 0.0f, 0.0f, 0.9f, 0.9f }; q.driveGain = 2.0f;
            double product[3], level[3]; const float sats[3] = { 1.0f, 0.25f, 0.0f };
            for (int i = 0; i < 3; ++i)
            {
                q.saturation = sats[i];
                const auto x = render (q, 10.0);
                product[i] = lineOf (x, 289.2607, 6.0, 10.0) / lineOf (x, 329.6276, 6.0, 10.0);
                level[i] = rmsOf (x, 6.0, 10.0);
            }
            std::printf ("Saettigung: Mischton unter dem Ton bei 100 %%: %.1f dB, bei 25 %%: %.1f dB, bei 0 %%: %.1f dB. Pegel %.2f, %.2f, %.2f dB\n",
                         20 * std::log10 (product[0]), 20 * std::log10 (product[1]), 20 * std::log10 (product[2] + 1e-30),
                         20 * std::log10 (level[0]), 20 * std::log10 (level[1]), 20 * std::log10 (level[2]));
            check (product[0] > 1.0e-3 && product[1] < 0.5 * product[0], "Saettigung: der Mischton zweier Schichten faellt mit dem Regler");
            check (product[2] < 3.0e-6, "Saettigung 0: das Ladder mischt die Schichten nicht mehr (Mischton unter -110 dB)");
            check (std::fabs (20 * std::log10 (level[2] / level[0])) < 1.5, "Saettigung 0 und 100 %: Pegel bleibt innerhalb von 1,5 dB");
        }

        // 2) Saettigung im laufenden Drone umschalten, Resonance am Anschlag ohne Saettigung
        {
            DroneParams q; q.on = true; q.cutoffHz = 900.0f; q.resonance = 0.5f;
            const auto steady = render (q, 12.0);
            const auto toggled = render (q, 12.0, [] (DroneParams& c, double t) { c.saturation = ((int) (t * 2.0)) % 2 ? 0.0f : 1.0f; });
            std::printf ("Saettigung alle 0,5 s umschalten: groesster Schritt %.5f, ohne Umschalten %.5f\n", stepOf (toggled, 5.0, 12.0), stepOf (steady, 5.0, 12.0));
            check (stepOf (toggled, 5.0, 12.0) < 1.5 * stepOf (steady, 5.0, 12.0), "Saettigung umschalten im laufenden Drone: kein Knacken");

            DroneParams hot = q; hot.resonance = 1.0f; hot.saturation = 0.0f; hot.cutoffHz = 400.0f; hot.move = 1.0f;
            bool finite = true; double peak = 0;
            const auto x = render (hot, 30.0, [] (DroneParams& c, double t) { if (t > 20.0) c.on = false; });
            for (float v : x) { finite = finite && std::isfinite (v); peak = std::fmax (peak, std::fabs ((double) v)); }
            double tail = 0; for (size_t i = 2 * (size_t) (27.0 * fs); i < x.size(); ++i) tail = std::fmax (tail, std::fabs ((double) x[i]));
            std::printf ("Saettigung 0, Resonance 100 %%, Bewegung 100 %%: Spitze %.3f, 7 s nach dem Ausschalten %.2e\n", peak, tail);
            check (finite && peak < 4.0 && tail < 1.0e-5, "linear mit voller Resonance: bleibt begrenzt und klingt aus (keine Selbstoszillation)");
        }

        // 3) Verstimmung: Schicht Grund mit Obertoenen auf 110 Hz. Rein harmonisch wiederholt sich das Signal nach 55 Perioden
        //    (0,5 s, 96000 Samples), mit der festen Verstimmung der Teiltoene (bis 1,5 Cent) laeuft es auseinander
        {
            DroneParams q = calm; q.rootMidi = 45; q.mood = 0; q.layer = { 0.0f, 0.8f, 0.0f, 0.0f, 0.0f }; q.source = { 0, drone::overtones, 0, 0, 0 };
            q.saturation = 0.0f; q.cutoffHz = 18000.0f; q.resonance = 0.0f;
            double residual[3]; const float detunes[3] = { 1.0f, 0.5f, 0.0f };
            for (int i = 0; i < 3; ++i)
            {
                q.detune = detunes[i];
                const auto x = render (q, 9.0);
                double diff = 0, sum = 0;
                for (size_t n = 2 * (size_t) (6.0 * fs); n < 2 * (size_t) (8.0 * fs); ++n)
                {
                    const double a = x[n], b = x[n + 2 * 96000];
                    diff += (a - b) * (a - b); sum += a * a;
                }
                residual[i] = std::sqrt (diff / sum);
            }
            std::printf ("Verstimmung: Abweichung nach 0,5 s bei 100 %%: %.3f, bei 50 %%: %.3f, bei 0 %%: %.4f\n", residual[0], residual[1], residual[2]);
            check (residual[0] > 0.2 && residual[1] < residual[0] && residual[2] < 0.03, "Verstimmung 0: die Teiltoene stehen rein auf Vielfachen des Grundtons");
        }

        // 4) Schwinden: Schicht Grund mit Atem. Gemessen wird, wie schnell sich der Pegel aendert (Bloecke von 100 ms,
        //    das sind genau 11 Perioden des Grundtons: sonst misst man die Welle statt der Huellkurve)
        {
            DroneParams q = calm; q.rootMidi = 45; q.mood = 0; q.layer = { 0.0f, 0.8f, 0.0f, 0.0f, 0.0f }; q.source = { 0, drone::breath, 0, 0, 0 };
            auto motion = [&] (const std::vector<float>& x) {
                const size_t block = (size_t) (0.1 * fs); double path = 0, mean = 0, last = -1; int count = 0;
                for (size_t start = (size_t) (6.0 * fs); start + block < x.size() / 2; start += block)
                {
                    double s = 0; for (size_t i = 0; i < block; ++i) s += (double) x[2 * (start + i)] * x[2 * (start + i)];
                    const double now = std::sqrt (s / (double) block);
                    if (last >= 0) path += std::fabs (now - last);
                    last = now; mean += now; ++count;
                }
                return path / mean * (double) count / (double) (count - 1);       // mittlere Aenderung je Block, bezogen auf den Pegel
            };
            DroneParams a = q; a.beat = 1.0f;                       // folgt der Schwebung (wie bisher)
            DroneParams same = a; same.fading = 1.0f;
            DroneParams frozen = a; frozen.fading = 0.0f;
            DroneParams fast = a; fast.fading = 3.0f;
            DroneParams apart = q; apart.beat = 0.0f; apart.fading = 1.0f;
            DroneParams old = q; old.beat = 0.0f;                   // Schwebung 0, Schwinden folgt: eingefroren wie bisher
            const auto xa = render (a, 26.0), xs = render (same, 26.0);
            check (xa == xs, "Schwinden gleich Schwebung: bitgenau dasselbe wie \"folgt\"");
            const double mA = motion (xa), mFrozen = motion (render (frozen, 26.0)), mFast = motion (render (fast, 26.0)),
                         mApart = motion (render (apart, 26.0)), mOld = motion (render (old, 26.0));
            std::printf ("Schwinden (Aenderung des Pegels je 100 ms): folgt bei Schwebung 100 %%: %.4f, Schwinden 0: %.4f, 300 %%: %.4f, "
                         "Schwebung 0 mit Schwinden 100 %%: %.4f, Schwebung 0 mit \"folgt\": %.4f\n", mA, mFrozen, mFast, mApart, mOld);
            check (mFrozen < 0.25 * mA && mFast > 1.5 * mA, "Schwinden stellt das Tempo der Huellkurven (0 steht, 300 % ist schneller)");
            check (mApart > 0.6 * mA && mOld < 0.25 * mA, "Schwebung 0 friert Atem nicht mehr ein, wenn Schwinden eigens gestellt ist");
        }

        // 5) Entflechten: fuenf Schichten mit Obertoenen in D mit None (E und Fis nebeneinander)
        {
            DroneParams q; q.on = true; q.rootMidi = 50; q.mood = 11; q.cutoffHz = 3000.0f; q.resonance = 0.1f; q.noise = 0.0f;
            q.source = { drone::overtones, drone::overtones, drone::overtones, drone::overtones, drone::overtones };
            DroneParams on = q; on.thin = 1.0f;
            float depth = 0.0f, depthOff = 0.0f;
            const auto plain = render (q, 16.0, nullptr, &depthOff);
            const auto thinned = render (on, 16.0, nullptr, &depth);
            const double loss = 20 * std::log10 (rmsOf (thinned, 6.0, 16.0) / rmsOf (plain, 6.0, 16.0));
            std::printf ("Entflechten 100 %%: groesste Absenkung %.1f dB, Pegel %.2f dB\n", depth, loss);
            check (depthOff == 0.0f && depth > 3.0f && depth <= 12.001f, "Entflechten findet reibende Teiltoene und senkt hoechstens um 12 dB ab");
            check (loss < -0.05 && loss > -1.5, "Entflechten: der Pegel faellt um hoechstens 1,5 dB");

            // nach dem Zurueckdrehen laeuft alles genau wie ohne: die Absenkungen kehren auf 1 zurueck
            const auto back = render (q, 16.0, [] (DroneParams& c, double t) { c.thin = (t >= 4.0 && t < 8.0) ? 1.0f : 0.0f; });
            // (bitgenau wird es nicht: die Huellkurven der Teiltoene laufen in Schritten auf ihr Ziel, und deren Rundung
            // haengt am Weg dorthin. Bitgenau ist der Klang, wenn Entflechten von Anfang an auf 0 steht.)
            double late = 0, during = 0;
            for (size_t i = 2 * (size_t) (13.0 * fs); i < plain.size(); ++i) late = std::fmax (late, std::fabs ((double) plain[i] - (double) back[i]));
            for (size_t i = 2 * (size_t) (6.0 * fs); i < 2 * (size_t) (8.0 * fs); ++i) during = std::fmax (during, std::fabs ((double) plain[i] - (double) back[i]));
            std::printf ("Entflechten von 4 bis 8 s: Abweichung vom Lauf ohne waehrenddessen %.4f, 5 s danach %.2e (Pegel %.3f)\n", during, late, rmsOf (plain, 13.0, 16.0));
            check (during > 1.0e-3 && late < 1.0e-6, "Entflechten zurueck auf 0: nach 5 s wieder wie ohne (Abweichung unter 1e-6)");

            const auto toggled = render (q, 16.0, [] (DroneParams& c, double t) { c.thin = ((int) t) % 2 ? 1.0f : 0.0f; });
            std::printf ("Entflechten jede Sekunde umschalten: groesster Schritt %.5f, ohne %.5f\n", stepOf (toggled, 5.0, 16.0), stepOf (plain, 5.0, 16.0));
            check (stepOf (toggled, 5.0, 16.0) < 1.3 * stepOf (plain, 5.0, 16.0), "Entflechten umschalten: kein Knacken");

            // eine Schicht allein, und Sub mit Grund als Sinus: nichts abzusenken, also bitgenau wie ohne
            DroneParams one = q; one.layer = { 0.0f, 0.0f, 0.8f, 0.0f, 0.0f };
            DroneParams oneOn = one; oneOn.thin = 1.0f;
            DroneParams bass = calm; bass.layer = { 0.8f, 0.8f, 0.0f, 0.0f, 0.0f };
            DroneParams bassOn = bass; bassOn.thin = 1.0f;
            check (render (one, 8.0) == render (oneOn, 8.0), "Entflechten bei einer einzigen Schicht: aendert nichts");
            check (render (bass, 8.0) == render (bassOn, 8.0), "Entflechten: die Grundtoene von Sub und Grund bleiben unberuehrt");

            // das binaurale Paar zaehlt als Hindernis: Schicht Mitte (164,8 Hz) neben dem Traeger 220 Hz gibt nach
            DroneParams bin = calm; bin.rootMidi = 45; bin.mood = 1; bin.layer = { 0.0f, 0.0f, 0.5f, 0.0f, 0.0f }; bin.source = { 0, 0, drone::overtones, 0, 0 };
            bin.thin = 1.0f; bin.binauralHz = 4.0f; bin.binauralGain = 0.3f;
            float withPair = 0.0f, withoutPair = 0.0f;
            render (bin, 8.0, nullptr, &withPair);
            bin.binauralHz = 0.0f;
            render (bin, 8.0, nullptr, &withoutPair);
            std::printf ("Entflechten neben dem binauralen Paar: Absenkung %.1f dB, ohne Paar %.1f dB\n", withPair, withoutPair);
            // jedes Ohr hoert nur eine der beiden Linien: beide zusammen zaehlen wie eine (vorher doppelt: 4,0 dB)
            check (withPair > 1.5f && withPair < 3.3f && withoutPair == 0.0f, "Entflechten: das binaurale Paar zaehlt als Hindernis, je Ohr zur Haelfte");

            // Rechenzeit: 20 s mit und ohne
            auto timed = [&] (const DroneParams& c) {
                const auto t0 = std::chrono::steady_clock::now();
                render (c, 20.0);
                return std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            };
            const double tOff = timed (q), tOn = timed (on);
            std::printf ("Rechenzeit fuer 20 s Drone mit fuenf Teiltonbaenken: ohne Entflechten %.2f s, mit %.2f s\n", tOff, tOn);
            check (tOn < 1.25 * tOff + 0.1, "Entflechten kostet weniger als ein Viertel der Rechenzeit des Drones");
        }
    }

    // --- Befunde aus der Durchsicht von Codex vom 14.12.2026 (docs/codex-umbauten-review-2026-12-14.md) ---
    {
        std::printf ("\nDurchsicht der Umbauten\n");
        const double PI2 = 6.283185307179586;

        // 1) P0: Saettigung im laufenden Eingang verstellen, bei grossem Pegel im Filter.
        //    Abwaerts rastete die Glaettung bei 1e-5 ein, dort ist die Kennlinie fuer grosse Pegel noch krumm: der Sprung
        //    auf linear war ein Impuls. Aufwaerts sprang der erste Schritt von linear auf s = 1e-4: was die Stufen
        //    hielten, kam als Impuls heraus (Nachpruefung von Codex: Spitze 2,1 bei eingeschwungenen 0,007).
        //    Fall von Codex: Sinus 12 kHz mit Amplitude 0,5, Eingang +24 dB, Drive +30 dB, Cutoff 1 kHz, Resonance und
        //    Bass-Kompensation voll, zwei Durchlaeufe. Der Impuls haengt an der Phase, deshalb acht Startphasen.
        {
            // liefert je Startphase die Spitzen je Block von 512 Samples (2,7 ms), Wechsel der Saettigung nach 1 s
            auto sweep = [&] (float before, float after, int phase) {
                DroneEngine d; d.prepare (fs);
                DroneParams q; q.on = false; q.move = 0.0f; q.filterMoveOct = 0.0f; q.width = 0.0f; q.cutoffHz = 1000.0f;
                q.resonance = 1.0f; q.bassComp = 1.0f; q.driveGain = 31.62f; q.inputGain = 15.85f; q.slope = 3; q.iterations = 2;
                std::vector<float> l (512), r (512), inL (512), inR (512);
                std::vector<double> peaks;
                long n = 0;
                for (long pos = 0; pos < (long) (3.5 * fs); pos += 512)
                {
                    q.saturation = pos < (long) (1.0 * fs) ? before : after;
                    for (int i = 0; i < 512; ++i, ++n)
                        inL[(size_t) i] = inR[(size_t) i] = (float) (0.5 * std::sin (PI2 * (12000.0 * (double) n / fs + (double) phase / 8.0)));
                    std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                    d.process (l.data(), r.data(), 512, q, inL.data(), inR.data());
                    double peak = 0.0;
                    for (int i = 0; i < 512; ++i) peak = std::fmax (peak, std::fabs ((double) l[(size_t) i]));
                    peaks.push_back (peak);
                }
                return peaks;
            };
            auto top = [&] (const std::vector<double>& peaks, double from, double to) {
                double m = 0.0;
                for (size_t b = (size_t) (from * fs / 512.0); b < peaks.size() && b < (size_t) (to * fs / 512.0); ++b) m = std::fmax (m, peaks[b]);
                return m;
            };

            // abwaerts: nach dem Zudrehen (ab 1,2 s) gegen den eingeschwungenen linearen Betrieb am Ende
            double worst = 0.0, settledPeak = 0.0, worstPeak = 0.0;
            for (int phase = 0; phase < 8; ++phase)
            {
                const auto peaks = sweep (1.0f, 0.0f, phase);
                const double settled = top (peaks, 3.0, 3.5), high = top (peaks, 1.2, 3.5);
                if (high / settled > worst) { worst = high / settled; settledPeak = settled; worstPeak = high; }
            }
            std::printf ("Saettigung auf 0 bei grossem Pegel im Eingang: groesste Spitze danach %.5f, eingeschwungen %.5f (Verhaeltnis %.2f)\n", worstPeak, settledPeak, worst);
            check (worst < 1.5 && settledPeak > 1.0e-4, "Saettigung auf 0: kein Impuls beim Einrasten auf linear (acht Startphasen)");

            // aufwaerts aus dem linearen Betrieb: lauter als linear darf es danach nie werden (Saettigung nimmt nur weg)
            double upWorst[3] = { 0, 0, 0 }, linearPeak = 0.0;
            const float goals[3] = { 1.0f, 0.1f, 0.01f };
            for (int gI = 0; gI < 3; ++gI)
                for (int phase = 0; phase < 8; ++phase)
                {
                    const auto peaks = sweep (0.0f, goals[gI], phase);
                    linearPeak = top (peaks, 0.7, 1.0);
                    upWorst[gI] = std::fmax (upWorst[gI], top (peaks, 1.0, 3.5));
                }
            std::printf ("Saettigung aus 0 hochdrehen: linear eingeschwungen %.5f, groesste Spitze danach bei Ziel 100 %%: %.5f, 10 %%: %.5f, 1 %%: %.5f\n",
                         linearPeak, upWorst[0], upWorst[1], upWorst[2]);
            check (linearPeak > 1.0e-4 && upWorst[0] < 1.5 * linearPeak && upWorst[1] < 1.5 * linearPeak && upWorst[2] < 1.5 * linearPeak,
                   "Saettigung aus 0 hochdrehen: kein Impuls beim Anfahren (drei Ziele, acht Startphasen)");

            // Nachpruefungen von Codex: aendert sich die Resonanz, waehrend die Saettigung laeuft, sprang die
            // Rueckkopplung (Spitze 0,92 und 2,02), ebenso beim Richtungswechsel mitten im Anlauf (0,26), und ein
            // Sprung der Bass-Kompensation kam als Sprung des Eingangspegels an (0,27 und 0,66).
            // plan stellt zu jeder Zeit die Regler. Gerechnet wird in Bloecken von 64 Samples, damit ein Wechsel
            // nach genau 12 ms moeglich ist, die Spitzen werden wie oben je 512 Samples gesammelt.
            auto planned = [&] (const std::function<void (double, DroneParams&)>& plan, int phase) {
                DroneEngine d; d.prepare (fs);
                DroneParams q; q.on = false; q.move = 0.0f; q.filterMoveOct = 0.0f; q.width = 0.0f; q.cutoffHz = 1000.0f;
                q.resonance = 1.0f; q.bassComp = 1.0f; q.driveGain = 31.62f; q.inputGain = 15.85f; q.slope = 3; q.iterations = 2;
                std::vector<float> l (64), r (64), inL (64), inR (64);
                std::vector<double> peaks;
                long n = 0;
                double peak = 0.0;
                for (long pos = 0; pos < (long) (3.5 * fs); pos += 64)
                {
                    plan ((double) pos / fs, q);
                    for (int i = 0; i < 64; ++i, ++n)
                        inL[(size_t) i] = inR[(size_t) i] = (float) (0.5 * std::sin (PI2 * (12000.0 * (double) n / fs + (double) phase / 8.0)));
                    std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                    d.process (l.data(), r.data(), 64, q, inL.data(), inR.data());
                    for (int i = 0; i < 64; ++i) peak = std::fmax (peak, std::fabs ((double) l[(size_t) i]));
                    if ((pos + 64) % 512 == 0) { peaks.push_back (peak); peak = 0.0; }
                }
                return peaks;
            };
            struct Case { const char* name; std::function<void (double, DroneParams&)> plan; };
            const Case cases[6] = {
                { "Saettigung 0 auf 100 %, Resonance 100 auf 50 %", [] (double t, DroneParams& c) { c.saturation = t < 1.0 ? 0.0f : 1.0f; c.resonance = t < 1.0 ? 1.0f : 0.5f; } },
                { "Saettigung 0 auf 100 %, Resonance 100 auf 0 %",  [] (double t, DroneParams& c) { c.saturation = t < 1.0 ? 0.0f : 1.0f; c.resonance = t < 1.0 ? 1.0f : 0.0f; } },
                { "Saettigung 1e-6 auf 0, Resonance 100 auf 0 %",   [] (double t, DroneParams& c) { c.saturation = t < 1.0 ? 1.0e-6f : 0.0f; c.resonance = t < 1.0 ? 1.0f : 0.0f; } },
                { "Saettigung 0 auf 100 %, nach 12 ms zurueck auf 1e-9", [] (double t, DroneParams& c) { c.saturation = t < 1.0 ? 0.0f : (t < 1.012 ? 1.0f : 1.0e-9f); } },
                { "dasselbe, dabei Bass-Kompensation 100 auf 0 %",  [] (double t, DroneParams& c) { c.saturation = t < 1.0 ? 0.0f : (t < 1.012 ? 1.0f : 1.0e-9f); c.bassComp = t < 1.012 ? 1.0f : 0.0f; } },
                { "Saettigung 0 auf 100 %, nach 40 ms Bass-Kompensation 100 auf 0 %", [] (double t, DroneParams& c) { c.saturation = t < 1.0 ? 0.0f : 1.0f; c.bassComp = t < 1.040 ? 1.0f : 0.0f; } } };
            bool calm = true;
            for (const auto& c : cases)
            {
                double before = 0.0, after = 0.0;
                for (int phase = 0; phase < 8; ++phase)
                {
                    const auto peaks = planned (c.plan, phase);
                    before = std::fmax (before, top (peaks, 0.7, 1.0));
                    after = std::fmax (after, top (peaks, 1.0, 3.5));
                }
                std::printf ("%s: Spitze vorher %.5f, groesste danach %.5f\n", c.name, before, after);
                calm = calm && before > 1.0e-4 && after < 1.5 * std::fmax (before, linearPeak);
            }
            check (calm, "Saettigung mit Resonance oder Bass-Kompensation zugleich verstellen, Richtungswechsel im Anlauf: kein Impuls (acht Startphasen)");
        }

        // 2) Entflechten laeuft nur, solange der Drone klingt: allein mit dem Effekt-Eingang sucht es nicht
        {
            DroneEngine d; d.prepare (fs);
            DroneParams q; q.on = false; q.rootMidi = 50; q.mood = 11; q.cutoffHz = 3000.0f; q.resonance = 0.1f; q.noise = 0.0f; q.thin = 1.0f;
            q.source = { drone::overtones, drone::overtones, drone::overtones, drone::overtones, drone::overtones };
            q.inputGain = 1.0f;
            std::vector<float> l (512), r (512), in (512, 0.01f);
            float inputOnly = 0.0f, running = 0.0f, fadedOut = 0.0f, silent = 0.0f;
            auto run = [&] (double seconds, bool withInput, float& deepest, double countFrom) {
                for (long pos = 0; pos < (long) (seconds * fs); pos += 512)
                {
                    std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                    d.process (l.data(), r.data(), 512, q, withInput ? in.data() : nullptr, withInput ? in.data() : nullptr);
                    if ((double) pos / fs >= countFrom) deepest = std::fmax (deepest, d.thinDepthNow.load());
                }
            };
            run (2.0, true, inputOnly, 0.0);
            q.on = true;  run (8.0, true, running, 0.0);
            q.on = false; run (6.0, true, fadedOut, 4.5);           // 4 s Ausblenden, danach nur noch der Eingang
            q.on = true;  run (6.0, false, running, 0.0);
            q.on = false; run (4.5, false, silent, 4.3);            // ganz aus, ohne Eingang: frueher Ruecksprung
            run (0.1, false, silent, 0.0);
            std::printf ("Entflechten, groesste Absenkung: nur Eingang %.1f dB, Drone laeuft %.1f dB, ausgeblendet mit Eingang %.1f dB, alles aus %.1f dB\n",
                         inputOnly, running, fadedOut, silent);
            check (inputOnly == 0.0f && running > 3.0f && fadedOut == 0.0f && silent == 0.0f, "Entflechten sucht nur, solange der Drone klingt, die Anzeige geht mit aus");
        }

        // 3) Wechsel des Tongenerators: die Absenkung der ganzen Schicht (Klassisch) geht nicht in den neuen Klang mit
        {
            DroneEngine d; d.prepare (fs);
            DroneParams q; q.on = true; q.move = 0.0f; q.beat = 0.0f; q.driftCents = 0.0f; q.filterMoveOct = 0.0f; q.noise = 0.0f;
            q.rootMidi = 50; q.mood = 11; q.cutoffHz = 3000.0f; q.resonance = 0.1f; q.thin = 1.0f;
            q.layer = { 0.6f, 0.8f, 0.6f, 0.6f, 0.6f };
            q.source = { drone::overtones, drone::overtones, 0, 0, 0 };     // die oberen drei Klassisch: ihr Grundton kann nachgeben
            std::vector<float> l (512), r (512);
            std::array<float, 5> lowest {};
            auto run = [&] (double seconds) {
                lowest.fill (1.0f);
                for (long pos = 0; pos < (long) (seconds * fs); pos += 512)
                {
                    std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
                    d.process (l.data(), r.data(), 512, q);
                    for (int i = 0; i < 5; ++i) lowest[(size_t) i] = std::fmin (lowest[(size_t) i], d.layerThin (i));
                }
            };
            run (8.0);
            int which = 2;
            for (int i = 3; i < 5; ++i) if (lowest[(size_t) i] < lowest[(size_t) which]) which = i;
            const float classic = lowest[(size_t) which];
            q.source[(size_t) which] = drone::choir;
            run (0.5);                                                  // die Schicht blendet erst aus, dann wird umgeschaltet
            run (3.0);
            const float after = lowest[(size_t) which];
            std::printf ("Entflechten beim Wechsel des Tongenerators: Schicht %d als Klassisch auf %.3f abgesenkt, nach dem Wechsel zu Chor %.3f\n", which + 1, classic, after);
            check (classic < 0.95f && after == 1.0f, "Entflechten: die Absenkung der Schicht geht nicht in den neuen Tongenerator mit");
        }

        // 4) die Glaettung kommt auch bei sehr hohen Abtastraten an (Schritt kleiner als die Aufloesung von float)
        {
            float v = 0.63f; int steps = 0;
            while (v != 1.0f && steps < 4000000) { v = drone::approach (v, 1.0f, 4.0e-5f); ++steps; }
            check (v == 1.0f, "Glaettung der Absenkung: erreicht ihr Ziel auch mit sehr kleinem Koeffizienten");
        }
    }

    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
