// The particle picture on the graphics card. Objective-C++ only because Metal is spoken that way: this file
// defines no Objective-C class of its own, so the instrument and the effect can live in one host side by side.
#include "ParticleField.h"
#include "FerroFluid.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <simd/simd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <mutex>
#include <random>
#include <string>
#include <thread>

namespace particle
{
namespace
{
struct Particle { simd_float4 pos, vel, aux; };              // xyz + life, xyz + seed, heat + tone + how far it shows + whether the veil held it

struct Uniforms
{
    simd_float4x4 viewProj, invViewProj;
    simd_float4 time;       // seconds, dt, steps, flow
    simd_float4 sound;      // level, bass, mid, high, eased for what moves
    simd_float4 sound2;     // onset, motion, centroid, width
    simd_float4 sound3;     // event, heat, how far the veil has come apart, colours (0 tube, 1 dusk, 2 aurora, 3 silver)
    simd_float4 shape;      // ember, stream, ferro, particle count
    simd_float4 pointer;    // world xyz, pull
    simd_float4 screen;     // width, height, point scale, exposure
    simd_float4 eye;        // camera xyz, light of one particle
    simd_float4 poles[4];   // the magnets of the liquid: x, y, strength 0 .. 1, reach
    simd_float4 plate;      // width over height, turn of the colours, brightness, warmth
    simd_float4 lit;        // level eased for what glows, free, how far the flow has carried the veil, its turn
    float bands[numBands];  // the spectrum for what moves
    float glow[numBands];   // the spectrum for what glows
    simd_float4 middle;     // where the flow of the veil has carried the middle, which is taken off every grain
    // the veil, as its conductor decides it once for a picture
    simd_float4 veil;       // the figure it comes from, the one it goes to, the way between them, free
    simd_float4 veil2;      // tension (bass), slack (tail), spread (stereo), swarm
    simd_float4 wind;       // where loose grains drift, and whether the cloud gathers (grains fly home in sight)
    simd_float4 clock;      // time of the flow, time of the ripples, how far the threads have let go, where their weak places lie
    simd_float4 crystal;    // where the wave started on the sheet (two values), its age (negative: none), how far it has let go
    simd_float4 crystal2;   // the two clocks when it started with the speed of the first, the height of the folds then
    simd_float4 pulse[2];   // a light on a few threads: its row, where it is along them, its strength, how many rows
    simd_float4 lead;       // a fold led by the pad: where on the sheet (two values), how much, and how much the mids fold
    simd_float4 focus;      // the distance that is sharp, how fast grains soften away from it, light lost behind it, how near the camera is
    simd_float4 fit;        // how much smaller the figure is made across, up and in depth so that it stays in the picture, free
    simd_float4 part[2];    // an opening between two folds: its middle along the threads, its row, half its length, how far it is open
    simd_float4 part2[2];   // where along its length it is widest, which edge comes forward (0: neither), how wide it is, free
    simd_float4 strand[3];  // a thread that spans out: its row, the middle of the part that goes out, half its length, where its arc is highest
    simd_float4 strand2[3]; // where its highest point lies against its place in the sheet, how far it is out
};
static_assert (sizeof (Uniforms) == 896, "must match the layout in the shader");
static_assert (offsetof (Uniforms, part) == 736 && offsetof (Uniforms, strand) == 800 && offsetof (Uniforms, strand2) == 848, "must match the layout in the shader");
static_assert (offsetof (Uniforms, lit) == 336 && offsetof (Uniforms, bands) == 352 && offsetof (Uniforms, glow) == 448
               && offsetof (Uniforms, middle) == 544 && offsetof (Uniforms, veil) == 560 && offsetof (Uniforms, pulse) == 656
               && offsetof (Uniforms, focus) == 704 && offsetof (Uniforms, fit) == 720, "must match the layout in the shader");
static_assert (sizeof (Particle) == 48, "must match the layout in the shader");
static_assert (numBands == 24, "the shader counts 24 bands");

const char* const shaderSource = R"METAL(
#include <metal_stdlib>
using namespace metal;

struct Particle { float4 pos; float4 vel; float4 aux; };
struct Uniforms
{
    float4x4 viewProj, invViewProj;
    float4 time, sound, sound2, sound3, shape, pointer, screen, eye;
    float4 poles[4];
    float4 plate;
    float4 lit;
    float bands[24];
    float glow[24];
    float4 middle;
    float4 veil, veil2, wind, clock, crystal, crystal2;
    float4 pulse[2];
    float4 lead, focus, fit;
    float4 part[2];
    float4 part2[2];
    float4 strand[3];
    float4 strand2[3];
};

static float hash11 (float p)
{
    p = fract (p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return fract (p);
}

// 1 below the first edge, 0 above the second. smoothstep itself is only defined for rising edges.
static float falloff (float from, float to, float x) { return 1.0 - smoothstep (from, to, x); }

// A smooth vector field of slow sines. Its curl has no sources and no sinks: particles that ride it neither
// pile up nor thin out, which is what reads as a liquid.
static float3 potential (float3 p, float t)
{
    return float3 (sin (p.y * 1.7 + t * 0.6) + 0.6 * sin (p.z * 2.3 - t * 0.4) + 0.3 * sin (p.x * 3.1 + p.y * 2.9 + t),
                   sin (p.z * 1.9 - t * 0.5) + 0.6 * sin (p.x * 2.1 + t * 0.3) + 0.3 * sin (p.y * 3.3 + p.z * 2.7 - t),
                   sin (p.x * 1.5 + t * 0.7) + 0.6 * sin (p.y * 2.5 - t * 0.2) + 0.3 * sin (p.z * 3.5 + p.x * 2.5 + t));
}

static float3 curl (float3 p, float t)
{
    const float e = 0.03;
    const float3 dx = potential (p + float3 (e, 0, 0), t) - potential (p - float3 (e, 0, 0), t);
    const float3 dy = potential (p + float3 (0, e, 0), t) - potential (p - float3 (0, e, 0), t);
    const float3 dz = potential (p + float3 (0, 0, e), t) - potential (p - float3 (0, 0, e), t);
    return float3 (dy.z - dz.y, dz.x - dx.z, dx.y - dy.x) / (2.0 * e);
}

// The curl of the potential, written out: the same field without the six samples a difference costs.
static float3 swirl (float3 p, float t)
{
    return float3 (1.50 * cos (p.y * 2.5 - t * 0.2) - 1.90 * cos (p.z * 1.9 - t * 0.5) - 0.81 * cos (p.y * 3.3 + p.z * 2.7 - t),
                   1.38 * cos (p.z * 2.3 - t * 0.4) - 1.50 * cos (p.x * 1.5 + t * 0.7) - 0.75 * cos (p.z * 3.5 + p.x * 2.5 + t),
                   1.26 * cos (p.x * 2.1 + t * 0.3) - 1.70 * cos (p.y * 1.7 + t * 0.6) - 0.87 * cos (p.x * 3.1 + p.y * 2.9 + t));
}

// Turned about the axis from left to right: what points up leans towards the camera.
static float3 leaning (float3 p, float by)
{
    const float c = cos (by), s = sin (by);
    return float3 (p.x, p.y * c - p.z * s, p.y * s + p.z * c);
}

// The figures the veil can take. Each one is the same sheet of threads, laid out differently: flat, as a
// twisted band, closed to a ring, to a shell that is open at both ends, or to a calyx with five lobes. The
// turn lets the threads run round the closed ones. (VeilConductor.h says the same for the few points the
// processor has to know: what is changed here is changed there.)
static float3 figureAt (int which, float2 uv, float turn)
{
    const float pi = 3.14159265;
    const float a = uv.x * pi + turn, q = uv.y * 0.5 + 0.5;
    if (which == 1)
    {
        const float twist = uv.x * pi * 0.75 + turn;
        return float3 (uv.x * 1.70, uv.y * 0.58 * cos (twist), uv.y * 0.58 * sin (twist));
    }
    if (which == 2)
    {
        const float b = uv.y * pi, r = 1.08 + 0.34 * cos (b);
        return leaning (float3 (1.45 * r * cos (a), 0.34 * sin (b), r * sin (a)), 1.0);
    }
    if (which == 3)
    {
        const float lat = uv.y * 1.25;
        return leaning (float3 (1.25 * cos (lat) * cos (a), sin (lat), cos (lat) * sin (a)) * 1.12, 0.5);     // wound like the ring, or the way from one to the other would pass through a line
    }
    if (which == 4)
    {
        const float q4 = q * q * q * q;
        const float r = (0.07 + 0.25 * q + 0.72 * q4) * (1.0 + 0.14 * q * q * cos (5.0 * a));
        return leaning (float3 (1.35 * r * cos (a), -0.80 + 1.45 * q - 0.22 * q4, 1.35 * r * sin (a)), 0.6);
    }
    return float3 (uv.x * 1.90, uv.y * 0.74, 0.0);
}

// Keeps a value within the bound without a kink: untouched up to the knee, and what lies beyond is pressed
// into the rest of the way.
static float3 within (float3 p, float3 knee, float3 bound)
{
    const float3 beyond = max (abs (p) - knee, 0.0), room = bound - knee;
    return sign (p) * (min (abs (p), knee) + room * tanh (beyond / room));
}

// ---- simulation ----
kernel void simulate (device Particle* particles [[buffer (0)]],
                      constant Uniforms& u [[buffer (1)]],
                      uint id [[thread_position_in_grid]])
{
    if (id >= uint (u.shape.w)) return;
    Particle p = particles[id];
    float3 pos = p.pos.xyz, vel = p.vel.xyz;
    float life = p.pos.w, heat = p.aux.x;
    const float seed = p.vel.w;
    const int steps = max (1, int (u.time.z));
    const float dt = u.time.y / float (steps);
    const float level = u.sound.x, bass = u.sound.y, mid = u.sound.z, high = u.sound.w;
    const float onset = u.sound2.x, width = u.sound2.w, event = u.sound3.x;
    // The liquid of the third form is not made of these particles. While a change of form is under way they
    // keep turning unseen under the forces of the embers, and while only the liquid shows this kernel rests.
    const float3 w = float3 (u.shape.x + u.shape.z, u.shape.y, 0.0);
    const float h1 = hash11 (seed * 91.7), h2 = hash11 (seed * 13.1 + 3.0), h3 = hash11 (seed * 57.3 + 7.0);
    const float mine = u.bands[min (23, int (h3 * 24.0))], mineLit = u.glow[min (23, int (h3 * 24.0))];
    const bool dust = seed > 0.72;

    // The place of this particle on the veil: threads that run from left to right, the grains close along
    // a thread and the threads further apart, which is what reads as woven.
    const float rows = max (8.0, floor (sqrt (u.shape.w / 7.8)));
    const float columns = max (1.0, floor (u.shape.w / rows));
    const float row = min (floor (float (id) / columns), rows - 1.0);
    const float2 uv = float2 ((float (id) - row * columns + h1) / columns, (row + 0.5) / rows) * 2.0 - 1.0;
    float tone = p.aux.y;
    bool held = true;
    float seen = p.aux.z;                                    // how far a grain of the veil shows
    if (! (seen >= 0.0 && seen <= 1.0)) seen = 0.0;

    // Veil: one sheet of threads. Its conductor (VeilConductor.h) decides once for a picture which figure it
    // shows and how far it is on the way to another one, and the sound decides when. A slow flow carries the
    // figure along: it draws folds, lobes and tongues out of it, the further the louder and the lower the
    // sound is. Smaller folds swell with the mids. The spectrum lies across the sheet, low on the left and
    // high on the right, and each band ripples the part where it sits.
    // The place is worked out once for a picture, not for each step of it, and not at all while only the
    // embers show: it is by far the dearest part of this kernel.
    const float pi = 3.14159265;
    const float across = clamp (uv.x * 0.5 + 0.5, 0.0, 1.0) * 23.0;
    const int lower = min (22, int (across));
    const float local = mix (u.bands[lower], u.bands[lower + 1], across - float (lower));
    float3 place = float3 (0.0), fb = float3 (0.0);
    float still = 0.0, glint = 0.0, spanned = 0.0;
    bool leaving = false;       // a grain the sheet takes back from far away, still seen where it drifts
    if (w.y > 0.0)
    {
        // The crystal: a wave runs out from one place of the sheet, and where it has passed time stands. Each
        // place keeps the time at which the wave reached it, so nothing jumps back: it simply stops. When
        // the net lets go again, each place catches up with the time of the others.
        float tl = u.clock.x, rl = u.clock.y;
        if (u.crystal.z >= 0.0)
        {
            const float stop = min (length (uv - u.crystal.xy) / 1.05, 2.5);
            const float k = 0.3, close = max (k - abs (u.crystal.z - stop), 0.0) / k;
            const float lived = min (u.crystal.z, stop) - close * close * k * 0.25;
            const float keep = 1.0 - u.crystal.w;
            tl = mix (tl, u.crystal2.x + u.crystal2.y * lived, keep);
            rl = mix (rl, u.crystal2.z + 0.15 * lived, keep);
            still = keep * smoothstep (stop - 0.25, stop + 0.15, u.crystal.z);
            const float front = (u.crystal.z - stop) / 0.22;
            glint = keep * (0.9 * exp (-front * front) + 0.10 * still);
        }
        // An open stereo picture: the two halves of the sheet run apart in time, one behind, one ahead.
        tl += u.veil2.z * 0.8 * sin (pi * uv.x);

        // An opening between two folds. Along a seam between two rows the threads on both sides slide apart
        // over the figure, most where the opening is widest and not at all at its two ends: a wedge in which
        // no thread lies, with the threads gathered at its rims. Every thread stays whole, nothing is cut.
        // The conductor lays a second one into the wall behind, so that the view goes through to the dark,
        // and it may let one rim come forward and the other sink back.
        float2 on = uv;                                          // where on the figure this grain lies
        float3 apartBy = float3 (0.0);
        for (int i = 0; i < 2; ++i)
            if (u.part[i].w > 0.0)
            {
                float du = uv.x - u.part[i].x;
                du -= 2.0 * round (du * 0.5);                    // a closed figure: the seam may lie across the join
                const float t = du / u.part[i].z;
                if (abs (t) >= 1.0) continue;
                const float most = u.part2[i].x;
                const float k = (t - most) / (t < most ? 1.0 + most : 1.0 - most);
                const float along = (1.0 - k * k) * (1.0 - k * k);          // no width and no slope at either end
                const float seam = floor ((u.part[i].y * 0.5 + 0.5) * rows) / rows * 2.0 - 1.0;       // between two rows, never on one
                const float s = uv.y - seam;
                const float reach = 0.55 * u.part2[i].z;
                const float beside = max (0.0, 1.0 - abs (s) / reach);
                const float push = u.part[i].w * along * beside * beside;
                on.y += sign (s) * 0.17 * u.part2[i].z * push;
                // the rim that comes forward rises a little, the other one sinks back further than that
                const float front = sign (s) * u.part2[i].y;
                apartBy += push * (front > 0.0 ? float3 (0.0, 0.03, 0.15) : float3 (0.0, -0.04, -0.26)) * abs (u.part2[i].y);
            }
        on.y = clamp (on.y, -1.0, 1.0);

        const int from = clamp (int (u.veil.x + 0.5), 0, 4), to = clamp (int (u.veil.y + 0.5), 0, 4);
        float3 carried = figureAt (from, on, u.lit.w);
        if (u.veil.z > 0.0 && to != from) carried = mix (carried, figureAt (to, on, u.lit.w), u.veil.z);
        // Stereo gives the two sides depth: the ends come forward, the middle goes back. A lasting bass lets
        // the sheet hang between its ends in one deep arc.
        const float outer = 0.5 - 0.5 * cos (pi * uv.x);
        carried.z += u.veil2.z * 0.40 * (outer - 0.35);
        carried.y -= u.veil2.x * 0.34 * (1.0 - outer) * (0.55 + 0.45 * cos (uv.y * 1.5708));
        for (int k = 0; k < 6; ++k)
            carried += swirl (carried * 0.95 + float3 (0.0, 0.0, 1.3), tl * 0.7) * (0.085 * u.lit.z);
        // The middle is carried along too and taken off again: the flow shapes the figure, it does not take
        // it out of the picture. Along each axis the figure is made as small as it has to be to stay in the
        // picture (the conductor measures it), so its rim is not pressed flat against a wall. Only what still reaches
        // further bends back softly. The picture is as wide as its shape allows, and what comes towards the
        // camera grows, so the depth is held closer. The folds below are laid on top of that.
        const float wide = min (2.0, 1.08 * u.plate.x);
        const float3 bounds = float3 (wide, 1.00, 0.9);
        carried = within ((carried - u.middle.xyz) * (0.86 * u.fit.xyz), 0.86 * bounds, bounds);
        fb = potential (carried * 1.7 + float3 (3.1, 0.7, 0.0), tl * 1.3);
        const float3 fc = potential (carried * 3.9 + fb * 0.5, tl * 1.9 + rl);
        // How high the mids fold the sheet. A bass that spans it pulls the folds flatter, a sound that dies
        // away lets them go limp, and in the crystal they keep the height they had.
        const float fold = mix ((0.20 + 0.90 * mid * u.lead.w) * (1.0 - 0.6 * u.veil2.x) * (1.0 + 0.5 * u.veil2.y), u.crystal2.w, still);
        place = carried + float3 (0.19, 0.22, 0.36) * fb * fold + fc * mix (0.025 + 0.05 * local + 0.02 * high, 0.012, still);
        // A band of the mids that moves sends a small fold from thread to thread, where that band lies.
        place.z += 0.07 * local * u.lead.w * (1.0 - still) * sin (uv.y * 7.0 + uv.x * 2.0 - tl * 6.0);
        // A slow pull on the pad leads one fold through the net.
        const float2 led = uv - u.lead.xy;
        const float bump = u.lead.z * exp (-dot (led, led) / 0.09);
        place += float3 (0.0, 0.10, 0.30) * bump;
        glint += 0.45 * bump;
        place += apartBy;
        place = within (place, bounds, bounds + 0.12);
        // A thread that spans out of the outline on one side: one row, and of it one connected part. Its
        // two ends stay where they are in the sheet, between them it rises to a long flat arc. It may leave
        // the room the figure keeps to: the conductor sees to it that it stays in the picture.
        for (int i = 0; i < 3; ++i)
            if (u.strand2[i].w > 0.0 && floor ((u.strand[i].x * 0.5 + 0.5) * rows) == row)
            {
                float du = uv.x - u.strand[i].y;
                du -= 2.0 * round (du * 0.5);
                const float t = du / u.strand[i].z;
                if (abs (t) >= 1.0) continue;
                const float most = u.strand[i].w;
                const float k = (t - most) / (t < most ? 1.0 + most : 1.0 - most);
                const float arc = (1.0 - k * k) * (1.0 - k * k) * u.strand2[i].w;
                place += u.strand2[i].xyz * arc;
                spanned = max (spanned, arc);
                glint += 0.5 * smoothstep (0.0, 0.2, arc);      // alone over the dark it has to read: it glows a little
            }
    }

    // Where the net comes apart. Each thread has its own strength, neighbours are alike (so groups of threads
    // let go together), and each has a weak place somewhere along it: there it opens first, and the gap grows
    // to both sides the further the net comes apart. So a fold can tear in its middle while the threads
    // beside it still hold the halves. A few threads are much stronger than the rest: they still stand when
    // nearly all the net has become a cloud. A grain that is held stays held a little longer than a loose one
    // stays loose, so nothing flickers at the border.
    const float rowHash = hash11 (row * 7.31 + 1.7);
    const float groups = 0.62 * sin (uv.y * 4.3 + u.clock.w) + 0.38 * sin (uv.y * 11.0 - u.clock.w * 1.7 + 0.9);
    float strength = clamp (0.50 + 0.34 * groups + 0.30 * (rowHash - 0.5), 0.08, 1.0);
    if (hash11 (row * 3.77 + 9.1) > 0.94) strength = 2.3;
    strength -= u.veil2.y * 0.45 * smoothstep (0.55, 1.0, abs (uv.y));     // a sound that dies away: the outer threads loosen
    strength += 2.0 * smoothstep (0.0, 0.05, spanned);                     // a thread that spans out holds: it stays rooted in the sheet
    const float weak = 0.80 * sin (uv.y * 2.3 + u.clock.w * 1.3) + 0.22 * sin (uv.y * 7.1 - u.clock.w) + (rowHash - 0.5) * 0.16;
    const float gap = max (0.0, u.clock.z * 2.6 - strength) * 1.5;
    float hold = p.aux.w;                                    // how firmly the sheet holds this grain, 0 when it is loose
    if (! (hold >= 0.0 && hold <= 1.0)) hold = 0.0;
    const bool bound = abs (uv.x - weak) + (h2 - 0.5) * 0.24 > gap + (hold > 0.0 ? -0.03 : 0.03);
    const bool gathering = u.wind.w > 0.5;
    const float cloud = u.veil2.w;

    // A light that runs along a few threads, for a single bright overtone.
    for (int i = 0; i < 2; ++i)
        if (u.pulse[i].z > 0.0)
        {
            const float dv = (uv.y - u.pulse[i].x) / u.pulse[i].w, dx = (uv.x - u.pulse[i].y) / 0.11;
            glint += u.pulse[i].z * 1.3 * exp (-dv * dv - dx * dx) * (bound ? 1.0 : 0.25);
        }

    for (int s = 0; s < steps; ++s)
    {
        const float t = u.time.x - u.time.y + dt * float (s + 1);

        // Ember: a funnel that turns. Its height is the spectrum, low at the foot, high at the top.
        const float h = clamp ((pos.y + 0.95) / 1.8, 0.0, 1.0);
        // between two bands the value glides: a grain that rises must not step from one band into the next
        const float along = h * 23.0;
        const int below = min (22, int (along));
        const float here = mix (u.bands[below], u.bands[below + 1], along - float (below));
        const float2 axis = float2 (sin (h * 3.1 + t * 0.3), cos (h * 2.3 + t * 0.22)) * (0.05 + 0.12 * width + 0.08 * event) * h;
        const float2 d = pos.xz - axis;
        const float r = max (length (d), 1.0e-4);
        const float2 n = d / r, tg = float2 (-n.y, n.x);
        const float wanted = dust ? (0.22 + 0.95 * h1) * (1.0 + 0.3 * bass)
                                  : (0.05 + 0.60 * pow (h, 1.6)) * (0.86 + 0.28 * h1) * (1.0 + 0.32 * here + 0.16 * bass)
                                    + 0.045 * h * sin (2.0 * atan2 (d.y, d.x) + h * 11.0 - t * 0.6);
        // A calm turn: the sound makes it a little quicker, it never whirls.
        const float turn = (0.34 + 0.50 * bass + 0.20 * level) / (0.35 + 1.5 * r) * r;
        const float rise = dust ? (-0.95 + 0.05 * h2 - pos.y) * 3.0 : (0.06 + 0.15 * level + 0.08 * mine) * (0.5 + h2);
        const float3 ember = float3 (tg.x * turn + n.x * (wanted - r) * 4.5, rise, tg.y * turn + n.y * (wanted - r) * 4.5);

        // A grain the sheet takes back from the dust does not shoot home from far away: it is set on its
        // place unseen and comes up there. This rule leaves a grain alone that the sheet already holds: however
        // fast its place moves, it follows. While one form flows into the other nothing is set either, the
        // grains fly: unseen is only unseen once the veil shows alone. And when the cloud gathers to a new
        // figure the grains fly home in sight: that is the picture then. (A grain that is lost, further down,
        // is still put back: that is the way out of a broken state, not part of the picture.)
        // And it does not vanish where it was either: a grain that is still seen goes out there first, over
        // a fifth of a second, drifting on as dust meanwhile.
        const bool far = bound && hold <= 0.0 && ! gathering && w.y > 0.98 && distance (pos, place) > 0.5;
        leaving = far && seen > 0.02;
        if (far && ! leaving) { pos = place; vel = float3 (0.0); seen = 0.0; }
        const bool taken = bound && ! leaving;
        // The sheet takes hold of a grain over a second and a half: softly at first, then firmly.
        hold = taken ? min (1.0, hold + dt / 1.5) : 0.0;
        float3 stream;
        if (taken)
            stream = (place - pos) * mix (0.9, 3.0, hold);      // at full hold, with the grip of 12 below: a spring that settles without swinging past
        else
        {
            // Loose grains drift on a slow wind. As a cloud they hardly drift: they turn slowly about the
            // middle and are kept together in a round room that is wider than high, well inside the picture.
            const float3 drift = u.wind.xyz * (0.6 + 0.8 * h3) + float3 (0.0, 0.03 * sin (seed * 40.0 + t * 0.2), 0.03 * sin (seed * 71.0));
            const float outside = smoothstep (0.55, 1.25, length (pos / float3 (1.45, 0.80, 0.80)));
            stream = drift * (1.0 - 0.7 * cloud)
                   + curl (pos * 1.4 + float3 (0.0, 0.0, seed * 2.0), t * 0.12) * (0.045 + 0.055 * mid + 0.06 * onset + 0.11 * cloud)
                   + cloud * (cross (float3 (0.15, 1.0, 0.10), pos) * 0.10 - pos * float3 (0.10, 0.16, 0.14) - pos * outside * 0.55);
        }

        const float3 want = w.x * ember + w.y * stream;
        const float grip = w.x * 4.0 + w.y * (taken ? mix (2.0, 12.0, hold) : 1.2);
        vel += (want - vel) * (1.0 - exp (-grip * dt));

        // Turbulence in the embers. Highs shake single particles.
        const float rough = (0.035 + 0.12 * mid + 0.15 * high * h1 * h1 + 0.15 * event) * w.x;
        vel += curl (pos * 2.1 + float3 (seed * 7.0, 0.0, 0.0), t * 0.18) * rough * dt * 2.4;

        // An onset pushes outwards.
        const float3 out = pos - float3 (axis.x, pos.y, axis.y) * w.x;
        vel += normalize (out + 1.0e-4) * onset * (0.4 + h2) * dt * 5.0 * (w.x + 0.06 * w.y * (1.0 - still));

        // The pointer stirs: it pulls and turns what is near.
        const float3 to = u.pointer.xyz - pos;
        const float reach = u.pointer.w / (0.06 + 3.0 * dot (to, to)) * (1.0 - still * w.y);     // not where the crystal holds the net
        vel += (to * 1.3 + cross (float3 (0.0, 0.0, 1.0), to) * 2.2) * reach * dt * 6.0;

        pos += vel * dt;
        // An ember lives and is born again at the foot. A grain of the veil stays while it holds its place
        // and fades once it has let go.
        if (w.y > 0.5) life = taken ? 0.5 : leaving ? life : life - dt * (0.08 + 0.12 * h3) * (1.0 - 0.9 * cloud);      // the cloud lives on
        else life -= dt * (0.05 + 0.08 * h2);
        held = taken;
        if (w.y > 0.5) { if (bound) tone = 0.5 + 0.5 * sin (uv.x * 2.2 + uv.y * 1.6 + 1.1 * fb.y); }
        else tone = clamp (h * 0.75 + 0.25 * h1, 0.0, 1.0);

        const bool lost = life <= 0.0 || (w.x > 0.5 && ! dust && pos.y > 0.9) || any (abs (pos) > 5.0)
                       || any (isnan (pos)) || any (isnan (vel));
        if (lost)
        {
            const float k = seed * 517.3 + t * 3.7 + float (s);
            const float a = hash11 (k) * 6.2831853, b = hash11 (k + 1.3), e = hash11 (k + 2.9);
            if (w.y <= 0.0 || hash11 (k + 4.1) * (w.x + w.y + w.z + 1.0e-3) < w.x + w.z)
            {
                const float rr = dust ? wanted : 0.34 * sqrt (b);
                pos = float3 (cos (a) * rr, -0.95 + 0.07 * e, sin (a) * rr);
                life = 1.0;
            }
            else
            {
                pos = place;        // back to its place on the sheet, unseen at first
                life = 0.5;
                seen = 0.0;
            }
            vel = float3 (0.0);
        }

        // Heat follows slowly, like a filament: loud and bright sound, its own band, an onset, a hard-driven filter.
        const float localLit = mix (u.glow[lower], u.glow[lower + 1], across - float (lower));
        const float band = mix (mineLit, localLit, w.y);
        // The veil does not flash with every onset. Its own lights come on quickly and glow after: the front
        // of the crystal, a light along a few threads, the fold the pad leads.
        const float lights = w.y * glint;
        const float glow = 0.20 + 0.24 * w.y + 0.32 * u.lit.x + 0.50 * band * (0.4 + 0.6 * h1) + 0.05 * min (length (vel), 3.0)
                         + 0.35 * u.sound3.y + 0.3 * onset * mix (1.0, 0.35, w.y) + lights;
        heat += (glow - heat) * (1.0 - exp (-dt / (glow > heat ? mix (0.28, 0.08, clamp (lights, 0.0, 1.0)) : 0.8)));
    }

    particles[id].pos = float4 (pos, life);
    particles[id].vel = float4 (vel, seed);
    // What has let go fades with its life at once, what comes back comes up over a third of a second.
    const float shows = (w.y > 0.5 && ! held) ? clamp (life * 2.0, 0.0, 1.0) : 1.0;
    if (leaving) seen = min (shows, seen) * exp (-u.time.y / 0.06);
    else seen = shows < seen ? shows : seen + (shows - seen) * (1.0 - exp (-u.time.y / 0.3));
    particles[id].aux = float4 (heat, tone, seen, hold);
}

// ---- drawing the particles ----
struct PointOut
{
    float4 position [[position]];
    float size [[point_size]];
    float3 light;
};

// The colour of something that glows by heat: dull red, orange, amber, and only the hottest reach warm white.
static float3 incandescent (float heat)
{
    const float3 dull = float3 (0.85, 0.09, 0.010), orange = float3 (1.0, 0.27, 0.035),
                 amber = float3 (1.0, 0.47, 0.09), white = float3 (1.0, 0.80, 0.50);
    float3 c = mix (dull, orange, smoothstep (0.0, 0.4, heat));
    c = mix (c, amber, smoothstep (0.35, 0.85, heat));
    return mix (c, white, smoothstep (0.9, 1.5, heat));
}

// The colours of the picture. Tube is the glow by heat. The others take their place between two or more
// colours from where a particle sits, and only the hottest turn pale.
static float3 tint (float colours, float heat, float tone)
{
    if (colours < 0.5) return incandescent (heat);
    float3 c;
    if (colours < 1.5)
        c = mix (float3 (0.26, 0.42, 1.0), float3 (1.0, 0.46, 0.60), smoothstep (0.15, 0.85, tone));        // dusk
    else if (colours < 2.5)
    {
        c = mix (float3 (0.10, 0.30, 1.0), float3 (0.05, 0.85, 0.80), smoothstep (0.0, 0.35, tone));        // aurora
        c = mix (c, float3 (0.30, 1.0, 0.30), smoothstep (0.30, 0.65, tone));
        c = mix (c, float3 (1.0, 0.62, 0.12), smoothstep (0.62, 1.0, tone));
    }
    else
        c = mix (float3 (0.64, 0.78, 1.0), float3 (1.0, 0.90, 0.80), tone);                                 // silver
    return mix (c, float3 (1.0, 0.95, 0.92), 0.55 * smoothstep (0.9, 1.5, heat));
}

vertex PointOut pointVertex (uint vid [[vertex_id]],
                             const device Particle* particles [[buffer (0)]],
                             constant Uniforms& u [[buffer (1)]])
{
    const Particle p = particles[vid];
    const float seed = p.vel.w, life = p.pos.w;
    const float h1 = hash11 (seed * 91.7), h3 = hash11 (seed * 57.3 + 7.0);
    PointOut out;
    out.position = u.viewProj * float4 (p.pos.xyz, 1.0);
    const float veil = u.shape.y;
    float size = u.screen.z * mix (0.55 + 0.75 * h1 * h1, 0.50 + 0.22 * h1, veil) / max (out.position.w, 0.25);
    float fade = smoothstep (0.0, 0.1, life) * falloff (0.9, 1.0, life);
    // Each particle breathes a little, and with highs single ones glint softly for a good half second.
    const float flicker = 0.9 + 0.1 * sin (u.time.x * (0.8 + 2.2 * h1) + seed * 311.0);
    const float spark = pow (max (0.0, sin (u.time.x * (1.1 + 2.6 * h3) + seed * 977.0)), 8.0) * u.sound.w * 1.0;
    const float heat = p.aux.x * flicker + spark;
    // Most particles are dim and a few are bright: that is what reads as embers and not as fog.
    const float rank = hash11 (seed * 23.7 + 1.0);
    // The veil is cloth: its grains are alike, and a few glint.
    const float bright = mix (0.12 + 6.0 * pow (rank, 7.0), 0.50 + 0.45 * rank + 5.0 * pow (rank, 26.0), veil);
    fade *= mix (1.0, falloff (0.5, 0.92, p.pos.y), u.shape.x + u.shape.z);
    fade *= mix (1.0, p.aux.z * p.aux.z, veil);
    size *= mix (0.85 + 0.5 * pow (rank, 6.0), 1.0, veil);
    // In front of and behind the plane that is sharp, a grain of the veil becomes softer with the same light.
    // Only a little in the wide shot: the figures have depth, and their grains are meant to stay grains. Near
    // a fold the depth is shallow. A grain in front of the sharp plane is a little brighter and behind it
    // light is lost: so depth reads as depth. This is measured against the sharp plane, not against the eye:
    // when the camera comes near, the fold it looks at keeps its light and does not burn out.
    const float blur = 1.0 + veil * u.focus.y * abs (out.position.w - u.focus.x);
    size *= blur;
    const float depth = max (out.position.w, 0.45), behind = max (out.position.w - u.focus.x, 0.0);
    const float before = u.focus.x / depth;
    const float nearer = mix (1.0, clamp (before * before, 0.45, 1.5) * mix (1.0, 0.5, u.focus.w), veil) / (1.0 + veil * u.focus.z * behind * behind);
    float power = heat * heat * fade * bright * u.eye.w * mix (1.0, 3.2, veil) * nearer / (blur * blur);
    if (size < 0.9) { power *= size * size / 0.81; size = 0.9; }          // too small for a pixel: dimmer, not gone
    out.size = min (size * 3.2, 96.0);
    out.light = tint (u.sound3.w, heat, p.aux.y) * power * (1.0 - u.shape.z);
    return out;
}

fragment float4 pointFragment (PointOut in [[stage_in]], float2 at [[point_coord]])
{
    const float2 d = (at - 0.5) * 2.0;
    const float dd = dot (d, d);
    const float core = exp (-dd * 11.0) + 0.025 * exp (-dd * 3.0);     // a grain with a hard core, hardly any skirt
    return float4 (in.light * core, 0.0);
}

// ---- full picture passes ----
struct Quad { float4 position [[position]]; float2 uv; };

vertex Quad quadVertex (uint vid [[vertex_id]])
{
    const float2 p = float2 (float ((vid << 1) & 2), float (vid & 2));
    Quad out;
    out.position = float4 (p * 2.0 - 1.0, 0.0, 1.0);
    out.uv = float2 (p.x, 1.0 - p.y);
    return out;
}

fragment float4 fadeFragment (Quad in [[stage_in]]) { return float4 (0.0); }

fragment float4 downFragment (Quad in [[stage_in]], texture2d<float> source [[texture (0)]])
{
    constexpr sampler s (filter::linear, address::clamp_to_edge);
    const float2 o = 1.0 / float2 (source.get_width(), source.get_height());
    float4 sum = source.sample (s, in.uv) * 4.0;
    sum += source.sample (s, in.uv + float2 (-o.x, -o.y));
    sum += source.sample (s, in.uv + float2 (o.x, -o.y));
    sum += source.sample (s, in.uv + float2 (-o.x, o.y));
    sum += source.sample (s, in.uv + float2 (o.x, o.y));
    return sum / 8.0;
}

fragment float4 upFragment (Quad in [[stage_in]], texture2d<float> source [[texture (0)]])
{
    constexpr sampler s (filter::linear, address::clamp_to_edge);
    const float2 o = 0.5 / float2 (source.get_width(), source.get_height());
    float4 sum = source.sample (s, in.uv + float2 (-2.0 * o.x, 0.0));
    sum += source.sample (s, in.uv + float2 (-o.x, o.y)) * 2.0;
    sum += source.sample (s, in.uv + float2 (0.0, 2.0 * o.y));
    sum += source.sample (s, in.uv + float2 (o.x, o.y)) * 2.0;
    sum += source.sample (s, in.uv + float2 (2.0 * o.x, 0.0));
    sum += source.sample (s, in.uv + float2 (o.x, -o.y)) * 2.0;
    sum += source.sample (s, in.uv + float2 (0.0, -2.0 * o.y));
    sum += source.sample (s, in.uv + float2 (-o.x, -o.y)) * 2.0;
    return sum / 12.0;
}

// ---- the liquid of the ferro form: one dark mass in a round cell in front of a lit pane ----
constant float ferroIso = 0.8;          // where the summed parcels count as liquid
constant float ferroDish = 0.86;        // radius of the cell, the picture is 2 high

struct BlobOut { float4 position [[position]]; float2 at; };

vertex BlobOut blobVertex (uint vid [[vertex_id]], uint iid [[instance_id]],
                           const device float4* parcels [[buffer (0)]],
                           constant Uniforms& u [[buffer (1)]])
{
    const float2 corner = float2 (float (vid & 1), float (vid >> 1)) * 2.0 - 1.0;
    const float2 p = parcels[iid].xy + corner * parcels[iid].z;
    BlobOut out;
    out.position = float4 (p.x / u.plate.x, p.y, 0.0, 1.0);
    out.at = corner;
    return out;
}

fragment float4 blobFragment (BlobOut in [[stage_in]])
{
    const float q = 1.0 - min (1.0, dot (in.at, in.at));
    return float4 (q * q * q);
}

// The light of the pane in the chosen colours, turning slowly. A hard driven filter warms one side.
static float3 paneLight (float2 p, constant Uniforms& u)
{
    const float g = clamp (0.5 + 0.62 * dot (p, float2 (cos (u.plate.y), sin (u.plate.y))), 0.0, 1.0);
    float3 first = float3 (1.0, 0.36, 0.70), second = float3 (0.60, 0.40, 1.0), third = float3 (0.18, 0.55, 1.0);      // dusk
    if (u.sound3.w < 0.5)      { first = float3 (1.0, 0.56, 0.18); second = float3 (1.0, 0.30, 0.07); third = float3 (0.72, 0.09, 0.05); }   // tube
    else if (u.sound3.w > 2.5) { first = float3 (1.0, 0.95, 0.90); second = float3 (0.72, 0.78, 0.92); third = float3 (0.42, 0.50, 0.70); }  // silver
    else if (u.sound3.w > 1.5) { first = float3 (0.50, 1.0, 0.32); second = float3 (0.05, 0.85, 0.75); third = float3 (0.10, 0.35, 1.0); }   // aurora
    float3 c = g < 0.5 ? mix (first, second, g * 2.0) : mix (second, third, g * 2.0 - 1.0);
    return mix (c, float3 (1.0, 0.55, 0.22), 0.55 * u.plate.w * (1.0 - g));
}

// How much liquid lies at a place. Where the field of the magnets is strong, pointed teeth stand on the rim:
// they point away from the middle magnet and differ in length. The open pane stays clean.
static float massAt (float2 uv, texture2d<float> mass, constant Uniforms& u)
{
    constexpr sampler s (filter::linear, address::clamp_to_edge);
    const float d = mass.sample (s, uv).r;
    const float2 p = float2 ((uv.x - 0.5) * 2.0 * u.plate.x, (0.5 - uv.y) * 2.0);
    float field = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        const float away = length (p - u.poles[i].xy) / max (u.poles[i].w, 0.05);
        field += u.poles[i].z * 2.598 * away / pow (1.0 + away * away, 1.5);
    }
    const float2 from = p - u.poles[0].xy;
    const float far = length (from);
    const float strong = smoothstep (0.50, 1.10, field);
    if (strong <= 0.0 || far < 0.06) return d;
    // the rim is read a little further in where a tooth stands: that moves it outward by the length of the tooth
    const float around = atan2 (from.y, from.x) * (52.0 / 6.2832);
    const float rounded = sin (3.14159265 * fract (around));
    const float tooth = rounded * rounded;        // squared once more below: a tooth without a kink at its foot or its tip
    const float tall = 0.35 + 0.65 * fract (sin (floor (around) * 12.9898) * 43758.5453);
    const float nearRim = 1.0 - smoothstep (ferroIso + 0.1, ferroIso + 1.1, d);       // deep inside the surface stays smooth
    const float2 inward = from / far * (0.034 * strong * tall * tooth * tooth * nearRim);
    const float2 q = p - inward;
    return mass.sample (s, float2 (q.x / (2.0 * u.plate.x) + 0.5, 0.5 - q.y * 0.5)).r;
}

static float3 ferroPicture (float2 uv, texture2d<float> mass, constant Uniforms& u)
{
    const float2 p = float2 ((uv.x - 0.5) * 2.0 * u.plate.x, (0.5 - uv.y) * 2.0);
    const float r = length (p) / ferroDish;
    const float bright = u.plate.z;

    // the lit pane behind the cell, the dark housing around it, a rim that catches a little light
    float3 pane = paneLight (p, u) * bright * (1.0 - 0.20 * r * r);
    pane *= 1.0 - 0.5 * smoothstep (0.88, 1.0, r);
    const float3 housing = float3 (0.034, 0.033, 0.040) * (1.0 - 0.5 * length (uv - 0.5))
                         + paneLight (p * 0.5, u) * bright * 0.14 * exp (-max (r - 1.0, 0.0) * 4.5);
    const float inside = falloff (0.996, 1.004, r);
    float3 c = mix (housing, pane, inside);
    const float2 outward = p / max (length (p), 1.0e-4);
    c += float3 (0.9, 0.92, 1.0) * 0.16 * exp (-pow ((r - 1.014) / 0.009, 2.0)) * (0.35 + 0.65 * max (0.0, dot (outward, float2 (-0.6, 0.8))));

    const float d = massAt (uv, mass, u);
    const float2 e = float2 (2.0 / float (mass.get_width()), 2.0 / float (mass.get_height()));
    const float dx = massAt (uv + float2 (e.x, 0.0), mass, u) - massAt (uv - float2 (e.x, 0.0), mass, u);
    const float dy = massAt (uv - float2 (0.0, e.y), mass, u) - massAt (uv + float2 (0.0, e.y), mass, u);
    constexpr sampler plain (filter::linear, address::clamp_to_edge);
    c *= 1.0 - 0.28 * smoothstep (0.05, ferroIso, mass.sample (plain, uv).r) * inside;      // the mass shades the pane around it

    const float edge = max (fwidth (d) * 0.8, 0.03);
    // the liquid ends at the wall of the cell, also where a soft disc or a tooth would reach across it
    const float cover = smoothstep (ferroIso - edge, ferroIso + edge, d) * inside;
    if (cover <= 0.0) return c;

    // A dome that is steep at the rim and flat in the middle, with a slow swell on it: its normal decides
    // what the black gloss mirrors.
    const float steep = 1.1 * exp (-max (d - ferroIso, 0.0) * 1.1);
    const float2 slope = float2 (dx, dy) / (4.0 * e.y) * steep * 0.045;
    const float t = u.time.x;
    const float2 swell = 0.11 * float2 (sin (p.y * 11.0 + t * 0.5 + 2.0 * sin (p.x * 5.0 - t * 0.3)),
                                         cos (p.x * 9.0 - t * 0.4 + 2.0 * sin (p.y * 6.0 + t * 0.2)));
    const float3 n = normalize (float3 (-slope + swell, 1.0));
    const float3 mirror = float3 (2.0 * n.z * n.xy, 2.0 * n.z * n.z - 1.0);
    float3 body = float3 (0.012, 0.012, 0.028) + paneLight (p + n.xy * 0.6, u) * bright * (0.035 + 0.5 * dot (swell, swell) / 0.0242 * 0.07);
    const float key = falloff (0.08, 0.30, length ((mirror.xy - float2 (-0.24, 0.28)) * float2 (1.0, 1.6)));
    const float strip = falloff (0.02, 0.08, abs (mirror.y + 0.52)) * falloff (0.22, 0.5, abs (mirror.x - 0.32));
    body += float3 (0.90, 0.94, 1.0) * (key * 0.80 + strip * 0.30);
    // towards its rim the liquid mirrors the lit pane
    body += paneLight (p + n.xy * 0.3, u) * bright * pow (1.0 - n.z, 2.5) * 0.85;
    return mix (c, body, cover);
}

fragment float4 composeFragment (Quad in [[stage_in]],
                                 texture2d<float> direct [[texture (0)]],
                                 texture2d<float> bloom [[texture (1)]],
                                 texture2d<float> mass [[texture (2)]],
                                 constant Uniforms& u [[buffer (1)]])
{
    constexpr sampler s (filter::linear, address::clamp_to_edge);
    const float2 centred = in.uv - 0.5;
    float3 c = float3 (0.0040, 0.0024, 0.0016) * max (0.0, 1.0 - 2.2 * dot (centred, centred));     // a dark warm room
    // Light adds up before the eye compresses it: tight cores from the particles, the halos from the blurred copies.
    c += direct.sample (s, in.uv).rgb + bloom.sample (s, in.uv).rgb * 0.20;
    const float luma = dot (c, float3 (0.25, 0.60, 0.15));
    const float mapped = 1.0 - exp (-luma * u.screen.w);
    c = c * (mapped / max (luma, 1.0e-5));
    c = mix (c, float3 (mapped), smoothstep (0.8, 1.0, mapped) * 0.3);
    c *= 1.0 - 0.42 * pow (length (centred) * 1.3, 2.4);
    const float2 pixel = in.uv * u.screen.xy;
    const float grain = fract (sin (dot (floor (pixel) + fract (u.time.x) * 61.0, float2 (12.9898, 78.233))) * 43758.5453) - 0.5;
    c = pow (max (c, 0.0), float3 (1.0 / 2.2));
    // the liquid has its own light and is not part of the glow: it comes in over the finished picture
    if (u.shape.z > 0.002)
        c = mix (c, ferroPicture (in.uv, mass, u), smoothstep (0.0, 1.0, u.shape.z));
    return float4 (saturate (c + grain * 0.006), 1.0);
}
)METAL";

simd_float4x4 perspective (float fovY, float aspect, float nearZ, float farZ)
{
    const float y = 1.0f / std::tan (fovY * 0.5f), x = y / aspect, z = farZ / (nearZ - farZ);
    return simd_matrix (simd_make_float4 (x, 0, 0, 0), simd_make_float4 (0, y, 0, 0),
                        simd_make_float4 (0, 0, z, -1), simd_make_float4 (0, 0, z * nearZ, 0));
}

simd_float4x4 lookAt (simd_float3 eye, simd_float3 centre)
{
    const simd_float3 z = simd_normalize (eye - centre), x = simd_normalize (simd_cross (simd_make_float3 (0, 1, 0), z)),
                      y = simd_cross (z, x);
    return simd_matrix (simd_make_float4 (x.x, y.x, z.x, 0), simd_make_float4 (x.y, y.y, z.y, 0),
                        simd_make_float4 (x.z, y.z, z.z, 0),
                        simd_make_float4 (-simd_dot (x, eye), -simd_dot (y, eye), -simd_dot (z, eye), 1));
}

constexpr int bloomLevels = 5;
constexpr float fieldOfView = 0.66f;                 // radians, vertical
constexpr long long maxPixels = 3700000;             // the picture is scaled by the view, not rendered larger than this
}

struct Field::Impl
{
    int count = 0;
    uint32_t seed = 1;
    std::atomic<bool> isReady { false }, hasFailed { false }, noDevice { false }, abandon { false }, clearTrail { true };
    std::mutex problemLock;
    std::string problem;
    std::thread setup;

    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLComputePipelineState> simulate;
    id<MTLRenderPipelineState> points, fade, down, up, compose, blobs;
    id<MTLBuffer> particles, parcels;
    id<MTLTexture> light, result, mass;
    ferro::Fluid fluid { false };       // laid out only: it settles on the setup thread (scatter), not where this object is made
    id<MTLTexture> bloom[bloomLevels];
    int width = 0, height = 0;

    // state of the picture between frames (only touched by the caller's thread)
    float weights[numForms] { 1.0f, 0.0f, 0.0f };
    bool weightsSet = false;
    double flow = 0.0;
    float lastFlux = 0.0f, lastEvent = 0.0f, paneBright = 0.5f;
    veil::Conductor conductor;              // the long course of the veil: its figure, how far it comes apart, the camera
    double kickQuiet = 0.0;

    veil::Ear ear;                          // what is heard, eased for what moves and for what glows

    // the picture on its way (only touched by the caller's thread)
    id<MTLCommandBuffer> pending;
    id<MTLTexture> pendingFrom;
    int pendingWidth = 0, pendingHeight = 0;
    double gpuMs = 0.0;

    // Any problem ends the picture for this object. The first one is the one that is reported.
    void fail (NSError* error, const char* what)
    {
        const std::lock_guard<std::mutex> lock (problemLock);
        if (hasFailed.load()) return;
        problem = what;
        if (error != nil) problem += std::string (": ") + error.localizedDescription.UTF8String;
        hasFailed.store (true);
    }

    id<MTLRenderPipelineState> pipeline (id<MTLLibrary> library, NSString* vertex, NSString* fragment,
                                         MTLPixelFormat format, int blend)
    {
        if (abandon.load() || hasFailed.load()) return nil;
        auto* d = [MTLRenderPipelineDescriptor new];
        d.vertexFunction = [library newFunctionWithName:vertex];
        d.fragmentFunction = [library newFunctionWithName:fragment];
        auto* a = d.colorAttachments[0];
        a.pixelFormat = format;
        if (blend != 0)
        {
            a.blendingEnabled = YES;
            a.rgbBlendOperation = a.alphaBlendOperation = MTLBlendOperationAdd;
            // 1: light adds up, 2: what is there fades by the blend colour, 3: adds up weighted by the blend colour
            a.sourceRGBBlendFactor = a.sourceAlphaBlendFactor = blend == 1 ? MTLBlendFactorOne : blend == 2 ? MTLBlendFactorZero : MTLBlendFactorBlendColor;
            a.destinationRGBBlendFactor = a.destinationAlphaBlendFactor = blend == 2 ? MTLBlendFactorBlendColor : MTLBlendFactorOne;
        }
        NSError* error = nil;
        id<MTLRenderPipelineState> state = [device newRenderPipelineStateWithDescriptor:d error:&error];
        if (state == nil) fail (error, "pipeline");
        return state;
    }

    void build()
    {
        @autoreleasepool
        {
            device = MTLCreateSystemDefaultDevice();
            if (device == nil) { noDevice.store (true); fail (nil, "no Metal device"); return; }
            queue = [device newCommandQueue];
            if (queue == nil) { fail (nil, "command queue"); return; }
            if (abandon.load()) return;
            NSError* error = nil;
            id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:shaderSource] options:nil error:&error];
            if (library == nil) { fail (error, "shader"); return; }
            if (abandon.load()) return;
            simulate = [device newComputePipelineStateWithFunction:[library newFunctionWithName:@"simulate"] error:&error];
            if (simulate == nil) { fail (error, "simulation"); return; }
            const auto hdr = MTLPixelFormatRGBA16Float;
            points = pipeline (library, @"pointVertex", @"pointFragment", hdr, 1);
            fade = pipeline (library, @"quadVertex", @"fadeFragment", hdr, 2);
            down = pipeline (library, @"quadVertex", @"downFragment", hdr, 0);
            up = pipeline (library, @"quadVertex", @"upFragment", hdr, 3);
            compose = pipeline (library, @"quadVertex", @"composeFragment", MTLPixelFormatBGRA8Unorm, 0);
            blobs = pipeline (library, @"blobVertex", @"blobFragment", MTLPixelFormatR16Float, 1);
            if (hasFailed.load() || abandon.load()) return;
            particles = [device newBufferWithLength:sizeof (Particle) * (size_t) count options:MTLResourceStorageModeShared];
            parcels = [device newBufferWithLength:sizeof (simd_float4) * (size_t) ferro::Fluid::count options:MTLResourceStorageModeShared];
            if (particles == nil || parcels == nil) { fail (nil, "particle buffer"); return; }
            scatter();
            isReady.store (true);
        }
    }

    void scatter()
    {
        std::mt19937 rng (seed);
        std::uniform_real_distribution<float> unit (0.0f, 1.0f);
        auto* p = static_cast<Particle*> (particles.contents);
        for (int i = 0; i < count; ++i)
        {
            p[i].pos = simd_make_float4 ((unit (rng) * 2 - 1) * 1.4f, (unit (rng) * 2 - 1) * 0.8f, (unit (rng) * 2 - 1) * 0.8f, unit (rng));
            p[i].vel = simd_make_float4 (0, 0, 0, unit (rng));
            p[i].aux = simd_make_float4 (0, 0, 0, 0);
        }
        clearTrail.store (true);
        weightsSet = false;
        flow = 0.0;
        ear = {};
        lastFlux = lastEvent = 0.0f;
        paneBright = 0.5f;
        conductor.reset (seed);
        kickQuiet = 0.0;
        fluid.reset (seed);          // two seconds of settling: here on the setup thread, never on the one that paints
        showFluid();
    }

    // The liquid as it stands, for the pass that draws it.
    void showFluid()
    {
        auto* out = static_cast<simd_float4*> (parcels.contents);
        const auto& points = fluid.points();
        for (int i = 0; i < ferro::Fluid::count; ++i)
            out[i] = simd_make_float4 (points[(size_t) i * 2], points[(size_t) i * 2 + 1], ferro::Fluid::spacing * 2.1f, 0.0f);
    }

    id<MTLTexture> texture (int w, int h, MTLPixelFormat format, bool readable)
    {
        auto* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:(NSUInteger) w height:(NSUInteger) h mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        d.storageMode = readable ? MTLStorageModeShared : MTLStorageModePrivate;
        if (readable) d.allowGPUOptimizedContents = NO;     // read back in every picture: no packed layout to undo first
        return [device newTextureWithDescriptor:d];
    }

    bool resize (int w, int h, bool nativeVideo)
    {
        // Every side between 64 and 16384 points (the largest texture of the graphics card), then the whole
        // within the limit, rounded down to even numbers: with these sides no rounding can lift the product
        // above the limit again. A request that is narrower or longer than that loses its proportions.
        w = std::clamp (w, 64, 16384);
        h = std::clamp (h, 64, 16384);
        const auto limit = nativeVideo ? 3840LL * 2160 : maxPixels;
        const double scale = std::min (1.0, std::sqrt ((double) limit / ((double) w * (double) h)));
        w = (int) std::floor (w * scale) & ~1;
        h = (int) std::floor (h * scale) & ~1;
        if (w == width && h == height && light != nil) return true;
        // All of the new size or nothing: a half built set must not pass for a finished one the next time.
        id<MTLTexture> newLight = texture (w, h, MTLPixelFormatRGBA16Float, false);
        id<MTLTexture> newResult = texture (w, h, MTLPixelFormatBGRA8Unorm, true);
        id<MTLTexture> newMass = texture (std::max (1, w / 2), std::max (1, h / 2), MTLPixelFormatR16Float, false);
        id<MTLTexture> newBloom[bloomLevels];
        bool ok = newLight != nil && newResult != nil && newMass != nil;
        for (int i = 0; i < bloomLevels; ++i)
        {
            newBloom[i] = texture (std::max (1, w >> (i + 1)), std::max (1, h >> (i + 1)), MTLPixelFormatRGBA16Float, false);
            ok = ok && newBloom[i] != nil;
        }
        if (! ok) { fail (nil, "textures"); return false; }
        width = w;
        height = h;
        light = newLight;
        result = newResult;
        mass = newMass;
        for (int i = 0; i < bloomLevels; ++i) bloom[i] = newBloom[i];
        clearTrail.store (true);
        return true;
    }

    Uniforms prepare (const Frame& f)
    {
        const float dt = std::isfinite (f.dt) ? std::clamp (f.dt, 0.0f, 0.1f) : 0.0f;
        // Whatever arrives, the picture gets numbers between 0 and 1: one stray value must not blacken it for good.
        const auto unit = [] (float v) { return std::isfinite (v) ? std::clamp (v, 0.0f, 1.0f) : 0.0f; };
        Drive d = f.drive;
        for (float* v : { &d.level, &d.bass, &d.mid, &d.high, &d.flux, &d.motion, &d.centroid, &d.width, &d.event, &d.heat, &d.tail }) *v = unit (*v);
        for (auto& band : d.bands) band = unit (band);
        const float pointerX = std::isfinite (f.pointerX) ? std::clamp (f.pointerX, -1.0f, 1.0f) : 0.0f,
                    pointerY = std::isfinite (f.pointerY) ? std::clamp (f.pointerY, -1.0f, 1.0f) : 0.0f;
        const double seconds = std::isfinite (f.seconds) ? f.seconds : 0.0;

        // A change of form flows: the forces blend over one to two seconds.
        for (int i = 0; i < numForms; ++i)
        {
            const float target = (int) f.form == i ? 1.0f : 0.0f;
            weights[i] = weightsSet ? weights[i] + (target - weights[i]) * (1.0f - std::exp (-dt / 0.7f)) : target;
            if (std::abs (weights[i] - target) < 1.0e-3f) weights[i] = target;
        }
        weightsSet = true;

        // The picture moves on eased copies of what is heard (see veil::Ear). They follow the time that
        // has really passed: with few pictures a second the grains move on a tenth of a second at most, but
        // what was heard meanwhile is not held back.
        // A long time is taken in steps of a twentieth of a second at most: the two stages of the easing
        // then run the curve they run with thirty pictures a second.
        const float passed = std::isfinite (f.elapsed) && f.elapsed > dt ? std::min (f.elapsed, 1.0f) : dt;
        const int hearings = std::max (1, (int) std::ceil (passed / 0.05f - 1.0e-4f));
        for (int i = 0; i < hearings; ++i) ear.hear (d, passed / (float) hearings);
        const Drive& m = ear.moving;            // for what moves
        const float litLevel = ear.litLevel, warmth = ear.warmth, onset = ear.onset, happening = ear.happening;
        const auto& lit = ear.lit;
        flow += dt * (0.35 + 0.5 * m.level + 0.4 * m.motion);

        const float aspect = (float) width / (float) height;

        // The liquid of the third form. An onset throws drops off it, a held high value does not do so in
        // every picture. While another form shows, the liquid rests where it is.
        float kick = 0.0f;
        if (dt > 0.0f)          // a picture without a time step must not use up an onset: the liquid would never get it
        {
            kickQuiet += dt;
            // Only a real onset counts: the flutter of a standing sound reaches a third of the range now and then.
            if (kickQuiet > 0.35 && ((d.flux > 0.55f && lastFlux <= 0.55f) || (d.event > 0.5f && lastEvent <= 0.5f)))
            {
                kick = std::max (d.flux, d.event);
                kickQuiet = 0.0;
            }
            lastFlux = d.flux;
            lastEvent = d.event;
        }
        const auto range = [&m] (int from, int to) {
            float sum = 0.0f;
            for (int i = from; i < to; ++i) sum += m.bands[(size_t) i];
            return sum / (float) (to - from);
        };
        ferro::Magnet magnet = ferro::magnetFor (m.level, m.bass, range (6, 12), range (12, 18), range (18, 24), m.motion, seconds);
        magnet.kick = kick;
        magnet.pointerX = pointerX * aspect;
        magnet.pointerY = pointerY;
        magnet.pointerPull = unit (f.pointerPull);
        if (weights[2] > 0.0f)
        {
            fluid.advance (dt, magnet);         // a time step of nothing moves nothing, the picture is drawn all the same
            showFluid();
        }
        paneBright += ((0.50f + 0.50f * litLevel) - paneBright) * (1.0f - std::exp (-dt / 0.6f));

        // The veil: which figure it shows and when it takes another one, how far it comes apart, where the
        // camera stands, which gesture answers the sound. All of that is decided once for a picture.
        veil::Input heard;
        // the veil decides by the time that has really passed (it takes long times in steps of its own)
        heard.dt = passed;
        heard.seconds = seconds;
        heard.raw = d;
        heard.eased = m;
        heard.onset = onset;
        heard.happening = happening;
        heard.aspect = aspect;
        heard.captured = f.captured && dt > 0.0f;
        heard.padKnown = f.padKnown;
        heard.padX = f.padX;
        heard.padY = f.padY;
        heard.holdFigure = f.figure;
        heard.pairFrom = f.pairFrom;
        heard.pairTo = f.pairTo;
        heard.pairMix = f.pairMix;
        heard.holdApart = f.apart;
        heard.holdSwarm = f.swarm;
        heard.holdNear = f.nearness;
        heard.holdOpening = f.opening;
        heard.holdStrands = f.strands;
        const veil::Score& net = conductor.advance (heard);
        // 0 follows the form: embers glow like a tube, the veil and the pane of the liquid show dusk
        const int chosen = std::clamp (f.colour, 0, numColours - 1);
        const float colours = chosen > 0 ? (float) (chosen - 1) : (f.form == Form::ember ? 0.0f : 1.0f);

        const float sway = 0.22f * (float) std::sin (seconds * 0.07);
        // The embers and the liquid are looked at as before. The veil has a camera of its own, which its
        // conductor moves: a wide shot from a little above (what the veil may reach, folds included, then lies
        // about as far from the upper edge of the picture as from the lower one), and now and then a slow way
        // close to a fold. A change of form takes the camera from the one to the other.
        const float distance = 4.7f, veilShare = weights[1];
        const simd_float3 plainEye = simd_make_float3 (distance * std::sin (sway), 0.12f, distance * std::cos (sway)),
                          plainCentre = simd_make_float3 (0.0f, -0.05f, 0.0f);
        const simd_float3 eye = simd_mix (plainEye, simd_make_float3 (net.eye.x, net.eye.y, net.eye.z), simd_make_float3 (veilShare, veilShare, veilShare)),
                          centre = simd_mix (plainCentre, simd_make_float3 (net.centre.x, net.centre.y, net.centre.z), simd_make_float3 (veilShare, veilShare, veilShare));
        const auto view = lookAt (eye, centre), projection = perspective (fieldOfView, aspect, 0.1f, 30.0f);

        Uniforms u {};
        u.viewProj = simd_mul (projection, view);
        u.invViewProj = simd_inverse (u.viewProj);
        const int steps = dt > 1.0f / 45.0f ? 2 : 1;
        u.time = simd_make_float4 ((float) std::fmod (seconds, 36000.0), dt, (float) steps, (float) std::fmod (flow, 36000.0));
        u.sound = simd_make_float4 (m.level, m.bass, m.mid, m.high);
        u.sound2 = simd_make_float4 (onset, m.motion, d.centroid, m.width);
        u.sound3 = simd_make_float4 (happening, warmth, net.apart, colours);
        u.lit = simd_make_float4 (litLevel, 0.0f, net.reach, net.turn);
        u.shape = simd_make_float4 (weights[0], weights[1], weights[2], (float) count);
        u.middle = simd_make_float4 (net.middle.x, net.middle.y, net.middle.z, 0.0f);
        u.veil = simd_make_float4 ((float) net.from, (float) net.to, net.mix, 0.0f);
        u.fit = simd_make_float4 (net.fit.x, net.fit.y, net.fit.z, 0.0f);
        u.veil2 = simd_make_float4 (net.tension, net.slack, net.spread, net.swarm);
        u.wind = simd_make_float4 (net.wind.x, net.wind.y, net.wind.z, net.gather);
        u.clock = simd_make_float4 (net.flow, net.ripple, net.apart, net.tear);
        u.crystal = simd_make_float4 (net.crystalU, net.crystalV, net.crystalAge, net.crystalRelease);
        u.crystal2 = simd_make_float4 (net.heldFlow, net.heldRate, net.heldRipple, net.heldFold);
        for (int i = 0; i < 2; ++i)
            u.pulse[i] = simd_make_float4 (net.pulses[(size_t) i].row, net.pulses[(size_t) i].at, net.pulses[(size_t) i].strength, net.pulses[(size_t) i].rows);
        u.lead = simd_make_float4 (net.leadU, net.leadV, net.lead, net.folds);
        for (int i = 0; i < 2; ++i)
        {
            const veil::Opening& o = net.openings[(size_t) i];
            u.part[i] = simd_make_float4 (o.u, o.v, o.half, o.open);
            u.part2[i] = simd_make_float4 (o.skew, o.depth, o.wide, 0.0f);
        }
        for (int i = 0; i < 3; ++i)
        {
            const veil::Strand& t = net.strands[(size_t) i];
            u.strand[i] = simd_make_float4 (t.row, t.u, t.half, t.skew);
            u.strand2[i] = simd_make_float4 (t.reach.x, t.reach.y, t.reach.z, t.out);
        }
        // the other forms keep their plane at the distance of the camera and lose no light in the depth
        u.focus = simd_make_float4 (simd_length (plainEye) + (net.focus - simd_length (plainEye)) * veilShare, 0.35f + (net.soft - 0.35f) * veilShare,
                                    net.dim * veilShare, net.nearness * veilShare);

        // The pointer lies on the plane through the middle that faces the camera.
        const simd_float3 forward = simd_normalize (centre - eye), right = simd_normalize (simd_cross (forward, simd_make_float3 (0, 1, 0))),
                          upward = simd_cross (right, forward);
        const float tangent = std::tan (fieldOfView * 0.5f);
        const simd_float3 ray = simd_normalize (forward + right * (pointerX * tangent * aspect) + upward * (pointerY * tangent));
        const simd_float3 where = eye + ray * (simd_dot (centre - eye, forward) / simd_dot (ray, forward));
        u.pointer = simd_make_float4 (where.x, where.y, where.z, unit (f.pointerPull));

        // The trail of light fades by time, not by pictures, and the light of one particle is scaled so that
        // the picture is as bright with 100000 particles as with 400000 and at any picture rate.
        const float pointScale = 0.0032f * (float) height / (2.0f * tangent);
        const float keep = std::exp (-dt / 0.035f);
        const float each = (1.0f - keep) * 0.22f * (320000.0f / (float) count);
        u.screen = simd_make_float4 ((float) width, (float) height, pointScale, 1.7f);
        u.eye = simd_make_float4 (eye.x, eye.y, eye.z, each);
        for (int i = 0; i < 4; ++i)
            u.poles[i] = simd_make_float4 (magnet.poles[(size_t) i].x, magnet.poles[(size_t) i].y,
                                           std::min (1.5f, magnet.poles[(size_t) i].pull / 36.0f), magnet.poles[(size_t) i].reach);
        u.plate = simd_make_float4 (aspect, (float) std::fmod (0.9 + seconds * 0.045, 6.283185307), paneBright, warmth);
        for (int i = 0; i < numBands; ++i) { u.bands[i] = m.bands[(size_t) i]; u.glow[i] = lit[(size_t) i]; }
        trailKeep = keep;
        return u;
    }
    float trailKeep = 0.8f;

    static MTLRenderPassDescriptor* pass (id<MTLTexture> target, bool keep)
    {
        auto* d = [MTLRenderPassDescriptor renderPassDescriptor];
        d.colorAttachments[0].texture = target;
        d.colorAttachments[0].loadAction = keep ? MTLLoadActionLoad : MTLLoadActionClear;
        d.colorAttachments[0].clearColor = MTLClearColorMake (0, 0, 0, 0);
        d.colorAttachments[0].storeAction = MTLStoreActionStore;
        return d;
    }

    id<MTLCommandBuffer> encode (const Frame& f, bool picture)
    {
        if (! resize (f.width, f.height, f.nativeVideo)) return nil;
        const Uniforms u = prepare (f);
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        if (commands == nil) { fail (nil, "command buffer"); return nil; }

        const bool onlyLiquid = weights[2] >= 1.0f;        // nothing of the particles shows: they rest
        if (! onlyLiquid)
        {
            id<MTLComputeCommandEncoder> e = [commands computeCommandEncoder];
            if (e == nil) { fail (nil, "encoder"); return nil; }
            [e setComputePipelineState:simulate];
            [e setBuffer:particles offset:0 atIndex:0];
            [e setBytes:&u length:sizeof (u) atIndex:1];
            const NSUInteger group = std::min<NSUInteger> (simulate.maxTotalThreadsPerThreadgroup, 256);
            [e dispatchThreads:MTLSizeMake ((NSUInteger) count, 1, 1) threadsPerThreadgroup:MTLSizeMake (group, 1, 1)];
            [e endEncoding];
        }
        {
            const bool fresh = clearTrail.exchange (false);
            id<MTLRenderCommandEncoder> e = [commands renderCommandEncoderWithDescriptor:pass (light, ! fresh)];
            if (e == nil) { fail (nil, "encoder"); return nil; }
            if (! fresh)
            {
                [e setRenderPipelineState:fade];
                [e setBlendColorRed:trailKeep green:trailKeep blue:trailKeep alpha:trailKeep];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            }
            if (! onlyLiquid)
            {
                [e setRenderPipelineState:points];
                [e setVertexBuffer:particles offset:0 atIndex:0];
                [e setVertexBytes:&u length:sizeof (u) atIndex:1];
                [e drawPrimitives:MTLPrimitiveTypePoint vertexStart:0 vertexCount:(NSUInteger) count];
            }
            [e endEncoding];
        }
        if (! picture) return commands;

        if (weights[2] > 0.0f)
        {
            // the parcels of the liquid, summed up into one soft field
            id<MTLRenderCommandEncoder> e = [commands renderCommandEncoderWithDescriptor:pass (mass, false)];
            if (e == nil) { fail (nil, "encoder"); return nil; }
            [e setRenderPipelineState:blobs];
            [e setVertexBuffer:parcels offset:0 atIndex:0];
            [e setVertexBytes:&u length:sizeof (u) atIndex:1];
            [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger) ferro::Fluid::count];
            [e endEncoding];
        }

        for (int i = 0; i < bloomLevels; ++i)
        {
            id<MTLRenderCommandEncoder> e = [commands renderCommandEncoderWithDescriptor:pass (bloom[i], false)];
            if (e == nil) { fail (nil, "encoder"); return nil; }
            [e setRenderPipelineState:down];
            [e setFragmentTexture:(i == 0 ? light : bloom[i - 1]) atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [e endEncoding];
        }
        for (int i = bloomLevels - 2; i >= 0; --i)
        {
            // every wider halo is weaker than the one inside it: a tight strong glow and a wide faint one
            id<MTLRenderCommandEncoder> e = [commands renderCommandEncoderWithDescriptor:pass (bloom[i], true)];
            if (e == nil) { fail (nil, "encoder"); return nil; }
            [e setRenderPipelineState:up];
            [e setBlendColorRed:0.62f green:0.62f blue:0.62f alpha:0.62f];
            [e setFragmentTexture:bloom[i + 1] atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [e endEncoding];
        }
        {
            id<MTLRenderCommandEncoder> e = [commands renderCommandEncoderWithDescriptor:pass (result, false)];
            if (e == nil) { fail (nil, "encoder"); return nil; }
            [e setRenderPipelineState:compose];
            [e setFragmentTexture:light atIndex:0];
            [e setFragmentTexture:bloom[0] atIndex:1];
            [e setFragmentTexture:mass atIndex:2];
            [e setFragmentBytes:&u length:sizeof (u) atIndex:1];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [e endEncoding];
        }
        return commands;
    }

    // Copies the finished picture, if there is one. Nobody is called back when the graphics card is done:
    // the caller asks. So no code of this module runs on a thread of the system, and nothing can come back
    // after the plugin is gone.
    bool collect (std::vector<uint8_t>& pixels, int& w, int& h)
    {
        if (pending == nil) return false;
        const MTLCommandBufferStatus status = pending.status;
        if (status != MTLCommandBufferStatusCompleted && status != MTLCommandBufferStatusError) return false;
        id<MTLCommandBuffer> done = pending;
        id<MTLTexture> from = pendingFrom;
        pending = nil;
        pendingFrom = nil;
        if (status == MTLCommandBufferStatusError) { fail (done.error, "frame"); return false; }
        w = pendingWidth;
        h = pendingHeight;
        pixels.resize ((size_t) w * (size_t) h * 4);
        [from getBytes:pixels.data() bytesPerRow:(NSUInteger) w * 4 fromRegion:MTLRegionMake2D (0, 0, (NSUInteger) w, (NSUInteger) h) mipmapLevel:0];
        gpuMs = (done.GPUEndTime - done.GPUStartTime) * 1000.0;
        return true;
    }

    void keep (id<MTLCommandBuffer> commands)
    {
        pending = commands;
        pendingFrom = result;
        pendingWidth = width;
        pendingHeight = height;
    }
};

Field::Field (int particleCount, uint32_t seed, bool waitForSetup) : impl (std::make_shared<Impl>())
{
    impl->count = std::clamp (particleCount, 1000, 2000000);
    impl->seed = seed;
    // Compiling the shaders takes a moment: not on the thread that paints.
    impl->setup = std::thread ([state = impl.get()] { state->build(); });
    if (waitForSetup) impl->setup.join();
}

Field::~Field()
{
    // Nothing of this object outlives it. The setup thread is its own and is joined (it gives up between two
    // steps, a step that is running is waited for), a picture on its way is waited for, and there is no handler
    // that the system could still call when the host has unloaded the plugin. No limit of time is promised here.
    impl->abandon.store (true);
    if (impl->setup.joinable()) impl->setup.join();
    @autoreleasepool
    {
        if (impl->pending != nil) [impl->pending waitUntilCompleted];
        impl->pending = nil;
        impl->pendingFrom = nil;
    }
}

bool Field::ready() const noexcept { return impl->isReady.load() && ! impl->hasFailed.load(); }
bool Field::failed() const noexcept { return impl->hasFailed.load(); }
bool Field::unavailable() const noexcept { return impl->noDevice.load(); }
double Field::lastGpuMs() const noexcept { return impl->gpuMs; }
int Field::particleCount() const noexcept { return impl->count; }
const veil::Conductor& Field::conductor() const noexcept { return impl->conductor; }

std::string Field::failure() const
{
    const std::lock_guard<std::mutex> lock (impl->problemLock);
    return impl->problem;
}

void Field::injectFailure (const char* what) { impl->fail (nil, what); }

bool Field::submit (const Frame& frame)
{
    if (! ready()) return false;
    @autoreleasepool
    {
        if (impl->pending != nil)
        {
            const MTLCommandBufferStatus status = impl->pending.status;
            if (status == MTLCommandBufferStatusError)
            {
                impl->fail (impl->pending.error, "frame");
                impl->pending = nil;
                impl->pendingFrom = nil;
                return false;
            }
            if (status != MTLCommandBufferStatusCompleted) return false;     // a picture on its way: leave this one out
        }
        id<MTLCommandBuffer> commands = impl->encode (frame, true);
        if (commands == nil) return false;
        [commands commit];
        impl->keep (commands);
    }
    return true;
}

bool Field::renderNow (const Frame& frame, int warmUp)
{
    if (! ready()) return false;
    @autoreleasepool
    {
        if (impl->pending != nil)
        {
            // A picture of submit() that was still on its way: its fate counts, a failed one is a failure.
            [impl->pending waitUntilCompleted];
            id<MTLCommandBuffer> before = impl->pending;
            impl->pending = nil;
            impl->pendingFrom = nil;
            if (before.status == MTLCommandBufferStatusError) { impl->fail (before.error, "frame"); return false; }
        }
        Frame f = frame;
        for (int i = warmUp; i >= 0; --i)
        {
            f.seconds = frame.seconds - (double) i * (double) frame.dt;
            id<MTLCommandBuffer> commands = impl->encode (f, i == 0);
            if (commands == nil) return false;
            [commands commit];
            [commands waitUntilCompleted];
            if (commands.status != MTLCommandBufferStatusCompleted) { impl->fail (commands.error, "frame"); return false; }
            impl->gpuMs = (commands.GPUEndTime - commands.GPUStartTime) * 1000.0;
            if (i == 0) impl->keep (commands);
        }
    }
    return true;
}

bool Field::take (std::vector<uint8_t>& pixels, int& width, int& height)
{
    @autoreleasepool { return impl->collect (pixels, width, height); }
}
}
