// Measures whether the controls of the drone grasp: each control at the lower end, in the middle and at the upper
// end, next to it the size that it should set (level stroke, distance, beats per second, cents, octaves, side
// portion).
// The coincidence is the same in each run (fixed starting value), so differences come from the control.
// Run cmake --build build --target regler && ./build/regler
#include "DroneEngine.h"
#include <algorithm>
#include <cstdio>
#include <vector>

namespace
{
const double fs = 192000.0;

struct Probe
{
    double rmsDb = -200.0, sideDb = -200.0, brightHz = 0.0;
    double levelRangeDb = 0.0, levelPath = 0.0;             // Average over the shifts: stroke in dB, distance in percent of control per minute
    double cutRangeOct = 0.0, cutPath = 0.0;                // Cutoff: Span in octaves, way in octaves per minute
    double beatsPerSec = 0.0, envRangeDb = 0.0;             // Cut-out curve of the centre (100 ms)
    double centsRange = 0.0, centsPath = 0.0, hz = 0.0;     // pitch from the zero crossings (only meaningful for a single sine)
    std::array<int, 5> interval {};
    std::array<float, 5> levelAt {};                        // Level of the layers at the end
};

double db (double v)    { return 20.0 * std::log10 (v > 1.0e-10 ? v : 1.0e-10); }

/**
    stepAt: after so many seconds, "later" applies instead of "p" (for the question of how fast a rotation
    arrives at the control).
*/
Probe run (DroneParams p, double seconds, const DroneParams* later = nullptr, double stepAt = 0.0, std::array<float, 5>* levelAfter = nullptr, double afterSeconds = 0.5)
{
    p.on = true;
    DroneEngine d; d.prepare (fs);
    std::vector<float> l (512), r (512);
    Probe res;

    const long total = (long) (seconds * fs), skip = (long) (6.0 * fs);
    double sumMid = 0, sumSide = 0, sumDiff = 0, sumAll = 0, last = 0;
    long n = 0;

    std::array<double, 5> lvMin, lvMax, lvPath {}, lvLast;
    lvMin.fill (1e9); lvMax.fill (0); lvLast.fill (-1);
    double cutMin = 1e9, cutMax = -1e9, cutPath = 0, cutLast = -1e9;

    std::vector<double> env;
    double envSum = 0; long envN = 0; const long envLen = (long) (0.100 * fs);

    std::vector<double> pitch;
    double crossFirst = -1, crossLast = -1; long crossCount = 0, winStart = skip; double prev = 0;

    for (long pos = 0; pos < total; pos += 512)
    {
        const bool stepped = later != nullptr && pos >= (long) (stepAt * fs);
        if (stepped) { p = *later; p.on = true; }
        std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
        d.process (l.data(), r.data(), 512, p);
        if (levelAfter != nullptr && later != nullptr && pos < (long) ((stepAt + afterSeconds) * fs))
            for (size_t i = 0; i < 5; ++i) (*levelAfter)[i] = d.layerNow[i].load();
        if (pos < skip)
        {
            prev = l[511];
            continue;
        }

        for (size_t i = 0; i < 5; ++i)
        {
            const double v = d.layerNow[i].load();
            lvMin[i] = std::min (lvMin[i], v); lvMax[i] = std::max (lvMax[i], v);
            if (lvLast[i] >= 0) lvPath[i] += std::fabs (v - lvLast[i]);
            lvLast[i] = v;
        }
        const double cut = std::log2 ((double) d.cutoffNow.load());
        cutMin = std::min (cutMin, cut); cutMax = std::max (cutMax, cut);
        if (cutLast > -1e8) cutPath += std::fabs (cut - cutLast);
        cutLast = cut;

        for (int i = 0; i < 512; ++i)
        {
            const double a = l[(size_t) i], b = r[(size_t) i], mid = 0.5 * (a + b), side = 0.5 * (a - b);
            sumMid += mid * mid; sumSide += side * side; sumAll += a * a + b * b;
            sumDiff += (mid - last) * (mid - last); last = mid; ++n;

            envSum += mid * mid;
            if (++envN >= envLen) { env.push_back (std::sqrt (envSum / (double) envN)); envSum = 0; envN = 0; }

            // Zero crossings upward, linear between the samples
            const long at = pos + i;
            if (prev < 0.0 && a >= 0.0)
            {
                const double t = (double) at - a / (a - prev);
                if (crossFirst < 0) crossFirst = t;
                crossLast = t; ++crossCount;
            }
            prev = a;
            if (at - winStart >= (long) fs)
            {
                if (crossCount > 2) pitch.push_back ((double) (crossCount - 1) * fs / (crossLast - crossFirst));
                crossFirst = -1; crossCount = 0; winStart = at;
            }
        }
    }

    const double minutes = (double) n / fs / 60.0;
    res.rmsDb = db (std::sqrt (sumAll / (2.0 * (double) n)));
    res.sideDb = db (std::sqrt (sumSide / (double) n)) - db (std::sqrt (sumMid / (double) n));
    res.brightHz = sumMid > 0 ? fs / 6.283185307179586 * std::sqrt (sumDiff / sumMid) : 0.0;

    int used = 0;
    for (size_t i = 0; i < 5; ++i)
    {
        res.interval[i] = d.intervalNow[i].load();
        res.levelAt[i] = d.layerNow[i].load();
        if (p.layer[i] <= 0.0f || lvMin[i] <= 0.0) continue;
        res.levelRangeDb += db (lvMax[i] / lvMin[i]);
        res.levelPath += 100.0 * lvPath[i] / (double) p.layer[i] / minutes;
        ++used;
    }
    if (used > 0) { res.levelRangeDb /= used; res.levelPath /= used; }
    res.cutRangeOct = cutMax - cutMin;
    res.cutPath = cutPath / minutes;

    if (env.size() > 20)
    {
        auto sorted = env; std::sort (sorted.begin(), sorted.end());
        const double lo = sorted[sorted.size() / 20], hi = sorted[sorted.size() - 1 - sorted.size() / 20], med = sorted[sorted.size() / 2];
        res.envRangeDb = db (hi / std::max (lo, 1.0e-9));
        int beats = 0; bool below = true;
        for (double v : env)
        {
            if (below && v > med * 1.08) { ++beats; below = false; }
            else if (! below && v < med * 0.92) below = true;
        }
        res.beatsPerSec = (double) beats / ((double) env.size() * 0.100);
    }
    if (pitch.size() > 2)
    {
        double lo = 1e9, hi = 0, path = 0, sum = 0;
        for (size_t i = 0; i < pitch.size(); ++i)
        {
            lo = std::min (lo, pitch[i]); hi = std::max (hi, pitch[i]); sum += pitch[i];
            if (i > 0) path += std::fabs (1200.0 * std::log2 (pitch[i] / pitch[i - 1]));
        }
        res.centsRange = 1200.0 * std::log2 (hi / lo);
        res.centsPath = path / ((double) pitch.size() / 60.0);
        res.hz = sum / (double) pitch.size();
    }
    return res;
}

/** A single layer as a pure sine, filter wide open: the tone and beat can be read cleanly. */
DroneParams single (int layerIndex, int source = 0)
{
    DroneParams p;
    p.layer = { 0, 0, 0, 0, 0 };
    p.layer[(size_t) layerIndex] = 0.8f;
    p.source[(size_t) layerIndex] = source;
    p.wave = 3;
    p.noise = 0.0f;
    p.cutoffHz = 8000.0f;
    p.resonance = 0.0f;
    p.filterMoveOct = 0.0f;
    return p;
}
}

int main()
{
    const DroneParams base;      // Basic setting of the drone panel
    const double longRun = 186.0, shortRun = 26.0;

    std::printf ("Regler des Drones: Wirkung gemessen (192 kHz, je Lauf derselbe Zufall)\n\n");

    std::printf ("Bewegung (Tempo 1): Pegelhub der Schichten, Weg der Pegel, Cutoff, Lautheit, ueber 3 min\n");
    for (float v : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        auto p = base; p.move = v;
        const auto a = run (p, longRun);
        std::printf ("  %3.0f %%   Hub %5.1f dB   Weg %6.1f %%/min   Cutoff-Spanne %.2f oct, Weg %.2f oct/min   RMS %6.1f dB\n",
                     100.0 * v, a.levelRangeDb, a.levelPath, a.cutRangeOct, a.cutPath, a.rmsDb);
    }

    std::printf ("\nTempo (Bewegung 50 %%)\n");
    for (float v : { 0.1f, 1.0f, 4.0f })
    {
        auto p = base; p.tempo = v;
        const auto a = run (p, longRun);
        std::printf ("  %3.1f x   Hub %5.1f dB   Weg %6.1f %%/min   Cutoff-Spanne %.2f oct, Weg %.2f oct/min\n", (double) v, a.levelRangeDb, a.levelPath, a.cutRangeOct, a.cutPath);
    }

    std::printf ("\nDreh an Bewegung von 50 auf 100 %% nach 60 s: Pegel der Schichten davor und 0,5 s danach\n");
    {
        auto later = base; later.move = 1.0f;
        std::array<float, 5> before {}, after {};
        auto same = base;
        run (base, 61.0, &same, 60.0, &before);
        run (base, 61.0, &later, 60.0, &after);
        for (size_t i = 0; i < 5; ++i)
            std::printf ("  Schicht %d: %.3f auf %.3f (%+.1f dB)\n", (int) i + 1, (double) before[i], (double) after[i], db (after[i] / std::max (before[i], 1.0e-6f)));
    }

    std::printf ("\nSchwebung: Schicht Hoch allein als Sinus (Klassisch), Schwebungen je Sekunde und Pegelhub\n");
    for (float v : { 0.0f, 1.0f, 3.0f })
    {
        auto p = single (3); p.beat = v; p.move = 0.0f;
        const auto a = run (p, 66.0);
        std::printf ("  %3.0f %%   %.2f je s   Hub %5.1f dB   (Ton %.2f Hz)\n", 100.0 * v, a.beatsPerSec, a.envRangeDb, a.hz);
    }
    std::printf ("Schwebung je Schicht bei 100 %% (Sinus, Grundton D, Oktave 2, Stimmung Quinte)\n");
    for (int i = 0; i < 5; ++i)
    {
        auto p = single (i); p.move = 0.0f;
        const auto a = run (p, 126.0);
        std::printf ("  Schicht %d   %.3f je s (eine Schwebung alle %.1f s)   Ton %.1f Hz\n", i + 1, a.beatsPerSec, a.beatsPerSec > 0 ? 1.0 / a.beatsPerSec : 0.0, a.hz);
    }
    std::printf ("Schwebung bei den Teiltonbaenken: Schicht Hoch allein, Pegelhub der Huellkurve\n");
    for (int source : { 2, 3, 4, 5 })
    {
        std::printf ("  Tongenerator %d:", source);
        for (float v : { 0.0f, 1.0f, 3.0f })
        {
            auto p = single (3, source); p.beat = v; p.move = 0.0f;
            const auto a = run (p, 66.0);
            std::printf ("   %3.0f %%: %5.1f dB, %.2f je s", 100.0 * v, a.envRangeDb, a.beatsPerSec);
        }
        std::printf ("\n");
    }

    std::printf ("\nDrift: Schicht Hoch allein als Sinus, Schwebung 0, Tonhoehe je Sekunde ueber 3 min\n");
    for (float move : { 0.5f, 1.0f })
        for (float v : { 0.0f, 8.0f, 30.0f })
        {
            auto p = single (3); p.beat = 0.0f; p.driftCents = v; p.move = move;
            const auto a = run (p, longRun);
            std::printf ("  Bewegung %3.0f %%, Drift %4.1f ct   Spanne %5.2f ct   Weg %5.2f ct/min   (Ton %.3f Hz)\n", 100.0 * move, (double) v, a.centsRange, a.centsPath, a.hz);
        }

    std::printf ("\nFilterbewegung (Cutoff 1200 Hz), ueber 3 min\n");
    for (float v : { 0.0f, 1.0f, 3.0f })
    {
        auto p = base; p.filterMoveOct = v;
        const auto a = run (p, longRun);
        std::printf ("  %.1f oct   Cutoff-Spanne %.2f oct   Weg %.2f oct/min   Helligkeit %5.0f Hz\n", (double) v, a.cutRangeOct, a.cutPath, a.brightHz);
    }

    std::printf ("\nBreite: Seite gegen Mitte\n");
    for (float v : { 0.0f, 0.35f, 0.7f, 1.0f })
    {
        auto p = base; p.width = v;
        const auto a = run (p, shortRun + 40.0);
        std::printf ("  %3.0f %%   Seite %6.1f dB unter der Mitte\n", 100.0 * v, -a.sideDb);
    }

    std::printf ("\nRauschen: Pegel des ganzen Drones und des Rauschens allein (Schichten auf 0)\n");
    for (float v : { 0.0f, 0.15f, 0.5f, 1.0f })
    {
        auto p = base; p.noise = v;
        auto q = p; q.layer = { 0, 0, 0, 0, 0 };
        const auto a = run (p, shortRun), b = run (q, shortRun);
        std::printf ("  %3.0f %%   Drone %6.1f dB   Rauschen allein %6.1f dB\n", 100.0 * v, a.rmsDb, b.rmsDb);
    }

    std::printf ("\nRauschfarbe: Rauschen allein (100 %%), Helligkeit und Pegel hinter dem Filter\n");
    for (float cut : { 600.0f, 1200.0f, 8000.0f })
        for (float v : { 100.0f, 800.0f, 6000.0f })
        {
            auto p = base; p.noise = 1.0f; p.noiseColorHz = v; p.cutoffHz = cut; p.filterMoveOct = 0.0f; p.layer = { 0, 0, 0, 0, 0 };
            const auto a = run (p, shortRun);
            std::printf ("  Cutoff %5.0f Hz, Farbe %5.0f Hz   Helligkeit %5.0f Hz   Pegel %6.1f dB\n", (double) cut, (double) v, a.brightHz, a.rmsDb);
        }

    std::printf ("\nPegel der Schichten: jede einzeln von 0 auf 100 %% (die anderen wie in der Grundeinstellung)\n");
    for (size_t i = 0; i < 5; ++i)
    {
        auto lo = base, hi = base; lo.layer[i] = 0.0f; hi.layer[i] = 1.0f;
        const auto a = run (lo, shortRun), b = run (hi, shortRun);
        std::printf ("  Schicht %d   %6.1f auf %6.1f dB (%+.1f dB)   Helligkeit %5.0f auf %5.0f Hz\n", (int) i + 1, a.rmsDb, b.rmsDb, b.rmsDb - a.rmsDb, a.brightHz, b.brightHz);
    }

    std::printf ("\nWelle: alle Schichten Klassisch, dann alle Obertoene\n");
    for (int source : { 0, 1, 2 })
        for (int wave = 0; wave < 4; ++wave)
        {
            auto p = base; p.wave = wave; p.source = { source, source, source, source, source };
            const auto a = run (p, shortRun);
            std::printf ("  Tongenerator %d, Welle %d   Helligkeit %5.0f Hz   Pegel %6.1f dB\n", source, wave, a.brightHz, a.rmsDb);
        }

    std::printf ("\nTongenerator: alle Schichten gleich\n");
    for (int source = 0; source < 6; ++source)
    {
        auto p = base; p.source = { source, source, source, source, source };
        const auto a = run (p, shortRun + 40.0);
        std::printf ("  %d   Helligkeit %5.0f Hz   Pegel %6.1f dB   Hub der Huellkurve %5.1f dB   Seite %5.1f dB unter der Mitte\n", source, a.brightHz, a.rmsDb, a.envRangeDb, -a.sideDb);
    }

    std::printf ("\nStimmung, Grundton, Oktave: Toene der Schichten und Tonhoehe der Schicht Grund (Sinus)\n");
    for (int mood : { 0, 1, 6, 11 })
    {
        auto p = base; p.mood = mood;
        const auto a = run (p, 8.0);
        std::printf ("  Stimmung %2d   %d %d %d %d %d\n", mood, a.interval[0], a.interval[1], a.interval[2], a.interval[3], a.interval[4]);
    }
    for (int rootMidi : { 26, 38, 45, 50 })
    {
        auto p = single (1); p.beat = 0.0f; p.driftCents = 0.0f; p.rootMidi = rootMidi;
        const auto a = run (p, 12.0);
        std::printf ("  Grundton MIDI %d   %.2f Hz (soll %.2f)\n", rootMidi, a.hz, 440.0 * std::pow (2.0, (rootMidi - 69) / 12.0));
    }

    std::printf ("\nPegel (levelGain)\n");
    for (float dbv : { -36.0f, -9.0f, 6.0f })
    {
        auto p = base; p.levelGain = std::pow (10.0f, dbv / 20.0f);
        const auto a = run (p, shortRun);
        std::printf ("  %+5.1f dB   RMS %6.1f dB\n", (double) dbv, a.rmsDb);
    }
    return 0;
}
