// Test of the drone presets: g++ -O2 -std=c++17 tests/preset_test.cpp -o preset_test && ./preset_test Each preset
// runs for 40 seconds through drone generator, fat stage, air, reverb and its equalizer.
#include "../Source/DronePresets.h"
#include "../Source/Fattener.h"
#include "../Source/AirLayer.h"
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#include <atomic>
#include <thread>

int main()
{
    const double fs = 192000.0;
    int fails = 0;
    auto check = [&] (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; };
    auto within = [] (float v, float lo, float hi) { return v >= lo && v <= hi; };

    bool ranges = true, names = true, finite = true, peaks = true, loudness = true, binauralPure = true;

    // the EQ presets themselves: names unique, values in the range of regulators, no gain for species without gain
    bool eqRanges = true, eqNames = true, eqGains = true;
    for (int i = 0; i < eqPresets::count; ++i)
    {
        const auto& e = eqPresets::all[i];
        if (std::strcmp (e.name, eqPresets::standard.name) == 0) eqNames = false;
        for (int j = 0; j < i; ++j)
            if (std::strcmp (e.name, eqPresets::all[j].name) == 0) eqNames = false;
        for (const auto& b : e.bands)
        {
            if (b.type < 0 || b.type >= Equalizer::numTypes || ! within (b.freq, 20.0f, 20000.0f)
                || ! within (b.gainDb, -18.0f, 18.0f) || ! within (b.q, 0.2f, 10.0f)) eqRanges = false;
            if (! Equalizer::hasGain (b.type) && b.gainDb != 0.0f) eqGains = false;
        }
    }
    double quietest = 0.0, loudest = -200.0;

    // RMS and peak apply before the EQ: on this, tools/level.py balances (the level control sits before the Fat
    // stage, a compensation for the EQ would change the saturation).
    bool eqLevels = true;
    double eqMost = 0.0;
    // The measurement for each preset runs in parallel (each preset has its own building blocks), and is then
    // evaluated in sequence.
    struct Measured { double rmsDb = 0.0, peak = 0.0, eqDb = 0.0, eqPeak = 0.0; bool finite = true; };
    auto measure = [fs] (const DronePreset& p)
    {
        Measured m;
        DroneEngine drone; drone.prepare (fs);
        Fattener fattener; fattener.setParams (p.fat, p.fatColor); fattener.prepare (fs);
        const DroneParams params = p.params();
        Reverb reverb; reverb.prepare (fs / 4.0);
        AirLayer air; air.prepare (fs / 4.0);
        const ReverbParams reverbParams = p.reverbParams();
        Equalizer equalizer; equalizer.prepare (fs / 4.0);
        const EqParams eqParams = p.eqParams();

        // as in the plugin: Drone and fat in four times, then down (simply averaged here), then air, reverb and EQ
        std::vector<float> l (512), r (512), dl (128), dr (128);
        double sum = 0.0, peak = 0.0, eqSum = 0.0, eqPeak = 0.0; long n = 0;
        for (long pos = 0; pos < (long) (40.0 * fs); pos += 512)
        {
            std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
            drone.process (l.data(), r.data(), 512, params);
            fattener.process (l.data(), r.data(), 512);
            for (size_t s = 0; s < 128; ++s)
            {
                dl[s] = 0.25f * (l[4 * s] + l[4 * s + 1] + l[4 * s + 2] + l[4 * s + 3]);
                dr[s] = 0.25f * (r[4 * s] + r[4 * s + 1] + r[4 * s + 2] + r[4 * s + 3]);
            }
            AirParams airParams;
            airParams.amount = params.air; airParams.drive = drone.airDrive(); airParams.baseHz = drone.airBaseHz(); airParams.width = params.width;
            airParams.lines = params.airLines;      // Sparkle: missing here, a preset with its own glory had been measured differently
            air.process (dl.data(), dr.data(), 128, airParams);
            reverb.process (dl.data(), dr.data(), 128, reverbParams);
            for (int s = 0; s < 128; ++s)
            {
                const double a = dl[(size_t) s], b = dr[(size_t) s];
                if (! std::isfinite (a) || ! std::isfinite (b)) m.finite = false;
                peak = std::fmax (peak, std::fmax (std::fabs (a), std::fabs (b)));
                if (pos > (long) (10.0 * fs)) { sum += 0.5 * (a * a + b * b); ++n; }
            }
            equalizer.process (dl.data(), dr.data(), 128, eqParams);
            for (int s = 0; s < 128; ++s)
            {
                const double a = dl[(size_t) s], b = dr[(size_t) s];
                if (! std::isfinite (a) || ! std::isfinite (b)) m.finite = false;
                eqPeak = std::fmax (eqPeak, std::fmax (std::fabs (a), std::fabs (b)));
                if (pos > (long) (10.0 * fs)) eqSum += 0.5 * (a * a + b * b);
            }
        }
        m.rmsDb = 10.0 * std::log10 (sum / (double) n + 1.0e-20);
        m.eqDb = 10.0 * std::log10 (eqSum / (double) n + 1.0e-20);
        m.peak = peak; m.eqPeak = eqPeak;
        return m;
    };
    std::vector<Measured> measured ((size_t) dronePresets::count);
    {
        std::atomic<int> next { 0 };
        std::vector<std::thread> workers;
        const unsigned threads = std::max (1u, std::min (std::thread::hardware_concurrency(), 12u));
        for (unsigned t = 0; t < threads; ++t)
            workers.emplace_back ([&] { for (int i; (i = next.fetch_add (1)) < dronePresets::count;) measured[(size_t) i] = measure (dronePresets::all[i]); });
        for (auto& w : workers) w.join();
    }

    std::printf ("%-34s %8s %8s   %10s %8s  %s\n", "Preset", "RMS dB", "Spitze", "mit EQ dB", "Spitze", "EQ");
    for (int i = 0; i < dronePresets::count; ++i)
    {
        const auto& p = dronePresets::all[i];

        for (int j = 0; j < i; ++j)
            if (std::strcmp (p.name, dronePresets::all[j].name) == 0) names = false;

        bool ok = p.root >= 0 && p.root <= 11 && p.octave >= 0 && p.octave <= 2 && p.mood >= 0 && p.mood < DroneEngine::numMoods
               && p.wave >= 0 && p.wave <= 3 && (p.fugue == 0 || bach::fugue (p.fugue) != nullptr) && p.fugueMode >= 0 && p.fugueMode <= 2
               && p.slope >= 0 && p.slope <= 3
               && within (p.move, 0.0f, 1.0f) && within (p.tempo, 0.1f, 4.0f) && within (p.beat, 0.0f, 3.0f) && within (p.drift, 0.0f, 30.0f)
               && within (p.filterMove, 0.0f, 3.0f) && within (p.width, 0.0f, 1.0f) && within (p.noise, 0.0f, 1.0f)
               && within (p.noiseColor, 100.0f, 6000.0f) && within (p.levelDb, -36.0f, 6.0f) && within (p.fugueCycle, 8.0f, 600.0f)
               && within (p.cutoff, 20.0f, 20000.0f) && within (p.resonance, 0.0f, 1.0f) && within (p.driveDb, -12.0f, 30.0f)
               && within (p.bassComp, 0.0f, 1.0f) && within (p.fat, 0.0f, 1.0f) && within (p.fatColor, 0.0f, 1.0f)
               && within (p.binauralHz, 0.0f, 40.0f) && within (p.binauralDb, -48.0f, -6.0f)
               && p.reverb >= 0 && p.reverb <= reverbPresets::count && within (p.reverbMix, 0.0f, 1.0f)
               && p.lift >= 0 && p.lift <= 2 && within (p.smooth, 0.0f, 1.0f) && within (p.air, 0.0f, 1.0f)
               && p.eq >= 0 && p.eq <= eqPresets::count
               && within (p.ensemble.density, 0.0f, 1.0f) && within (p.ensemble.seconds, 8.0f, 180.0f)
               && within (p.thin, 0.0f, 1.0f) && within (p.saturation, 0.0f, 1.0f) && within (p.detune, 0.0f, 1.0f)
               // Fade and shine: a value in the range or exactly the value for "follows"
               && (p.fade == drone::follows || within (p.fade, 0.0f, 3.0f))
               && (p.airLines == drone::follows || within (p.airLines, 0.0f, 1.0f));
        if (i + 1 >= dronePresets::ambientFirst && i + 1 <= dronePresets::ambientLast)
            ok = ok && p.airLines == 0.0f && p.ensemble.enabled && ! p.ensemble.hold && std::popcount (p.soundscape.mask) == 3
                 && (p.soundscape.mask >> found::numCategories) == 0;
        if (p.binauralHz > 0.0f && p.eq != 0) binauralPure = false;
        for (float l : p.layer) ok = ok && within (l, 0.0f, 1.0f);
        for (int s : p.src) ok = ok && s >= 0 && s < drone::numSources;
        if (! ok) { ranges = false; std::printf ("   Wert ausserhalb des Reglerbereichs: %s\n", p.name); }

        const Measured& m = measured[(size_t) i];
        const double rmsDb = m.rmsDb, peak = m.peak, eqDb = m.eqDb, eqPeak = m.eqPeak;
        if (! m.finite) finite = false;
        std::printf ("%-34s %8.1f %8.3f   %10.1f %8.3f  %s\n", p.name, rmsDb, peak, eqDb, eqPeak, p.eq > 0 ? eqPresets::get (p.eq).name : "aus");
        if (p.eq == 0 && (eqDb != rmsDb || eqPeak != peak)) eqLevels = false;      // EQ from: bit-exactly passed through
        if (std::fabs (eqDb - rmsDb) > 2.5 || eqPeak > 0.9) eqLevels = false;
        eqMost = std::fmax (eqMost, std::fabs (eqDb - rmsDb));
        quietest = std::fmin (quietest, rmsDb); loudest = std::fmax (loudest, rmsDb);
        if (peak > 0.9) peaks = false;
        if (rmsDb < -24.0 || rmsDb > -16.0) loudness = false;
    }

    std::printf ("\nLeisestes Preset %.1f dB, lautestes %.1f dB (vor dem Regler Gain)\n", quietest, loudest);
    check (names, "jeder Name kommt nur einmal vor");
    bool groupsOk = true;
    int expected = dronePresets::first;
    for (const auto& g : dronePresets::groups)
    {
        if (g.first != expected || g.last < g.first) groupsOk = false;
        expected = g.last + 1;
    }
    check (groupsOk && expected == dronePresets::count + 1, "die Gruppen zeigen genau die neue Werksbank");
    check (ranges, "alle Werte liegen im Bereich ihrer Regler");
    check (eqNames, "EQ-Presets: jeder Name kommt nur einmal vor");
    check (eqRanges, "EQ-Presets: alle Werte liegen im Bereich ihrer Regler");
    check (eqGains, "EQ-Presets: Baender ohne Gain (Low Cut, High Cut, Notch, Band Pass) stehen auf 0 dB");
    check (binauralPure, "Presets mit binauraler Schwebung lassen den EQ aus");
    check (finite, "keine NaN");
    check (peaks, "Spitzen bleiben unter 0,9");
    check (loudness, "alle Presets sind aehnlich laut (RMS zwischen -24 und -16 dB)");
    std::printf ("groesste Pegelaenderung durch den EQ eines Presets: %.1f dB\n", eqMost);
    check (eqLevels, "der EQ eines Presets aendert den Pegel um hoechstens 2,5 dB, die Spitze bleibt unter 0,9, ohne EQ aendert sich nichts");

    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
