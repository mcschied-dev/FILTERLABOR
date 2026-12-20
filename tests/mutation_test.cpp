// Test of the preset mutation: c++ -O2 -std=c++20 -Wall -Wextra tests/mutation_test.cpp -o build/mutation_test && ./build/mutation_test
// Checks that amount 0 changes nothing, that every child stays inside the valid range and inside the span of the
// factory presets, that locks freeze their groups bit for bit, that the distance grows with the amount, that the
// same settings give the same child, that a parent outside the span is not pulled to its edge, that fields without
// effect keep the parent's value, and that levelled() trims the level of a child to the target. measure() includes
// the hall (bit equal to the old computation at mix 0), and levelled() raises the layer levels when levelDb is at
// +6 dB. matched() levels a child to its parent over a window of 20 s and pulls it back halfway when no room is
// left; an independent measurement with the hall (30 s after 30 s) judges children against their parents.
// FL_MUTATION_STUDY=1 adds the window study (about 80 s more).
#include "../Source/Mutation.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <future>
#include <memory>
#include <random>
#include <thread>
#include <vector>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }

bool same (float a, float b) { return std::bit_cast<uint32_t> (a) == std::bit_cast<uint32_t> (b); }
bool within (float v, float lo, float hi) { return v >= lo && v <= hi; }

/** Every field of a group bit-equal (own list, independent of the header). */
bool groupEqual (const DronePreset& a, const DronePreset& b, unsigned group)
{
    bool ok = true;
    if (group & mutate::key)
        ok = ok && a.root == b.root && a.octave == b.octave && a.mood == b.mood && a.fugue == b.fugue
               && a.fugueMode == b.fugueMode && same (a.fugueCycle, b.fugueCycle);
    if (group & mutate::layers)
    {
        ok = ok && a.wave == b.wave && a.lift == b.lift;
        for (int i = 0; i < 5; ++i) ok = ok && a.src[i] == b.src[i] && same (a.layer[i], b.layer[i]);
    }
    if (group & mutate::motion)
        ok = ok && same (a.move, b.move) && same (a.tempo, b.tempo) && same (a.beat, b.beat) && same (a.drift, b.drift)
               && same (a.filterMove, b.filterMove) && same (a.width, b.width) && same (a.noise, b.noise)
               && same (a.noiseColor, b.noiseColor) && same (a.detune, b.detune) && same (a.fade, b.fade)
               && same (a.ensemble.density, b.ensemble.density) && same (a.ensemble.seconds, b.ensemble.seconds);
    if (group & mutate::filter)
        ok = ok && same (a.cutoff, b.cutoff) && same (a.resonance, b.resonance) && same (a.driveDb, b.driveDb)
               && a.slope == b.slope && same (a.bassComp, b.bassComp) && same (a.saturation, b.saturation);
    if (group & mutate::space)
        ok = ok && a.reverb == b.reverb && same (a.reverbMix, b.reverbMix);
    if (group & mutate::colour)
        ok = ok && same (a.smooth, b.smooth) && same (a.air, b.air) && same (a.airLines, b.airLines) && same (a.fat, b.fat)
               && same (a.fatColor, b.fatColor) && a.eq == b.eq && same (a.thin, b.thin);
    return ok;
}

/** The fields a mutation must never touch. */
bool untouchedEqual (const DronePreset& a, const DronePreset& b)
{
    return a.name == b.name && same (a.binauralHz, b.binauralHz) && same (a.binauralDb, b.binauralDb) && same (a.levelDb, b.levelDb)
        && a.ensemble.enabled == b.ensemble.enabled && a.ensemble.hold == b.ensemble.hold
        && a.soundscape.mask == b.soundscape.mask && same (a.soundscape.levelDb, b.soundscape.levelDb)
        && same (a.soundscape.density, b.soundscape.density) && same (a.soundscape.toneHz, b.soundscape.toneHz)
        && same (a.soundscape.reverb, b.soundscape.reverb);
}

constexpr unsigned allGroups = mutate::key | mutate::layers | mutate::motion | mutate::filter | mutate::space | mutate::colour;

bool allEqual (const DronePreset& a, const DronePreset& b) { return groupEqual (a, b, allGroups) && untouchedEqual (a, b); }

/** The valid range that tests/preset_test.cpp demands (without the checks that only apply to the ambient rows). */
bool validRange (const DronePreset& p)
{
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
           && (p.fade == drone::follows || within (p.fade, 0.0f, 3.0f))
           && (p.airLines == drone::follows || within (p.airLines, 0.0f, 1.0f));
    for (float l : p.layer) ok = ok && within (l, 0.0f, 1.0f);
    for (int s : p.src) ok = ok && s >= 0 && s < drone::numSources;
    return ok;
}

/** Smallest and largest value of each continuous field over the factory table (own computation). */
struct Spans
{
    static constexpr int n = 30;
    float lo[n], hi[n];

    static void values (const DronePreset& p, float* v)
    {
        const float list[n] = { p.move, p.tempo, p.beat, p.drift, p.filterMove, p.width, p.noise, p.noiseColor, p.detune,
                                p.ensemble.density, p.ensemble.seconds, p.layer[0], p.layer[1], p.layer[2], p.layer[3], p.layer[4],
                                p.fugueCycle, p.cutoff, p.resonance, p.driveDb, p.bassComp, p.saturation, p.reverbMix,
                                p.smooth, p.air, p.fat, p.fatColor, p.thin, p.fade, p.airLines };
        std::memcpy (v, list, sizeof (list));
    }

    Spans()
    {
        for (int i = 0; i < n; ++i) { lo[i] = 1.0e9f; hi[i] = -1.0e9f; }
        for (const auto& p : dronePresets::all)
        {
            float v[n];
            values (p, v);
            for (int i = 0; i < n; ++i)
            {
                if (i >= n - 2 && drone::isFollowing (v[i])) continue;     // fade and airLines: only the set values
                lo[i] = std::min (lo[i], v[i]); hi[i] = std::max (hi[i], v[i]);
            }
        }
        for (int i = n - 2; i < n; ++i) { lo[i] = 0.0f; hi[i] = std::max (hi[i], 0.0f); }
    }

    bool inside (const DronePreset& p) const
    {
        float v[n];
        values (p, v);
        for (int i = 0; i < n; ++i)
        {
            if (i >= n - 2 && drone::isFollowing (v[i])) continue;
            if (! within (v[i], lo[i], hi[i])) return false;
        }
        return true;
    }
};

/** Fields that move in the logarithm of their value: tempo, noise colour, fugue cycle, cutoff. */
bool isLog (int i) { return i == 1 || i == 7 || i == 16 || i == 17; }

/** Position of v on the scale of field i (the logarithm for the log fields). */
double scaled (int i, float v) { return isLog (i) ? std::log ((double) v) : (double) v; }

/** Number of characters of a UTF-8 string (lead bytes only). */
int characters (const char* text)
{
    int n = 0;
    for (const char* c = text; *c != 0; ++c) n += ((unsigned char) *c & 0xC0u) != 0x80u ? 1 : 0;
    return n;
}

/** Prints text left aligned in a column of the given width in characters. */
void printPadded (const char* text, int width)
{
    std::printf ("%s", text);
    for (int i = characters (text); i < width; ++i) std::printf (" ");
}

int loudLayers (const DronePreset& p)
{
    int count = 0;
    for (float l : p.layer) count += l >= 0.15f ? 1 : 0;
    return count;
}

/** Copy of mutate::measure before the hall came in (commit 07d3311), to show that a dry preset measures the same. */
mutate::Level oldMeasure (const DronePreset& preset, double seconds = 6.0, double prerollSeconds = 4.0)
{
    constexpr double fs = 192000.0;
    constexpr int block = 512, down = block / 4;
    auto drone = std::make_unique<DroneEngine>();
    drone->prepare (fs);
    Fattener fattener; fattener.setParams (preset.fat, preset.fatColor); fattener.prepare (fs);
    AirLayer air; air.prepare (fs / 4.0);
    const DroneParams params = preset.params();

    std::vector<float> l (block), r (block), dl (down), dr (down);
    const long total = (long) ((prerollSeconds + seconds) * fs), from = (long) (prerollSeconds * fs / 4.0);
    double sum = 0.0, peak = 0.0;
    long n = 0;
    bool finite = true;
    for (long pos = 0; pos < total; pos += block)
    {
        std::fill (l.begin(), l.end(), 0.0f); std::fill (r.begin(), r.end(), 0.0f);
        drone->process (l.data(), r.data(), block, params);
        fattener.process (l.data(), r.data(), block);
        for (size_t s = 0; s < (size_t) down; ++s)
        {
            dl[s] = 0.25f * (l[4 * s] + l[4 * s + 1] + l[4 * s + 2] + l[4 * s + 3]);
            dr[s] = 0.25f * (r[4 * s] + r[4 * s + 1] + r[4 * s + 2] + r[4 * s + 3]);
        }
        AirParams airParams;
        airParams.amount = params.air; airParams.drive = drone->airDrive(); airParams.baseHz = drone->airBaseHz();
        airParams.width = params.width; airParams.lines = params.airLines;
        air.process (dl.data(), dr.data(), down, airParams);
        for (int s = 0; s < down; ++s)
        {
            const double a = dl[(size_t) s], b = dr[(size_t) s];
            if (! std::isfinite (a) || ! std::isfinite (b)) { finite = false; continue; }
            peak = std::max (peak, std::max (std::fabs (a), std::fabs (b)));
            if (pos / 4 + s >= from) { sum += 0.5 * (a * a + b * b); ++n; }
        }
    }
    mutate::Level level;
    level.finite = finite;
    level.peak = (float) peak;
    if (n > 0) level.rmsDb = (float) std::max (-120.0, 10.0 * std::log10 (sum / (double) n + 1.0e-20));
    return level;
}

/** Independent measurement: the chain of tests/preset_test.cpp with the hall and without the EQ, by default
    10 s after 12 s of preroll at 192 kHz. Written here on its own, without anything from Mutation.h. */
double chainDb (const DronePreset& p, double from = 12.0, double length = 10.0)
{
    constexpr double fs = 192000.0;
    DroneEngine drone; drone.prepare (fs);
    Fattener fattener; fattener.setParams (p.fat, p.fatColor); fattener.prepare (fs);
    const DroneParams params = p.params();
    Reverb reverb; reverb.prepare (fs / 4.0);
    AirLayer air; air.prepare (fs / 4.0);
    const ReverbParams reverbParams = p.reverbParams();
    std::vector<float> l (512), r (512), dl (128), dr (128);
    double sum = 0.0; long n = 0;
    for (long pos = 0; pos < (long) ((from + length) * fs); pos += 512)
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
        airParams.lines = params.airLines;
        air.process (dl.data(), dr.data(), 128, airParams);
        reverb.process (dl.data(), dr.data(), 128, reverbParams);
        if (pos >= (long) (from * fs))
            for (int s = 0; s < 128; ++s) { const double a = dl[(size_t) s], b = dr[(size_t) s]; sum += 0.5 * (a * a + b * b); ++n; }
    }
    return 10.0 * std::log10 (sum / (double) std::max (n, 1L) + 1.0e-20);
}

/** Runs job (i) for i in 0 .. count - 1 on all cores. */
template <typename Job>
void parallel (int count, Job job)
{
    std::atomic<int> next { 0 };
    std::vector<std::thread> workers;
    const int threads = (int) std::max (1u, std::thread::hardware_concurrency());
    for (int t = 0; t < threads; ++t)
        workers.emplace_back ([&] { for (int i; (i = next.fetch_add (1)) < count;) job (i); });
    for (auto& w : workers) w.join();
}

/** Number (1 based) of the reverb preset with the longest decay. */
int longestReverb()
{
    int best = 1;
    for (int i = 1; i <= reverbPresets::count; ++i)
        if (reverbPresets::get (i).decay > reverbPresets::get (best).decay) best = i;
    return best;
}

/** Value at quantile q (0 to 1) of the values, nearest rank. */
double quantile (std::vector<double> values, double q)
{
    if (values.empty()) return 0.0;
    std::sort (values.begin(), values.end());
    const size_t k = (size_t) std::min ((double) values.size() - 1.0, std::ceil (q * (double) values.size()) - 1.0);
    return values[k];
}

double seconds (std::chrono::steady_clock::time_point since)
{
    return std::chrono::duration<double> (std::chrono::steady_clock::now() - since).count();
}
}

int main()
{
    const auto start = std::chrono::steady_clock::now();
    std::mt19937 rng (20261220);
    auto randomRow = [&] { return (int) (rng() % (uint32_t) dronePresets::count); };
    auto randomUnit = [&] { return (float) ((double) rng() / 4294967296.0); };
    const Spans spans;

    // 1. amount 0 returns the parent
    {
        bool ok = true;
        for (int i = 0; i < 20; ++i)
        {
            const auto& parent = dronePresets::all[(i * 11) % dronePresets::count];
            const DronePreset child = mutate::mutated (parent, { 0.0f, 0u, (uint32_t) (i + 1) });
            ok = ok && mutate::distance (parent, child) == 0.0f && allEqual (parent, child);
        }
        check (ok, "amount 0: 20 Kinder mit Abstand 0 zum Elternteil");
    }

    // 2, 5, 8: 3000 mutations with random parent, amount and locks
    {
        bool valid = true, inSpan = true, untouched = true, twoLayers = true, notFewer = true;
        int fewParents = 0, fewChildren = 0;
        for (int i = 0; i < 3000; ++i)
        {
            const auto& parent = dronePresets::all[randomRow()];
            const mutate::Settings s { randomUnit(), (unsigned) (rng() % 64u), (uint32_t) (1000 + i) };
            const DronePreset child = mutate::mutated (parent, s);
            if (! validRange (child)) { if (valid) std::printf ("   ausserhalb des Reglerbereichs: Kind von %s\n", parent.name); valid = false; }
            if (! spans.inside (child)) { if (inSpan) std::printf ("   ausserhalb der Spanne: Kind von %s\n", parent.name); inSpan = false; }
            if (! untouchedEqual (parent, child)) untouched = false;
            const int parentLoud = loudLayers (parent), childLoud = loudLayers (child);
            if (parentLoud >= 2 && childLoud < 2) twoLayers = false;
            if (childLoud < std::min (2, parentLoud)) notFewer = false;
            if (parentLoud < 2) { ++fewParents; if (childLoud < 2) ++fewChildren; }
        }
        check (valid, "3000 Kinder: jedes Feld im Reglerbereich wie in preset_test");
        check (inSpan, "3000 Kinder: jedes stetige Feld in der Spanne der Werkspresets");
        check (untouched, "3000 Kinder: Name, Binaural, levelDb, Ensemble an/Halten und Fundklang-Szene unberuehrt");
        int rowsFew = 0;
        for (const auto& p : dronePresets::all) rowsFew += loudLayers (p) < 2 ? 1 : 0;
        std::printf ("   Werkspresets mit weniger als zwei Schichten ab 0,15: %d von %d, davon gezogen: %d Eltern, %d Kinder mit weniger als zwei\n",
                     rowsFew, dronePresets::count, fewParents, fewChildren);
        check (twoLayers, "3000 Kinder: mindestens zwei Schichten ab 0,15, wo der Elternteil zwei hat");
        check (notFewer, "3000 Kinder: nie weniger laute Schichten als min (2, Elternteil)");
    }

    // 3. each lock alone freezes its group at amount 1
    {
        const unsigned groups[6] = { mutate::key, mutate::layers, mutate::motion, mutate::filter, mutate::space, mutate::colour };
        const char* names[6] = { "key", "layers", "motion", "filter", "space", "colour" };
        for (int g = 0; g < 6; ++g)
        {
            bool ok = true;
            for (int i = 0; i < 300; ++i)
            {
                const auto& parent = dronePresets::all[randomRow()];
                ok = ok && groupEqual (parent, mutate::mutated (parent, { 1.0f, groups[g], (uint32_t) (5000 + i) }), groups[g]);
            }
            char text[120];
            std::snprintf (text, sizeof (text), "Sperre %s: 300 Kinder bei amount 1 lassen die Gruppe bitgleich", names[g]);
            check (ok, text);
        }
    }

    // 4. all locks: the child is the parent
    {
        bool ok = true;
        for (int i = 0; i < 300; ++i)
        {
            const auto& parent = dronePresets::all[randomRow()];
            const DronePreset child = mutate::mutated (parent, { 1.0f, allGroups, (uint32_t) (9000 + i) });
            ok = ok && mutate::distance (parent, child) == 0.0f && allEqual (parent, child);
        }
        check (ok, "alle sechs Sperren: Kind gleich Elternteil, Abstand 0");
    }

    // 6. distance grows with the amount
    {
        const float amounts[3] = { 0.1f, 0.4f, 0.9f };
        double mean[3] = {};
        for (int a = 0; a < 3; ++a)
        {
            for (int i = 0; i < 300; ++i)
            {
                const auto& parent = dronePresets::all[randomRow()];
                mean[a] += mutate::distance (parent, mutate::mutated (parent, { amounts[a], 0u, (uint32_t) (20000 + i) }));
            }
            mean[a] /= 300.0;
        }
        std::printf ("   mittlerer Abstand: amount 0,1: %.4f, 0,4: %.4f, 0,9: %.4f\n", mean[0], mean[1], mean[2]);
        check (mean[0] < mean[1] && mean[1] < mean[2], "der mittlere Abstand waechst mit amount");
    }

    // 7. reproducible, and another seed gives another child
    {
        bool reproducible = true;
        int different = 0;
        for (int i = 0; i < 100; ++i)
        {
            const auto& parent = dronePresets::all[randomRow()];
            const mutate::Settings s { 0.5f, mutate::key, (uint32_t) (30000 + i) };
            const DronePreset a = mutate::mutated (parent, s), b = mutate::mutated (parent, s);
            reproducible = reproducible && allEqual (a, b);
            const DronePreset c = mutate::mutated (parent, { 0.5f, mutate::key, (uint32_t) (40000 + i) });
            different += allEqual (a, c) ? 0 : 1;
        }
        std::printf ("   anderer Seed, anderes Kind: %d von 100\n", different);
        check (reproducible, "gleiche Einstellungen ergeben dasselbe Kind");
        check (different >= 95, "ein anderer Seed ergibt in mindestens 95 von 100 Faellen ein anderes Kind");
    }

    // 9. levelled: 12 children at amount 0.6, rendered in parallel
    {
        const int rows[12] = { 0, 20, 45, 80, 120, 150, 175, 189, 5, 60, 100, 140 };
        struct Result { DronePreset child; mutate::Level before, after; };
        std::vector<Result> results (12, Result { dronePresets::all[0], {}, {} });
        std::vector<std::thread> workers;
        for (int i = 0; i < 12; ++i)
            workers.emplace_back ([&results, &rows, i]
            {
                const DronePreset child = mutate::mutated (dronePresets::all[rows[i]], { 0.6f, mutate::key, (uint32_t) (777 + i) });
                const DronePreset trimmed = mutate::levelled (child);
                results[(size_t) i] = { trimmed, mutate::measure (child), mutate::measure (trimmed) };
            });
        for (auto& w : workers) w.join();

        bool ok = true, peaks = true;
        std::printf ("   ");
        printPadded ("Elternteil", 35);
        std::printf ("%9s %9s %9s %7s\n", "vorher dB", "levelDb", "nachher", "Spitze");
        double worstMiss = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const auto& r = results[(size_t) i];
            const bool atLimit = r.child.levelDb <= -36.0f || r.child.levelDb >= 6.0f;
            const bool hit = std::fabs (r.after.rmsDb + 18.5f) <= 0.5f || atLimit;
            std::printf ("   ");
            printPadded (dronePresets::all[rows[i]].name, 35);
            std::printf ("%9.2f %9.2f %9.2f %7.3f%s\n", r.before.rmsDb, r.child.levelDb,
                         r.after.rmsDb, r.after.peak, atLimit ? "  (levelDb am Anschlag)" : "");
            if (! atLimit) worstMiss = std::max (worstMiss, (double) std::fabs (r.after.rmsDb + 18.5f));
            ok = ok && hit;
            peaks = peaks && r.after.finite && r.after.peak < 0.9f && r.before.finite;
        }
        std::printf ("   groesste Abweichung vom Ziel ohne Anschlag: %.3f dB\n", worstMiss);
        check (ok, "levelled: 12 Kinder bei amount 0,6 auf -18,5 dB +- 0,5 dB oder levelDb am Anschlag");
        check (peaks, "levelled: Spitze unter 0,9 und endlich in allen Faellen");
    }

    // 11. a parent outside the factory span: a small amount does not pull it to the edge, amount 1 stays in the widened span
    {
        DronePreset parent = dronePresets::all[0];
        parent.resonance = 0.9f; parent.saturation = 0.0f; parent.layer[4] = 1.0f; parent.tempo = 4.0f;
        float pv[Spans::n];
        Spans::values (parent, pv);
        double worstShare = 0.0;
        int worstField = -1;
        bool small = true, widened = true;
        for (int i = 0; i < 200; ++i)
        {
            for (const float amount : { 0.01f, 1.0f })
            {
                const DronePreset child = mutate::mutated (parent, { amount, 0u, (uint32_t) (50000 + i) });
                float cv[Spans::n];
                Spans::values (child, cv);
                for (int f = 0; f < Spans::n; ++f)
                {
                    if (f >= Spans::n - 2 && (drone::isFollowing (pv[f]) || drone::isFollowing (cv[f]))) continue;
                    const float lo = std::min (spans.lo[f], pv[f]), hi = std::max (spans.hi[f], pv[f]);
                    if (! within (cv[f], lo, hi)) widened = false;
                    if (amount < 0.5f)
                    {
                        if (f == 22 && child.reverb != parent.reverb) continue;   // reverb mix follows a changed reverb choice
                        const double width = scaled (f, spans.hi[f]) - scaled (f, spans.lo[f]);
                        const double share = width > 0.0 ? std::fabs (scaled (f, cv[f]) - scaled (f, pv[f])) / width : (cv[f] != pv[f] ? 1.0 : 0.0);
                        if (share > worstShare) { worstShare = share; worstField = f; }
                        if (share > 0.05) small = false;
                    }
                }
            }
        }
        std::printf ("   Elternteil ausserhalb der Spanne (Resonance 0,9, Saturation 0, Schicht 5 1,0, Tempo 4): resonance %.2f bis %.2f, saturation %.2f bis %.2f\n",
                     spans.lo[18], spans.hi[18], spans.lo[21], spans.hi[21]);
        std::printf ("   amount 0,01, 200 Seeds: groesste Bewegung %.2f %% der Spanne (Feld %d)\n", 100.0 * worstShare, worstField);
        check (small, "amount 0,01: kein Feld bewegt sich um mehr als 5 % seiner Spanne, auch ausserhalb der Werksspanne");
        check (widened, "amount 1: kein Feld verlaesst die um den Elternwert erweiterte Spanne");
    }

    // 12. fields without effect keep the parent's value
    {
        bool fugueOk = true, ensembleOk = true;
        int noFugue = 0, fugueChanged = 0, ensembleOff = 0;
        for (int i = 0; i < 300; ++i)
        {
            const auto& parent = dronePresets::all[randomRow()];
            const DronePreset child = mutate::mutated (parent, { 1.0f, 0u, (uint32_t) (60000 + i) });
            if (child.fugue == 0)
            {
                ++noFugue;
                fugueChanged += parent.fugue != 0 ? 1 : 0;
                fugueOk = fugueOk && child.fugueMode == parent.fugueMode && same (child.fugueCycle, parent.fugueCycle);
            }
        }
        for (int i = 0; i < 300; ++i)
        {
            const auto& parent = dronePresets::all[randomRow()];
            const DronePreset child = mutate::mutated (parent, { 1.0f, 0u, (uint32_t) (70000 + i) });
            if (! child.ensemble.enabled)
            {
                ++ensembleOff;
                ensembleOk = ensembleOk && same (child.ensemble.density, parent.ensemble.density)
                                        && same (child.ensemble.seconds, parent.ensemble.seconds);
            }
        }
        std::printf ("   300 Kinder ohne Fuge: %d (davon Elternteil mit Fuge: %d), 300 Kinder mit Ensemble aus: %d\n",
                     noFugue, fugueChanged, ensembleOff);
        check (fugueOk && noFugue > 0, "Kind ohne Fuge: fugueMode und fugueCycle wie beim Elternteil");
        check (ensembleOk && ensembleOff > 0, "Ensemble aus: density und seconds wie beim Elternteil");
    }

    // 13. hall mix 0: measure gives the same numbers as the copy of the old computation, bit for bit
    {
        std::vector<DronePreset> dry;
        for (const auto& p : dronePresets::all)
            if ((p.reverb == 0 || p.reverbMix <= 0.0f) && dry.size() < 6) dry.push_back (p);
        for (const int row : { 1, 60, 150 })                       // presets with hall, the hall taken away
        {
            DronePreset p = dronePresets::all[row];
            p.reverb = 0; p.reverbMix = 0.0f;
            dry.push_back (p);
        }
        DronePreset zeroMix = dronePresets::all[60];               // a hall chosen, but mix 0
        zeroMix.reverb = longestReverb(); zeroMix.reverbMix = 0.0f;
        dry.push_back (zeroMix);
        std::vector<mutate::Level> now (dry.size()), old (dry.size());
        parallel ((int) dry.size(), [&] (int i) { now[(size_t) i] = mutate::measure (dry[(size_t) i]); old[(size_t) i] = oldMeasure (dry[(size_t) i]); });
        bool ok = true;
        for (size_t i = 0; i < dry.size(); ++i)
            ok = ok && same (now[i].rmsDb, old[i].rmsDb) && same (now[i].peak, old[i].peak) && now[i].finite == old[i].finite;
        std::printf ("   %zu Presets ohne Hall (6 aus der Tabelle, 3 mit entferntem Hall, 1 mit Hall-Preset und Mix 0), z. B. %s: %.4f dB, Spitze %.5f\n",
                     dry.size(), dry[0].name, now[0].rmsDb, now[0].peak);
        check (ok, "Hall-Mix 0: measure liefert bitgleich RMS und Spitze der alten Rechnung (Kopie im Test)");
    }

    // 14. Matching a child to its parent. A drone changes its own loudness over time (fugue lines, wandering
    // layers) by up to 4.5 dB between windows of 6 to 10 s (round 1 of this follow up), so the judge is an
    // independent measurement in a later and longer window: 30 s after 30 s. Same 30 children as before:
    // parents 1, 5, 23, 60, 101, 150, amount 0.6, lock key, five seeds each.
    {
        const auto t0 = std::chrono::steady_clock::now();
        const int rows[6] = { 1, 5, 23, 60, 101, 150 };
        constexpr double judgeFrom = 30.0, judgeLength = 30.0;
        const bool study = std::getenv ("FL_MUTATION_STUDY") != nullptr;
        struct Window { double seconds, preroll; };
        const Window windows[4] = { { 6.0, 4.0 }, { 12.0, 4.0 }, { 20.0, 5.0 }, { 30.0, 5.0 } };
        const int numWindows = study ? 4 : 0;

        struct Child
        {
            int row = 0, parentIndex = 0; uint32_t seed = 0;
            DronePreset child = dronePresets::all[0];
            mutate::Matched match;
            double matchJudge = 0.0;
            double studyJudge[4] = {};
        };
        std::vector<Child> children;
        for (int r = 0; r < 6; ++r)
            for (uint32_t k = 0; k < 5; ++k)
            {
                Child c; c.row = rows[r]; c.parentIndex = r; c.seed = 900u + 10u * (uint32_t) rows[r] + k;
                c.child = mutate::mutated (dronePresets::all[c.row], { 0.6f, mutate::key, c.seed });
                c.match.preset = c.child;
                children.push_back (c);
            }
        double parentJudge[6] = {};
        double parentTarget[4][6] = {};

        // Study only: the parents measured in each window (the levelling targets).
        if (study)
            parallel (6 * numWindows, [&] (int i)
            {
                const Window& w = windows[i / 6];
                parentTarget[i / 6][i % 6] = mutate::measure (dronePresets::all[rows[i % 6]], w.seconds, w.preroll).rmsDb;
            });

        // One pool: the parents' judges, matched() and its judge per child, and in the study each window's
        // levelling and its judge. Largest jobs first.
        const uint32_t noRoomSeeds[3] = { 1130, 1131, 1133 };     // C2c, see below
        struct Plain { mutate::Levelling level; double judge = 0.0; };
        std::vector<Plain> plain (3);
        auto childOf = [&children] (uint32_t seed) -> Child& { return *std::find_if (children.begin(), children.end(), [seed] (const Child& x) { return x.seed == seed; }); };
        std::vector<std::pair<int, int>> jobs;                 // (kind, index): 0 matched, 1 study, 2 parent judge, 3 plain
        for (int i = 0; i < 3; ++i) jobs.push_back ({ 3, i });
        for (int i = 0; i < 30; ++i) jobs.push_back ({ 0, i });
        for (int i = 0; i < 30 * numWindows; ++i) jobs.push_back ({ 1, i });
        for (int i = 0; i < 6; ++i) jobs.push_back ({ 2, i });
        parallel ((int) jobs.size(), [&] (int j)
        {
            const auto [kind, i] = jobs[(size_t) j];
            if (kind == 2) { parentJudge[i] = chainDb (dronePresets::all[rows[i]], judgeFrom, judgeLength); return; }
            if (kind == 3)
            {
                // Plain levelling in the window of matched() (two rounds, the computation matched() starts with).
                // Its own measurement of the parent: the same deterministic render as inside matched().
                const Child& c = childOf (noRoomSeeds[i]);
                const float target = mutate::measure (dronePresets::all[c.row], 20.0, 5.0).rmsDb;
                plain[(size_t) i].level = mutate::detail::levelling (c.child, target, 2, 20.0, 5.0, nullptr, true);
                plain[(size_t) i].judge = chainDb (plain[(size_t) i].level.preset, judgeFrom, judgeLength);
                return;
            }
            if (kind == 0)
            {
                Child& c = children[(size_t) i];
                c.match = mutate::matched (dronePresets::all[c.row], c.child);
                c.matchJudge = chainDb (c.match.preset, judgeFrom, judgeLength);
                return;
            }
            Child& c = children[(size_t) (i % 30)];
            const int w = i / 30;
            const DronePreset levelled = mutate::levelled (c.child, (float) parentTarget[w][c.parentIndex], 3, windows[w].seconds, windows[w].preroll);
            c.studyJudge[w] = chainDb (levelled, judgeFrom, judgeLength);
        });

        // C2a: window study, printed only
        if (study)
        {
            std::printf ("   Fensterstudie (Urteil: 30 s nach 30 s), |Kind - Elternteil| ueber 30 Kinder:\n");
            for (int w = 0; w < 4; ++w)
            {
                std::vector<double> d;
                int within2 = 0;
                for (const auto& c : children)
                {
                    const double x = std::fabs (c.studyJudge[w] - parentJudge[c.parentIndex]);
                    d.push_back (x);
                    within2 += x <= 2.0 ? 1 : 0;
                }
                std::printf ("   levelled %2.0f s nach %.0f s: Median %.2f dB, 90 %% %.2f dB, innerhalb 2 dB: %d von 30\n",
                             windows[w].seconds, windows[w].preroll, quantile (d, 0.5), quantile (d, 0.9), within2);
            }
        }
        else
            std::printf ("   Fensterstudie uebersprungen (FL_MUTATION_STUDY=1 schaltet sie ein, rund 80 s)\n");

        // C2b: the gate. matched() with its defaults (20 s after 5 s).
        // Limits as asked for: median at most 1.5 dB, at least 24 of 30 within 3 dB.
        std::vector<double> d;
        int within3 = 0;
        std::printf ("   ");
        printPadded ("Elternteil", 22);
        std::printf ("%5s %8s %8s %7s %7s %7s  %s\n", "Seed", "Eltern", "Kind", "Diff", "miss", "levelDb", "");
        for (const auto& c : children)
        {
            const double diff = c.matchJudge - parentJudge[c.parentIndex];
            d.push_back (std::fabs (diff));
            within3 += std::fabs (diff) <= 3.0 ? 1 : 0;
            std::printf ("   ");
            printPadded (dronePresets::all[c.row].name, 22);
            std::printf ("%5u %8.2f %8.2f %+7.2f %+7.2f %7.2f  %s%s%s\n", c.seed, parentJudge[c.parentIndex], c.matchJudge, diff,
                         c.match.missDb, c.match.preset.levelDb, c.match.pulledBack ? "zurueckgezogen " : "",
                         c.match.levelledAtLimit ? "am Anschlag " : "", std::fabs (diff) > 3.0 ? "AUSSERHALB 3 dB" : "");
        }
        for (const auto& c : children)
        {
            const double diff = c.matchJudge - parentJudge[c.parentIndex];
            if (std::fabs (diff) > 3.0)
                std::printf ("   ausserhalb 3 dB: %s Seed %u, %+.2f dB, %s, %s, eigene Schaetzung %+.2f dB\n", dronePresets::all[c.row].name,
                             c.seed, diff, c.match.pulledBack ? "zurueckgezogen" : "nicht zurueckgezogen",
                             c.match.levelledAtLimit ? "levelDb am Anschlag" : "levelDb nicht am Anschlag", c.match.missDb);
        }
        const double median = quantile (d, 0.5);
        std::printf ("   matched: Median %.2f dB, 90 %% %.2f dB, innerhalb 3 dB: %d von 30, innerhalb 1,5 dB: %d von 30\n", median,
                     quantile (d, 0.9), within3, (int) std::count_if (d.begin(), d.end(), [] (double x) { return x <= 1.5; }));
        check (median <= 1.5, "matched: Median von |Kind - Elternteil| hoechstens 1,5 dB (Urteil 30 s nach 30 s)");
        check (within3 >= 24, "matched: mindestens 24 von 30 Kindern innerhalb 3 dB");
        bool valid = true;
        for (const auto& c : children) valid = valid && validRange (c.match.preset);
        check (valid, "matched: alle 30 Kinder im Reglerbereich");
        // A child made not finite cannot be built from the factory table; matched() then returns the child
        // unchanged with finite false (early return, see its doc comment). Here every render must be finite.
        bool finite = true;
        int measured = 0;
        for (const auto& c : children) { finite = finite && c.match.finite; measured += c.match.measured ? 1 : 0; }
        std::printf ("   childDb gemessen nach der letzten Korrektur: %d von 30, sonst lineare Schaetzung\n", measured);
        check (finite, "matched: alle 30 Kinder mit finite (Elternteil und jede Berechnung endlich)");

        // C2c: the three Mönchschor children that had no room in round 1: plain levelling against matched().
        {
            const uint32_t* seeds = noRoomSeeds;
            bool never = true;
            for (int i = 0; i < 3; ++i)
            {
                const Child& c = childOf (seeds[i]);
                const double plainMiss = plain[(size_t) i].level.estimateDb - c.match.parentDb;
                std::printf ("   Mönchschor Seed %u: Fehlbetrag ohne Zurueckziehen %+.2f dB (Urteil %+.2f dB), mit matched %+.2f dB (Urteil %+.2f dB)%s\n",
                             seeds[i], plainMiss, plain[(size_t) i].judge - parentJudge[c.parentIndex], c.match.missDb,
                             c.matchJudge - parentJudge[c.parentIndex], c.match.pulledBack ? ", zurueckgezogen" : ", nicht zurueckgezogen");
                never = never && std::fabs (c.match.missDb) <= std::fabs (plainMiss) + 1.0e-4;
            }
            check (never, "Mönchschor 1130, 1131, 1133: matched ersetzt den einfachen Kandidaten nie durch einen mit groesserem Fehlbetrag");
        }
        std::printf ("   Dauer des Abschnitts: %.1f s\n", seconds (t0));
    }

    // Sections 16 and 17 need only a few threads each: they run in the background while 14d and 15 run, and
    // print in their own sections. The timings of 16 are therefore taken with other work on the machine (at most
    // about 14 threads on 14 cores).
    DronePreset hall = mutate::mutated (dronePresets::all[60], { 0.6f, mutate::key, 4242u });
    hall.reverb = longestReverb(); hall.reverbMix = 0.3f;
    DronePreset dry = hall;
    dry.reverb = 0; dry.reverbMix = 0.0f;
    double times[4] = {};
    DronePreset timedHall = hall, timedDry = dry;
    mutate::Matched matchedHall, matchedDry;
    auto timing = std::async (std::launch::async, [&]
    {
        const DronePreset& parent = dronePresets::all[60];
        parallel (4, [&] (int i)
        {
            const auto t0 = std::chrono::steady_clock::now();
            if (i == 0) matchedHall = mutate::matched (parent, hall);
            else if (i == 1) matchedDry = mutate::matched (parent, dry);
            else if (i == 2) timedHall = mutate::levelled (hall);
            else timedDry = mutate::levelled (dry);
            times[i] = seconds (t0);
        });
    });
    DronePreset fill = dronePresets::all[0];
    fill.reverb = longestReverb(); fill.reverbMix = 0.4f;
    DronePreset fillDry = fill;
    fillDry.reverb = 0; fillDry.reverbMix = 0.0f;
    mutate::Level wet12, wet40, dry12, dry40;
    std::vector<int> hallRows;
    for (int i = 0; i < dronePresets::count && hallRows.size() < 2; ++i)
        if (dronePresets::all[i].reverb > 0 && dronePresets::all[i].reverbMix > 0.0f) hallRows.push_back (i);
    double sameMeasure[2] = {}, sameChain[2] = {};
    auto filling = std::async (std::launch::async, [&]
    {
        parallel (8, [&] (int i)
        {
            if (i >= 4)
            {
                const DronePreset& h = dronePresets::all[hallRows[(size_t) ((i - 4) / 2)]];
                if (i % 2 == 0) sameMeasure[(i - 4) / 2] = mutate::measure (h, 10.0, 12.0).rmsDb;
                else sameChain[(i - 4) / 2] = chainDb (h);
                return;
            }
            if (i == 0) wet12 = mutate::measure (fill, 6.0, 12.0);
            else if (i == 1) wet40 = mutate::measure (fill, 6.0, 40.0);
            else if (i == 2) dry12 = mutate::measure (fillDry, 6.0, 12.0);
            else dry40 = mutate::measure (fillDry, 6.0, 40.0);
        });
    });

    // 14d. a silent parent returns the child unchanged: fully silent, and at the boundary (all layers at 0, but
    // noise band and air left as they are, which measure about -69 dB: below the threshold of -50 dB)
    {
        DronePreset silent = dronePresets::all[23];
        for (float& l : silent.layer) l = 0.0f;
        silent.binauralHz = 0.0f;
        DronePreset boundary = silent;
        silent.noise = 0.0f; silent.air = 0.0f; silent.airLines = 0.0f;
        const DronePreset child = mutate::mutated (dronePresets::all[23], { 0.6f, mutate::key, 1130u });
        mutate::Matched m[2];
        parallel (2, [&] (int i) { m[i] = mutate::matched (i == 0 ? silent : boundary, child); });
        std::printf ("   stiller Elternteil: %.1f dB, nur Schichten auf 0 (Rauschen und Luft wie im Preset): %.1f dB\n", m[0].parentDb, m[1].parentDb);
        for (int i = 0; i < 2; ++i)
            check (allEqual (m[i].preset, child) && m[i].missDb == 0.0f && ! m[i].pulledBack && m[i].finite,
                   i == 0 ? "matched: stiller Elternteil gibt das Kind unveraendert zurueck"
                          : "matched: Elternteil nur mit Rauschen und Luft (unter -50 dB) gibt das Kind unveraendert zurueck");
    }

    // 15. parent at +4 dB whose child needs more than +6 dB: the layer levels take the rest
    {
        // Found in round 1 by a search (rows 0, 1, 5, 20, 45, 80, 150, 175 at +4 dB, only the layer group
        // changing at amount 1, seeds 3001 to 3012): the child must miss more than 3 dB, have room in its layers,
        // and parent and child must be steady in loudness (at most 0.5 dB between the window of levelled() and
        // the window of chainDb()). The search took 10 s, the result is fixed here and its conditions checked.
        struct Probe { DronePreset parent, child; float parentDb = 0.0f, childDb = 0.0f, parentLater = 0.0f, childLater = 0.0f; };
        Probe found;
        found.parent = dronePresets::all[45];
        found.parent.levelDb = 4.0f;
        found.child = mutate::mutated (found.parent, { 1.0f, allGroups & ~(unsigned) mutate::layers, 3011u });
        parallel (4, [&] (int i)
        {
            if (i == 0) found.parentDb = mutate::measure (found.parent).rmsDb;
            else if (i == 1) found.childDb = mutate::measure (found.child).rmsDb;
            else if (i == 2) found.parentLater = mutate::measure (found.parent, 10.0, 12.0).rmsDb;
            else found.childLater = mutate::measure (found.child, 10.0, 12.0).rmsDb;
        });
        const Probe* pick = &found;
        {
            float loudest = 0.0f;
            for (float l : found.child.layer) loudest = std::max (loudest, l);
            const float shortfall = found.parentDb - found.childDb, room = -20.0f * std::log10 (std::max (loudest, 1.0e-6f));
            const bool steady = std::fabs (found.parentLater - found.parentDb) <= 0.5f && std::fabs (found.childLater - found.childDb) <= 0.5f;
            if (! (steady && shortfall > 3.0f && room > shortfall - 2.0f + 1.0f)) pick = nullptr;
        }
        if (pick == nullptr)
        {
            std::printf ("   kein passendes Kind gefunden\n");
            check (false, "Elternteil bei +4 dB: ein Kind gefunden, das mehr als +6 dB braucht");
        }
        else
        {
            const DronePreset& before = pick->child;
            const DronePreset after = mutate::levelled (before, pick->parentDb);
            double parentDb = 0.0, childDb = 0.0;
            parallel (2, [&] (int i) { if (i == 0) parentDb = chainDb (pick->parent); else childDb = chainDb (after); });
            bool ratios = true, inRange = true;
            for (int a = 0; a < 5; ++a)
            {
                inRange = inRange && within (after.layer[a], 0.0f, 1.0f);
                for (int b = 0; b < 5; ++b)
                {
                    if (before.layer[b] <= 0.0f || after.layer[b] <= 0.0f) continue;
                    if (after.layer[a] >= 1.0f || after.layer[b] >= 1.0f) continue;      // hit its limit
                    const double rb = (double) before.layer[a] / before.layer[b], ra = (double) after.layer[a] / after.layer[b];
                    if (std::fabs (ra - rb) > 1.0e-4 * std::max (1.0, rb)) ratios = false;
                }
            }
            std::printf ("   %s (Seed des Kindes gesucht): Elternteil %.2f dB, Kind bei +4 dB %.2f dB (fehlen %.2f dB)\n",
                         pick->parent.name, pick->parentDb, pick->childDb, pick->parentDb - pick->childDb);
            std::printf ("   Schichten vorher %.3f %.3f %.3f %.3f %.3f, nachher %.3f %.3f %.3f %.3f %.3f, levelDb %.2f\n",
                         before.layer[0], before.layer[1], before.layer[2], before.layer[3], before.layer[4],
                         after.layer[0], after.layer[1], after.layer[2], after.layer[3], after.layer[4], after.levelDb);
            std::printf ("   unabhaengig gemessen: Elternteil %.2f dB, Kind %.2f dB, Differenz %+.2f dB\n", parentDb, childDb, childDb - parentDb);
            check (after.levelDb >= 6.0f && after.layer[0] + after.layer[1] + after.layer[2] + after.layer[3] + after.layer[4]
                                             > before.layer[0] + before.layer[1] + before.layer[2] + before.layer[3] + before.layer[4],
                   "Elternteil bei +4 dB: levelDb am Anschlag, die Schichten wurden angehoben");
            check (std::fabs (childDb - parentDb) <= 1.5, "Elternteil bei +4 dB: Kind in unabhaengiger Messung innerhalb 1,5 dB");
            check (inRange && validRange (after), "Elternteil bei +4 dB: keine Schicht ausserhalb 0 bis 1");
            check (ratios, "Elternteil bei +4 dB: Verhaeltnisse der Schichten auf 1e-4 gleich (ausser am Anschlag)");

            // When even the layers are not enough: the loudest layer already at 1, the target 10 dB above.
            DronePreset full = before;
            float loudest = 0.0f;
            for (float l : full.layer) loudest = std::max (loudest, l);
            for (float& l : full.layer) l /= loudest;
            full.levelDb = 6.0f;
            const float fullDb = mutate::measure (full).rmsDb;
            const DronePreset stuck = mutate::levelled (full, fullDb + 10.0f);
            const float stuckDb = mutate::measure (stuck).rmsDb;
            std::printf ("   ohne Raum (lauteste Schicht 1, levelDb +6, Ziel 10 dB darueber): Kind bleibt %.2f dB zu leise\n",
                         fullDb + 10.0f - stuckDb);
            check (validRange (stuck) && stuckDb < fullDb + 10.0f - 5.0f, "ohne Raum: Kind bleibt im Reglerbereich und leiser als das Ziel");
        }
    }

    // 16. time of one levelled call and one matched call, with the longest hall and without hall
    {
        timing.get();
        std::printf ("   levelled mit Hall %s (%.0f s, Mix 0,3): %.2f s (levelDb %.2f), ohne Hall: %.2f s (levelDb %.2f)\n",
                     reverbPresets::get (hall.reverb).name, (double) reverbPresets::get (hall.reverb).decay, times[2], timedHall.levelDb,
                     times[3], timedDry.levelDb);
        std::printf ("   matched mit Hall %s: %.2f s (Fehlbetrag %+.2f dB%s), ohne Hall: %.2f s (Fehlbetrag %+.2f dB%s)\n",
                     reverbPresets::get (hall.reverb).name, times[0], matchedHall.missDb, matchedHall.pulledBack ? ", zurueckgezogen" : "",
                     times[1], matchedDry.missDb, matchedDry.pulledBack ? ", zurueckgezogen" : "");
    }

    // 17. the fill rule: a 60 s hall measured after 12 s of preroll against 40 s. The drone itself changes its
    // loudness between the two windows, so the same preset without hall is measured in the same windows too; the
    // difference of the two differences is what the hall has not yet filled after 12 s.
    {
        filling.get();
        std::printf ("   %s mit Hall %s (60 s, Mix 0,4): Vorlauf 12 s %.2f dB, Vorlauf 40 s %.2f dB, Differenz %+.2f dB\n",
                     fill.name, reverbPresets::get (fill.reverb).name, wet12.rmsDb, wet40.rmsDb, wet12.rmsDb - wet40.rmsDb);
        std::printf ("   ohne Hall in denselben Fenstern: %.2f dB und %.2f dB, Anteil des Halls an der Differenz %+.2f dB (Rechnung: 94 %% Energie, -0,27 dB im Hallanteil)\n",
                     dry12.rmsDb, dry40.rmsDb, (wet12.rmsDb - wet40.rmsDb) - (dry12.rmsDb - dry40.rmsDb));
        check (std::fabs (wet12.rmsDb - wet40.rmsDb) <= 1.0f, "Hall 60 s: Vorlauf 12 s misst innerhalb 1,0 dB von Vorlauf 40 s");
    }

    // 17b. measure() with a hall against the chain of this test in the same window (10 s after 12 s). The chain in
    // the test is a retyped copy of tests/preset_test.cpp: this guards against later edits to measure(), not
    // against an error both copies share.
    {
        double worst = 0.0;
        for (int i = 0; i < 2; ++i)
        {
            std::printf ("   %s (Hall %s, Mix %.2f): measure %.4f dB, Kette im Test %.4f dB\n", dronePresets::all[hallRows[(size_t) i]].name,
                         reverbPresets::get (dronePresets::all[hallRows[(size_t) i]].reverb).name,
                         (double) dronePresets::all[hallRows[(size_t) i]].reverbMix, sameMeasure[i], sameChain[i]);
            worst = std::max (worst, std::fabs (sameMeasure[i] - sameChain[i]));
        }
        check (hallRows.size() == 2 && worst <= 0.05,
               "measure mit Hall gleich der abgeschriebenen Kette im Test im selben Fenster (2 Presets, 0,05 dB): Schutz gegen spaetere Aenderungen an measure");
    }

    // 18. cancelling: matched() with a flag that another thread sets after about 50 ms returns at once, the result is
    //     marked cancelled and unmeasured; a flag that is never set gives the same result as no flag at all.
    {
        const DronePreset& parent = dronePresets::all[60];
        std::atomic<bool> cancel { false };
        const auto t0 = std::chrono::steady_clock::now();
        std::thread setter ([&cancel] { std::this_thread::sleep_for (std::chrono::milliseconds (50)); cancel.store (true); });
        const mutate::Matched stopped = mutate::matched (parent, hall, 20.0, 5.0, &cancel);
        const double took = seconds (t0);
        setter.join();
        char line[240];
        std::snprintf (line, sizeof line, "matched mit Abbruch nach 50 ms kehrt nach %.3f s zurueck (hoechstens 0,5 s), cancelled, nicht gemessen, Kind unveraendert",
                       took);
        check (took < 0.5 && stopped.cancelled && ! stopped.measured && allEqual (stopped.preset, hall), line);

        const std::atomic<bool> never { false };
        mutate::Matched with, without;
        mutate::Level levelWith, levelWithout;
        parallel (4, [&] (int i)
        {
            if (i == 0) with = mutate::matched (parent, hall, 6.0, 4.0, &never);
            else if (i == 1) without = mutate::matched (parent, hall, 6.0, 4.0);
            else if (i == 2) levelWith = mutate::measure (hall, 6.0, 4.0, &never);
            else levelWithout = mutate::measure (hall, 6.0, 4.0);
        });
        check (allEqual (with.preset, without.preset) && std::memcmp (&with.childDb, &without.childDb, sizeof (float)) == 0
                   && with.missDb == without.missDb && with.measured == without.measured && ! with.cancelled
                   && std::memcmp (&levelWith.rmsDb, &levelWithout.rmsDb, sizeof (float)) == 0,
               "matched und measure mit nie gesetztem Abbruch: bitgleich wie ohne den Parameter");
    }

    // 10. time of one measure call
    {
        const auto t0 = std::chrono::steady_clock::now();
        const mutate::Level m = mutate::measure (dronePresets::all[1]);
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("   measure (6 s nach 4 s Vorlauf): %.3f s, %.2f dB\n", seconds, m.rmsDb);
        check (seconds < 2.0, "ein Aufruf von measure dauert weniger als 2 s");
    }

    std::printf ("Laufzeit des Tests: %.1f s\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count());
    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
