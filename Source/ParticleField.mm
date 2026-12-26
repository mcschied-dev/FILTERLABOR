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
    simd_float4 lit;        // level eased for what glows, the figure of the veil (0 .. 5), how far the flow has carried it, its turn
    float bands[numBands];  // the spectrum for what moves
    float glow[numBands];   // the spectrum for what glows
    simd_float4 middle;     // where the flow of the veil has carried the middle, which is taken off every grain
};
static_assert (sizeof (Uniforms) == 560, "must match the layout in the shader");
static_assert (offsetof (Uniforms, lit) == 336 && offsetof (Uniforms, bands) == 352 && offsetof (Uniforms, glow) == 448
               && offsetof (Uniforms, middle) == 544, "must match the layout in the shader");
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
// turn lets the threads run round the closed ones.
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

    // Veil: one sheet of threads that takes one figure after the other and flows from each into the next.
    // A slow flow carries the figure along: it draws folds, lobes and tongues out of it, the further the
    // louder and the lower the sound is. Smaller folds swell with the mids. The spectrum lies across the
    // sheet, low on the left and high on the right, and each band ripples the part where it sits. From
    // the right the sheet comes apart: what lies past a wandering front lets go of its place and drifts
    // off as dust. Onsets push the front in.
    // The place is worked out once for a picture, not for each step of it, and not at all while only the
    // embers show: it is by far the dearest part of this kernel.
    const float across = clamp (uv.x * 0.5 + 0.5, 0.0, 1.0) * 23.0;
    const int lower = min (22, int (across));
    const float local = mix (u.bands[lower], u.bands[lower + 1], across - float (lower));
    const float tf = u.time.w * 0.25;
    float3 place = float3 (0.0), fb = float3 (0.0);
    if (w.y > 0.0)
    {
        const int figure = clamp (int (u.lit.y), 0, 4);
        float3 carried = mix (figureAt (figure, uv, u.lit.w), figureAt ((figure + 1) % 5, uv, u.lit.w),
                              smoothstep (0.4, 1.0, fract (u.lit.y)));
        for (int k = 0; k < 6; ++k)
            carried += swirl (carried * 0.95 + float3 (0.0, 0.0, 1.3), tf * 0.7) * (0.085 * u.lit.z);
        // The middle is carried along too and taken off again: the flow shapes the figure, it does not take
        // it out of the picture. What the flow draws out stays in the picture: the tongues bend back at its
        // edge. The picture is as wide as its shape allows, and what comes towards the camera grows, so the
        // depth is held closer. The folds below are laid on top of that. Inside these bounds they are left as
        // they are, and what they add beyond is pressed into a rim of 0.12: with loud mids they would reach
        // up to half a unit past the bounds and out of the picture.
        const float wide = min (2.0, 1.08 * u.plate.x);
        const float3 bounds = float3 (wide, 1.00, 0.9);
        carried = within ((carried - u.middle.xyz) * 0.86, float3 (0.7 * wide, 0.60, 0.5), bounds);
        fb = potential (carried * 1.7 + float3 (3.1, 0.7, 0.0), tf * 1.3);
        const float3 fc = potential (carried * 3.9 + fb * 0.5, tf * 1.9 + u.time.x * 0.15);
        place = within (carried + float3 (0.19, 0.22, 0.36) * fb * (0.20 + 0.90 * mid) + fc * (0.025 + 0.05 * local + 0.02 * high),
                        bounds, bounds + 0.12);
    }
    const float front = 0.80 - 1.30 * u.sound3.z + 0.22 * sin (uv.y * 2.6 + tf * 0.5) + 0.12 * sin (uv.y * 6.1 - tf * 0.8 + 1.7);
    const bool bound = uv.x + (h2 - 0.5) * 0.30 < front;
    bool was = p.aux.w > 0.5;                               // whether the sheet held this grain a step ago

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
        // grains fly: unseen is only unseen once the veil shows alone. (A grain that is lost, further down,
        // is still put back: that is the way out of a broken state, not part of the picture.)
        if (bound && ! was && w.y > 0.98 && distance (pos, place) > 0.5) { pos = place; vel = float3 (0.0); seen = 0.0; }
        was = bound;
        float3 stream;
        if (bound)
            stream = (place - pos) * 3.0;       // with the grip of 12 below: a spring that settles without swinging past
        else
            stream = float3 (0.15 + 0.15 * level, 0.04 + 0.05 * sin (seed * 40.0 + t * 0.2), 0.04 * sin (seed * 71.0)) * (0.6 + 0.8 * h3)
                   + curl (pos * 1.4 + float3 (0.0, 0.0, seed * 2.0), t * 0.12) * (0.045 + 0.055 * mid + 0.10 * onset);

        const float3 want = w.x * ember + w.y * stream;
        const float grip = w.x * 4.0 + w.y * (bound ? 12.0 : 1.2);
        vel += (want - vel) * (1.0 - exp (-grip * dt));

        // Turbulence in the embers. Highs shake single particles.
        const float rough = (0.035 + 0.12 * mid + 0.15 * high * h1 * h1 + 0.15 * event) * w.x;
        vel += curl (pos * 2.1 + float3 (seed * 7.0, 0.0, 0.0), t * 0.18) * rough * dt * 2.4;

        // An onset pushes outwards.
        const float3 out = pos - float3 (axis.x, pos.y, axis.y) * w.x;
        vel += normalize (out + 1.0e-4) * onset * (0.4 + h2) * dt * 5.0 * (w.x + 0.2 * w.y);

        // The pointer stirs: it pulls and turns what is near.
        const float3 to = u.pointer.xyz - pos;
        const float reach = u.pointer.w / (0.06 + 3.0 * dot (to, to));
        vel += (to * 1.3 + cross (float3 (0.0, 0.0, 1.0), to) * 2.2) * reach * dt * 6.0;

        pos += vel * dt;
        // An ember lives and is born again at the foot. A grain of the veil stays while it holds its place
        // and fades once it has let go.
        if (w.y > 0.5) life = bound ? 0.5 : life - dt * (0.08 + 0.12 * h3);
        else life -= dt * (0.05 + 0.08 * h2);
        held = bound;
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
        const float glow = 0.20 + 0.24 * w.y + 0.32 * u.lit.x + 0.50 * band * (0.4 + 0.6 * h1) + 0.05 * min (length (vel), 3.0)
                         + 0.35 * u.sound3.y + 0.3 * onset;
        heat += (glow - heat) * (1.0 - exp (-dt / (glow > heat ? 0.28 : 0.8)));
    }

    particles[id].pos = float4 (pos, life);
    particles[id].vel = float4 (vel, seed);
    // What has let go fades with its life at once, what comes back comes up over a third of a second.
    const float shows = (w.y > 0.5 && ! held) ? clamp (life * 2.0, 0.0, 1.0) : 1.0;
    seen = shows < seen ? shows : seen + (shows - seen) * (1.0 - exp (-u.time.y / 0.3));
    particles[id].aux = float4 (heat, tone, seen, was ? 1.0 : 0.0);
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
    // In front of and behind the plane the camera looks at, a grain of the veil becomes a little softer with the
    // same light. Only a little: the figures have depth, and their grains are meant to stay grains.
    const float blur = 1.0 + veil * 0.35 * abs (out.position.w - length (u.eye.xyz));
    size *= blur;
    float power = heat * heat * fade * bright * u.eye.w * mix (1.0, 3.2, veil) / (blur * blur);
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
    float lastFlux = 0.0f, lastEvent = 0.0f, paneBright = 0.5f, apart = 0.12f;
    double figure = 0.25, turn = 0.0;       // which figure the veil shows (0 .. 5, the fraction is the way to the next), how far its threads have run round
    float reach = 0.45f;                    // how far the flow has carried the figure
    double kickQuiet = 0.0;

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
    // What is heard, eased: slowly for what moves (level, bass, mid, high, motion, width, the bands), more
    // quickly for what glows (level, heat of the filter, the bands).
    Eased moving[6], glowing[2], bandMoving[numBands], bandGlowing[numBands];
    float onset = 0.0f, happening = 0.0f;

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
        for (auto& e : moving) e = {};
        for (auto& e : glowing) e = {};
        for (auto& e : bandMoving) e = {};
        for (auto& e : bandGlowing) e = {};
        onset = happening = 0.0f;
        lastFlux = lastEvent = 0.0f;
        paneBright = 0.5f;
        apart = 0.12f;
        figure = 0.25;
        turn = 0.0;
        reach = 0.45f;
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

    bool resize (int w, int h)
    {
        // Every side between 64 and 16384 points (the largest texture of the graphics card), then the whole
        // within the limit, rounded down to even numbers: with these sides no rounding can lift the product
        // above the limit again. A request that is narrower or longer than that loses its proportions.
        w = std::clamp (w, 64, 16384);
        h = std::clamp (h, 64, 16384);
        const double scale = std::min (1.0, std::sqrt ((double) maxPixels / ((double) w * (double) h)));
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
        for (float* v : { &d.level, &d.bass, &d.mid, &d.high, &d.flux, &d.motion, &d.centroid, &d.width, &d.event, &d.heat }) *v = unit (*v);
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

        // The picture moves on eased copies of what is heard. Where something stands and how fast it turns
        // follows within a good second, the light within a third of one: a beat or a flutter of the sound
        // does not shake the picture, it shows as a slow swell.
        const float body = 0.45f, shine = 0.13f;
        Drive m = d;            // for what moves
        m.level = moving[0].follow (d.level, dt, body);
        m.bass = moving[1].follow (d.bass, dt, body);
        m.mid = moving[2].follow (d.mid, dt, body);
        m.high = moving[3].follow (d.high, dt, body);
        m.motion = moving[4].follow (d.motion, dt, body);
        m.width = moving[5].follow (d.width, dt, body);
        const float litLevel = glowing[0].follow (d.level, dt, shine), warmth = glowing[1].follow (d.heat, dt, shine);
        std::array<float, numBands> lit {};
        for (int i = 0; i < numBands; ++i)
        {
            m.bands[(size_t) i] = bandMoving[i].follow (d.bands[(size_t) i], dt, body);
            lit[(size_t) i] = bandGlowing[i].follow (d.bands[(size_t) i], dt, shine);
        }
        // A standing sound flutters a little in its onsets all the time: only what stands out of that counts
        // as one, and it comes in over a fifth of a second and goes over most of one.
        const float hit = unit ((d.flux - 0.22f) / 0.6f);
        onset += (hit - onset) * (1.0f - std::exp (-dt / (hit > onset ? 0.18f : 0.7f)));
        happening += (d.event - happening) * (1.0f - std::exp (-dt / (d.event > happening ? 0.25f : 0.9f)));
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

        // How far the veil has come apart: a little at rest, slowly more and less, and an onset opens it
        // over half a second. It closes again over a few seconds.
        const float tear = std::clamp (0.12f + 0.10f * (float) std::sin (seconds * 0.13) + 0.60f * std::max (onset, happening) + 0.10f * m.high, 0.0f, 1.0f);
        apart += (tear - apart) * (1.0f - std::exp (-dt / (tear > apart ? 0.45f : 2.5f)));
        // The figure of the veil wanders: it holds one for some seconds and flows into the next over about
        // ten, a little quicker while the sound moves. The flow carries it further out the louder
        // and the lower the sound is, and an onset or an event in the recordings adds to that for a while.
        if (f.figure >= 0.0f && std::isfinite (f.figure)) figure = std::fmod ((double) f.figure, 5.0);
        else figure = std::fmod (figure + dt * (0.8 + 0.3 * m.level + 0.5 * m.motion) / 17.0, 5.0);
        turn = std::fmod (turn + dt * (0.025 + 0.035 * m.level + 0.05 * m.motion), 2.0 * 3.14159265358979);
        const float far = std::clamp (0.25f + 0.18f * (float) std::sin (seconds * 0.11) + 0.45f * m.bass + 0.25f * m.level
                                      + 0.25f * std::max (onset, happening), 0.0f, 1.0f);
        reach += (far - reach) * (1.0f - std::exp (-dt / (far > reach ? 1.3f : 2.6f)));
        // 0 follows the form: embers glow like a tube, the veil and the pane of the liquid show dusk
        const int chosen = std::clamp (f.colour, 0, numColours - 1);
        const float colours = chosen > 0 ? (float) (chosen - 1) : (f.form == Form::ember ? 0.0f : 1.0f);

        const float sway = 0.22f * (float) std::sin (seconds * 0.07);
        // The veil is looked at from a little above. What it may reach, folds included, then lies about as far
        // from the upper edge of the picture as from the lower one, at this distance and these two heights.
        const float distance = 4.7f;
        const simd_float3 eye = simd_make_float3 (distance * std::sin (sway), 0.12f + 0.25f * weights[1], distance * std::cos (sway)),
                          centre = simd_make_float3 (0.0f, -0.05f - 0.03f * weights[1], 0.0f);
        const auto view = lookAt (eye, centre), projection = perspective (fieldOfView, aspect, 0.1f, 30.0f);

        Uniforms u {};
        u.viewProj = simd_mul (projection, view);
        u.invViewProj = simd_inverse (u.viewProj);
        const int steps = dt > 1.0f / 45.0f ? 2 : 1;
        u.time = simd_make_float4 ((float) std::fmod (seconds, 36000.0), dt, (float) steps, (float) std::fmod (flow, 36000.0));
        u.sound = simd_make_float4 (m.level, m.bass, m.mid, m.high);
        u.sound2 = simd_make_float4 (onset, m.motion, d.centroid, m.width);
        u.sound3 = simd_make_float4 (happening, warmth, apart, colours);
        // As a float the figure may round up to the end of the round: that is its beginning, not the last figure once more.
        const float shown = (float) figure;
        u.lit = simd_make_float4 (litLevel, shown < 5.0f ? shown : 0.0f, reach, (float) turn);
        u.shape = simd_make_float4 (weights[0], weights[1], weights[2], (float) count);
        // The flow carries the middle of the veil along with every grain. Where it ends up is the same for
        // all of them, so it is worked out here once, with the steps of the kernel.
        {
            const float tv = u.time.w * 0.25f * 0.7f, step = 0.085f * reach;
            float x = 0.0f, y = 0.0f, z = 0.0f;
            for (int k = 0; k < 6; ++k)
            {
                const float px = x * 0.95f, py = y * 0.95f, pz = z * 0.95f + 1.3f;
                const float sx = 1.50f * std::cos (py * 2.5f - tv * 0.2f) - 1.90f * std::cos (pz * 1.9f - tv * 0.5f) - 0.81f * std::cos (py * 3.3f + pz * 2.7f - tv),
                            sy = 1.38f * std::cos (pz * 2.3f - tv * 0.4f) - 1.50f * std::cos (px * 1.5f + tv * 0.7f) - 0.75f * std::cos (pz * 3.5f + px * 2.5f + tv),
                            sz = 1.26f * std::cos (px * 2.1f + tv * 0.3f) - 1.70f * std::cos (py * 1.7f + tv * 0.6f) - 0.87f * std::cos (px * 3.1f + py * 2.9f + tv);
                x += sx * step; y += sy * step; z += sz * step;
            }
            u.middle = simd_make_float4 (x, y, z, 0.0f);
        }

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
        if (! resize (f.width, f.height)) return nil;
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
