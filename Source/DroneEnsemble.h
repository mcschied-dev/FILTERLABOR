#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

namespace drone
{
struct EnsembleParams
{
    bool enabled = false;
    float density = 0.62f;
    float seconds = 32.0f;
    bool hold = false;
};

// Steuert die vorhandenen, unabhängig schwingenden Klangerzeuger im Steuertakt.
// Ein eigener Zufallsstrom lässt die Wanderer und das Rauschen unverändert.
class Ensemble
{
public:
    using Notes = std::array<int, 5>;
    using Levels = std::array<float, 5>;

    void prepare (uint32_t seed) noexcept
    {
        *this = Ensemble {};
        rng = seed ? seed : 1u;
    }

    void advance (const EnsembleParams& p, double dt, int mood, bool fixedNotes, Notes& notes) noexcept
    {
        if (! p.enabled)
        {
            if (active) reset();
            return;
        }
        if (! active || mood != lastMood || fixedNotes != lastFixed)
        {
            reset();
            active = true;
            lastMood = mood;
            lastFixed = fixedNotes;
            upper = { notes[3], notes[4] };
        }

        if (! p.hold)
        {
            phase += dt / (duration * std::clamp (p.seconds, 8.0f, 180.0f));
            if (phase >= 1.0)
            {
                phase -= 1.0;
                incoming = 1 - incoming;
                duration = 0.76 + 0.48 * random();
                from = to;
                to = 0.22f + 0.78f * random();
                // Der ausklingende Ton ist schon vor dem Ende bei null. Der
                // neue bekommt auch bei schnellstem Wechsel Zeit zum Einrasten.
                if (! fixedNotes) chooseNote (mood);
            }
        }

        const float t = (float) phase;
        const float d = std::clamp (p.density, 0.0f, 1.0f);
        const float focus = from + (to - from) * ease (t);
        const float overlap = 0.42f * d;
        const float rise = ease ((t - (0.50f - overlap)) / 0.41f);
        const float fall = ease (((0.50f + overlap) - t) / 0.41f);
        // Tiefe Stimmen weichen nur wenig zurück. Bei niedriger Dichte darf
        // zeitweise nur der Bordun mit der mittleren Stimme stehen bleiben.
        level[0] = 1.0f - 0.16f * focus;
        level[1] = 1.0f - 0.34f * focus;
        level[2] = 0.26f + 0.25f * d + 0.48f * focus;
        const float high = (0.38f + 0.62f * d) * (1.0f - 0.22f * focus);
        level[3 + incoming] = high * rise;
        level[4 - incoming] = high * fall;
        width = 0.60f + 0.40f * std::max (rise, fall) * (1.0f - 0.5f * focus);
        if (fixedNotes)
        {
            // Eine Melodie der Fuge oder eine freigestellte obere Stimme
            // soll auch in den Zwischenräumen noch zu hören sein.
            for (int i : { 3, 4 }) level[i] = 0.65f + 0.35f * level[i];
        }
        else
        {
            notes[3] = upper[0];
            notes[4] = upper[1];
        }
    }

    Levels level { 1, 1, 1, 1, 1 };
    float width = 1.0f;

private:
    static float ease (float x) noexcept
    {
        x = std::clamp (x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    float random() noexcept
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng >> 8) * (1.0f / 16777216.0f);
    }

    void reset() noexcept { prepare (rng); }

    void chooseNote (int mood) noexcept
    {
        // Relative Halbtonschritte, Reihenfolge wie DroneEngine::mood.
        // Jeweils nur eine Stimme bewegt sich. Keine neuen kleinen Sekunden
        // zwischen den beiden hohen Stimmen und keine Verdopplung im Unisono.
        static constexpr int colours[][5] = {
            { 12, 24, 12, 24, 12 }, { 12, 19, 24, 19, 12 },
            { 12, 15, 17, 19, 22 }, { 12, 14, 16, 19, 21 },
            { 12, 14, 19, 21, 24 }, { 12, 17, 19, 22, 24 },
            {  7, 12, 13, 19, 24 }, { 12, 15, 17, 19, 22 },
            { 12, 14, 16, 19, 23 }, { 12, 14, 16, 19, 22 },
            { 12, 15, 18, 21, 24 }, { 12, 14, 16, 19, 21 }
        };
        const auto& scale = colours[std::clamp (mood, 0, 11)];
        const int start = (int) (random() * 5.0f);
        for (int i = 0; i < 5; ++i)
        {
            const int next = scale[(start + i) % 5];
            const int distance = next - upper[1 - incoming];
            if (next != upper[incoming] && (distance < -1 || distance > 1))
            {
                upper[incoming] = next;
                break;
            }
        }
    }

    uint32_t rng = 1u;
    bool active = false, lastFixed = false;
    int lastMood = -1, incoming = 1;
    std::array<int, 2> upper {};
    double phase = 0.0, duration = 1.0;
    float from = 0.30f, to = 0.96f;
};
}
