#pragma once

// The liquid of the ferro form: one dark mass in a round cell, like a magnetic fluid in front of a lit pane.
// A few hundred parcels that hold together (double density relaxation after Clavet, Beaudoin and Poulin, 2005:
// a pressure that also pulls keeps the mass in one piece and rounds its drops). Gravity lets it rest as a pool
// at the bottom, magnets behind the pane lift it, an onset throws drops off that fall back and merge again.
// Plain C++ without JUCE and without the graphics card, so it can be measured on its own. One object belongs
// to one thread.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace ferro
{
/** One magnet behind the pane. Its pull is strongest at about 0.7 of its reach and fades to nothing at its middle. */
struct Pole
{
    float x = 0.0f, y = 0.0f;
    float pull = 0.0f;          // strongest acceleration towards it, in heights of half the picture per second squared
    float reach = 0.45f;
};

/** Everything that moves the liquid during one picture. */
struct Magnet
{
    std::array<Pole, 4> poles;
    float kick = 0.0f;          // an onset, 0 .. 1: throws drops off, once per call of advance
    float pointerX = 0.0f, pointerY = 0.0f, pointerPull = 0.0f;
};

constexpr float gravity = 6.0f;

/** The magnets for a sound. All values 0 .. 1, whatever arrives is limited.
    The middle one follows loudness and bass and carries the mass. Three smaller ones stand around it, a third of
    a turn apart, and wander slowly: each follows one range of the spectrum above the bass and draws an arm out
    of the mass. Their strength also swells and fades on its own, slowly, so that a held sound does not freeze
    the picture. Below a quiet level nothing holds, and the liquid sinks. */
inline Magnet magnetFor (float level, float bass, float lowMid, float highMid, float high, float motion, double seconds) noexcept
{
    const auto unit = [] (float v) { return std::isfinite (v) ? std::min (1.0f, std::max (0.0f, v)) : 0.0f; };
    level = unit (level);
    bass = unit (bass);
    motion = unit (motion);
    const float arms[3] { unit (lowMid), unit (highMid), unit (high) };
    const float t = std::isfinite (seconds) ? (float) std::fmod (seconds, 36000.0) : 0.0f;
    const auto rise = [] (float from, float to, float v) {
        const float x = std::min (1.0f, std::max (0.0f, (v - from) / (to - from)));
        return x * x * (3.0f - 2.0f * x);
    };
    const float awake = rise (0.04f, 0.32f, level);
    const float breath = 1.0f + (0.10f + 0.20f * motion) * std::sin (t * 0.83f) * std::sin (t * 0.31f + 1.7f);

    Magnet m;
    float drawn = 0.0f;
    const float turn = t * 0.07f + 0.6f * std::sin (t * 0.043f);
    for (int k = 0; k < 3; ++k)
    {
        const float fk = (float) k;
        const float swell = 0.5f + 0.5f * std::sin (t * (0.37f + 0.11f * fk) + 2.1f * fk) * std::sin (t * (0.23f - 0.05f * fk) + 1.3f + 4.0f * fk);
        const float strength = arms[k] * (0.30f + 0.70f * swell) + 0.12f * swell * motion;
        const float angle = turn + 2.0943951f * fk + 0.35f * std::sin (t * 0.19f + 1.9f * fk);
        const float far = 0.49f + 0.07f * std::sin (t * 0.29f + 2.7f * fk);
        m.poles[(size_t) k + 1] = { far * std::cos (angle), far * std::sin (angle) + 0.03f, awake * 95.0f * strength, 0.25f };
        drawn = std::max (drawn, strength);
    }
    // what the arms take, the middle gives: the mass is shared out, not just pulled harder
    m.poles[0] = { 0.04f * std::sin (t * 0.21f), 0.03f + 0.04f * std::sin (t * 0.17f + 0.6f),
                   awake * (15.0f + 8.0f * level + 12.0f * bass) * breath * (1.0f - 0.72f * drawn), 0.46f };
    return m;
}

class Fluid
{
public:
    static constexpr int count = 720;
    static constexpr float dish = 0.86f;                // radius of the round cell, the picture is 2 high
    static constexpr float spacing = 0.026f;            // rest distance of two parcels
    static constexpr float reach = spacing * 2.5f;      // how far one parcel feels the others

    /** At rest as a pool, or, with false, only laid out: letting it settle takes two seconds of simulation,
        and whoever must not wait for that calls reset() later on another thread. */
    explicit Fluid (bool settled = true)
    {
        if (settled) reset (1); else { place (1); publish(); }
    }

    /** The liquid at rest as a pool at the bottom of the cell. The same seed and the same calls after it give
        the same liquid in the same build. */
    void reset (uint32_t seed)
    {
        place (seed);
        const Magnet none;
        for (int i = 0; i < 360; ++i) step (1.0f / 180.0f, none);      // let it settle
        publish();
    }

    /** Moves the liquid on by this time (at most a tenth of a second per call), in steps of at most a
        hundred-and-eightieth of a second. */
    void advance (float seconds, const Magnet& magnet)
    {
        if (! std::isfinite (seconds) || seconds <= 0.0f) return;
        seconds = std::min (seconds, 0.1f);
        if (std::isfinite (magnet.kick) && magnet.kick > 0.0f) kick (std::min (1.0f, magnet.kick));
        const int steps = stepsFor (seconds);
        for (int i = 0; i < steps; ++i) step (seconds / (float) steps, magnet);
        publish();
    }

    /** How many steps advance() takes for this time: none for no time, negative time or a time that is no number. */
    static int stepsFor (float seconds) noexcept
    {
        if (! std::isfinite (seconds) || seconds <= 0.0f) return 0;
        return std::max (1, (int) std::ceil (std::min (seconds, 0.1f) * 180.0f));
    }

    /** Pairs of neighbours that found no room in the list since the last reset. More than none means a clump
        so dense that the liquid was not computed in full. For tests. */
    long long pairsLeftOut() const noexcept { return leftOut; }

    /** x and y of every parcel, one after the other. x runs to the right, y up, the cell is centred at 0. */
    const std::array<float, (size_t) count * 2>& points() const noexcept { return shown; }

    /** Middle of the mass. */
    void centre (float& cx, float& cy) const noexcept
    {
        double sx = 0.0, sy = 0.0;
        for (int i = 0; i < count; ++i) { sx += x[(size_t) i]; sy += y_[(size_t) i]; }
        cx = (float) (sx / count);
        cy = (float) (sy / count);
    }

    /** Fastest parcel, for tests of rest and of limits. A speed that is no number counts as endless. */
    float fastest() const noexcept
    {
        float most = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            const float speed = std::hypot (vx[(size_t) i], vy[(size_t) i]);
            if (! std::isfinite (speed)) return std::numeric_limits<float>::infinity();
            most = std::max (most, speed);
        }
        return most;
    }

    /** Parcels in the largest group that hangs together (each within reach of another of the group): all of
        them while the liquid is one mass. For tests. */
    int largestMass() const
    {
        std::vector<int> group ((size_t) count, -1), stack;
        int largest = 0;
        for (int start = 0; start < count; ++start)
        {
            if (group[(size_t) start] >= 0) continue;
            int members = 0;
            stack.assign (1, start);
            group[(size_t) start] = start;
            while (! stack.empty())
            {
                const int i = stack.back();
                stack.pop_back();
                ++members;
                for (int j = 0; j < count; ++j)
                {
                    if (group[(size_t) j] >= 0) continue;
                    const float dx = x[(size_t) j] - x[(size_t) i], dy = y_[(size_t) j] - y_[(size_t) i];
                    if (dx * dx + dy * dy < reach * reach) { group[(size_t) j] = start; stack.push_back (j); }
                }
            }
            largest = std::max (largest, members);
        }
        return largest;
    }

    /** Parcels that have no neighbour within the rest distance times 1.6: single drops in flight. */
    int loose() const noexcept
    {
        int alone = 0;
        const float near2 = spacing * spacing * 2.56f;
        for (int i = 0; i < count; ++i)
        {
            bool found = false;
            for (int j = 0; j < count && ! found; ++j)
            {
                const float dx = x[(size_t) j] - x[(size_t) i], dy = y_[(size_t) j] - y_[(size_t) i];
                found = j != i && dx * dx + dy * dy < near2;
            }
            alone += found ? 0 : 1;
        }
        return alone;
    }

private:
    static constexpr int maxPairs = count * 48;                 // more than a dense clump needs: beyond it pairs are left out, nothing grows

    void place (uint32_t seed)
    {
        serial = seed * 2654435761u + 12345u;
        leftOut = 0;
        pairs.reserve ((size_t) maxPairs);
        int placed = 0;
        for (int row = 0; placed < count; ++row)
        {
            const float y = -dish + spacing * (0.6f + 0.866f * (float) row);
            const float half = std::sqrt (std::max (0.0f, dish * dish - y * y)) - spacing * 0.6f;
            const float width = std::min (half, 0.42f);
            const int columns = std::max (1, (int) (2.0f * width / spacing));
            for (int c = 0; c < columns && placed < count; ++c)
            {
                x[(size_t) placed] = -width + spacing * ((float) c + ((row & 1) != 0 ? 0.5f : 0.0f)) + spacing * 0.2f * (hash() - 0.5f);
                y_[(size_t) placed] = y + spacing * 0.2f * (hash() - 0.5f);
                vx[(size_t) placed] = vy[(size_t) placed] = 0.0f;
                ++placed;
            }
        }
    }

    static constexpr int cells = (int) (2.0f / reach);          // cells of at least the reach across the picture
    static constexpr float stiffness = 46.0f;                   // pressure for density above or below rest
    static constexpr float nearStiffness = 60.0f;               // keeps two parcels from falling into one
    static constexpr float restDensity = 3.85f;                 // a little under a full hexagonal packing: the surface pulls
    static constexpr float viscosity = 14.0f;                   // per second, between two parcels that close in on each other
    static constexpr float drag = 1.1f;                         // the clear liquid around the dark one

    struct Pair { int a, b; float q, nx, ny; };

    static float limited (float v) noexcept { return std::min (4.0f, std::max (-4.0f, v)); }

    float hash() noexcept
    {
        serial = serial * 1664525u + 1013904223u;
        return (float) (serial >> 8) * (1.0f / 16777216.0f);
    }

    void publish() noexcept
    {
        for (int i = 0; i < count; ++i)
        {
            shown[(size_t) i * 2] = x[(size_t) i];
            shown[(size_t) i * 2 + 1] = y_[(size_t) i];
        }
    }

    void kick (float strength) noexcept
    {
        float cx = 0.0f, cy = 0.0f;
        centre (cx, cy);
        // One side of the mass is thrown off, not single parcels all over it: drops need neighbours to fly with.
        const float angle = hash() * 6.2831853f;
        const float sx = std::cos (angle), sy = std::sin (angle);
        for (int i = 0; i < count; ++i)
        {
            const float dx = x[(size_t) i] - cx, dy = y_[(size_t) i] - cy;
            const float r = std::hypot (dx, dy) + 1.0e-4f;
            const float side = (dx * sx + dy * sy) / r;
            const float share = std::max (0.0f, side - 0.35f) * std::min (1.0f, r / 0.12f);
            const float speed = strength * (3.2f + 4.0f * hash()) * share;
            vx[(size_t) i] += dx / r * speed + sx * speed * 0.5f;
            vy[(size_t) i] += dy / r * speed + sy * speed * 0.5f + strength * 0.5f * share;
        }
    }

    void findPairs()
    {
        const float cell = 2.0f / (float) cells;
        std::fill (first.begin(), first.end(), 0);
        for (int i = 0; i < count; ++i)
        {
            // limited before the conversion: a value that is no number must never be turned into an index
            const float fx = (x[(size_t) i] + 1.0f) / cell, fy = (y_[(size_t) i] + 1.0f) / cell;
            const int cx = fx >= 0.0f ? (fx < (float) cells ? (int) fx : cells - 1) : 0;
            const int cy = fy >= 0.0f ? (fy < (float) cells ? (int) fy : cells - 1) : 0;
            where[(size_t) i] = cy * cells + cx;
            ++first[(size_t) where[(size_t) i] + 1];
        }
        for (int c = 0; c < cells * cells; ++c) first[(size_t) c + 1] += first[(size_t) c];
        std::copy (first.begin(), first.end() - 1, next.begin());
        for (int i = 0; i < count; ++i) order[(size_t) next[(size_t) where[(size_t) i]]++] = i;

        pairs.clear();
        const auto test = [this] (int a, int b) {
            const float dx = x[(size_t) b] - x[(size_t) a], dy = y_[(size_t) b] - y_[(size_t) a];
            const float r2 = dx * dx + dy * dy;
            if (r2 >= reach * reach) return;
            const float r = std::sqrt (r2);
            // two parcels on one spot are pushed apart along a direction that depends on who they are
            const float nx = r > 1.0e-6f ? dx / r : ((a + b) & 1 ? 1.0f : -1.0f), ny = r > 1.0e-6f ? dy / r : 0.0f;
            if ((int) pairs.size() < maxPairs) pairs.push_back ({ a, b, r / reach, nx, ny }); else ++leftOut;
        };
        for (int cy = 0; cy < cells; ++cy)
            for (int cx = 0; cx < cells; ++cx)
            {
                const int c = cy * cells + cx;
                for (int i = first[(size_t) c]; i < first[(size_t) c + 1]; ++i)
                {
                    for (int j = i + 1; j < first[(size_t) c + 1]; ++j) test (order[(size_t) i], order[(size_t) j]);
                    static constexpr int ox[4] { 1, -1, 0, 1 }, oy[4] { 0, 1, 1, 1 };
                    for (int n = 0; n < 4; ++n)
                    {
                        const int nx = cx + ox[n], ny = cy + oy[n];
                        if (nx < 0 || nx >= cells || ny >= cells) continue;
                        const int o = ny * cells + nx;
                        for (int j = first[(size_t) o]; j < first[(size_t) o + 1]; ++j) test (order[(size_t) i], order[(size_t) j]);
                    }
                }
            }
    }

    void step (float dt, const Magnet& magnet)
    {
        // what pulls
        const float keep = std::exp (-drag * dt);
        const float stir = std::isfinite (magnet.pointerPull) ? std::min (1.0f, std::max (0.0f, magnet.pointerPull)) : 0.0f;
        for (int i = 0; i < count; ++i)
        {
            float ax = 0.0f, ay = -gravity;
            for (const auto& pole : magnet.poles)
            {
                if (! (pole.pull > 0.0f) || ! std::isfinite (pole.pull) || ! std::isfinite (pole.x) || ! std::isfinite (pole.y)) continue;
                // a magnet far outside the picture is as good as one at its edge, and its numbers stay small
                const float dx = limited (pole.x) - x[(size_t) i], dy = limited (pole.y) - y_[(size_t) i];
                const float r = std::hypot (dx, dy) + 1.0e-5f;
                const float s = r / (std::isfinite (pole.reach) ? std::min (4.0f, std::max (0.05f, pole.reach)) : 0.45f);
                const float g = 2.598f * s / ((1.0f + s * s) * std::sqrt (1.0f + s * s));
                const float a = std::min (pole.pull, 80.0f) * g / r;
                ax += dx * a;
                ay += dy * a;
            }
            if (stir > 0.0f && std::isfinite (magnet.pointerX) && std::isfinite (magnet.pointerY))
            {
                const float dx = limited (magnet.pointerX) - x[(size_t) i], dy = limited (magnet.pointerY) - y_[(size_t) i];
                const float r = std::hypot (dx, dy) + 1.0e-5f;
                const float s = r / 0.3f;
                const float a = 34.0f * stir * 2.598f * s / ((1.0f + s * s) * std::sqrt (1.0f + s * s)) / r;
                ax += dx * a;
                ay += dy * a;
            }
            if (! std::isfinite (ax) || ! std::isfinite (ay)) { ax = 0.0f; ay = -gravity; }
            vx[(size_t) i] = (vx[(size_t) i] + ax * dt) * keep;
            vy[(size_t) i] = (vy[(size_t) i] + ay * dt) * keep;
            if (! std::isfinite (vx[(size_t) i]) || ! std::isfinite (vy[(size_t) i])) vx[(size_t) i] = vy[(size_t) i] = 0.0f;
        }

        // neighbours drag each other along
        findPairs();
        for (const auto& p : pairs)
        {
            const float u = (vx[(size_t) p.a] - vx[(size_t) p.b]) * p.nx + (vy[(size_t) p.a] - vy[(size_t) p.b]) * p.ny;
            if (u <= 0.0f) continue;
            const float impulse = std::min (0.5f * u, dt * (1.0f - p.q) * viscosity * u);
            vx[(size_t) p.a] -= impulse * p.nx;
            vy[(size_t) p.a] -= impulse * p.ny;
            vx[(size_t) p.b] += impulse * p.nx;
            vy[(size_t) p.b] += impulse * p.ny;
        }

        // move, then give way to each other
        for (int i = 0; i < count; ++i)
        {
            px[(size_t) i] = x[(size_t) i];
            py[(size_t) i] = y_[(size_t) i];
            x[(size_t) i] += vx[(size_t) i] * dt;
            y_[(size_t) i] += vy[(size_t) i] * dt;
            if (! std::isfinite (x[(size_t) i]) || ! std::isfinite (y_[(size_t) i]))      // before anybody looks for its neighbours
            {
                x[(size_t) i] = px[(size_t) i];
                y_[(size_t) i] = py[(size_t) i];
                vx[(size_t) i] = vy[(size_t) i] = 0.0f;
            }
        }
        findPairs();
        std::fill (density.begin(), density.end(), 1.0f);
        std::fill (nearDensity.begin(), nearDensity.end(), 1.0f);
        for (const auto& p : pairs)
        {
            const float w = 1.0f - p.q;
            density[(size_t) p.a] += w * w;
            density[(size_t) p.b] += w * w;
            nearDensity[(size_t) p.a] += w * w * w;
            nearDensity[(size_t) p.b] += w * w * w;
        }
        std::fill (mx.begin(), mx.end(), 0.0f);
        std::fill (my.begin(), my.end(), 0.0f);
        for (const auto& p : pairs)
        {
            const float w = 1.0f - p.q;
            const float pressure = 0.5f * stiffness * (density[(size_t) p.a] + density[(size_t) p.b] - 2.0f * restDensity);
            const float nearPressure = 0.5f * nearStiffness * (nearDensity[(size_t) p.a] + nearDensity[(size_t) p.b] - 2.0f);
            float d = dt * dt * (pressure * w + nearPressure * w * w) * 0.5f;
            d = std::min (spacing * 0.3f, std::max (-spacing * 0.3f, d));
            mx[(size_t) p.a] -= d * p.nx;
            my[(size_t) p.a] -= d * p.ny;
            mx[(size_t) p.b] += d * p.nx;
            my[(size_t) p.b] += d * p.ny;
        }

        // the wall of the cell, and the new speed from the way that was really gone
        const float wall = dish - spacing * 0.5f;
        for (int i = 0; i < count; ++i)
        {
            float nx = x[(size_t) i] + mx[(size_t) i], ny = y_[(size_t) i] + my[(size_t) i];
            if (! std::isfinite (nx) || ! std::isfinite (ny)) { nx = px[(size_t) i]; ny = py[(size_t) i]; }
            const float r = std::hypot (nx, ny);
            if (r > wall)
            {
                nx *= wall / r;
                ny *= wall / r;
                // a little grip along the glass
                const float tx = -ny / wall, ty = nx / wall;
                const float along = (nx - px[(size_t) i]) * tx + (ny - py[(size_t) i]) * ty;
                nx -= tx * along * 0.12f;
                ny -= ty * along * 0.12f;
            }
            x[(size_t) i] = nx;
            y_[(size_t) i] = ny;
            float sx = (nx - px[(size_t) i]) / dt, sy = (ny - py[(size_t) i]) / dt;
            const float speed = std::hypot (sx, sy);
            if (speed > 9.0f) { sx *= 9.0f / speed; sy *= 9.0f / speed; }
            vx[(size_t) i] = sx;
            vy[(size_t) i] = sy;
        }
    }

    std::array<float, (size_t) count> x {}, y_ {}, vx {}, vy {}, px {}, py {}, mx {}, my {}, density {}, nearDensity {};
    std::array<float, (size_t) count * 2> shown {};
    std::array<int, (size_t) count> where {}, order {};
    std::array<int, (size_t) cells * cells + 1> first {}, next {};
    std::vector<Pair> pairs;
    uint32_t serial = 1;
    long long leftOut = 0;
};
}
