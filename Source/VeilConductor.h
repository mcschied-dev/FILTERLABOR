#pragma once

#include "ParticleAudio.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// The long view of the veil, the net of threads in the particle picture. Once for every picture it decides
// what the whole net does: which figure it shows and when it flows into another one, how far it comes apart,
// where the camera stands, and which gesture answers the sound just now. The grains themselves are moved on
// the graphics card (ParticleField.mm), which only gets the numbers decided here.
// No JUCE, no Metal, no clock of its own: the same seed and the same sound give the same decisions, and that
// can be tested without a picture.
namespace veil
{
constexpr int numFigures = 5;
enum Figure : int { cloth = 0, band = 1, ring = 2, shell = 3, calyx = 4 };

/** Why the net took another figure. */
enum class Cause : int { none = 0, wider, narrower, fuller, thinner, brighter, darker, rounder, returned };

inline const char* name (Cause c) noexcept
{
    switch (c)
    {
        case Cause::wider:    return "stereo opens";
        case Cause::narrower: return "stereo closes";
        case Cause::fuller:   return "more energy";
        case Cause::thinner:  return "less energy";
        case Cause::brighter: return "brighter";
        case Cause::darker:   return "darker";
        case Cause::rounder:  return "mids come forward";
        case Cause::returned: return "sound returns";
        default:              return "none";
    }
}

inline const char* figureName (int figure) noexcept
{
    static constexpr const char* names[numFigures] { "cloth", "band", "ring", "shell", "calyx" };
    return figure >= 0 && figure < numFigures ? names[figure] : "?";
}

/** The ways the net may take from one figure to another. Each one was looked at as a row of pictures: the
    sheet neither folds through itself to a line nor knots on any of them. Only the ring and the calyx do not
    go into each other directly (half way the sheet pinches to a bright knot): that way leads over a third
    figure. */
constexpr bool allowed[numFigures][numFigures] {
    //            cloth  band   ring   shell  calyx
    /* cloth */ { false, true,  true,  true,  true  },
    /* band  */ { true,  false, true,  true,  true  },
    /* ring  */ { true,  true,  false, true,  false },
    /* shell */ { true,  true,  true,  false, true  },
    /* calyx */ { true,  true,  false, true,  false },
};

struct Vec { float x = 0.0f, y = 0.0f, z = 0.0f; };
inline Vec operator+ (Vec a, Vec b) noexcept { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
inline Vec operator- (Vec a, Vec b) noexcept { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline Vec operator* (Vec a, float s) noexcept { return { a.x * s, a.y * s, a.z * s }; }
inline Vec scaled (Vec a, Vec b) noexcept { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
inline float dot (Vec a, Vec b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float length (Vec a) noexcept { return std::sqrt (dot (a, a)); }
inline Vec mix (Vec a, Vec b, float t) noexcept { return a + (b - a) * t; }
inline Vec normalised (Vec a) noexcept { const float l = length (a); return l > 1.0e-6f ? a * (1.0f / l) : Vec { 0.0f, 0.0f, 1.0f }; }

inline float unit (float v) noexcept { return std::isfinite (v) ? std::clamp (v, 0.0f, 1.0f) : 0.0f; }
inline float smooth (float from, float to, float x) noexcept
{
    const float t = unit ((x - from) / (to - from));
    return t * t * (3.0f - 2.0f * t);
}
/** Starts and ends without a jolt: no speed and no push at either end. */
inline float gentle (float t) noexcept
{
    t = unit (t);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}
inline float towards (float dt, float tau) noexcept { return 1.0f - std::exp (-dt / tau); }

// ---- the sheet as the shader lays it out, for the few places the processor has to know ----
// These functions say the same as figureAt, swirl, potential and within in ParticleField.mm. They are used
// for a handful of points in a picture (how large the figure has become, where the camera looks), never for
// the grains.
namespace sheet
{
constexpr float pi = 3.14159265f;

inline Vec leaning (Vec p, float by) noexcept
{
    const float c = std::cos (by), s = std::sin (by);
    return { p.x, p.y * c - p.z * s, p.y * s + p.z * c };
}

inline Vec figureAt (int which, float u, float v, float turn) noexcept
{
    const float a = u * pi + turn, q = v * 0.5f + 0.5f;
    if (which == band)
    {
        const float twist = u * pi * 0.75f + turn;
        return { u * 1.70f, v * 0.58f * std::cos (twist), v * 0.58f * std::sin (twist) };
    }
    if (which == ring)
    {
        const float b = v * pi, r = 1.08f + 0.34f * std::cos (b);
        return leaning ({ 1.45f * r * std::cos (a), 0.34f * std::sin (b), r * std::sin (a) }, 1.0f);
    }
    if (which == shell)
    {
        const float lat = v * 1.25f;
        return leaning (Vec { 1.25f * std::cos (lat) * std::cos (a), std::sin (lat), std::cos (lat) * std::sin (a) } * 1.12f, 0.5f);
    }
    if (which == calyx)
    {
        const float q4 = q * q * q * q;
        const float r = (0.07f + 0.25f * q + 0.72f * q4) * (1.0f + 0.14f * q * q * std::cos (5.0f * a));
        return leaning ({ 1.35f * r * std::cos (a), -0.80f + 1.45f * q - 0.22f * q4, 1.35f * r * std::sin (a) }, 0.6f);
    }
    return { u * 1.90f, v * 0.74f, 0.0f };
}

inline Vec potential (Vec p, float t) noexcept
{
    return { std::sin (p.y * 1.7f + t * 0.6f) + 0.6f * std::sin (p.z * 2.3f - t * 0.4f) + 0.3f * std::sin (p.x * 3.1f + p.y * 2.9f + t),
             std::sin (p.z * 1.9f - t * 0.5f) + 0.6f * std::sin (p.x * 2.1f + t * 0.3f) + 0.3f * std::sin (p.y * 3.3f + p.z * 2.7f - t),
             std::sin (p.x * 1.5f + t * 0.7f) + 0.6f * std::sin (p.y * 2.5f - t * 0.2f) + 0.3f * std::sin (p.z * 3.5f + p.x * 2.5f + t) };
}

inline Vec swirl (Vec p, float t) noexcept
{
    return { 1.50f * std::cos (p.y * 2.5f - t * 0.2f) - 1.90f * std::cos (p.z * 1.9f - t * 0.5f) - 0.81f * std::cos (p.y * 3.3f + p.z * 2.7f - t),
             1.38f * std::cos (p.z * 2.3f - t * 0.4f) - 1.50f * std::cos (p.x * 1.5f + t * 0.7f) - 0.75f * std::cos (p.z * 3.5f + p.x * 2.5f + t),
             1.26f * std::cos (p.x * 2.1f + t * 0.3f) - 1.70f * std::cos (p.y * 1.7f + t * 0.6f) - 0.87f * std::cos (p.x * 3.1f + p.y * 2.9f + t) };
}

inline float within (float p, float knee, float bound) noexcept
{
    const float beyond = std::max (std::abs (p) - knee, 0.0f), room = bound - knee;
    return std::copysign (std::min (std::abs (p), knee) + room * std::tanh (beyond / room), p);
}

/** What the layout of one picture depends on. */
struct Layout
{
    int from = cloth, to = cloth;
    float mix = 0.0f;           // the way from one figure to the other, already eased
    float turn = 0.0f;          // how far the threads have run round
    float reach = 0.45f;        // how far the flow carries the figure
    float flow = 0.0f;          // the time of the flow
    float spread = 0.0f;        // an open stereo picture: the two sides gain depth and move apart in time
    float tension = 0.0f;       // a lasting bass: the sheet hangs in one deep arc
    Vec fit { 1.0f, 1.0f, 1.0f };   // the figure made smaller along each axis so that it stays in the picture
    float wide = 1.92f;         // half the width the figure may take
    Vec middle;                 // where the flow has carried the middle
};

constexpr float boundHigh = 1.0f, boundDeep = 0.9f, scale = 0.86f, knee = 0.86f;
constexpr float spreadDeep = 0.40f, spreadLate = 0.8f, arc = 0.34f;
constexpr double clockRound = 2.0 * 200.0 * 3.14159265358979323846;      // 1256.64: see where the clocks are wound on
constexpr float viewTangent = 0.342522f;     // tan of half the vertical angle of view (fieldOfView in ParticleField.mm, 0.66)

/** The figure carried along the flow, before it is made to fit: relative to the carried middle. */
inline Vec carriedAt (const Layout& l, float u, float v) noexcept
{
    Vec p = figureAt (l.from, u, v, l.turn);
    if (l.mix > 0.0f && l.to != l.from) p = mix (p, figureAt (l.to, u, v, l.turn), l.mix);
    const float outer = 0.5f - 0.5f * std::cos (pi * u);
    p.z += l.spread * spreadDeep * (outer - 0.35f);
    p.y -= l.tension * arc * (1.0f - outer) * (0.55f + 0.45f * std::cos (v * 1.5708f));
    const float t = (l.flow + l.spread * spreadLate * std::sin (pi * u)) * 0.7f;
    for (int k = 0; k < 6; ++k)
        p = p + swirl (p * 0.95f + Vec { 0.0f, 0.0f, 1.3f }, t) * (0.085f * l.reach);
    return (p - l.middle) * scale;
}

/** Where the flow carries the middle itself. */
inline Vec middleOf (float flow, float reach) noexcept
{
    Vec p;
    for (int k = 0; k < 6; ++k)
        p = p + swirl (p * 0.95f + Vec { 0.0f, 0.0f, 1.3f }, flow * 0.7f) * (0.085f * reach);
    return p;
}

/** Where a place of the sheet lies in the picture, with the large folds (not the fine ripples). */
inline Vec placeAt (const Layout& l, float u, float v, float fold) noexcept
{
    Vec p = scaled (carriedAt (l, u, v), l.fit);
    p = { within (p.x, knee * l.wide, l.wide), within (p.y, knee * boundHigh, boundHigh), within (p.z, knee * boundDeep, boundDeep) };
    const float t = l.flow + l.spread * spreadLate * std::sin (pi * u);
    const Vec f = potential (p * 1.7f + Vec { 3.1f, 0.7f, 0.0f }, t * 1.3f);
    return { p.x + 0.19f * f.x * fold, p.y + 0.22f * f.y * fold, p.z + 0.36f * f.z * fold };
}
}

/** A value that follows its target without a kink: two steps of the same time constant, one behind the
    other. The first target is taken as it is, so a picture does not start with a slow crawl. */
struct Eased
{
    float first = 0.0f, second = 0.0f;
    bool known = false;
    float follow (float target, float dt, float tau) noexcept
    {
        if (! known) { first = second = target; known = true; }
        const float k = 1.0f - std::exp (-dt / tau);
        first += (target - first) * k;
        second += (first - second) * k;
        return second;
    }
};

/** What is heard, eased for the picture: slowly for what moves (level, bass, mid, high, motion, width, the
    bands), more quickly for what glows (level, heat of the filter, the bands). Where something stands and
    how fast it turns follows within a good second, the light within a third of one: a beat or a flutter of
    the sound does not shake the picture, it shows as a slow swell. All forms of the particle picture use it. */
struct Ear
{
    particle::Drive moving;                             // for what moves
    std::array<float, particle::numBands> lit {};       // the bands for what glows
    float litLevel = 0.0f, warmth = 0.0f;
    float onset = 0.0f;                                 // what stands out of the flutter of a standing sound
    float happening = 0.0f;                             // events in the recordings

    /** One picture. Every value of what is heard has to lie between 0 and 1. */
    void hear (const particle::Drive& d, float dt) noexcept
    {
        const float body = 0.45f, shine = 0.13f;
        moving = d;
        moving.level = move[0].follow (d.level, dt, body);
        moving.bass = move[1].follow (d.bass, dt, body);
        moving.mid = move[2].follow (d.mid, dt, body);
        moving.high = move[3].follow (d.high, dt, body);
        moving.motion = move[4].follow (d.motion, dt, body);
        moving.width = move[5].follow (d.width, dt, body);
        litLevel = glow[0].follow (d.level, dt, shine);
        warmth = glow[1].follow (d.heat, dt, shine);
        for (int i = 0; i < particle::numBands; ++i)
        {
            moving.bands[(size_t) i] = bandMove[i].follow (d.bands[(size_t) i], dt, body);
            lit[(size_t) i] = bandGlow[i].follow (d.bands[(size_t) i], dt, shine);
        }
        // A standing sound flutters a little in its onsets all the time: only what stands out of that counts
        // as one, and it comes in over a fifth of a second and goes over most of one.
        const float hit = unit ((d.flux - 0.22f) / 0.6f);
        onset += (hit - onset) * (1.0f - std::exp (-dt / (hit > onset ? 0.18f : 0.7f)));
        happening += (d.event - happening) * (1.0f - std::exp (-dt / (d.event > happening ? 0.25f : 0.9f)));
    }

private:
    Eased move[6], glow[2], bandMove[particle::numBands], bandGlow[particle::numBands];
};

/** What the conductor hears and is told, once per picture. */
struct Input
{
    float dt = 0.0f;                // time since the last picture
    double seconds = 0.0;           // running time of the picture
    particle::Drive raw;            // as heard, every value 0 .. 1
    particle::Drive eased;          // level, bass, mid, high, motion, width and the bands eased for what moves
    float onset = 0.0f;             // what stands out of the flutter of a standing sound
    float happening = 0.0f;         // events in the recordings
    float aspect = 16.0f / 9.0f;    // width over height of the picture
    bool captured = false;          // a live capture has just succeeded (true for one picture)
    bool padKnown = false;          // the first pad of the filter is read
    float padX = 0.5f, padY = 0.5f;
    // for tests and previews: a negative value lets the net decide
    float holdFigure = -1.0f;       // 0 .. 5 holds a place in the old round (cloth, band, ring, shell, calyx, the fraction is the way to the next)
    int pairFrom = -1, pairTo = -1; // holds a place on the way between two figures
    float pairMix = 0.0f;
    float holdApart = -1.0f;        // how far the threads have let go
    float holdSwarm = -1.0f;        // the net as a cloud
    float holdNear = -1.0f;         // how near the camera is
    float holdOpening = -1.0f;      // how far an opening between two folds is open
    float holdStrands = -1.0f;      // how far threads span out of the outline
};

/** An opening in the sheet: along a seam between two rows the threads on both sides run apart, so that a dark
    wedge shows between two folds. It is widest at one place and runs out to nothing at both ends. */
struct Opening
{
    float u = 0.0f, v = 0.0f;       // the middle of the seam along the threads, and the row it runs along
    float half = 0.3f;              // half its length along the threads
    float open = 0.0f;              // how far it is open, 0 .. 1
    float skew = 0.0f;              // where along its length it is widest, -1 .. 1
    float depth = 0.0f;             // one edge comes forward and the other goes back (the sign says which), 0: neither
    float wide = 1.0f;              // how wide it is against the usual one
};

/** A thread that leaves the outline on one side, spans a long flat arc over the dark and finds back. */
struct Strand
{
    float row = 0.0f;               // the row it is, as a place across the sheet
    float u = 0.0f, half = 0.5f;    // the part of the thread that goes out: its middle and half its length
    float skew = 0.0f;              // where along that part the arc is highest, -1 .. 1
    float out = 0.0f;               // how far it is out, 0 .. 1
    Vec reach;                      // where its highest point lies against its place in the sheet
};

/** A light that runs along a few threads. */
struct Pulse { float row = 0.0f, at = -2.0f, strength = 0.0f, rows = 0.02f, speed = 0.0f; };

/** What the picture is given. */
struct Score
{
    int from = cloth, to = cloth;
    float mix = 0.0f;               // eased way between the two figures
    float turn = 0.0f, reach = 0.45f;
    Vec fit { 1.0f, 1.0f, 1.0f };   // the figure made smaller along each axis so that it stays in the picture
    float flow = 0.0f;              // the time of the flow
    float ripple = 0.0f;            // the time of the fine ripples
    float apart = 0.16f;            // how far the threads have let go, 0 .. 1
    float tear = 0.0f;              // where the weak places of the threads lie: it wanders slowly
    float swarm = 0.0f;             // the net as one loose cloud, 0 .. 1
    float gather = 0.0f;            // the cloud finds back: grains fly home in sight
    float tension = 0.0f;           // a lasting bass spans the sheet
    float slack = 0.0f;             // a sound that dies away lets it go limp
    float spread = 0.0f;            // an open stereo picture
    float folds = 1.0f;             // how much the mids fold the sheet
    Vec wind;                       // where loose grains drift, with their speed
    Vec middle;                     // where the flow has carried the middle
    std::array<Pulse, 2> pulses {};
    // the crystal: a wave that runs out from one place and holds the net where it has passed
    float crystalU = 0.0f, crystalV = 0.0f;
    float crystalAge = -1.0f;       // seconds since it began, negative: there is none
    float crystalRelease = 1.0f;    // 0 while it holds, 1 when it has let go
    float heldFlow = 0.0f, heldRate = 0.0f, heldRipple = 0.0f, heldFold = 0.2f;
    float leadU = 0.0f, leadV = 0.0f, lead = 0.0f;      // a fold led through the net by the pad
    std::array<Opening, 2> openings {};                 // in the wall that faces the camera, and in the one behind it
    std::array<Strand, 3> strands {};
    Vec eye { 0.0f, 0.37f, 4.7f }, centre { 0.0f, -0.08f, 0.0f };
    float focus = 4.7f;             // the distance that is sharp
    float soft = 0.35f;             // how quickly a grain softens away from it
    float dim = 0.10f;              // how much light is lost behind it
    float nearness = 0.0f;          // 0 the wide shot, 1 as near as the camera goes
};

/** One larger change, for the record. */
struct Change
{
    double at = 0.0;                // seconds of the picture
    int from = cloth, to = cloth;
    Cause cause = Cause::none;
    float size = 0.0f;              // how far the sound had moved from where it stood, 1 is the threshold
    float plain = 0.0f;             // the same without the patience of a figure that has stood for long
    bool swarm = false;
};

/** Why the camera left a fold again. */
enum class Back : int { none = 0, stayed, stirred, captured, silent };

inline const char* name (Back b) noexcept
{
    switch (b)
    {
        case Back::stayed:   return "its stay was over";
        case Back::stirred:  return "the sound changed";
        case Back::captured: return "a live capture";
        case Back::silent:   return "silence";
        default:             return "none";
    }
}

/** One visit of the camera to a fold, for the record. */
struct CloseUp
{
    double began = 0.0, ended = 0.0;    // seconds of the picture, ended is 0 while it is under way
    float nearest = 0.0f;               // how near it came, 1 is as near as it goes
    float nearFor = 0.0f;               // seconds it was at least half way there
    Back why = Back::none;              // why it went back
};

class Conductor
{
public:
    // The crystal: the wave runs for two and a half seconds, the net stands for three and a half and lets go
    // again over five. The shader counts with the same speed of the wave.
    static constexpr float waveTime = 2.5f, waveSpeed = 1.05f, standTime = 3.5f, releaseTime = 5.0f;
    static constexpr float rippleRate = 0.15f;

    void reset (uint32_t seedToUse) noexcept
    {
        *this = Conductor();
        seed = seedToUse;
    }

    /** One picture. The time since the last one may be long (a slow host, a busy graphics card): the decisions
        are then made in steps of at most a tenth of a second, so that a rest of twenty seconds stays twenty
        seconds. More than one second is taken as one second: after a real stop nothing is caught up on. */
    const Score& advance (const Input& given) noexcept
    {
        const float whole = std::isfinite (given.dt) ? std::clamp (given.dt, 0.0f, 1.0f) : 0.0f;
        if (whole <= 0.1f) return step (given);
        const int parts = (int) std::ceil (whole / 0.1f);
        Input part = given;
        part.dt = whole / (float) parts;
        // the pad went its way during the whole time, not in the first step of it: its speed is the same then
        // whatever the number of pictures a second
        const bool padWay = given.padKnown && padLastKnown && std::isfinite (given.padX) && std::isfinite (given.padY);
        const float padFromX = padLastX, padFromY = padLastY, padToX = unit (given.padX), padToY = unit (given.padY);
        for (int i = 0; i < parts; ++i)
        {
            part.seconds = given.seconds - (double) (part.dt * (float) (parts - 1 - i));
            part.captured = given.captured && i == 0;
            if (padWay)
            {
                const float gone = (float) (i + 1) / (float) parts;
                part.padX = padFromX + (padToX - padFromX) * gone;
                part.padY = padFromY + (padToY - padFromY) * gone;
            }
            step (part);
        }
        return score;
    }

private:
    const Score& step (const Input& given) noexcept
    {
        // whatever arrives, the decisions are made on numbers between 0 and 1
        Input in = given;
        for (particle::Drive* d : { &in.raw, &in.eased })
        {
            for (float* v : { &d->level, &d->bass, &d->mid, &d->high, &d->flux, &d->motion, &d->centroid, &d->width, &d->event, &d->heat, &d->tail, &d->gain }) *v = unit (*v);
            for (auto& band : d->bands) band = unit (band);
            for (auto& part : d->parts) part = unit (part);
        }
        in.onset = unit (in.onset);
        in.happening = unit (in.happening);
        const float dt = std::isfinite (in.dt) ? std::clamp (in.dt, 0.0f, 0.1f) : 0.0f;
        const double seconds = std::isfinite (in.seconds) ? in.seconds : 0.0;
        age += dt;
        const auto& m = in.eased;

        // ---- is there sound, and how awake is the net ----
        const bool sounding = in.raw.level > 0.02f;
        awake += ((sounding ? 1.0f : 0.0f) - awake) * towards (dt, sounding ? 1.5f : 4.0f);
        if (sounding)
        {
            if (quietFor > 6.0f && everSounded) comingBack = true;
            soundFor += dt;
            quietFor = 0.0f;
            everSounded = true;
        }
        else { quietFor += dt; soundFor = 0.0f; }
        // A break: the sound all but stops for a moment and sets in again, as when one sound ends and another
        // begins. For a while after it a smaller change of the colour is enough for another figure: a new
        // beginning is heard as another sound more readily. The same sound after a break stays the same sound.
        // (The time below the level of a break is added up until the sound is clearly there again: several
        // short dips with a low level between them count together. Known, and left as it is here.)
        if (in.raw.level < breakLevel) lowFor += dt;
        else
        {
            if (lowFor >= 0.25f && everSounded && in.raw.level > 3.0f * breakLevel) freshFor = freshTime;
            if (in.raw.level > 3.0f * breakLevel) lowFor = 0.0f;
        }
        freshFor = std::max (0.0f, freshFor - dt);

        // ---- the clocks, and the crystal that holds them: a live capture that succeeded ----
        // In silence the flow all but stops: what is left is the slow breathing of a figure at rest.
        const float rate = 0.25f * (0.07f + 0.28f * awake + 0.5f * m.level + 0.4f * m.motion);
        // A capture is shown once, and not minutes later. While the net is a cloud it waits. One that comes
        // while the net already stands as a crystal belongs to that crystal: several captures in a row are
        // one standing still, not one after the other.
        // Whatever becomes of it, the word has arrived: the counter is the answer to whoever tells it.
        if (in.captured) ++capturesTold;
        if (in.captured && crystalAge < 0.0f && crystalWaiting <= 0.0f) crystalWaiting = captureWait;
        if (crystalWaiting > 0.0f)
        {
            crystalWaiting -= dt;
            if (crystalAge < 0.0f && swarmEnvelope < 0.25f)
            {
                crystalAge = 0.0f;
                crystalWaiting = 0.0f;
                ++crystals;
                score.crystalU = (pick (crystals * 7u + 1u) - 0.5f) * 1.0f;
                score.crystalV = (pick (crystals * 7u + 2u) - 0.5f) * 0.8f;
                score.heldFlow = (float) flow;
                score.heldRate = rate;
                score.heldRipple = (float) ripple;
                score.heldFold = foldNow (m);
                heldMiddle = score.middle;
            }
        }
        float release = 1.0f;
        if (crystalAge >= 0.0f)
        {
            crystalAge += dt;
            if (crystalAge < waveTime + standTime)
            {
                // while the wave runs the clocks go on at the speed they had, so that what it has not reached
                // yet moves as before, and then they stand
                const float lived = std::min (crystalAge, waveTime);
                flow = (double) score.heldFlow + (double) score.heldRate * lived;
                ripple = (double) score.heldRipple + (double) rippleRate * lived;
                release = 0.0f;
            }
            else
            {
                release = gentle ((crystalAge - waveTime - standTime) / releaseTime);
                flow += (double) dt * rate * release;
                ripple += (double) dt * rippleRate * release;
                if (crystalAge >= waveTime + standTime + releaseTime) { crystalAge = -1.0f; release = 1.0f; }
            }
        }
        else
        {
            // The clocks start again now and then (after an hour of the liveliest sound at the earliest), at a
            // time at which every wave that reads them has run a whole number of times: all their speeds are
            // multiples of a hundredth. Nothing is seen of it, and the numbers stay small enough to be exact.
            flow = std::fmod (flow + (double) dt * rate, sheet::clockRound);
            ripple = std::fmod (ripple + (double) dt * rippleRate, sheet::clockRound);
        }
        // how still the long decisions are held meanwhile: everything below moves on by what is left of 1
        const float still = crystalAge < 0.0f ? 0.0f : crystalAge < waveTime + standTime ? gentle (crystalAge / 1.2f) : 1.0f - release;
        const float moving = 1.0f - still;
        score.crystalAge = crystalAge;
        score.crystalRelease = crystalAge < 0.0f ? 1.0f : release;

        // ---- the character of the sound and its course ----
        // It is read off the six parts of the spectrum as they stand. A sound that was put together by hand
        // (a preview, a test) may give only the bands: then the parts are taken from those.
        Character now;
        float sum = 0.0f, partsGiven = 0.0f;
        for (float part : in.raw.parts) partsGiven += part;
        for (int g = 0; g < 6; ++g)
        {
            if (partsGiven > 0.0f) now.v[(size_t) g] = in.raw.parts[(size_t) g];
            else for (int b = 0; b < 4; ++b) now.v[(size_t) g] += m.bands[(size_t) (g * 4 + b)] * 0.25f;
            sum += now.v[(size_t) g];
        }
        const bool readable = sounding && sum > 0.03f;
        if (readable)
        {
            // The colour is the contour of the spectrum, each part against the mean of all, and the energy is
            // the mean with the lift of the listener taken back. The listener compares a sound with its own
            // level and needs many seconds to forget a loud moment: read as they come, all parts would stand
            // lower for that long after a single loud note, and that is no change of the sound.
            // (This holds as far as the bands lie inside their range. Bands the lift has pushed to the lower or
            // the upper end do not follow it, and the lift is taken back in full all the same: with a narrow
            // sound a large move of the lift can show as a change of the energy. Known, and left as it is here.)
            const float mean = sum / 6.0f;
            for (int g = 0; g < 6; ++g) now.v[(size_t) g] -= mean;
            now.v[6] = m.width;
            now.v[7] = mean - (in.raw.gain * 36.0f - 12.0f) / 54.0f;
            if (! known) { quick = brief = now; known = true; }
            for (size_t i = 0; i < now.v.size(); ++i)
            {
                quick.v[i] += (now.v[i] - quick.v[i]) * towards (dt, 0.6f);
                brief.v[i] += (now.v[i] - brief.v[i]) * towards (dt, 2.0f);
            }
            // How much this sound moves about by itself from one moment to the next: a restless one has to
            // change more before the net follows. One change that stays hardly counts here, it passes.
            wander += (distance (quick, brief).size - wander) * towards (dt, 20.0f);
        }
        else if (quietFor > 5.0f) { known = false; anchored = false; stirred = false; stirredFor = 0.0f; strongest = strongestPlain = 0.0f; }
        // The short memory: a colour the sound had in the last twenty seconds or so is nothing new. Hearing it
        // again keeps it in mind, so a sound that swings between two colours is known as that after one swing.
        for (auto& r : remembered)
        {
            if (r.age >= memoryTime) continue;
            r.age = readable && distance (quick, r.what).size < 0.6f ? 0.0f : r.age + dt;
        }
        // the same for the colour the figure stands on: how long ago the sound was last there
        anchorAway = known && anchored && readable && distance (quick, anchor).size < 0.6f ? 0.0f : anchorAway + dt;
        // Where the sound stood when the figure was chosen. While a sound begins, the ear still finds its
        // level: until it has settled, where the sound stands simply follows.
        if (known && ! anchored) { anchor = brief; anchored = soundFor > settle; }

        Moved moved;
        if (known && anchored)
        {
            moved = distance (brief, anchor);
            moved.size = std::min (moved.size, newness (brief));
            lastRaw = moved.size;
            // The longer the figure has stood, the less the sound has to have moved: a drone that drifts
            // slowly still gets another figure after some minutes. A sound that does not move at all never does.
            plainNow = moved.size / (1.0f + restless * wander);
            moved.size = plainNow * (1.0f + std::min (rested, 600.0f) / patience) * (1.0f + (afterBreak - 1.0f) * smooth (0.0f, 3.0f, freshFor));
        }
        else plainNow = 0.0f;
        lastStir = moved.size;
        // Two thresholds: the sound has to move well away to stir the net, and come well back to calm it.
        if (moved.size > 1.0f) stirred = true;
        else if (moved.size < 0.6f) stirred = false;
        // And it has to be away still: a few notes of another colour leave a trace in what was heard over the
        // last seconds, but the sound of this moment is back where it was. Only time in which both say that the
        // sound has moved counts towards a change that lasts.
        const bool awayNow = known && anchored
                             && std::min (distance (quick, anchor).size, newness (quick)) * (moved.size / std::max (lastRaw, 1.0e-6f)) > 1.0f;
        stirredFor = stirred && awayNow ? stirredFor + dt : std::max (0.0f, stirredFor - 2.0f * dt);
        strongest = stirred ? std::max (strongest, moved.size) : 0.0f;
        strongestPlain = stirred ? std::max (strongestPlain, plainNow) : 0.0f;
        fatigue *= std::exp (-dt / 150.0f);
        sinceChange += dt;
        sinceSwarm += dt;
        sinceCloseUp += dt;

        // ---- the figure ----
        const bool pair = in.pairFrom >= 0 && in.pairTo >= 0;
        const bool heldByTest = pair || (in.holdFigure >= 0.0f && std::isfinite (in.holdFigure));
        if (heldByTest)
        {
            if (pair)
            {
                score.from = std::clamp (in.pairFrom, 0, numFigures - 1);
                score.to = std::clamp (in.pairTo, 0, numFigures - 1);
                score.mix = unit (in.pairMix);
            }
            else
            {
                const float f = std::fmod (in.holdFigure, 5.0f);
                score.from = std::clamp ((int) f, 0, numFigures - 1);
                score.to = (score.from + 1) % numFigures;
                score.mix = smooth (0.4f, 1.0f, f - std::floor (f));
            }
            figure = score.mix > 0.5f ? score.to : score.from;
            changing = false;
            swarmEnvelope = 0.0f;
            score.gather = 0.0f;
        }
        else
        {
            if (! changing)
            {
                rested += dt;
                // After a change the net rests. The rest is not a wall: right after a change only a very large
                // change of the sound moves it again, and the bar comes down to the usual one while the rest
                // passes. So a new sound that begins ten seconds after a change is not ignored for half a minute.
                const float left = unit (1.0f - rested / std::max (restNeeded, 1.0f));
                const float bar = 1.0f + 8.0f * left * left;
                const bool mayChange = sounding && still < 0.05f && nearness < 0.12f && rested >= leastRest;
                if (mayChange && ((anchored && stirredFor >= holdTime && moved.size >= bar) || (comingBack && soundFor > answer && left <= 0.0f)))
                    begin (seconds, comingBack ? Moved { std::max (1.0f, strongest), Cause::returned }
                                               : Moved { std::max (moved.size, strongest), moved.cause });
            }
            if (comingBack && soundFor > answer + 1.5f) comingBack = false;      // a return that could not be answered in time is let go
            if (changing)
            {
                progress += dt * moving;
                if (asSwarm)
                {
                    // the net lets go over three and a half seconds, finds its new figure as a cloud, and gathers
                    // over the last six
                    swarmEnvelope = std::min (smooth (0.0f, 3.5f, progress), 1.0f - gentle ((progress - (duration - 6.0f)) / 6.0f));
                    score.mix = gentle ((progress - 3.0f) / std::max (1.0f, duration - 8.0f));
                    score.gather = progress > duration - 6.5f ? 1.0f : 0.0f;
                }
                else score.mix = gentle (progress / duration);
                if (progress >= duration)
                {
                    figure = score.to;
                    score.from = score.to = figure;
                    score.mix = 0.0f;
                    swarmEnvelope = 0.0f;
                    changing = false;
                    rested = 0.0f;
                    gatherLeft = asSwarm ? 3.0f : 0.0f;      // the last grains still come home in sight
                    if (asSwarm && pick (changes * 23u + 7u) < 0.7f) spanSoon = 5.0f;   // and then a few threads may span out
                    // after several changes in a short time the net rests longer
                    restNeeded = (16.0f + 10.0f * pick (changes * 5u + 3u)) * (1.0f + 1.0f * fatigue);
                    fatigue += 1.0f;
                    // the sound as it is now is where the new figure stands
                    if (known) { remember (anchor, anchorAway); anchor = brief; anchored = true; anchorAway = 0.0f; }
                    stirred = false;
                    stirredFor = 0.0f;
                    strongest = strongestPlain = 0.0f;
                }
            }
            else
            {
                score.from = score.to = figure;
                score.mix = 0.0f;
                gatherLeft = std::max (0.0f, gatherLeft - dt);
                score.gather = gatherLeft > 0.0f ? 1.0f : 0.0f;
            }
        }
        if (in.holdSwarm >= 0.0f) swarmEnvelope = unit (in.holdSwarm);
        score.swarm = swarmEnvelope;

        // ---- the gestures that answer the sound: one of them leads, the others step back ----
        lastingBass += (m.bass - lastingBass) * towards (dt, m.bass > lastingBass ? 3.0f : 5.0f);
        dying += (in.raw.tail - dying) * towards (dt, in.raw.tail > dying ? 0.5f : 1.6f);
        const float claims[4] { smooth (0.50f, 0.85f, lastingBass),                         // arc
                                unit (m.mid * (0.6f + 0.8f * m.motion) * 1.2f),             // folds
                                smooth (0.15f, 0.70f, m.width),                             // spread
                                dying };                                                    // tail
        int best = leader;
        for (int i = 0; i < 4; ++i)
            if (claims[i] > claims[best] + (i == leader ? 0.0f : 0.12f)) best = i;
        if (best != leader)
        {
            challengerFor = best == challenger ? challengerFor + dt : 0.0f;
            challenger = best;
            if (challengerFor > 1.0f) { leader = best; challengerFor = 0.0f; }
        }
        else challengerFor = 0.0f;
        for (int i = 0; i < 4; ++i)
            weights[i] += ((i == leader ? 1.0f : 0.3f) - weights[i]) * towards (dt, 1.2f) * moving;
        score.tension += (claims[0] * weights[0] - score.tension) * towards (dt, 1.5f) * moving;
        score.folds = weights[1];
        score.spread += (claims[2] * weights[2] - score.spread) * towards (dt, 3.5f) * moving;
        score.slack += (claims[3] * weights[3] - score.slack) * towards (dt, 1.0f) * moving;

        // ---- how far the threads let go ----
        {
            const float alive = 0.4f + 0.6f * awake;
            const float want = std::clamp (0.16f + alive * (0.05f * (float) std::sin (seconds * 0.13) + 0.04f * (float) std::sin (seconds * 0.047 + 1.9))
                                           + 0.26f * std::max (in.onset, in.happening) + 0.06f * m.high
                                           + (changing && ! asSwarm ? 0.10f * std::sin (sheet::pi * unit (progress / duration)) : 0.0f)
                                           + 0.16f * score.slack, 0.0f, 0.6f);
            loose += (want - loose) * towards (dt, want > loose ? 0.9f : 3.0f) * moving;
            score.apart = in.holdApart >= 0.0f ? unit (in.holdApart) : std::max (loose, swarmEnvelope);
            tear = std::fmod (tear + (double) dt * 0.012 * (0.3 + 0.7 * awake) * moving, 6283.185307);
            score.tear = (float) tear;
        }

        // ---- how far the flow carries the figure, how far the threads run round ----
        {
            const float alive = 0.3f + 0.7f * awake;
            const float far = std::clamp (0.25f + alive * 0.18f * (float) std::sin (seconds * 0.11) + 0.25f * m.bass + 0.25f * m.level
                                          + 0.20f * std::max (in.onset, in.happening) + (changing ? 0.10f : 0.0f) - 0.15f * score.slack, 0.0f, 1.0f);
            score.reach += (far - score.reach) * towards (dt, far > score.reach ? 1.3f : 2.6f) * moving;
            turn = std::fmod (turn + (double) dt * (0.008 + 0.017 * awake + 0.035 * m.level + 0.05 * m.motion) * moving, 2.0 * 3.14159265358979);
            score.turn = (float) turn;
        }
        score.flow = (float) flow;
        score.ripple = (float) ripple;
        {
            const Vec current = sheet::middleOf (score.flow, score.reach);
            score.middle = crystalAge < 0.0f ? current : mix (heldMiddle, current, release);
        }

        // ---- loose grains drift on a slow wind that does not always blow the same way ----
        {
            const float a = 0.7f * (float) std::sin (seconds * 0.021) + 0.5f * (float) std::sin (seconds * 0.0093 + 2.0);
            const float speed = 0.06f + 0.07f * awake + 0.09f * m.level;
            score.wind = Vec { std::cos (a), 0.25f * (float) std::sin (seconds * 0.017 + 0.6), 0.5f * std::sin (a) } * speed;
        }

        // ---- a single bright overtone: a light runs along a few threads ----
        sincePulse += dt;
        for (auto& p : score.pulses)
            if (p.strength > 0.0f)
            {
                p.at += p.speed * dt;
                if (std::abs (p.at) > 1.3f) p.strength = 0.0f;
            }
        for (int b = 14; b < particle::numBands; ++b)
        {
            const size_t i = (size_t) b;
            const float value = in.raw.bands[i];
            const float around = 0.5f * (in.raw.bands[i - 2] + in.raw.bands[(size_t) std::min (particle::numBands - 1, b + 2)]);
            const float rising = value - usual[i];
            if (dt > 0.0f && value - around > 0.22f && rising > 0.20f && sincePulse > 5.0f && swarmEnvelope < 0.3f && still < 0.3f)
                for (auto& p : score.pulses)
                    if (p.strength <= 0.0f)
                    {
                        ++pulses;
                        const float way = pick (pulses * 11u + 5u) < 0.5f ? -1.0f : 1.0f;
                        p = { (pick (pulses * 11u + 6u) - 0.5f) * 1.6f, -1.2f * way, unit (0.55f + 1.2f * rising), 0.018f + 0.012f * pick (pulses * 11u + 7u),
                              way * (0.70f + 0.30f * pick (pulses * 11u + 8u)) };
                        sincePulse = 0.0f;
                        break;
                    }
            usual[i] += (value - usual[i]) * towards (dt, 1.5f);
        }

        // ---- a fold led through the net by the pad ----
        if (in.padKnown && std::isfinite (in.padX) && std::isfinite (in.padY))
        {
            const float x = unit (in.padX), y = unit (in.padY);
            if (! padSeen) { padX = x; padY = y; padSeen = true; }
            const float speed = dt > 0.0f ? std::hypot (x - padLastX, y - padLastY) / dt : 0.0f;
            const bool pulled = padLastKnown && speed > 0.015f;
            padLastX = x; padLastY = y; padLastKnown = true;
            // (while the crystal holds the net the fold stands where it is, like everything else)
            led += ((pulled ? 1.0f : 0.0f) - led) * towards (dt, pulled ? 0.6f : 4.0f) * moving;
            padX += (x - padX) * towards (dt, 0.5f) * moving;
            padY += (y - padY) * towards (dt, 0.5f) * moving;
            score.leadU = (padX * 2.0f - 1.0f) * 0.9f;
            score.leadV = (padY * 2.0f - 1.0f) * 0.9f;
        }
        else { padLastKnown = false; led *= std::exp (-dt * moving / 4.0f); }
        score.lead = led < 1.0e-3f ? 0.0f : led;

        // ---- the size of the figure: it is made to fit as a whole, not pressed flat at the rim ----
        sheet::Layout l;
        l.from = score.from; l.to = score.to; l.mix = score.mix;
        l.turn = score.turn; l.reach = score.reach; l.flow = score.flow;
        l.spread = score.spread; l.tension = score.tension;
        l.wide = std::min (2.0f, 1.08f * (std::isfinite (in.aspect) && in.aspect > 0.1f ? in.aspect : 1.78f));
        l.middle = score.middle;
        {
            // Measured on a coarse grid of the sheet, along each axis for itself. The bulk of the figure counts,
            // not its furthest tongue: nine tenths of the grid have to lie inside the part of the room where
            // nothing is bent. So a body that is too deep is made flatter in depth, where nobody misses it,
            // and keeps its width in the picture. What still reaches further bends back softly at the rim.
            std::array<float, 117> across {}, up {}, deep {};
            size_t n = 0;
            for (int i = 0; i < 13; ++i)
                for (int j = 0; j < 9; ++j)
                {
                    const Vec p = sheet::carriedAt (l, -1.0f + (float) i / 6.0f, -1.0f + (float) j / 4.0f);
                    across[n] = std::abs (p.x); up[n] = std::abs (p.y); deep[n] = std::abs (p.z);
                    ++n;
                }
            const auto most = [] (std::array<float, 117>& values) {
                std::nth_element (values.begin(), values.begin() + 105, values.end());
                return std::max (values[105], 1.0e-3f);
            };
            const Vec want { std::clamp (sheet::knee * l.wide / most (across), fitLeast.x, 1.0f),
                             std::clamp (sheet::knee * sheet::boundHigh / most (up), fitLeast.y, 1.0f),
                             std::clamp (sheet::knee * sheet::boundDeep / most (deep), fitLeast.z, 1.0f) };
            if (! fitKnown) { score.fit = want; fitKnown = true; }
            score.fit.x += (want.x - score.fit.x) * towards (dt, want.x < score.fit.x ? 0.9f : 2.4f) * moving;
            score.fit.y += (want.y - score.fit.y) * towards (dt, want.y < score.fit.y ? 0.9f : 2.4f) * moving;
            score.fit.z += (want.z - score.fit.z) * towards (dt, want.z < score.fit.z ? 0.9f : 2.4f) * moving;
        }
        l.fit = score.fit;

        laid = l;
        laidFold = foldNow (m);
        asides (in, l, dt, sounding, heldByTest, still, foldNow (m));
        camera (in, l, dt, seconds, sounding, heldByTest, still, foldNow (m));
        return score;
    }

public:
    const Score& now() const noexcept { return score; }

    /** The larger changes so far, oldest first (the last 32 of them). */
    int changeCount() const noexcept { return (int) std::min<uint32_t> (changes, (uint32_t) record.size()); }
    const Change& change (int index) const noexcept
    {
        const uint32_t first = changes > record.size() ? changes - (uint32_t) record.size() : 0u;
        return record[(size_t) ((first + (uint32_t) index) % record.size())];
    }
    uint32_t changesEver() const noexcept { return changes; }
    /** A break was heard a moment ago: the sound all but stopped and set in again. */
    bool heardBreak() const noexcept { return freshFor > 0.0f; }
    /** For tests: the two clocks as they stand after hours, shortly before they are wound on. */
    void setClocks (double flowNow, double rippleNow) noexcept { flow = flowNow; ripple = rippleNow; }
    uint32_t crystalsEver() const noexcept { return crystals; }
    /** A capture that was told has been answered: the net stands as a crystal (or lets go of one) just now. */
    bool crystalNow() const noexcept { return crystalAge >= 0.0f; }
    /** How many times a capture has been told and taken note of (it starts a crystal, waits for the cloud to
        gather or belongs to the crystal that stands). Whoever tells one reads this before and after: a
        crystal that ends in the same picture is no reason to tell it again. */
    uint32_t capturesHeard() const noexcept { return capturesTold; }
    /** How long a capture waits for its crystal while the net is a cloud, in seconds. */
    static constexpr float captureWait = 20.0f;
    uint32_t closeUpsEver() const noexcept { return closeUps; }
    /** The visits of the camera so far, oldest first (the last 16 of them). */
    int closeUpCount() const noexcept { return (int) std::min<uint32_t> (closeUps, (uint32_t) visits.size()); }
    const CloseUp& closeUp (int index) const noexcept
    {
        const uint32_t first = closeUps > visits.size() ? closeUps - (uint32_t) visits.size() : 0u;
        return visits[(size_t) ((first + (uint32_t) index) % visits.size())];
    }
    uint32_t pulsesEver() const noexcept { return pulses; }
    uint32_t openingsEver() const noexcept { return partings; }
    uint32_t strandsEver() const noexcept { return spans; }
    /** On which side the threads of the last time went out: -1 left, 1 right. */
    float strandSide() const noexcept { return spanSide; }
    /** The layout of the last picture and how high its folds stood: for tests that ask where a place of the sheet lies. */
    const sheet::Layout& layout() const noexcept { return laid; }
    float folded() const noexcept { return laidFold; }
    /** How far the sound has moved from where it stood when the figure was chosen (1 is the threshold). */
    float stir() const noexcept { return lastStir; }
    /** The same before the restlessness of the sound is taken into account. */
    float rawStir() const noexcept { return lastRaw; }
    float restlessness() const noexcept { return wander; }
    int leading() const noexcept { return leader; }             // 0 arc, 1 folds, 2 spread, 3 tail
    int standing() const noexcept { return figure; }
    bool underWay() const noexcept { return changing; }

private:
    struct Character { std::array<float, 8> v {}; };            // six parts of the spectrum against their mean, width, energy
    struct Moved { float size = 0.0f; Cause cause = Cause::none; };

    // How high the mids fold the sheet just now. The shader says the same.
    float foldNow (const particle::Drive& m) const noexcept
    {
        return (0.20f + 0.90f * m.mid * score.folds) * (1.0f - 0.6f * score.tension) * (1.0f + 0.5f * score.slack);
    }

    // How far one character lies from another, in units of what counts as a lasting change, and in which way.
    static Moved distance (const Character& a, const Character& from) noexcept
    {
        float shape = 0.0f;
        for (int g = 0; g < 6; ++g) shape += 0.5f * std::abs (a.v[(size_t) g] - from.v[(size_t) g]);
        const float low = (a.v[0] + a.v[1]) - (from.v[0] + from.v[1]), middle = (a.v[2] + a.v[3]) - (from.v[2] + from.v[3]),
                    high = (a.v[4] + a.v[5]) - (from.v[4] + from.v[5]);
        const float width = a.v[6] - from.v[6], energy = a.v[7] - from.v[7];
        const float byShape = shape / shapeStep, byWidth = std::abs (width) / widthStep, byEnergy = std::abs (energy) / energyStep;
        Moved m;
        m.size = std::max ({ byShape, byWidth, byEnergy });
        if (byWidth >= byShape && byWidth >= byEnergy) m.cause = width > 0.0f ? Cause::wider : Cause::narrower;
        else if (byEnergy >= byShape) m.cause = energy > 0.0f ? Cause::fuller : Cause::thinner;
        else if (middle > 0.0f && middle >= std::abs (low) && middle >= std::abs (high)) m.cause = Cause::rounder;
        else m.cause = high - low > 0.0f ? Cause::brighter : Cause::darker;
        return m;
    }

    // How far a character lies from everything the net still has in mind, in the same units.
    float newness (const Character& c) const noexcept
    {
        float least = 1.0e9f;
        for (const auto& r : remembered)
            if (r.age < memoryTime) least = std::min (least, distance (c, r.what).size);
        return least;
    }

    // Keeps a colour in mind, with the time since it was last heard.
    void remember (const Character& c, float heardAgo = 0.0f) noexcept
    {
        if (heardAgo >= memoryTime) return;
        size_t oldest = 0;
        for (size_t i = 0; i < remembered.size(); ++i)
        {
            if (remembered[i].age < memoryTime && distance (c, remembered[i].what).size < 0.6f)
            {
                remembered[i].age = std::min (remembered[i].age, heardAgo);
                return;
            }
            if (remembered[i].age > remembered[oldest].age) oldest = i;
        }
        remembered[oldest] = { c, heardAgo };
    }

    // The figure a change of the sound asks for.
    static int wishFor (Cause c) noexcept
    {
        switch (c)
        {
            case Cause::wider:    return cloth;         // the picture opens: a wide sheet
            case Cause::narrower: return band;          // it closes: the sheet twists to a band
            case Cause::fuller:   return shell;         // more weight: it closes to a body
            case Cause::thinner:  return ring;          // less: a body with an opening
            case Cause::brighter: return calyx;         // it opens upward
            case Cause::darker:   return shell;
            case Cause::rounder:  return ring;
            default:              return cloth;
        }
    }

    // The figure it asks for when the net already stands in that one: a related one, not just any.
    static int secondWishFor (Cause c) noexcept
    {
        switch (c)
        {
            case Cause::wider:    return calyx;
            case Cause::narrower: return shell;
            case Cause::fuller:   return band;
            case Cause::thinner:  return cloth;
            case Cause::brighter: return cloth;
            case Cause::darker:   return ring;
            case Cause::rounder:  return shell;
            default:              return band;
        }
    }

    // Steps along the allowed ways from one figure to another.
    static int stepsBetween (int a, int b) noexcept
    {
        if (a == b) return 0;
        std::array<int, numFigures> far;
        far.fill (99);
        far[(size_t) a] = 0;
        for (int round = 0; round < numFigures; ++round)
            for (int i = 0; i < numFigures; ++i)
                for (int j = 0; j < numFigures; ++j)
                    if (allowed[i][j]) far[(size_t) j] = std::min (far[(size_t) j], far[(size_t) i] + 1);
        return far[(size_t) b];
    }

    void begin (double seconds, Moved why) noexcept
    {
        const int wish = wishFor (why.cause) != figure ? wishFor (why.cause) : secondWishFor (why.cause);
        // One step towards the figure the sound asks for. The figure the net has just come from is avoided for
        // two minutes: so it does not swing between two. After that a sound that returns may bring its figure back.
        int best = -1, bestSteps = 99;
        float bestTie = 2.0f;
        for (int next = 0; next < numFigures; ++next)
        {
            if (! allowed[figure][next]) continue;
            int steps = stepsBetween (next, wish);
            if (next == cameFrom && sinceChange < swingTime) steps += 2;       // not straight back, unless minutes have passed
            const float tie = pick (changes * 13u + (uint32_t) next);
            if (steps < bestSteps || (steps == bestSteps && tie < bestTie)) { best = next; bestSteps = steps; bestTie = tie; }
        }
        if (best < 0) return;
        cameFrom = figure;
        sinceChange = 0.0f;
        score.from = figure;
        score.to = best;
        score.mix = 0.0f;
        progress = 0.0f;
        changing = true;
        // A very large change may let the whole net go for a while, but not often and not on a schedule. What
        // counts is how far the sound itself has moved: a figure that has merely stood for long does not
        // dissolve for a small change, and neither does a sound that only comes back from silence.
        // After a break a change counts for more here as well: one sound has ended and another one begins.
        const float plain = why.cause == Cause::returned ? 0.0f
                          : std::max (plainNow, strongestPlain) * (1.0f + (afterBreak - 1.0f) * smooth (0.0f, 3.0f, freshFor));
        asSwarm = plain >= swarmSize && sinceSwarm > swarmRest && age > 30.0;
        // the colour that moved the net is known from now on, whether the sound stays with it or not
        if (known && why.cause != Cause::returned) remember (quick);
        duration = asSwarm ? 14.0f + 4.0f * pick (changes * 5u + 1u) : 11.0f + 4.0f * pick (changes * 5u + 1u);
        if (asSwarm) { sinceSwarm = 0.0f; swarmRest = 100.0f + 80.0f * pick (changes * 5u + 2u); }
        record[(size_t) (changes % record.size())] = { seconds, figure, best, why.cause, why.size, plain, asSwarm };
        ++changes;
        comingBack = false;
    }

    // Two things that happen now and then, beside the long course: an opening between two folds of a dense
    // figure, and a few threads that span out of the outline on one side. Neither follows a clock: each needs a
    // net that rests and sounds, has a pause of its own that is never the same twice, and ends when the net
    // takes another figure. Sometimes the threads go out a little before a shell opens, sometimes the opening
    // stays empty, and after a cloud has gathered a few threads may reach out once more.
    void asides (const Input& in, const sheet::Layout& l, float dt, bool sounding, bool heldByTest, float still, float fold) noexcept
    {
        const float moving = 1.0f - still;
        // a breath between two sounds is not silence: what is open or out stays for it, nothing new begins in it
        const bool heard = sounding || quietFor < 1.5f;
        const bool settled = heard && ! changing && ! heldByTest && swarmEnvelope < 0.05f && still < 0.05f && gatherLeft <= 0.0f;
        const bool quiet = settled && sounding && rested > 5.0f;
        const bool dense = figure == shell || figure == calyx;
        const Vec ahead = normalised (score.eye - score.centre);                // from the net towards the camera
        const Vec right = normalised (Vec { ahead.z, 0.0f, -ahead.x });
        const Vec above { ahead.y * right.z, ahead.z * right.x - ahead.x * right.z, -ahead.y * right.x };    // ahead x right
        sincePart += dt * moving;
        sinceSpan += dt * moving;
        if (spanSoon > 0.0f) spanSoon = std::max (0.0f, spanSoon - dt);

        // ---- the opening ----
        if (partWaits > 0.0f)
        {
            // the threads have gone out first: the wedge opens a little later
            partWaits -= dt * moving;
            if (! (settled && dense)) partWaits = 0.0f;
            else if (partWaits <= 0.0f) beginOpening (l, fold, ahead, right, above);
        }
        else if (! part.rising && part.at <= 0.0f && settled && sounding && dense && sincePart > partRest && rested > 2.5f)      // a dense figure may open soon after it has arrived
        {
            // Now and then the threads reach out first, on one side, and the wedge opens under them. More often
            // the dark it opens stays empty: then it waits until threads that are out have found back.
            const bool spanning = span.at > 0.0f || span.rising;
            const bool together = pick ((partings + 1u) * 19u + 1u) < 0.3f;
            if (spanning && ! together) sincePart -= 6.0f;
            else
            {
                ++partings;
                sincePart = 0.0f;
                partRest = 38.0f + 44.0f * pick (partings * 19u + 2u);
                if (! spanning && together && shot == Shot::wide && beginStrands (l, fold, right, above, in.aspect)) partWaits = 4.5f;
                else beginOpening (l, fold, ahead, right, above);
            }
        }
        if (part.rising && ! (settled && dense)) part.rising = false;            // another figure, a cloud, silence: it closes
        if (in.holdOpening >= 0.0f)
        {
            if (! partHeld) { ++partings; beginOpening (l, fold, ahead, right, above); partHeld = true; }
            part.rising = false;
            part.at = unit (in.holdOpening);
        }
        else part.run (dt * moving, 5.0f, 6.5f);
        {
            const float open = unit (gentle (part.at));
            // the threads of a closed figure run round: the opening stays where it is and they run through it
            const float carriedOn = (float) std::remainder (turn - partTurn, 2.0 * 3.14159265358979) / sheet::pi;
            for (size_t i = 0; i < score.openings.size(); ++i)
            {
                score.openings[i].open = open * partShare[i];
                score.openings[i].u = (float) std::remainder ((double) (partU[i] - carriedOn), 2.0);
            }
        }

        // ---- the threads that span out ----
        const bool mayReach = quiet && shot == Shot::wide && part.at <= 0.0f && ! part.rising;      // not over an opening that is meant to stay empty
        if (! span.rising && span.at <= 0.0f && mayReach && partWaits <= 0.0f
            && ((spanSoon > 0.0f && spanSoon < 2.5f && sinceSpan > 12.0f) || sinceSpan > spanRest))
        {
            if (beginStrands (l, fold, right, above, in.aspect)) spanSoon = 0.0f;
            else sinceSpan = std::max (0.0f, sinceSpan - 8.0f);                // no room on either side just now: a little later
        }
        // they are a matter of the wide shot: when the camera sets out towards a fold they find back, a little sooner
        if (span.rising && ! (heard && ! changing && swarmEnvelope < 0.05f && shot == Shot::wide)) span.rising = false;
        if (in.holdStrands >= 0.0f)
        {
            if (! spanHeld) spanHeld = beginStrands (l, fold, right, above, in.aspect);
            span.rising = false;
            span.at = spanHeld ? unit (in.holdStrands) : 0.0f;
        }
        else span.run (dt * moving, 7.0f, shot == Shot::wide ? 9.0f : 5.5f);
        for (size_t i = 0; i < score.strands.size(); ++i)
        {
            Strand& strand = score.strands[i];
            if (i >= (size_t) spanCount || span.at <= 0.0f) { strand.out = 0.0f; continue; }
            strand.out = unit (gentle (unit (span.at * 1.25f - 0.25f * (float) i / 2.0f)));      // one after the other, a little
            // the threads of a closed figure run round: the arc stays where it is and they run through it
            if (spanClosed) strand.u = (float) std::remainder ((double) spanU[i] - std::remainder (turn - spanTurn, 2.0 * 3.14159265358979) / sheet::pi, 2.0);
            // Where its arc points: out of the outline on its side, and never out of the picture. The root
            // moves on with the net, so the direction follows slowly.
            const float top = strand.u + strand.skew * strand.half;
            const Vec root = sheet::placeAt (l, spanClosed ? top : std::clamp (top, -1.0f, 1.0f), strand.row, fold);
            const float tilt = spanTilt + 0.10f * ((float) i - 1.0f);
            const Vec way = normalised (right * (spanSide * std::cos (tilt)) + above * std::sin (tilt) + ahead * 0.12f);
            const float far = reachInPicture (root, way, spanFar * spanLong[i], in.aspect);
            const Vec wanted = way * std::max (0.0f, far);
            strand.reach = spanFresh ? wanted : mix (strand.reach, wanted, towards (dt, 2.5f) * moving);
            // The root moves on while the arc follows slowly, so the arc is shortened where its tip would
            // leave the picture. This has the last word, also while the crystal holds the net (the camera
            // may still be on its way back then) and after the window got another shape: a thread that is
            // cut off by the rim is worse than one that gives way. The measure is taken at the tip of the
            // arc as this copy of the sheet sees it, without the fine waves and the grains that lag behind:
            // an aim with a margin (0.86 and 0.82 of the picture), not a proof.
            const float lengthNow = length (strand.reach);
            if (lengthNow > 1.0e-4f)
                strand.reach = strand.reach * (reachInPicture (root, strand.reach * (1.0f / lengthNow), lengthNow, in.aspect, 0.86f, 0.82f) / lengthNow);
        }
        spanFresh = false;
    }

    // How far a thread may reach from its root along a way and still lie inside the picture, as the camera of
    // the last picture sees it: within the given parts of its half width and half height. The figure itself
    // keeps to a smaller room in the middle: the dark between that room and the rim of the picture is where a
    // thread may span. Each of the four rims is a plane through the eye, so the answer is exact for the tip
    // of a straight way, and it moves without a step while the root or the camera moves and the way points
    // clearly out of or into the picture. One case is left: a root that lies on a rim (or beyond it) with a way
    // that runs almost along that rim. There the length can still jump between nothing and all of it when the
    // way turns from outwards to inwards. The roots lie in the room of the figure, well inside the rims.
    float reachInPicture (Vec root, Vec way, float wanted, float aspect, float partAcross = 0.80f, float partUp = 0.76f) const noexcept
    {
        const Vec ahead = normalised (score.eye - score.centre);
        const Vec right = normalised (Vec { ahead.z, 0.0f, -ahead.x });
        const Vec above { ahead.y * right.z, ahead.z * right.x - ahead.x * right.z, -ahead.y * right.x };
        const float shape = std::isfinite (aspect) && aspect > 0.1f ? aspect : 1.78f;
        const float away = dot (score.eye - root, ahead), nearer = dot (way, ahead);      // the tip is away - far * nearer from the eye
        float far = std::max (0.0f, wanted);
        if (nearer > 0.0f) far = std::min (far, std::max (0.0f, (away - 1.0f) / nearer));  // never closer than 1 to the eye
        const Vec off = root - score.centre;
        const float places[2] { dot (off, right), dot (off, above) }, ways[2] { dot (way, right), dot (way, above) };
        const float parts[2] { partAcross * sheet::viewTangent * shape, partUp * sheet::viewTangent };
        for (int axis = 0; axis < 2; ++axis)
            for (const float sign : { -1.0f, 1.0f })
            {
                // sign * (place + far * way) <= part * (away - far * nearer)
                const float left = parts[axis] * away - sign * places[axis], slope = sign * ways[axis] + parts[axis] * nearer;
                // The root itself may lie at this rim or beyond it: a thread that points outwards has no
                // length left there (and got there without a step: left / slope went to nothing), one that
                // points back inwards is not shortened by this rim at all.
                if (slope > 1.0e-6f) far = std::min (far, std::max (0.0f, left) / slope);
            }
        return far;
    }

    // Looks for the place of an opening: in the wall of the figure that faces the camera, a little off the
    // middle, and in the wall behind it, so that the view goes through to the dark.
    void beginOpening (const sheet::Layout& l, float fold, Vec ahead, Vec right, Vec above) noexcept
    {
        const uint32_t n = partings * 29u;
        const float aimAcross = (pick (n + 1u) - 0.5f) * 0.9f, aimUp = -0.05f + 0.40f * pick (n + 2u);
        // A wedge shows where the wall faces the camera: there the rows that slide apart move across the
        // picture. Seen along a wall it would only be a dark line. So the place is chosen by how wide a step
        // from row to row is in the picture, by how far forward it lies and by how near it is to the aim.
        float best = -1.0e9f, frontAcross = 0.0f, frontUp = 0.0f, frontDeep = 0.0f, frontWidth = 1.0f;
        for (int i = 0; i < 48; ++i)
            for (int j = 0; j < 13; ++j)
            {
                const float u = -1.0f + (float) i / 24.0f, v = -0.6f + (float) j * 0.1f;
                const Vec p = sheet::placeAt (l, u, v, fold);
                const Vec alongU = sheet::placeAt (l, u + 0.05f, v, fold) - sheet::placeAt (l, u - 0.05f, v, fold);
                const Vec alongV = (sheet::placeAt (l, u, v + 0.05f, fold) - sheet::placeAt (l, u, v - 0.05f, fold)) * 10.0f;       // for one whole step in v
                const float ux = dot (alongU, right), uy = dot (alongU, above), vx = dot (alongV, right), vy = dot (alongV, above);
                const float width = std::abs (ux * vy - uy * vx) / std::max (std::hypot (ux, uy), 0.02f);      // across the thread, as the camera sees it
                const float across = dot (p, right), up = dot (p, above), deep = dot (p, ahead);
                const float value = 1.3f * std::min (width, 1.0f) + 0.6f * deep - 1.2f * std::hypot (across - aimAcross, up - aimUp);
                if (value > best) { best = value; partU[0] = u; partV[0] = v; frontAcross = across; frontUp = up; frontDeep = deep; frontWidth = width; }
            }
        // the wall behind: the place that lies behind the first one as the camera sees it
        float nearest = 1.0e9f;
        partShare[1] = 0.0f;
        for (int i = 0; i < 48; ++i)
            for (int j = 0; j < 17; ++j)
            {
                const float u = -1.0f + (float) i / 24.0f, v = -0.8f + (float) j * 0.1f;
                const Vec p = sheet::placeAt (l, u, v, fold);
                if (frontDeep - dot (p, ahead) < 0.35f) continue;
                const float off = std::hypot (dot (p, right) - frontAcross, dot (p, above) - frontUp);
                if (off < nearest) { nearest = off; partU[1] = u; partV[1] = v; }
            }
        partShare[0] = 1.0f;
        if (nearest < 0.30f) partShare[1] = 1.0f;
        partTurn = turn;
        const float half = 0.26f + 0.14f * pick (n + 3u), skew = (pick (n + 4u) < 0.5f ? -1.0f : 1.0f) * (0.25f + 0.35f * pick (n + 5u));
        // mostly the upper edge comes forward as a lit fold and the lower one sinks back into the depth
        const float depth = pick (n + 6u) < 0.75f ? 1.0f : -1.0f;
        // where a step from row to row is short in the picture the rows slide a little further apart
        score.openings[0] = { partU[0], partV[0], half, 0.0f, skew, depth, std::clamp (0.55f / std::max (frontWidth, 0.05f), 1.0f, 1.45f) };
        score.openings[1] = { partU[1], partV[1], half * 1.25f, 0.0f, skew, 0.0f, 1.45f };
        part.begin (5.0f + 4.0f * pick (n + 7u));
    }

    // Looks for one to three threads that may span out, on one side of the figure. False: there is no room.
    // The way out lies across the picture, a little up or down, and the thread has to run across that way where
    // it leaves the outline: pushed along itself it would only make a loop at its end. Where the threads run
    // towards the side themselves (the flat cloth), the way out is steeper. The other side is tried last.
    bool beginStrands (const sheet::Layout& l, float fold, Vec right, Vec above, float aspect) noexcept
    {
        const uint32_t n = (spans + 1u) * 31u;
        const bool closed = l.from >= ring && (l.mix <= 0.0f || l.to >= ring);     // the threads run round
        const float first = pick (n + 1u) < 0.5f ? -1.0f : 1.0f;
        const float lean = (pick (n + 5u) - 0.5f) * 0.9f;
        const float steep = (lean < 0.0f ? -1.0f : 1.0f) * (0.90f + 0.25f * pick (n + 8u));
        const float tilts[3] { lean, steep, -steep };
        float side = first, tilt = lean, room = 0.0f, bestU = 0.0f, bestV = 0.0f;
        for (int attempt = 0; attempt < 6 && room < 0.60f; ++attempt)
        {
            const float sideNow = attempt < 3 ? first : -first, tiltNow = tilts[attempt % 3];
            const float dx = sideNow * std::cos (tiltNow), dy = std::sin (tiltNow);
            // the place of the sheet that lies furthest out that way, as the camera sees it
            float best = -1.0e9f, u0 = 0.0f, v0 = 0.0f;
            for (int i = 0; i < 24; ++i)
                for (int j = 0; j < 13; ++j)
                {
                    const float u = -1.0f + ((float) i + 0.5f) / 12.0f, v = -0.9f + (float) j * 0.15f;
                    const Vec p = sheet::placeAt (l, u, v, fold);
                    const float value = dot (p, right) * dx + dot (p, above) * dy;
                    if (value > best) { best = value; u0 = u; v0 = v; }
                }
            const float step = 0.06f;
            const float before = closed ? u0 - step : std::max (-1.0f, u0 - step), behind = closed ? u0 + step : std::min (1.0f, u0 + step);
            const Vec along = sheet::placeAt (l, behind, v0, fold) - sheet::placeAt (l, before, v0, fold);
            // (a thread that runs into the depth there lies across the way as well)
            const float length = std::sqrt (dot (along, along));
            if (length < 1.0e-5f || std::abs (dot (along, right) * dx + dot (along, above) * dy) > 0.62f * length) continue;
            const float roomNow = reachInPicture (sheet::placeAt (l, u0, v0, fold), normalised (right * dx + above * dy), 0.95f, aspect);
            if (roomNow > room) { room = roomNow; side = sideNow; tilt = tiltNow; bestU = u0; bestV = v0; }
        }
        if (room < 0.40f) return false;
        {
            ++spans;
            sinceSpan = 0.0f;
            spanRest = 55.0f + 60.0f * pick (n + 2u);
            spanSide = side;
            spanTilt = tilt;
            spanClosed = closed;
            spanTurn = turn;
            spanCount = 1 + (int) (pick (n + 3u) * 2.999f);
            spanFar = std::min (room, 0.70f + 0.50f * pick (n + 4u));
            const float bent = pick (n + 6u) < 0.5f ? -1.0f : 1.0f;
            float row = bestV;
            const float rowWay = bestV > 0.5f ? -1.0f : bestV < -0.5f ? 1.0f : pick (n + 21u) < 0.5f ? -1.0f : 1.0f;
            for (int i = 0; i < 3; ++i)
            {
                const float h = 0.50f + 0.22f * pick (n + 10u + (uint32_t) i) - 0.07f * (float) i;
                const float top = bestU + (pick (n + 13u + (uint32_t) i) - 0.5f) * 0.10f;      // where its arc is highest
                Strand& strand = score.strands[(size_t) i];
                strand.row = std::clamp (row, -0.92f, 0.92f);
                strand.half = h;
                if (closed)
                {
                    strand.skew = bent * (0.10f + 0.35f * pick (n + 16u + (uint32_t) i));
                    strand.u = (float) std::remainder ((double) (top - strand.skew * h), 2.0);
                }
                else
                {
                    // an open sheet has ends: the part that goes out stays inside the thread
                    strand.u = std::clamp (top, -1.0f + h, 1.0f - h);
                    strand.skew = std::clamp ((top - strand.u) / h, -0.6f, 0.6f);
                }
                spanU[i] = strand.u;
                strand.out = 0.0f;
                strand.reach = {};
                spanLong[i] = i == 0 ? 1.0f : i == 1 ? 0.66f + 0.10f * pick (n + 19u) : 0.38f + 0.12f * pick (n + 20u);
                row += rowWay * (0.035f + 0.060f * pick (n + 22u + (uint32_t) i));      // neighbours, not evenly spaced
            }
            span.begin (4.0f + 5.0f * pick (n + 7u));
            spanFresh = true;
        }
        return true;
    }

    // Where the camera stands. Mostly a calm wide shot. Now and then, when the net rests and nothing else is
    // going on, it comes slowly close to one fold until single rows of threads show, stays, and goes back.
    void camera (const Input& in, const sheet::Layout& l, float dt, double seconds, bool sounding, bool heldByTest, float still, float fold) noexcept
    {
        // the wide shot sways a little, on two slow motions that never line up to a circle
        const float sway = 0.16f * (float) std::sin (seconds * 0.043) + 0.07f * (float) std::sin (seconds * 0.0171 + 1.3);
        const float lift = 0.37f + 0.05f * (float) std::sin (seconds * 0.031 + 0.7);
        const Vec wideEye { 4.7f * std::sin (sway), lift, 4.7f * std::cos (sway) }, wideCentre { 0.0f, -0.08f, 0.0f };
        const bool heldNear = in.holdNear >= 0.0f;

        if (heldNear)
        {
            if (shot == Shot::wide) { targetU = 0.18f; targetV = 0.12f; side = 0.25f; target = sheet::placeAt (l, targetU, targetV, fold); }
            shot = Shot::stay;
        }
        else if (heldByTest) { shot = Shot::wide; nearness = 0.0f; }
        else if (shot == Shot::wide)
        {
            const bool calm = sounding && ! changing && rested > 12.0f && stirredFor <= 0.0f && lastStir < 0.6f && still < 0.05f && swarmEnvelope < 0.05f
                           && score.apart < 0.3f && age > 40.0 && sinceCloseUp > closeUpRest;
            if (calm)
            {
                visits[(size_t) (closeUps % visits.size())] = { seconds, 0.0, 0.0f, 0.0f, Back::none };
                troubled = 0.0f;
                gotBefore = 0.0f;
                ++closeUps;
                targetU = (pick (closeUps * 17u + 1u) - 0.5f) * 1.1f;
                targetV = (pick (closeUps * 17u + 2u) - 0.5f) * 1.0f;
                side = (pick (closeUps * 17u + 3u) - 0.5f) * 0.8f;
                stay = 8.0f + 4.0f * pick (closeUps * 17u + 4u);
                target = sheet::placeAt (l, targetU, targetV, fold);
                shot = Shot::approach;
                shotTime = 0.0f;
                limit = 1.0f;
            }
        }
        else
        {
            shotTime += dt;
            // A capture or silence: the camera does not wait out its stay (it goes back in less than half the
            // time then, still without a jolt). A change of the sound sends it back too, but a visit that has
            // got somewhere is given a little room: an early, shallow approach breaks off after a second of
            // it as before, one that is there waits up to five seconds for a change that just reaches the
            // threshold and two and a half for a very clear one. So a short swing of the sound does not end
            // the best moment, and a change that lasts still takes the camera back before the net follows.
            // All swings of one visit that last longer than a second get eight seconds together (the time
            // beyond that first second is what is counted), then it is over. How far the visit had got
            // is taken from before the swing began: an approach does not earn its room while the sound is
            // already asking it back.
            if (stirredFor <= 0.0f) gotBefore = nearness;
            const float got = smooth (0.6f, 0.9f, gotBefore);
            const float room = 1.0f + got * (4.0f - 2.5f * smooth (1.5f, 3.0f, lastStir));
            if (stirredFor > 1.0f) troubled += dt;
            const bool urgent = still > 0.05f || (! sounding && quietFor > 0.8f);       // silence, not a breath between two sounds
            const bool needed = urgent || stirredFor > room || troubled > 8.0f;
            const Back because = ! sounding ? Back::silent : still > 0.05f ? Back::captured : Back::stirred;
            if (shot == Shot::approach && needed) { shot = Shot::back; backTime = hurriedTime; backFrom = reached; shotTime = 0.0f; visit().why = because; }
            if (shot == Shot::approach && shotTime >= approachTime) { shot = Shot::stay; shotTime = 0.0f; }
            if (shot == Shot::stay && (shotTime >= stay || needed))
            {
                shot = Shot::back; backTime = needed ? hurriedTime : approachTime; backFrom = 1.0f; shotTime = 0.0f;
                visit().why = needed ? because : Back::stayed;
            }
            if (shot == Shot::back && needed && backTime > hurriedTime)
            {
                // it was on its calm way back: from where it is now it takes the quicker one
                backFrom = reached; backTime = hurriedTime; shotTime = 0.0f;
            }
            if (shot == Shot::back && shotTime >= backTime)
            {
                shot = Shot::wide;
                visit().ended = seconds;
                sinceCloseUp = 0.0f;
                closeUpRest = 90.0f + 70.0f * pick (closeUps * 17u + 5u);
            }
        }
        float wanted = 0.0f;
        if (heldNear) wanted = unit (in.holdNear);
        else if (shot == Shot::approach) wanted = gentle (shotTime / approachTime);
        else if (shot == Shot::stay) wanted = 1.0f;
        else if (shot == Shot::back) wanted = backFrom * (1.0f - gentle (shotTime / backTime));
        reached = wanted;

        if (shot != Shot::wide)
        {
            // the fold moves on: the camera follows where it is, softly
            const Vec where = sheet::placeAt (l, targetU, targetV, fold);
            target = mix (target, where, towards (dt, 0.8f));
        }
        // From the wide shot towards the fold, a little to one side of the straight way, and stopping well in
        // front of it. Where threads lie in the way the camera stays in front of them.
        const Vec toEye = normalised (wideEye - target);
        const Vec aside = normalised (Vec { toEye.z, 0.0f, -toEye.x });
        const Vec nearEye = target + normalised (toEye + aside * side + Vec { 0.0f, 0.12f, 0.0f }) * closest;
        if (shot == Shot::approach)
        {
            const Vec way = nearEye - wideEye;
            const float whole = dot (way, way);
            for (int i = 0; i < 13; ++i)
                for (int j = 0; j < 9; ++j)
                {
                    const Vec p = sheet::placeAt (l, -1.0f + (float) i / 6.0f, -1.0f + (float) j / 4.0f, fold);
                    const float along = dot (p - wideEye, way) / whole;
                    if (along <= 0.3f || along >= 1.0f) continue;
                    if (length (p - (wideEye + way * along)) < 0.20f) limit = std::min (limit, along - 0.12f);
                }
            // a thread that spans out of the outline may lie in the way as well
            for (const auto& strand : score.strands)
            {
                if (strand.out <= 0.0f) continue;
                const Vec p = sheet::placeAt (l, strand.u, strand.row, fold) + strand.reach * strand.out;
                const float along = dot (p - wideEye, way) / whole;
                if (along > 0.3f && along < 1.0f && length (p - (wideEye + way * along)) < 0.20f) limit = std::min (limit, along - 0.12f);
            }
        }
        const float goal = heldNear ? wanted : std::min (wanted, shot == Shot::wide ? 0.0f : limit);
        if (heldNear) nearness = goal;
        else nearness += (goal - nearness) * towards (dt, 0.7f);
        if (shot == Shot::wide && nearness < 1.0e-3f) nearness = 0.0f;
        if (closeUps > 0 && ! heldNear)
        {
            visit().nearest = std::max (visit().nearest, nearness);
            if (nearness >= 0.5f) visit().nearFor += dt;
        }

        score.nearness = nearness;
        score.eye = mix (wideEye, nearEye, nearness);
        score.centre = mix (wideCentre, target, unit (nearness * 1.2f));
        // in the wide shot the sharp plane wanders a little through the depth of the figure
        score.focus = length (score.eye - score.centre) + (1.0f - nearness) * 0.40f * (float) std::sin (seconds * 0.05 + 2.0);
        score.soft = 0.35f + 0.95f * nearness;
        score.dim = 0.10f + 0.25f * nearness;
    }

    // the visit of the camera that is under way or was the last
    CloseUp& visit() noexcept { return visits[(size_t) ((closeUps + (uint32_t) visits.size() - 1u) % visits.size())]; }

    // A number between 0 and 1 that depends on the seed and on what it is asked for, and on nothing else.
    float pick (uint32_t what) const noexcept
    {
        uint32_t x = seed * 0x9E3779B9u + what * 0x85EBCA6Bu + 0x7F4A7C15u;
        x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
        return (float) (x >> 8) / 16777216.0f;
    }

    // what counts as a lasting change: the contour of the spectrum has shifted by 0.44 of the range in all
    // (about 4 dB for each of its six parts, three up and three down), the stereo width has changed by a
    // fifth of its range, or the energy by a seventh (8 dB)
    static constexpr float shapeStep = 0.22f, widthStep = 0.20f, energyStep = 0.15f;
    static constexpr Vec fitLeast { 0.66f, 0.66f, 0.50f };  // the least the figure is made smaller to, across, up and in depth
    static constexpr float settle = 9.0f;               // seconds of sound before it is taken as where the sound stands
    static constexpr float answer = 4.0f;               // seconds after which a sound that returns from silence is answered
    static constexpr float restless = 1.2f;             // how much a sound that moves about by itself raises the threshold
    static constexpr float patience = 180.0f;           // seconds of rest after which half the change is enough
    static constexpr float leastRest = 6.0f;            // seconds after a change in which nothing moves the net again
    static constexpr float breakLevel = 0.10f;          // the level below which the sound counts as stopped for a moment
    static constexpr float freshTime = 15.0f;           // seconds after a break in which a smaller change is enough
    static constexpr float afterBreak = 1.6f;           // how much more a change counts in that time
    static constexpr float holdTime = 4.0f;             // seconds a change has to last before the net follows
    static constexpr float memoryTime = 24.0f;          // seconds a colour of the sound stays known after it was last heard
    static constexpr float swingTime = 120.0f;          // seconds in which the net does not go straight back to the figure it came from
    static constexpr float swarmSize = 1.5f;            // how large a change has to be to let the whole net go
    static constexpr float approachTime = 13.0f, hurriedTime = 5.0f, closest = 1.5f;

    uint32_t seed = 1;
    Score score;
    double age = 0.0, flow = 0.0, ripple = 0.0, turn = 0.0, tear = 0.0;
    float awake = 0.0f, quietFor = 0.0f, soundFor = 0.0f, lowFor = 0.0f, freshFor = 0.0f;
    bool everSounded = false, comingBack = false;

    Character quick, brief, anchor;
    struct Remembered { Character what; float age = 1.0e9f; };
    std::array<Remembered, 4> remembered;
    float anchorAway = 0.0f;
    bool known = false, anchored = false, stirred = false;
    float wander = 0.0f, stirredFor = 0.0f, strongest = 0.0f, lastStir = 0.0f, lastRaw = 0.0f, fatigue = 0.0f;
    float sinceChange = 1000.0f;
    float plainNow = 0.0f, strongestPlain = 0.0f;       // the same without the patience of a figure that has stood for long

    int figure = cloth, cameFrom = -1;
    bool changing = false, asSwarm = false;
    float progress = 0.0f, duration = 12.0f, rested = 0.0f, restNeeded = 10.0f, gatherLeft = 0.0f;
    float swarmEnvelope = 0.0f, sinceSwarm = 1000.0f, swarmRest = 100.0f;
    float loose = 0.16f;
    uint32_t changes = 0, crystals = 0, closeUps = 0, pulses = 0;
    std::array<Change, 32> record {};

    float crystalWaiting = 0.0f, crystalAge = -1.0f;
    Vec heldMiddle;

    float lastingBass = 0.0f, dying = 0.0f, challengerFor = 0.0f;
    int leader = 1, challenger = 1;
    float weights[4] { 0.3f, 1.0f, 0.3f, 0.3f };

    std::array<float, particle::numBands> usual {};
    float sincePulse = 10.0f;

    uint32_t capturesTold = 0;
    bool padSeen = false, padLastKnown = false;
    float padX = 0.5f, padY = 0.5f, padLastX = 0.5f, padLastY = 0.5f, led = 0.0f;

    bool fitKnown = false;

    enum class Shot { wide, approach, stay, back };
    Shot shot = Shot::wide;
    float shotTime = 0.0f, nearness = 0.0f, reached = 0.0f, limit = 1.0f, stay = 8.0f;
    float backTime = 13.0f, backFrom = 1.0f;            // the way back: how long it takes and how near it began
    float sinceCloseUp = 0.0f, closeUpRest = 55.0f;
    float targetU = 0.0f, targetV = 0.0f, side = 0.0f;
    Vec target;
    std::array<CloseUp, 16> visits {};
    float gotBefore = 0.0f;                             // how near the camera was before the sound began to ask it back
    float troubled = 0.0f;                              // seconds of this visit in which a change of the sound asked the camera back

    // Something that comes slowly, stays for a while and goes slowly: at runs from 0 to 1 and back.
    struct Slow
    {
        float at = 0.0f, held = 0.0f, holdFor = 0.0f;
        bool rising = false;
        void begin (float stay) noexcept { rising = true; held = 0.0f; holdFor = stay; }
        void run (float dt, float outTime, float homeTime) noexcept
        {
            if (rising)
            {
                at = std::min (1.0f, at + dt / outTime);
                if (at >= 1.0f) { held += dt; if (held >= holdFor) rising = false; }
            }
            else at = std::max (0.0f, at - dt / homeTime);
        }
    };
    Slow part, span;
    sheet::Layout laid;
    float laidFold = 0.2f;
    float sincePart = 0.0f, partRest = 24.0f, partWaits = 0.0f;
    float partU[2] { 0.0f, 0.0f }, partV[2] { 0.0f, 0.0f }, partShare[2] { 0.0f, 0.0f };
    double partTurn = 0.0;
    float sinceSpan = 0.0f, spanRest = 48.0f, spanSoon = 0.0f;
    float spanSide = 1.0f, spanFar = 0.6f, spanTilt = 0.0f, spanLong[3] { 1.0f, 0.7f, 0.45f };
    float spanU[3] { 0.0f, 0.0f, 0.0f };
    double spanTurn = 0.0;
    bool spanClosed = false;
    int spanCount = 0;
    bool spanFresh = false, partHeld = false, spanHeld = false;
    uint32_t partings = 0, spans = 0;
};
}
