// Test of the evolution core: c++ -O2 -std=c++20 -Wall -Wextra tests/evolution_test.cpp -o build/evolution_test &&
// ./build/evolution_test. Checks the values of the lanes at both ends, monotony and range, stepped lanes, the windows of
// the lanes inside their group, the staggering, the order of the groups, the seed, the smoothness of a ten minute
// journey, the sorting of parameter IDs and the sample clock.
#include "../Source/Evolution.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <thread>
#include <vector>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }

bool sameBits (float a, float b) { return std::memcmp (&a, &b, sizeof (float)) == 0; }

struct Case { evolve::Lane lane; int index = 0; };

std::vector<Case> randomLanes (int count, std::mt19937& rng, int group = -1, int stepped = -1)
{
    std::uniform_real_distribution<float> value (0.0f, 1.0f);
    std::uniform_int_distribution<int> anyGroup (0, evolve::numGroups - 1), coin (0, 1);
    std::vector<Case> cases ((size_t) count);
    for (int i = 0; i < count; ++i)
    {
        auto& c = cases[(size_t) i];
        c.lane.from = value (rng);
        c.lane.to = value (rng);
        c.lane.group = group >= 0 ? group : anyGroup (rng);
        c.lane.stepped = stepped >= 0 ? stepped == 1 : coin (rng) == 1;
        c.index = i;
    }
    return cases;
}

const char* groupName (int g)
{
    static const char* names[] = { "space", "layers", "harmony", "motion", "filter" };
    return g >= 0 && g < evolve::numGroups ? names[g] : "?";
}
}

int main()
{
    std::mt19937 rng (20261220);
    const uint32_t seed = 0x5eed1234u;
    char line[256];

    // 1. Both ends bit-exact.
    {
        const auto cases = randomLanes (500, rng);
        bool ok = true;
        for (const auto& c : cases)
            ok = ok && sameBits (evolve::valueAt (c.lane, c.index, 0.0, seed), c.lane.from)
                    && sameBits (evolve::valueAt (c.lane, c.index, 1.0, seed), c.lane.to);
        check (ok, "500 random lanes: progress 0 gives from, progress 1 gives to, bit-exact");
    }

    // 2. Gliding lanes stay in range and move monotonically.
    {
        const auto cases = randomLanes (500, rng, -1, 0);
        bool inRange = true, monotonic = true;
        for (const auto& c : cases)
        {
            const float lo = std::fmin (c.lane.from, c.lane.to), hi = std::fmax (c.lane.from, c.lane.to);
            const float dir = c.lane.to >= c.lane.from ? 1.0f : -1.0f;
            float prev = c.lane.from;
            for (int k = 0; k <= 2000; ++k)
            {
                const float v = evolve::valueAt (c.lane, c.index, (double) k / 2000.0, seed);
                inRange = inRange && v >= lo && v <= hi;
                monotonic = monotonic && dir * (v - prev) >= 0.0f;
                prev = v;
            }
        }
        check (inRange, "gliding lanes never leave the range between from and to (500 lanes, 2001 points)");
        check (monotonic, "gliding lanes move monotonically");
    }

    // 3. Stepped lanes: only from or to, exactly one change.
    {
        auto cases = randomLanes (500, rng, -1, 1);
        bool onlyEnds = true, once = true;
        for (auto& c : cases)
        {
            if (c.lane.from == c.lane.to) c.lane.to = c.lane.from < 0.5f ? 1.0f : 0.0f;    // a change must be visible
            int changes = 0;
            float prev = c.lane.from;
            for (int k = 0; k <= 2000; ++k)
            {
                const float v = evolve::valueAt (c.lane, c.index, (double) k / 2000.0, seed);
                onlyEnds = onlyEnds && (sameBits (v, c.lane.from) || sameBits (v, c.lane.to));
                if (! sameBits (v, prev)) ++changes;
                prev = v;
            }
            once = once && changes == 1;
        }
        check (onlyEnds, "stepped lanes only return from or to");
        check (once, "stepped lanes change exactly once");
    }

    // 4. Lane windows inside their group window, length 45 to 75 %.
    {
        bool inside = true, length = true;
        double minShare = 1.0, maxShare = 0.0;
        for (int g = 0; g < evolve::numGroups; ++g)
        {
            const auto gw = evolve::groupWindow (g);
            for (int i = 0; i < 1000; ++i)
            {
                const auto w = evolve::laneWindow (g, i, seed + (uint32_t) g);
                inside = inside && w.start >= gw.start && w.end <= gw.end && w.end > w.start;
                const double share = (w.end - w.start) / (gw.end - gw.start);
                length = length && share >= 0.45 - 1.0e-12 && share <= 0.75 + 1.0e-12;
                minShare = std::fmin (minShare, share);
                maxShare = std::fmax (maxShare, share);
            }
        }
        check (inside, "every lane window lies inside its group window (5 groups, 1000 lanes each)");
        std::snprintf (line, sizeof line, "lane window length 45 to 75 %% of the group window (measured %.1f to %.1f %%)",
                       100.0 * minShare, 100.0 * maxShare);
        check (length, line);
    }

    // 5. Staggering in the group motion.
    {
        double lo = 1.0, hi = 0.0;
        for (int i = 0; i < 200; ++i)
        {
            const evolve::Lane lane { 0.0f, 1.0f, false, evolve::motion };
            // first progress at which the lane has done half of its way, 20001 points
            double half = 1.0;
            for (int k = 0; k <= 20000; ++k)
            {
                const double p = (double) k / 20000.0;
                if (evolve::valueAt (lane, i, p, seed) >= 0.5f) { half = p; break; }
            }
            lo = std::fmin (lo, half);
            hi = std::fmax (hi, half);
        }
        std::snprintf (line, sizeof line, "staggering: half way of 200 motion lanes spread over %.3f (from %.3f to %.3f), at least 0.10",
                       hi - lo, lo, hi);
        check (hi - lo >= 0.10, line);
    }

    // 6. Order of the journey.
    {
        const auto filterLanes = randomLanes (300, rng, evolve::filter);
        const auto spaceLanes = randomLanes (300, rng, evolve::space);
        bool filterWaits = true, spaceDone = true;
        for (const auto& c : filterLanes)
            filterWaits = filterWaits && sameBits (evolve::valueAt (c.lane, c.index, 0.10, seed), c.lane.from);
        for (const auto& c : spaceLanes)
            spaceDone = spaceDone && sameBits (evolve::valueAt (c.lane, c.index, 0.60, seed), c.lane.to);
        check (filterWaits, "at progress 0.10 every filter lane is still exactly at from (300 lanes)");
        check (spaceDone, "at progress 0.60 every space lane is exactly at to (300 lanes)");
    }

    // 7. Seed.
    {
        const auto cases = randomLanes (100, rng);
        bool same = true;
        int different = 0;
        for (const auto& c : cases)
        {
            for (int k = 0; k <= 200; ++k)
            {
                const double p = (double) k / 200.0;
                same = same && sameBits (evolve::valueAt (c.lane, c.index, p, seed), evolve::valueAt (c.lane, c.index, p, seed));
            }
            const auto a = evolve::laneWindow (c.lane.group, c.index, seed);
            const auto b = evolve::laneWindow (c.lane.group, c.index, seed + 1u);
            if (a.start != b.start || a.end != b.end) ++different;
        }
        check (same, "same seed gives identical values");
        std::snprintf (line, sizeof line, "another seed gives a different window for %d of 100 lanes (at least 90)", different);
        check (different >= 90, line);
    }

    // 8. Smoothness: 10 minutes sampled 10 times per second.
    {
        const int steps = 6000;
        double largest = 0.0;
        double perGroup[evolve::numGroups] = {};
        for (int g = 0; g < evolve::numGroups; ++g)
        {
            for (int i = 0; i < 200; ++i)
            {
                const evolve::Lane lane { 0.0f, 1.0f, false, g };
                float prev = 0.0f;
                for (int k = 1; k <= steps; ++k)
                {
                    const float v = evolve::valueAt (lane, i, (double) k / (double) steps, seed);
                    perGroup[g] = std::fmax (perGroup[g], (double) (v - prev));
                    prev = v;
                }
            }
            largest = std::fmax (largest, perGroup[g]);
        }
        std::snprintf (line, sizeof line, "10 minute journey, 6000 steps: largest step of a gliding lane 0 to 1 is %.5f, below 0.0025", largest);
        // Bound from the rules: steepest slope of the smootherstep 1.875, shortest lane window 0.45 * 0.30 (harmony),
        // so at most 1.875 / (6000 * 0.135) = 0.00231 per step.
        check (largest < 0.0025, line);
        for (int g = 0; g < evolve::numGroups; ++g)
            std::printf ("      group %-8s largest step %.5f (200 lanes)\n", groupName (g), perGroup[g]);
    }

    // 9. groupFor.
    {
        check (evolve::groupFor ("droneMood") == evolve::harmony, "groupFor droneMood is harmony");
        check (evolve::groupFor ("droneL3") == evolve::layers, "groupFor droneL3 is layers");
        check (evolve::groupFor ("droneTempo") == evolve::motion, "groupFor droneTempo is motion");
        check (evolve::groupFor ("cutoff") == evolve::filter, "groupFor cutoff is filter");
        check (evolve::groupFor ("revDecay") == evolve::space, "groupFor revDecay is space");
        check (evolve::groupFor ("eq2Gain") == evolve::space, "groupFor eq2Gain is space");
        check (evolve::groupFor ("noSuchParameter") == evolve::space, "groupFor an unknown ID is space");
        check (evolve::groupFor (nullptr) == evolve::space, "groupFor a null pointer is space");
    }

    // 10. Clock.
    {
        const int64_t half = 1440000, total = 2880000;
        for (int block : { 64, 1024 })
        {
            evolve::Clock clock;
            clock.start (60.0, 48000.0);
            int64_t done = 0;
            bool runningBefore = true, notFinishedBefore = true, belowHalf = true;
            while (done < half)
            {
                const int n = (int) std::min<int64_t> (block, half - done);
                belowHalf = belowHalf && clock.progress() < 0.5;
                clock.advance (n);
                done += n;
            }
            const bool exactHalf = clock.progress() == 0.5;
            const double left = clock.secondsLeft();
            int64_t finishedAt = -1;
            while (done < total + 4 * block)
            {
                runningBefore = runningBefore && (finishedAt >= 0 || clock.running());
                notFinishedBefore = notFinishedBefore && (finishedAt >= 0 || ! clock.finished());
                clock.advance (block);
                done += block;
                if (finishedAt < 0 && clock.finished()) finishedAt = done;
            }
            // the block that finishes is the one that contains sample 2880000
            const bool finishedRight = finishedAt >= total && finishedAt < total + block;
            std::snprintf (line, sizeof line, "clock, blocks of %d: progress below 0.5 before and exactly 0.5 after 1440000 samples", block);
            check (belowHalf && exactHalf, line);
            std::snprintf (line, sizeof line, "clock, blocks of %d: secondsLeft at half time %.4f, 30 within 0.01", block, left);
            check (std::fabs (left - 30.0) < 0.01, line);
            std::snprintf (line, sizeof line, "clock, blocks of %d: finished in the block with sample 2880000 (block ends at %lld), running false, progress 1",
                           block, (long long) finishedAt);
            check (finishedRight && runningBefore && notFinishedBefore && ! clock.running() && clock.progress() == 1.0
                   && clock.secondsLeft() == 0.0, line);
        }

        evolve::Clock clock;
        clock.start (60.0, 48000.0);
        clock.advance (48000);
        const double before = clock.progress();
        clock.stop();
        clock.advance (48000);
        check (! clock.running() && ! clock.finished() && clock.progress() == before, "clock: advance after stop changes nothing");

        // run to the end, then start again
        clock.start (60.0, 48000.0);
        for (int i = 0; i < 3000; ++i) clock.advance (1024);
        const bool wasFinished = clock.finished();
        clock.start (60.0, 48000.0);
        check (wasFinished && ! clock.finished() && clock.running() && clock.progress() == 0.0
               && std::fabs (clock.secondsLeft() - 60.0) < 1.0e-9, "clock: start again begins at 0 and clears finished");

        clock.start (1.0, 48000.0);
        const double shortest = clock.secondsLeft();
        clock.start (100000.0, 48000.0);
        const double longest = clock.secondsLeft();
        std::snprintf (line, sizeof line, "clock: length clamped to 10 to 3600 s (asked 1 and 100000, got %.1f and %.1f)", shortest, longest);
        check (shortest == 10.0 && longest == 3600.0, line);

        evolve::Clock idle;
        idle.advance (512);
        check (! idle.running() && ! idle.finished() && idle.progress() == 0.0, "clock: never started stays at 0 and does not run");

        // the host prepares at another rate in the middle of a journey: same progress, same seconds left
        clock.start (60.0, 48000.0);
        clock.advance (48000 * 30);
        clock.setRate (96000.0);
        const double halfProgress = clock.progress(), halfLeft = clock.secondsLeft();
        const bool stillRunning = clock.running();
        for (int i = 0; i < 30; ++i) clock.advance (95000);           // 29.69 s at the new rate
        const bool notYet = ! clock.finished();
        clock.advance (96000);
        std::snprintf (line, sizeof line, "clock: 48 to 96 kHz at half time keeps progress %.6f and %.4f s left, ends after 30 s at the new rate", halfProgress, halfLeft);
        check (halfProgress == 0.5 && std::fabs (halfLeft - 30.0) < 1.0e-9 && stillRunning && notYet && clock.finished() && ! clock.running(), line);

        clock.setRate (44100.0);
        check (clock.finished() && clock.progress() == 1.0 && clock.secondsLeft() == 0.0, "clock: a finished journey stays finished at a new rate");
        clock.start (60.0, 48000.0);
        clock.stop();
        clock.setRate (96000.0);
        check (! clock.running() && clock.progress() == 0.0, "clock: a stopped journey stays stopped at a new rate");

        evolve::Clock empty;
        empty.complete();
        clock.start (60.0, 48000.0);
        clock.complete();
        check (empty.finished() && empty.progress() == 1.0 && clock.finished() && ! clock.running() && clock.progress() == 1.0
               && clock.secondsLeft() == 0.0, "clock: complete jumps to the end, also when never started");

        // setRate on another thread (prepareToPlay off the message thread) while a reader hammers finished() and
        // progress(): a journey that is 10 % (and 60 %) done must never look finished.
        for (double share : { 0.10, 0.60 })
        {
            evolve::Clock racing;
            racing.start (60.0, 44100.0);
            racing.advance ((int) std::lround (share * 60.0 * 44100.0));
            std::atomic<bool> writing { true };
            long reads = 0, falseFinished = 0, falseFull = 0;
            std::thread reader ([&]
            {
                while (writing.load())
                {
                    falseFinished += racing.finished() ? 1 : 0;
                    falseFull += racing.progress() >= 1.0 ? 1 : 0;
                    ++reads;
                }
            });
            for (int i = 0; i < 200000; ++i)
                racing.setRate (i % 2 == 0 ? 192000.0 : 44100.0);
            writing.store (false);
            reader.join();
            std::snprintf (line, sizeof line, "clock: 200000 changes of rate 44.1 / 192 kHz at %.0f %% against %ld reads: finished %ld times, progress 1 %ld times (never)",
                           100.0 * share, reads, falseFinished, falseFull);
            check (falseFinished == 0 && falseFull == 0 && ! racing.finished() && std::fabs (racing.progress() - share) < 1.0e-3, line);
        }
    }

    std::printf (fails ? "\n%d Test(s) fehlgeschlagen\n" : "\nAlle Tests bestanden\n", fails);
    return fails ? 1 : 0;
}
