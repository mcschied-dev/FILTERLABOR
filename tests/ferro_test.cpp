// Test of the liquid of the ferro form (Source/FerroFluid.h), without JUCE and without a graphics card.
//   cmake --build build --target ferro_test && ./build/ferro_test
#include "../Source/FerroFluid.h"

#include <chrono>
#include <cstdio>
#include <limits>

namespace
{
int failures = 0;
void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

constexpr float frame = 1.0f / 30.0f;

// Runs a liquid for some seconds with the magnets of a held sound.
void run (ferro::Fluid& fluid, float seconds, float level, float bass, float lowMid, float highMid, float high, double& clock)
{
    for (int i = 0; i < (int) (seconds / frame + 0.5f); ++i)
    {
        clock += frame;
        fluid.advance (frame, ferro::magnetFor (level, bass, lowMid, highMid, high, 0.3f, clock));
    }
}

// Greatest distance of a parcel from the middle of the cell.
float farthest (const ferro::Fluid& fluid)
{
    float most = 0.0f;
    const auto& p = fluid.points();
    for (int i = 0; i < ferro::Fluid::count; ++i)
        most = std::max (most, std::hypot (p[(size_t) i * 2], p[(size_t) i * 2 + 1]));
    return most;
}

// Places and speeds: a speed that is no number makes fastest() endless.
bool allFinite (const ferro::Fluid& fluid)
{
    for (const float v : fluid.points())
        if (! std::isfinite (v)) return false;
    return std::isfinite (fluid.fastest());
}

// Spread of the mass around its middle: root of the mean squared distance.
float spread (const ferro::Fluid& fluid)
{
    float cx = 0.0f, cy = 0.0f;
    fluid.centre (cx, cy);
    double sum = 0.0;
    const auto& p = fluid.points();
    for (int i = 0; i < ferro::Fluid::count; ++i)
    {
        const double dx = p[(size_t) i * 2] - cx, dy = p[(size_t) i * 2 + 1] - cy;
        sum += dx * dx + dy * dy;
    }
    return (float) std::sqrt (sum / ferro::Fluid::count);
}
}

int main()
{
    std::printf ("1. At rest\n");
    {
        ferro::Fluid fluid;
        float cx = 0.0f, cy = 0.0f;
        fluid.centre (cx, cy);
        std::printf ("     middle of the mass %.3f %.3f, fastest parcel %.3f, single parcels %d\n", cx, cy, fluid.fastest(), fluid.loose());
        check (cy < -0.55f, "a new liquid lies as a pool at the bottom of the cell");
        check (std::abs (cx) < 0.05f, "the pool lies in the middle");
        check (fluid.loose() == 0, "no parcel lies alone");
        check (fluid.largestMass() == ferro::Fluid::count, "the pool is one mass: every parcel hangs together with the rest");
        check (farthest (fluid) <= ferro::Fluid::dish, "every parcel is inside the cell");

        // Who must not wait for the settling builds the liquid laid out only and resets it later.
        ferro::Fluid raw (false);
        const bool laidOut = raw.points() != fluid.points() && farthest (raw) <= ferro::Fluid::dish;
        raw.reset (1);
        check (laidOut && raw.points() == fluid.points(), "a liquid built without settling is the same after reset as one built at rest");

        double clock = 0.0;
        run (fluid, 6.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, clock);
        float cx2 = 0.0f, cy2 = 0.0f;
        fluid.centre (cx2, cy2);
        std::printf ("     after 6 s of silence: middle %.3f %.3f, fastest %.3f\n", cx2, cy2, fluid.fastest());
        check (std::abs (cy2 - cy) < 0.03f && std::abs (cx2 - cx) < 0.03f, "in silence the pool stays where it is");
        check (fluid.fastest() < 0.25f, "in silence the pool comes to rest");
    }

    std::printf ("2. Sound lifts it, silence lets it sink\n");
    {
        ferro::Fluid fluid;
        double clock = 0.0;
        float cx = 0.0f, cy = 0.0f, restY = 0.0f;
        fluid.centre (cx, restY);
        run (fluid, 5.0f, 0.7f, 0.6f, 0.4f, 0.4f, 0.3f, clock);
        fluid.centre (cx, cy);
        std::printf ("     after 5 s of sound: middle %.3f %.3f (at rest %.3f), single parcels %d, largest mass %d of %d\n", cx, cy, restY, fluid.loose(),
                     fluid.largestMass(), ferro::Fluid::count);
        check (cy > restY + 0.45f, "a loud sound lifts the mass off the bottom");
        check (cy > -0.25f && cy < 0.35f && std::abs (cx) < 0.3f, "the lifted mass hangs around the middle of the cell");
        check (fluid.loose() < 12, "few parcels of the lifted liquid are alone");
        check (fluid.largestMass() >= ferro::Fluid::count * 9 / 10, "the lifted liquid is one mass: nine tenths of it hang together");

        run (fluid, 6.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, clock);
        fluid.centre (cx, cy);
        std::printf ("     6 s after the sound: middle %.3f %.3f, fastest %.3f\n", cx, cy, fluid.fastest());
        check (std::abs (cy - restY) < 0.06f, "in silence it sinks back to the pool");
        check (fluid.loose() == 0 && fluid.largestMass() == ferro::Fluid::count, "the pool is one piece again");
    }

    std::printf ("3. A quiet sound holds nothing, a louder one holds more\n");
    {
        float heights[3] {};
        const float levels[3] { 0.03f, 0.18f, 0.7f };
        for (int k = 0; k < 3; ++k)
        {
            ferro::Fluid fluid;
            double clock = 0.0;
            run (fluid, 5.0f, levels[k], levels[k], 0.2f, 0.2f, 0.2f, clock);
            float cx = 0.0f;
            fluid.centre (cx, heights[k]);
        }
        std::printf ("     middle of the mass at level 0.03, 0.18, 0.7: %.3f %.3f %.3f\n", heights[0], heights[1], heights[2]);
        check (heights[0] < -0.55f, "below the quiet level the liquid stays down");
        check (heights[1] > heights[0] + 0.02f && heights[2] > heights[1] + 0.1f, "the louder the sound the higher the mass");
    }

    std::printf ("4. The ranges of the spectrum draw arms\n");
    {
        ferro::Fluid round, armed;
        double clockA = 0.0, clockB = 0.0;
        run (round, 6.0f, 0.7f, 0.6f, 0.0f, 0.0f, 0.0f, clockA);
        run (armed, 6.0f, 0.7f, 0.6f, 0.9f, 0.9f, 0.9f, clockB);
        std::printf ("     spread of the mass without arms %.3f, with arms %.3f\n", spread (round), spread (armed));
        check (spread (armed) > spread (round) * 1.08f, "with sound in the upper ranges the mass reaches further out");

        // one range alone pulls the mass to its own magnet
        ferro::Fluid one;
        double clock = 0.0;
        run (one, 6.0f, 0.7f, 0.2f, 0.95f, 0.0f, 0.0f, clock);
        const ferro::Magnet m = ferro::magnetFor (0.7f, 0.2f, 0.95f, 0.0f, 0.0f, 0.3f, clock);
        float cx = 0.0f, cy = 0.0f;
        one.centre (cx, cy);
        const float towards = cx * m.poles[1].x + cy * m.poles[1].y;
        std::printf ("     one range alone: middle %.3f %.3f, its magnet at %.3f %.3f\n", cx, cy, m.poles[1].x, m.poles[1].y);
        check (towards > 0.02f, "one loud range pulls the mass towards its magnet");
    }

    std::printf ("5. An onset throws drops off that come back\n");
    {
        ferro::Fluid fluid;
        double clock = 0.0;
        run (fluid, 5.0f, 0.7f, 0.6f, 0.3f, 0.3f, 0.3f, clock);
        const float before = spread (fluid);
        ferro::Magnet m = ferro::magnetFor (0.7f, 0.6f, 0.3f, 0.3f, 0.3f, 0.3f, clock);
        m.kick = 1.0f;
        fluid.advance (frame, m);
        const float thrown = fluid.fastest();
        float widest = 0.0f;
        for (int i = 0; i < 9; ++i)
        {
            clock += frame;
            fluid.advance (frame, ferro::magnetFor (0.7f, 0.6f, 0.3f, 0.3f, 0.3f, 0.3f, clock));
            widest = std::max (widest, spread (fluid));
        }
        run (fluid, 5.0f, 0.7f, 0.6f, 0.3f, 0.3f, 0.3f, clock);
        std::printf ("     spread before %.3f, widest after the onset %.3f, 5 s later %.3f, fastest parcel right after it %.2f, at the end single parcels %d, largest mass %d\n",
                     before, widest, spread (fluid), thrown, fluid.loose(), fluid.largestMass());
        check (thrown > 1.5f, "an onset sets a part of the mass in fast motion");
        check (widest > before * 1.04f, "the mass is torn open by the onset");
        check (spread (fluid) < before * 1.25f && spread (fluid) < widest && fluid.loose() < 12 && fluid.largestMass() >= ferro::Fluid::count * 9 / 10,
               "five seconds later nine tenths of the liquid hang together again");
    }

    std::printf ("6. The same sound gives the same liquid\n");
    {
        ferro::Fluid a, b;
        double clockA = 0.0, clockB = 0.0;
        for (int i = 0; i < 150; ++i)
        {
            clockA += frame;
            clockB += frame;
            ferro::Magnet m = ferro::magnetFor (0.6f, 0.5f, 0.4f, 0.3f, 0.2f, 0.3f, clockA);
            m.kick = i % 40 == 20 ? 0.8f : 0.0f;
            a.advance (frame, m);
            b.advance (frame, m);
        }
        check (a.points() == b.points(), "two liquids with the same history are equal to the last bit");
        ferro::Fluid c;
        c.reset (7);
        ferro::Fluid d;
        d.reset (7);
        check (c.points() == d.points(), "the same seed gives the same pool");
    }

    std::printf ("7. The pointer stirs\n");
    {
        ferro::Fluid fluid;
        ferro::Magnet m;
        m.pointerX = 0.0f;
        m.pointerY = -0.35f;
        m.pointerPull = 1.0f;
        float cx = 0.0f, restY = 0.0f, cy = 0.0f;
        fluid.centre (cx, restY);
        for (int i = 0; i < 90; ++i) fluid.advance (frame, m);
        fluid.centre (cx, cy);
        std::printf ("     middle of the mass at rest %.3f, with the pointer above the pool %.3f\n", restY, cy);
        check (cy > restY + 0.08f, "a pointer above the pool pulls liquid up in silence");
    }

    std::printf ("8. Limits\n");
    {
        ferro::Fluid fluid;
        const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
        double clock = 0.0;
        float worst = 0.0f;
        bool finite = true, inside = true;
        for (int i = 0; i < 400; ++i)
        {
            clock += frame;
            ferro::Magnet m = ferro::magnetFor (i % 7 == 0 ? nan : 1.0f, i % 5 == 0 ? inf : 1.0f, 1.0f, i % 3 == 0 ? -inf : 1.0f, 1.0f,
                                                i % 11 == 0 ? nan : 1.0f, i % 13 == 0 ? (double) nan : clock);
            m.kick = i % 4 == 0 ? (i % 8 == 0 ? inf : 1.0f) : (i % 9 == 0 ? nan : 0.0f);
            if (i % 17 == 0) { m.poles[2].x = nan; m.poles[3].pull = inf; m.poles[1].reach = 0.0f; }
            m.pointerX = i % 6 == 0 ? nan : 0.9f;
            m.pointerY = -0.9f;
            m.pointerPull = i % 10 == 0 ? inf : 1.0f;
            fluid.advance (i % 19 == 0 ? nan : (i % 23 == 0 ? 10.0f : frame), m);
            worst = std::max (worst, fluid.fastest());
            finite = finite && allFinite (fluid);
            inside = inside && farthest (fluid) <= ferro::Fluid::dish;
        }
        std::printf ("     everything at the stop with values that are not numbers: fastest parcel %.2f\n", worst);
        check (finite, "the liquid stays finite");
        check (inside, "no parcel leaves the cell");
        check (worst <= 9.001f, "no parcel is faster than the limit of 9");
        const ferro::Magnet quiet = ferro::magnetFor (nan, nan, nan, nan, nan, nan, (double) nan);
        check (quiet.poles[0].pull == 0.0f && quiet.poles[1].pull == 0.0f, "a sound that is not a number counts as silence");

        // Magnets with the largest finite numbers: nothing overflows into a parcel.
        {
            ferro::Fluid far;
            const float huge = std::numeric_limits<float>::max();
            bool sound = true;
            for (int i = 0; i < 120; ++i)
            {
                ferro::Magnet m;
                m.poles[0] = { huge, -huge, huge, huge };
                m.poles[1] = { -huge, huge, 80.0f, 1.0e-30f };
                m.poles[2] = { i % 2 == 0 ? huge : 0.1f, 0.2f, 60.0f, nan };
                m.poles[3] = { 0.0f, 0.0f, huge, 0.3f };
                m.kick = huge;
                m.pointerX = huge;
                m.pointerY = -huge;
                m.pointerPull = huge;
                far.advance (frame, m);
                sound = sound && allFinite (far) && farthest (far) <= ferro::Fluid::dish && far.fastest() <= 9.001f;
            }
            check (sound, "magnets with the largest finite numbers leave the liquid finite, inside the cell and below the speed limit");
        }

        ferro::Fluid still;
        const auto before = still.points();
        still.advance (0.0f, ferro::Magnet());
        still.advance (-1.0f, ferro::Magnet());
        still.advance (nan, ferro::Magnet());
        still.advance (inf, ferro::Magnet());
        still.advance (-inf, ferro::Magnet());
        check (still.points() == before, "no time, negative time and a time that is no number or endless move nothing");
        check (ferro::Fluid::stepsFor (0.0f) == 0 && ferro::Fluid::stepsFor (-1.0f) == 0 && ferro::Fluid::stepsFor (nan) == 0 && ferro::Fluid::stepsFor (inf) == 0
               && ferro::Fluid::stepsFor (-inf) == 0 && ferro::Fluid::stepsFor (frame) == 7 && ferro::Fluid::stepsFor (10.0f) == 18,
               "the number of steps is none for such times, 7 for a thirtieth of a second and at most 18");
        check (fluid.pairsLeftOut() == 0, "the list of neighbours had room for every pair, also at the stops");
    }

    std::printf ("9. Time for one picture\n");
    {
        ferro::Fluid fluid;
        double clock = 0.0;
        run (fluid, 2.0f, 0.7f, 0.6f, 0.4f, 0.4f, 0.3f, clock);
        const int pictures = 300;
        double sum = 0.0, longest = 0.0;
        for (int i = 0; i < pictures; ++i)
        {
            clock += frame;
            ferro::Magnet m = ferro::magnetFor (0.7f, 0.6f, 0.4f, 0.4f, 0.3f, 0.3f, clock);
            m.kick = i % 45 == 30 ? 1.0f : 0.0f;                // an onset every second and a half: drops in flight count too
            const auto start = std::chrono::steady_clock::now();
            fluid.advance (frame, m);
            const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
            sum += ms;
            longest = std::max (longest, ms);
        }
        std::printf ("     one picture of a thirtieth of a second (%d steps, %d parcels): %.2f ms on average, %.2f ms the longest of %d\n",
                     ferro::Fluid::stepsFor (frame), ferro::Fluid::count, sum / pictures, longest, pictures);
        check (sum / pictures < 8.0, "a picture costs less than 8 ms on average for this sound with onsets");
        check (longest < 16.0, "the longest of these pictures stays below 16 ms");
        check (fluid.pairsLeftOut() == 0, "the list of neighbours had room for every pair");
    }

    std::printf (failures == 0 ? "\nAll checks passed.\n" : "\n%d checks FAILED.\n", failures);
    return failures == 0 ? 0 : 1;
}
