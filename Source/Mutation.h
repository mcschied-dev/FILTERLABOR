#pragma once
#include "DronePresets.h"
#include "Fattener.h"
#include "AirLayer.h"
#include "Reverb.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <future>
#include <memory>
#include <vector>

/**
    Mutation of drone presets: from a parent the user gets a related child, while the groups of properties he
    protects stay untouched. Continuous fields move by a normally distributed step scaled by their span over the
    factory table and never leave that span, widened to include the parent's own value (a parent taken from the
    user's current settings may lie outside it, and a small amount must not pull it to the edge). Choice fields take, with some probability, the value of a randomly
    drawn factory row. The level of a child is measured by an offline render (with its hall) and trimmed (levelled).

    mutated() and distance() neither allocate nor lock. measure(), levelled() and matched() render several seconds
    of audio and allocate (matched() also starts a second thread): call them from a background thread, never from
    the audio thread.

    Cancelling: measure(), levelled() and matched() take an optional flag as their last parameter. It is looked at
    once per rendered block (512 samples at 192 kHz, under 3 ms of audio) and between renders. Once it is true they
    return early: Level::cancelled and Matched::cancelled are true, Matched::measured is false, and the preset in the
    result is not to be applied. A flag that is never set changes nothing (the result is bit equal to the call
    without it).
*/
namespace mutate
{
/** Groups of properties that a mutation can leave untouched. */
enum Lock : unsigned { key = 1, layers = 2, motion = 4, filter = 8, space = 16, colour = 32 };

struct Settings
{
    float    amount = 0.35f;        // 0 to 1: how far the child moves away
    unsigned locks = key;           // protected groups
    uint32_t seed = 1;
};

struct Level { float rmsDb = -120.0f; float peak = 0.0f; bool finite = true; bool cancelled = false; };

namespace detail
{
    inline bool stopped (const std::atomic<bool>* cancel) noexcept
    {
        return cancel != nullptr && cancel->load (std::memory_order_relaxed);
    }

    /** How a continuous field moves: linear, in the logarithm of its value, or linear with a "follows" state. */
    enum class Scale { linear, log, follow };

    enum Continuous
    {
        cMove, cTempo, cBeat, cDrift, cFilterMove, cWidth, cNoise, cNoiseColor, cDetune, cDensity, cSeconds,
        cLayer0, cLayer1, cLayer2, cLayer3, cLayer4,
        cFugueCycle,
        cCutoff, cResonance, cDrive, cBassComp, cSaturation,
        cReverbMix,
        cSmooth, cAir, cFat, cFatColor, cThin,
        cFade, cAirLines,
        numContinuous
    };

    struct ContinuousInfo { Lock group; Scale scale; };

    inline constexpr ContinuousInfo continuousInfo[numContinuous] = {
        { motion, Scale::linear }, { motion, Scale::log }, { motion, Scale::linear }, { motion, Scale::linear },
        { motion, Scale::linear }, { motion, Scale::linear }, { motion, Scale::linear }, { motion, Scale::log },
        { motion, Scale::linear }, { motion, Scale::linear }, { motion, Scale::linear },
        { layers, Scale::linear }, { layers, Scale::linear }, { layers, Scale::linear }, { layers, Scale::linear },
        { layers, Scale::linear },
        { key, Scale::log },
        { filter, Scale::log }, { filter, Scale::linear }, { filter, Scale::linear }, { filter, Scale::linear },
        { filter, Scale::linear },
        { space, Scale::linear },
        { colour, Scale::linear }, { colour, Scale::linear }, { colour, Scale::linear }, { colour, Scale::linear },
        { colour, Scale::linear },
        { motion, Scale::follow }, { colour, Scale::follow },
    };

    /** The continuous field i of a preset (float& or const float&). */
    template <typename Preset>
    decltype (auto) continuous (Preset& p, int i) noexcept
    {
        switch (i)
        {
            case cMove:        return (p.move);
            case cTempo:       return (p.tempo);
            case cBeat:        return (p.beat);
            case cDrift:       return (p.drift);
            case cFilterMove:  return (p.filterMove);
            case cWidth:       return (p.width);
            case cNoise:       return (p.noise);
            case cNoiseColor:  return (p.noiseColor);
            case cDetune:      return (p.detune);
            case cDensity:     return (p.ensemble.density);
            case cSeconds:     return (p.ensemble.seconds);
            case cLayer0:      return (p.layer[0]);
            case cLayer1:      return (p.layer[1]);
            case cLayer2:      return (p.layer[2]);
            case cLayer3:      return (p.layer[3]);
            case cLayer4:      return (p.layer[4]);
            case cFugueCycle:  return (p.fugueCycle);
            case cCutoff:      return (p.cutoff);
            case cResonance:   return (p.resonance);
            case cDrive:       return (p.driveDb);
            case cBassComp:    return (p.bassComp);
            case cSaturation:  return (p.saturation);
            case cReverbMix:   return (p.reverbMix);
            case cSmooth:      return (p.smooth);
            case cAir:         return (p.air);
            case cFat:         return (p.fat);
            case cFatColor:    return (p.fatColor);
            case cThin:        return (p.thin);
            case cFade:        return (p.fade);
            default:           return (p.airLines);
        }
    }

    enum Choice
    {
        kRoot, kOctave, kMood, kFugue, kFugueMode,
        kWave, kSrc0, kSrc1, kSrc2, kSrc3, kSrc4, kLift,
        kSlope, kReverb, kEq,
        numChoices
    };

    inline constexpr Lock choiceGroup[numChoices] = { key, key, key, key, key,
                                                      layers, layers, layers, layers, layers, layers, layers,
                                                      filter, space, colour };

    /** The choice field i of a preset (int& or const int&). */
    template <typename Preset>
    decltype (auto) choice (Preset& p, int i) noexcept
    {
        switch (i)
        {
            case kRoot:      return (p.root);
            case kOctave:    return (p.octave);
            case kMood:      return (p.mood);
            case kFugue:     return (p.fugue);
            case kFugueMode: return (p.fugueMode);
            case kWave:      return (p.wave);
            case kSrc0:      return (p.src[0]);
            case kSrc1:      return (p.src[1]);
            case kSrc2:      return (p.src[2]);
            case kSrc3:      return (p.src[3]);
            case kSrc4:      return (p.src[4]);
            case kLift:      return (p.lift);
            case kSlope:     return (p.slope);
            case kReverb:    return (p.reverb);
            default:         return (p.eq);
        }
    }

    /** Range of the parameter droneLevel (Source/PluginProcessor.cpp). */
    inline constexpr float levelMin = -36.0f, levelMax = 6.0f;

    /**
        Span of a continuous field over all factory rows: lo and hi as values, a and b in the domain the field
        moves in (the logarithm for Scale::log). For Scale::follow only the set values count, and the span runs
        from 0 to their largest value.
    */
    struct Span { float lo = 0.0f, hi = 0.0f; double a = 0.0, b = 0.0; };

    inline const std::array<Span, numContinuous>& spans() noexcept
    {
        static const std::array<Span, numContinuous> table = []
        {
            std::array<Span, numContinuous> s {};
            for (int i = 0; i < numContinuous; ++i)
            {
                const bool follow = continuousInfo[i].scale == Scale::follow;
                float lo = follow ? 0.0f : 1.0e30f, hi = follow ? 0.0f : -1.0e30f;
                for (const auto& p : dronePresets::all)
                {
                    const float v = continuous (p, i);
                    if (follow && drone::isFollowing (v)) continue;
                    lo = std::min (lo, v);
                    hi = std::max (hi, v);
                }
                if (follow) lo = 0.0f;
                const bool log = continuousInfo[i].scale == Scale::log;
                s[(size_t) i] = { lo, hi, log ? std::log ((double) lo) : (double) lo, log ? std::log ((double) hi) : (double) hi };
            }
            return s;
        }();
        return table;
    }

    /** xorshift64* seeded through splitmix64, so that neighbouring seeds give unrelated sequences. */
    struct Random
    {
        uint64_t state;

        explicit Random (uint32_t seed) noexcept
        {
            uint64_t z = (uint64_t) seed + 0x9E3779B97F4A7C15ull;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            z ^= z >> 31;
            state = z != 0 ? z : 1;
        }

        uint64_t next() noexcept
        {
            state ^= state >> 12; state ^= state << 25; state ^= state >> 27;
            return state * 0x2545F4914F6CDD1Dull;
        }

        double uniform() noexcept { return (double) (next() >> 11) * 0x1.0p-53; }                   // [0, 1)
        double gauss() noexcept { return 2.0 * (uniform() + uniform() + uniform() - 1.5); }         // mean 0, variance 1
        int row() noexcept { return dronePresets::first - 1 + std::min ((int) (uniform() * nocturne::count), nocturne::count - 1); }
    };

    inline int loudLayers (const DronePreset& p) noexcept
    {
        int n = 0;
        for (float l : p.layer) n += l >= 0.15f ? 1 : 0;
        return n;
    }
}

/** A related preset. amount 0 returns the parent unchanged. */
inline DronePreset mutated (const DronePreset& parent, const Settings& settings) noexcept
{
    using namespace detail;
    if (! (settings.amount > 0.0f)) return parent;
    const double amount = std::min (settings.amount, 1.0f);
    const unsigned locks = settings.locks;
    const auto& span = spans();
    Random random (settings.seed);
    DronePreset child = parent;

    // The random numbers are drawn for every field, locked or not: a lock freezes its fields and leaves the
    // draws of all others as they would be without it.
    for (int i = 0; i < numContinuous; ++i)
    {
        const double g = random.gauss();
        if ((locks & continuousInfo[i].group) != 0) continue;
        float& v = continuous (child, i);
        if (continuousInfo[i].scale == Scale::follow && drone::isFollowing (v)) continue;      // stays following
        const Span& s = span[(size_t) i];
        const bool log = continuousInfo[i].scale == Scale::log;
        const float own = log && ! (v > 0.0f) ? s.lo : v;                                  // the logarithm needs a positive value
        const float lo = std::min (s.lo, own), hi = std::max (s.hi, own);                  // span widened by the parent's value
        const double a = log ? std::log ((double) lo) : (double) lo, b = log ? std::log ((double) hi) : (double) hi;
        double x = log ? std::log ((double) own) : (double) own;
        x = std::clamp (x + amount * 0.5 * (s.b - s.a) * g, a, b);
        v = std::clamp ((float) (log ? std::exp (x) : x), lo, hi);                         // exp may round past the edge
    }

    for (int i = 0; i < numChoices; ++i)
    {
        const double u = random.uniform();
        const int row = random.row();
        if ((locks & choiceGroup[i]) != 0) continue;
        if (u < amount * 0.5) choice (child, i) = choice (dronePresets::all[row], i);
    }

    // Fields without effect in the child keep the parent's value (the draws above stay as they were).
    if (child.fugue == 0)
    {
        child.fugueMode = parent.fugueMode;
        child.fugueCycle = parent.fugueCycle;
    }
    if (! child.ensemble.enabled)
    {
        child.ensemble.density = parent.ensemble.density;
        child.ensemble.seconds = parent.ensemble.seconds;
    }

    if ((locks & space) == 0)
    {
        if (child.reverb == 0)
            child.reverbMix = 0.0f;
        else if (parent.reverb == 0)
            child.reverbMix = std::min (std::max (child.reverbMix, 0.10f), std::max (span[cReverbMix].hi, 0.10f));
    }

    // At least two layers at 0.15 or more, otherwise the two strongest layers of the parent come back. A parent
    // with fewer than two such layers can only pass on what it has (its strongest layer comes back).
    if ((locks & layers) == 0 && loudLayers (child) < 2)
    {
        int first = 0, second = 1;
        if (parent.layer[second] > parent.layer[first]) std::swap (first, second);
        for (int i = 2; i < 5; ++i)
        {
            if (parent.layer[i] > parent.layer[first])        { second = first; first = i; }
            else if (parent.layer[i] > parent.layer[second])  second = i;
        }
        child.layer[first] = parent.layer[first];
        child.layer[second] = parent.layer[second];
    }
    return child;
}

/** Mean distance of the mutable fields, each scaled by its span, 0 = identical. For tests and display. */
inline float distance (const DronePreset& a, const DronePreset& b) noexcept
{
    using namespace detail;
    const auto& span = spans();
    double sum = 0.0;
    for (int i = 0; i < numContinuous; ++i)
    {
        const float va = continuous (a, i), vb = continuous (b, i);
        const Span& s = span[(size_t) i];
        const Scale scale = continuousInfo[i].scale;
        if (scale == Scale::follow)
        {
            const bool fa = drone::isFollowing (va), fb = drone::isFollowing (vb);
            if (fa != fb) { sum += 1.0; continue; }
            if (fa) continue;
        }
        const double width = s.b - s.a;
        double d;
        if (scale == Scale::log)
            d = std::fabs (std::log ((double) std::max (va, 1.0e-6f)) - std::log ((double) std::max (vb, 1.0e-6f)));
        else
            d = std::fabs ((double) va - (double) vb);
        sum += width > 0.0 ? d / width : (va != vb ? 1.0 : 0.0);
    }
    for (int i = 0; i < numChoices; ++i)
        sum += choice (a, i) != choice (b, i) ? 1.0 : 0.0;
    return (float) (sum / (double) ((int) numContinuous + (int) numChoices));
}

namespace detail
{
    /** Range of each layer level (droneL1 to droneL5). */
    inline constexpr float layerMin = 0.0f, layerMax = 1.0f;

    /**
        Preroll in seconds that measure() really uses. A reverb with decay time T builds up its energy as
        1 - 10^(-6 t / T) (the energy falls by 60 dB in T), so after 0.2 T about 94 % of it is there: enough to
        measure the level within a fraction of a dB. The fill time is capped at 12 s (a 60 s hall would need
        an endless render); a longer preroll asked for by the caller is kept. Without hall: prerollSeconds.
    */
    inline double preroll (const ReverbParams& reverb, double prerollSeconds) noexcept
    {
        if (! (reverb.mix > 0.0f)) return prerollSeconds;
        return std::max (prerollSeconds, std::min (0.2 * (double) reverb.decay, 12.0));
    }
}

/**
    Renders the preset offline (drone, fat stage, air layer and the preset's hall, before the EQ) and measures
    it. The EQ stays out because the factory presets are levelled in front of it too. With hall mix 0 the hall
    is not built at all and the result is the same as without it (the hall passes through bit exact at mix 0).
    With a hall the preroll grows with its decay time (detail::preroll), up to 12 s.
*/
inline Level measure (const DronePreset& preset, double seconds = 6.0, double prerollSeconds = 4.0,
                      const std::atomic<bool>* cancel = nullptr)
{
    if (detail::stopped (cancel))
    {
        Level stopped;
        stopped.cancelled = true;
        return stopped;
    }
    // The same chain as tests/preset_test.cpp without the EQ: drone and fat stage at four times the rate, mean
    // of four samples down to 48 kHz, then the air layer and the hall.
    constexpr double fs = 192000.0;
    constexpr int block = 512, down = block / 4;
    auto drone = std::make_unique<DroneEngine>();
    drone->prepare (fs);
    Fattener fattener; fattener.setParams (preset.fat, preset.fatColor); fattener.prepare (fs);
    AirLayer air; air.prepare (fs / 4.0);
    const DroneParams params = preset.params();
    const ReverbParams reverbParams = preset.reverbParams();
    std::unique_ptr<Reverb> reverb;
    if (reverbParams.mix > 0.0f)
    {
        reverb = std::make_unique<Reverb>();
        reverb->prepare (fs / 4.0);
    }
    const double prerollUsed = detail::preroll (reverbParams, prerollSeconds);

    std::vector<float> l (block), r (block), dl (down), dr (down);
    const long total = (long) ((prerollUsed + seconds) * fs), from = (long) (prerollUsed * fs / 4.0);
    double sum = 0.0, peak = 0.0;
    long n = 0;
    bool finite = true;
    for (long pos = 0; pos < total; pos += block)
    {
        if (detail::stopped (cancel))
        {
            Level stopped;
            stopped.cancelled = true;
            return stopped;
        }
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
        if (reverb != nullptr) reverb->process (dl.data(), dr.data(), down, reverbParams);
        for (int s = 0; s < down; ++s)
        {
            const double a = dl[(size_t) s], b = dr[(size_t) s];
            if (! std::isfinite (a) || ! std::isfinite (b)) { finite = false; continue; }
            peak = std::max (peak, std::max (std::fabs (a), std::fabs (b)));
            if (pos / 4 + s >= from) { sum += 0.5 * (a * a + b * b); ++n; }
        }
    }
    Level level;
    level.finite = finite;
    level.peak = (float) peak;
    if (n > 0) level.rmsDb = (float) std::max (-120.0, 10.0 * std::log10 (sum / (double) n + 1.0e-20));
    return level;
}

/** Result of a levelling: the preset, the last measurement, and the level the preset has now by estimate. */
struct Levelling
{
    DronePreset preset;
    Level last;                 // the last measurement
    float estimateDb = -120.0f; // last measurement plus the correction applied after it (see detail::levelling)
    int measurements = 0;       // renders done (a measurement handed in from outside does not count)
    bool measured = true;       // estimateDb is a measurement taken after the last correction (false: linear estimate)
    bool cancelled = false;     // stopped by the cancel flag: preset is not to be used
};

/** The child matched to the parent's loudness (matched()). */
struct Matched
{
    DronePreset preset;
    float parentDb = -120.0f;
    float childDb = -120.0f;    // estimated level of preset, as Levelling::estimateDb
    float missDb = 0.0f;        // childDb - parentDb
    bool pulledBack = false;    // preset is the closer child (continuous values halfway back to the parent)
    bool levelledAtLimit = false;   // levelDb of preset sits at -36 or +6 dB
    bool finite = true;         // false: the parent or a render of the child was not finite, preset is the child unchanged
    bool measured = true;       // childDb is a measurement after the last correction (false: the linear estimate)
    bool cancelled = false;     // stopped by the cancel flag: preset is not to be applied (measured is false)
};

namespace detail
{
    inline bool levelAtLimit (const DronePreset& p) noexcept { return p.levelDb <= levelMin || p.levelDb >= levelMax; }

    /**
        The levelling loop. Each round measures (the first round takes *first instead, when given), then moves
        levelDb by the miss; when levelDb reaches -36 or +6 dB and more than 0.5 dB is still missing, the five
        layer levels take the rest: all are scaled by the same factor (their ratios stay), limited so that none
        leaves 0 to 1. A correction in the last round is not measured. For estimateDb a change of levelDb counts
        as linear and is added to the last measurement; a change of the layer levels does not, and with settle
        it is measured once more (without settle estimateDb then stays the last measured value).
    */
    inline Levelling levelling (DronePreset preset, float targetDb, int rounds, double seconds, double prerollSeconds,
                                const Level* first = nullptr, bool settle = false, const std::atomic<bool>* cancel = nullptr)
    {
        Levelling result;
        float pendingDb = 0.0f;
        bool pendingLayers = false;
        auto stoppedHere = [&result, &preset]
        {
            result.preset = preset;
            result.cancelled = true;
            result.measured = false;
            return result;
        };
        for (int round = 0; round < rounds; ++round)
        {
            const bool given = round == 0 && first != nullptr;
            const Level m = given ? *first : measure (preset, seconds, prerollSeconds, cancel);
            if (m.cancelled) return stoppedHere();
            result.measurements += given ? 0 : 1;
            result.last = m;
            pendingDb = 0.0f;
            pendingLayers = false;
            if (! m.finite) break;
            const float miss = targetDb - m.rmsDb;
            if (std::fabs (miss) <= 0.3f) break;
            const float next = std::clamp (preset.levelDb + miss, levelMin, levelMax);
            const float rest = miss - (next - preset.levelDb);         // what levelDb cannot give
            pendingDb = next - preset.levelDb;
            bool changed = pendingDb != 0.0f;
            preset.levelDb = next;

            if (std::fabs (rest) > 0.5f)
            {
                float loudest = 0.0f;
                for (float l : preset.layer) loudest = std::max (loudest, l);
                double factor = std::pow (10.0, (double) rest / 20.0);
                if (loudest > 0.0f) factor = std::min (factor, (double) layerMax / (double) loudest);
                if (loudest > 0.0f && factor != 1.0)
                {
                    for (float& l : preset.layer)
                        l = std::clamp ((float) ((double) l * factor), layerMin, layerMax);
                    changed = true;
                    pendingLayers = true;
                }
            }
            if (! changed) break;                   // at every limit
        }
        result.preset = preset;
        if (pendingLayers && settle)
        {
            result.last = measure (preset, seconds, prerollSeconds, cancel);
            if (result.last.cancelled) return stoppedHere();
            ++result.measurements;
            result.estimateDb = result.last.rmsDb;
        }
        else
        {
            result.estimateDb = result.last.finite ? result.last.rmsDb + (pendingLayers ? 0.0f : pendingDb) : -120.0f;
            result.measured = ! pendingLayers && pendingDb == 0.0f;
        }
        return result;
    }

    /** Every continuous value of the child halfway back to the parent's value, in the domain the field moves in
        (the logarithm for Scale::log). A "follows" state on either side leaves the child's value. Choices and
        switches stay with the child, so does levelDb. */
    inline DronePreset halfwayBack (const DronePreset& parent, const DronePreset& child) noexcept
    {
        DronePreset closer = child;
        for (int i = 0; i < numContinuous; ++i)
        {
            float& v = continuous (closer, i);
            const float pv = continuous (parent, i);
            const Scale scale = continuousInfo[i].scale;
            if (scale == Scale::follow && (drone::isFollowing (v) || drone::isFollowing (pv))) continue;
            if (scale == Scale::log && v > 0.0f && pv > 0.0f)
                v = (float) std::sqrt ((double) v * (double) pv);
            else
                v = 0.5f * (v + pv);
        }
        if (closer.reverb == 0) closer.reverbMix = 0.0f;   // as mutated(): no hall, no mix
        return closer;
    }
}

/**
    Sets levelDb so that the measured level (measure() with the given window, with hall) meets the target, as
    tools/pegel.py does for the factory presets. levelDb ends at -36 and +6 dB. When it reaches one of these
    limits and more than 0.5 dB is still missing, the five layer levels take the rest: all are scaled by the same
    factor (their ratios stay), limited so that none leaves 0 to 1, and the next round measures again. If that is
    not enough either (the loudest layer is already at 1, or the drone does not follow its layer levels
    linearly), the child stays quieter (or louder) than the target by what is left; tests/mutation_test.cpp
    prints by how much. The last correction of the last round is not measured again. A drone changes its own
    loudness over time by several dB: a window of 6 s is a noisy estimate, matched() uses 20 s.
*/
inline DronePreset levelled (DronePreset preset, float targetDb = -18.5f, int rounds = 3,
                             double seconds = 6.0, double prerollSeconds = 4.0, const std::atomic<bool>* cancel = nullptr)
{
    return detail::levelling (preset, targetDb, rounds, seconds, prerollSeconds, nullptr, false, cancel).preset;
}

/**
    The whole matching of a child to its parent's loudness, for the processor: measures parent and child over
    the same window (the parent in a second thread), levels the child in two rounds (the first measurement of
    the child is the first round) and returns it with the estimate of the remaining miss.
    A parent below -50 dB returns the child unchanged (missDb 0): with all layers at 0 the noise band and the air
    layer alone still measure about -69 dB, and levelling a child toward that floor could never close.
    Not finite: if the parent or any render of the child is not finite, the child comes back unchanged with
    finite false (no levelling, no pull back).
    No room: if the child still misses by more than 3 dB with levelDb at -36 or +6 dB (only the level control
    is looked at, not the layer levels), a closer child is built once (detail::halfwayBack) and levelled the
    same way; the candidate with the smaller remaining miss wins, pulledBack tells which.
    childDb: measured after the last correction (measured true), or the last measurement plus a last change of
    levelDb (measured false). missDb near 0 with measured false means "inside the linear model": the level
    control is taken as a plain gain, which the chain follows closely but not exactly.
    Cost: each render is 25 to 32 s of audio (longer preroll with a long hall). At most 7 renders: parent and
    child in parallel (2), then the second round and the settling measurement (2), then the pull back with two
    rounds and the settling measurement (3). Measured on the development Mac (14 cores, nothing else running),
    worst case with pull back: matched 5.98 s with a 60 s hall and 3.98 s without (levelled with its defaults:
    1.67 s and 0.79 s). Background thread only.
    cancel: see the top of this file. A cancelled result has cancelled true, measured false and the child
    unchanged in preset; finite stays as far as it was known.
*/
inline Matched matched (const DronePreset& parent, const DronePreset& child, double seconds = 20.0, double prerollSeconds = 5.0,
                        const std::atomic<bool>* cancel = nullptr)
{
    auto parentLevel = std::async (std::launch::async, [&parent, seconds, prerollSeconds, cancel] { return measure (parent, seconds, prerollSeconds, cancel); });
    const Level first = measure (child, seconds, prerollSeconds, cancel);
    const Level p = parentLevel.get();

    Matched result;
    result.preset = child;
    result.parentDb = p.rmsDb;
    result.childDb = first.rmsDb;
    result.levelledAtLimit = detail::levelAtLimit (child);
    auto unchanged = [&result, &child]
    {
        result.preset = child;
        result.missDb = 0.0f;
        result.pulledBack = false;
        result.finite = false;
        result.levelledAtLimit = detail::levelAtLimit (child);
        return result;
    };
    auto cancelled = [&result, &child]
    {
        result.preset = child;
        result.missDb = 0.0f;
        result.pulledBack = false;
        result.cancelled = true;
        result.measured = false;
        result.levelledAtLimit = detail::levelAtLimit (child);
        return result;
    };
    if (p.cancelled || first.cancelled)
    {
        result.finite = (p.cancelled || p.finite) && (first.cancelled || first.finite);
        return cancelled();
    }
    if (! p.finite || ! first.finite) return unchanged();
    if (p.rmsDb < -50.0f) return result;                                     // silent parent, missDb stays 0

    const Levelling plain = detail::levelling (child, p.rmsDb, 2, seconds, prerollSeconds, &first, true, cancel);
    if (plain.cancelled) return cancelled();
    if (! plain.last.finite) return unchanged();
    result.preset = plain.preset;
    result.childDb = plain.estimateDb;
    result.missDb = plain.estimateDb - p.rmsDb;
    result.measured = plain.measured;
    result.levelledAtLimit = detail::levelAtLimit (plain.preset);

    if (std::fabs (result.missDb) > 3.0f && result.levelledAtLimit)
    {
        const Levelling closer = detail::levelling (detail::halfwayBack (parent, child), p.rmsDb, 2, seconds, prerollSeconds, nullptr, true, cancel);
        if (closer.cancelled) return cancelled();
        if (! closer.last.finite) return unchanged();
        const float miss = closer.estimateDb - p.rmsDb;
        if (std::fabs (miss) < std::fabs (result.missDb))
        {
            result.preset = closer.preset;
            result.childDb = closer.estimateDb;
            result.missDb = miss;
            result.measured = closer.measured;
            result.pulledBack = true;
            result.levelledAtLimit = detail::levelAtLimit (closer.preset);
        }
    }
    return result;
}
}
