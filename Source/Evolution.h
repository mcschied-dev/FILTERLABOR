#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace evolve
{
/**
    A drone preset slowly turns into another one over 1 to 60 minutes. This header holds the pure logic: which
    parameter moves when (lanes in five groups with staggered windows), and the sample clock that the audio thread
    advances. No JUCE, no memory allocation.

    The journey runs from progress 0 to 1. Each group moves in its own part of it (space first, the filter last),
    and inside the group every lane gets its own window from a hash of seed and lane index, so the parameters of a
    group do not all move at the same time.
*/

/** The five stages of the journey, in the order in which they begin. */
enum Group { space = 0, layers = 1, harmony = 2, motion = 3, filter = 4, numGroups = 5 };

/** One parameter on its way, values normalised 0 to 1. */
struct Lane
{
    float from = 0.0f, to = 0.0f;
    bool  stepped = false;      // choices and switches jump once, everything else glides
    int   group = space;
};

struct Window { double start = 0.0, end = 1.0; };

/** Part of the journey (0 to 1) in which a group moves. Unknown groups move with space. */
inline Window groupWindow (int group) noexcept
{
    switch (group)
    {
        case layers:  return { 0.15, 0.80 };
        case harmony: return { 0.35, 0.65 };
        case motion:  return { 0.25, 0.90 };
        case filter:  return { 0.45, 1.00 };
        default:      return { 0.00, 0.55 };
    }
}

/** Integer hash (two rounds of xorshift multiply, constants after Chris Wellons' lowbias32). */
inline uint32_t laneHash (uint32_t x) noexcept
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

/** The lane's own window inside its group window, fixed by seed and index. Length 45 to 75 % of the group window. */
inline Window laneWindow (int group, int laneIndex, uint32_t seed) noexcept
{
    static constexpr double minShare = 0.45, maxShare = 0.75;
    const uint32_t a = laneHash (seed ^ laneHash ((uint32_t) laneIndex * 2u + 0x9e3779b9u));
    const uint32_t b = laneHash (a ^ 0x85ebca6bu);
    const double u = (double) a / 4294967296.0, v = (double) b / 4294967296.0;   // both in [0, 1)

    const Window g = groupWindow (group);
    const double length = g.end - g.start;
    const double share = minShare + (maxShare - minShare) * u;
    const double offset = (1.0 - share) * v;                // the start is spread over the whole free room
    Window w { g.start + offset * length, g.start + (offset + share) * length };
    if (w.end > g.end) w.end = g.end;                       // rounding must never push the window out of its group
    return w;
}

/** Value of a lane at the overall progress p (0 to 1). Exact from at 0 and exact to at 1. */
inline float valueAt (const Lane& lane, int laneIndex, double progress, uint32_t seed) noexcept
{
    if (! (progress > 0.0)) return lane.from;               // also catches NaN
    if (progress >= 1.0) return lane.to;

    const Window w = laneWindow (lane.group, laneIndex, seed);
    const double t = (progress - w.start) / (w.end - w.start);

    if (lane.stepped)
        return t < 0.5 ? lane.from : lane.to;               // jumps once, in the middle of its window

    if (t <= 0.0) return lane.from;
    if (t >= 1.0) return lane.to;
    const double s = t * t * t * (t * (t * 6.0 - 15.0) + 10.0);    // smootherstep 6 t^5 - 15 t^4 + 10 t^3
    return (float) ((double) lane.from + ((double) lane.to - (double) lane.from) * s);
}

/** Sorts a parameter ID of the plugin into its group. Unknown IDs go to space. */
inline int groupFor (const char* parameterId) noexcept
{
    if (parameterId == nullptr) return space;
    if (std::strncmp (parameterId, "gen", 3) == 0) return layers;

    const auto in = [parameterId] (std::initializer_list<const char*> ids) noexcept
    {
        for (const char* id : ids)
            if (std::strcmp (parameterId, id) == 0) return true;
        return false;
    };

    if (in ({ "droneRoot", "droneOct", "droneMood", "droneFugue", "droneFugueMode", "droneFugueCycle" }))
        return harmony;
    if (in ({ "droneL1", "droneL2", "droneL3", "droneL4", "droneL5",
              "droneSrc1", "droneSrc2", "droneSrc3", "droneSrc4", "droneSrc5",
              "droneWave", "droneLift", "droneLevel", "droneBinaural", "droneBinauralLevel",
              "droneEnsemble", "droneDensity", "droneChange", "droneHold" }))
        return layers;
    if (in ({ "droneMove", "droneTempo", "droneBeat", "droneDrift", "droneFilterMove",
              "droneWidth", "droneNoise", "droneNoiseColor", "droneDetune", "droneFade" }))
        return motion;
    if (in ({ "cutoff", "resonance", "drive", "slope", "filterModel", "filterType", "bassComp", "saturation" }))
        return filter;
    return space;                                           // reverb, EQ, fat stage, smooth, air, thin, found sounds
}

/**
    Sample clock of a journey. advance() runs on the audio thread, everything else on the message thread.

    Only atomics, no lock. The count of samples is the one state that advance() writes, and it writes it with a
    compare and swap, so a start() that resets the count in between makes that one block of advance() drop out
    instead of carrying the old count into the new journey. finished() and running() are derived from count and
    total, advance() never writes a flag that start() could have just set.

    What a concurrent reader can observe: start() and setRate() frame their stores of count and total with a version
    counter, and the readers take count and total only as a pair from one unchanged, even version. A reader during
    start() therefore sees either the old journey (finished or not, as it was) or the new one at 0, never the new
    journey as finished, and a reader during setRate() never sees a running journey as finished. After start() has
    returned every reader sees the new journey.

    Two benign races remain. A block of advance() that is already running when start() is called can read the new
    count and total and advance the new journey by that one block. And secondsLeft() can once combine the new total
    with the old rate while start() changes the sample rate, which only affects the display.
*/
class Clock
{
public:
    static constexpr double minSeconds = 10.0, maxSeconds = 3600.0;

    /** From the beginning. seconds is clamped to 10 to 3600. */
    void start (double seconds, double sampleRate) noexcept
    {
        const double sr = sampleRate > 0.0 && std::isfinite (sampleRate) ? sampleRate : 48000.0;
        const double s = std::isfinite (seconds) ? (seconds < minSeconds ? minSeconds : (seconds > maxSeconds ? maxSeconds : seconds))
                                                 : minSeconds;
        int64_t n = (int64_t) std::llround (s * sr);
        if (n < 1) n = 1;

        active.store (false);
        version.fetch_add (1);
        count.store (0);
        rate.store (sr);
        total.store (n);
        version.fetch_add (1);
        active.store (true);
    }

    /** Stays where it is, running() becomes false. */
    void stop() noexcept    { active.store (false); }

    /** Jumps to the end: finished() becomes true, progress() 1. For a journey that has nothing to move. */
    void complete() noexcept
    {
        active.store (false);
        int64_t t = total.load();
        if (t <= 0) { total.store (1); t = 1; }
        count.store (t);
    }

    /**
        The host changed its sample rate: the same progress and the same length in seconds at the new rate. Call
        it where advance() cannot run at the same time (prepareToPlay), which may be a thread other than the
        message thread. Without a valid rate nothing changes.

        Readers on other threads must never see count >= total by mistake (a running journey taken as finished).
        So the two stores are ordered by direction: scaling up stores total before count, scaling down stores count
        before total, and in between count < total holds for every pair of old and new values. The stores are also
        framed by the version counter (odd while writing), and the readers (finished, progress, secondsLeft) take
        count and total only as a pair from the same version, so they cannot mix an old total with a new count.
    */
    void setRate (double sampleRate) noexcept
    {
        if (! (sampleRate > 0.0) || ! std::isfinite (sampleRate)) return;
        const double old = rate.load();
        if (sampleRate == old) return;
        const bool wasActive = active.load();
        active.store (false);
        const int64_t t = total.load(), c = count.load();
        version.fetch_add (1);                              // odd: a pair read now is not taken
        if (t > 0)
        {
            const double scale = sampleRate / old;
            int64_t nt = (int64_t) std::llround ((double) t * scale);
            if (nt < 1) nt = 1;
            int64_t nc = c >= t ? nt : (int64_t) std::llround ((double) c * scale);
            if (nc > nt) nc = nt;
            if (nc >= nt && c < t) nc = nt - 1;            // a running journey stays running
            if (nt >= t)
            {
                total.store (nt);
                count.store (nc);
            }
            else
            {
                count.store (nc);
                total.store (nt);
            }
            rate.store (sampleRate);
        }
        else
            rate.store (sampleRate);
        version.fetch_add (1);
        active.store (wasActive);
    }

    /** Audio thread, lock-free. Does nothing when not running. Stops by itself at the end. */
    void advance (int numSamples) noexcept
    {
        if (numSamples <= 0 || ! active.load()) return;
        const int64_t t = total.load();
        int64_t c = count.load();
        if (c >= t) return;
        const int64_t next = c + numSamples < t ? c + numSamples : t;
        count.compare_exchange_strong (c, next);           // fails only if start() reset the count meanwhile
    }

    bool running() const noexcept
    {
        if (! active.load()) return false;
        const Pair p = pair();
        return p.count < p.total;
    }

    /** Reached the end (and stopped by itself). */
    bool finished() const noexcept
    {
        const Pair p = pair();
        return p.total > 0 && p.count >= p.total;
    }

    /** 0 to 1. */
    double progress() const noexcept
    {
        const Pair p = pair();
        if (p.total <= 0) return 0.0;
        const double x = (double) p.count / (double) p.total;
        return x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
    }

    double secondsLeft() const noexcept
    {
        const Pair p = pair();
        const int64_t left = p.total - p.count;
        return left > 0 ? (double) left / rate.load() : 0.0;
    }

private:
    struct Pair { int64_t count, total; };

    /** count and total from the same version (see setRate). The writers are a handful of stores and never block, so
        the loop ends at once in practice. advance() does not take part: it runs where setRate cannot. */
    Pair pair() const noexcept
    {
        for (;;)
        {
            const unsigned before = version.load();
            const int64_t t = total.load();
            const int64_t c = count.load();
            if ((before & 1u) == 0 && version.load() == before)
                return { c, t };
        }
    }

    std::atomic<int64_t> count { 0 }, total { 0 };
    std::atomic<unsigned> version { 0 };                    // odd while start() or setRate() writes count and total
    std::atomic<double> rate { 48000.0 };
    std::atomic<bool> active { false };

    // advance() runs on the audio thread, so these must never fall back to a hidden lock.
    static_assert (std::atomic<int64_t>::is_always_lock_free);
    static_assert (std::atomic<double>::is_always_lock_free);
    static_assert (std::atomic<unsigned>::is_always_lock_free);
};
}
