#pragma once
#include "LayerGenerator.h"
#include "FilterModels.h"

// The factory table and the offline renderer share one description of the five voices.
// All material is synthesized, so opening these patches never needs a local recording.
namespace wander
{
struct Voice
{
    int source;
    float gain;
    drone::GeneratorParams g {};
};

constexpr Voice tone (int source, float level, float colour, float shape, float drift, float motion,
                      float a, float b, float c, float d, int choice = 0)
{
    Voice v { source, level };
    v.g.local = true;
    v.g.position = colour; v.g.size = shape; v.g.spread = drift; v.g.density = motion;
    v.g.extra = { a, b, c, d }; v.g.choice = choice;
    return v;
}

constexpr Voice partial (int source, float level, float tilt, float colour = .5f, float pulse = 0)
{
    return tone (source, level, tilt, .16f, .43f, .90f, colour, .6f, pulse, .24f);
}
constexpr Voice root (float level, int waveform = 4)
{
    return tone (drone::classic, level, .21f, .33f, .16f, .18f, .48f, 0, 0, .1f, waveform);
}
constexpr Voice swarm (float level, float beat, int wave)
{
    return tone (drone::swarm, level, beat, .27f, .62f, .89f, .89f, .59f, .09f, .17f, wave);
}
constexpr Voice table (float level, int index, float morph, float warp, float voices = .36f)
{
    return tone (drone::wavetable, level, morph, .83f, .21f + .27f * voices, .54f, warp, .56f, voices, .88f, index);
}
constexpr Voice cloud (float level, float size, float spray, float scan, float reverse)
{
    return tone (drone::granular, level, .32f + .42f * reverse, size, spray, .57f + size * .29f, scan, .045f, reverse, .37f + .3f * size);
}
constexpr Voice ice (float level, float position, float partials, float blur)
{
    return tone (drone::spectralFreeze, level, position, .89f, .22f, partials, blur, .7f, .12f, .47f);
}
constexpr Voice ring (float level, float material, float decay, float strike)
{
    return tone (drone::resonator, level, material, decay, .31f, .39f, .50f, .22f, .80f, strike);
}
constexpr Voice pulse (float level, float pitch, float width, float mask)
{
    return tone (drone::pulsar, level, pitch, width, .23f, .68f, .46f, mask, .28f, .12f);
}
constexpr Voice fm (float level, float ratio, float index, int algorithm, float cycle)
{
    auto v = tone (drone::fm, level, (ratio - .5f) / 4.5f, index, .17f, .33f, .08f, .333333f, .777778f, cycle, algorithm);
    v.g.operators = {{ {1, .18f, .74f, .63f, .64f}, {.77f, .03f, .69f, .24f, .43f},
                       {.52f, .37f, .55f, .32f, .65f}, {.43f, .07f, .86f, .19f, .67f} }};
    return v;
}
constexpr Voice pitch (Voice v, float semitones) { v.g.tune = semitones; return v; }

// Rate is the normalized speed control. Phase is a fraction of 180 degrees.
// The two moving parts generally have different rates so their swells rarely coincide.
constexpr Voice pan (Voice v, float rate, float phase, float depth, float tune = .14f)
{
    v.g.paired = true;
    v.g.stereo = { tune, phase, .16f + .50f * depth, rate, .72f, depth, .13f * depth, .94f };
    return v;
}

struct Patch
{
    const char* name;
    int midi, mood;
    fmodel::Cell cell;
    float cutoff, resonance, drive, sweep, pace;
    int hall;
    float mix, level;
    std::array<Voice, 5> layers;
};

using namespace fmodel;
using drone::overtones;
using drone::breath;
using drone::bowl;
using drone::choir;

// MIDI root, chord, matrix cell (zero-based slope), cutoff, resonance, drive, filter excursion,
// movement speed, hall preset, wet mix, calibrated layer bus dB, then sub through top.
inline constexpr Patch bank[] {
    { "Lichtfähre", 38, 11, { linear, lowPass, 0 }, 1820, .24f, .3f, .56f, .61f, 8, .26f, 0.1f,
      { root (.38f), partial (overtones,.43f,.28f), pan (table (.78f,42,.53f,.21f),.13f,.91f,.65f),
        pan (cloud (.46f,.81f,.36f,.524f,.16f),.18f,.76f,.59f), ice (.28f,.42f,.6f,.16f) } },
    { "Fluss aus Glas", 45, 8, { linear, bandPass, 0 }, 640, .32f, 2, .54f, .76f, 13, .32f, 2.4f,
      { root (.23f,3), table (.48f,49,.68f,.13f), pan (fm (.80f,2,.29f,2,.54f),.2f,.96f,.71f),
        pan (partial (bowl,.52f,.42f,.58f),.14f,.74f,.60f), cloud (.37f,.55f,.5f,.45f,.68f) } },
    { "Staub am Fenster", 43, 4, { linear, highPass, 1 }, 165, .16f, 1, .39f, .43f, 3, .18f, -0.9f,
      { root (.2f,3), swarm (.39f,.18f,3), pan (cloud (.87f,.30f,.8f,.55f,.46f),.25f,.9f,.62f),
        pan (partial (breath,.42f,.59f,.79f),.113f,.72f,.67f), pulse (.28f,.17f,.49f,.31f) } },
    { "Kreidespiegel", 36, 7, { linear, notch, 1 }, 520, .22f, .7f, 1.15f, .81f, 9, .34f, 5.6f,
      { partial (overtones,.48f,.23f), table (.52f,27,.56f,.2f), pan (ice (.71f,.49f,.84f,.43f),.102f,.96f,.79f),
        pan (partial (choir,.53f,.48f,.64f),.178f,.69f,.67f), ring (.24f,.83f,.71f,.23f) } },
    { "Zwei Monde", 40, 5, { linear, notch, 3 }, 980, .36f, 1, .96f, .47f, 7, .31f, 5.4f,
      { root (.34f), partial (bowl,.49f,.22f,.31f), pan (table (.75f,23,.72f,.49f,.68f),.09f,.95f,.76f),
        pan (fm (.56f,1.5f,.36f,3,.82f),.15f,.81f,.63f), pitch (ice (.28f,.61f,.52f,.1f),12) } },

    { "Bernsteinmotor", 33, 1, { ladder, lowPass, 3 }, 680, .63f, 6, 1.19f, 1.42f, 2, .15f, -4.8f,
      { root (.5f,3), swarm (.67f,.42f,1), pan (pulse (.83f,.44f,.56f,.11f),.31f,.88f,.72f,.21f),
        pan (table (.46f,8,.41f,.59f),.19f,.73f,.61f), ring (.27f,.32f,.24f,.69f) } },
    { "Samtstrom", 41, 2, { ladder, lowPass, 1 }, 1250, .30f, 3, .58f, .52f, 16, .37f, -1.3f,
      { root (.46f), partial (overtones,.51f,.31f), pan (partial (choir,.78f,.48f,.39f),.12f,.93f,.73f),
        pan (table (.54f,60,.7f,.17f),.17f,.73f,.66f), partial (breath,.19f,.28f,.43f) } },
    { "Roter Aufwind", 46, 9, { ladder, bandPass, 2 }, 570, .47f, 5, .76f, 1.13f, 4, .21f, -3.0f,
      { root (.27f,1), table (.53f,38,.68f,.32f), pan (swarm (.72f,.38f,2),.22f,.87f,.61f),
        pan (fm (.58f,3,.52f,1,.46f),.32f,.72f,.62f), pulse (.33f,.54f,.56f,.47f) } },
    { "Küstenfunk", 47, 4, { ladder, highPass, 0 }, 260, .31f, 4, .63f, .74f, 17, .24f, -2.4f,
      { root (.28f,3), partial (breath,.52f,.37f,.76f), pan (fm (.84f,1,.28f,0,.62f),.16f,.92f,.78f),
        pan (cloud (.59f,.48f,.57f,.44f,.83f),.27f,.81f,.58f), partial (bowl,.29f,.42f,.63f) } },
    { "Schiefergrat", 42, 6, { ladder, highPass, 2 }, 150, .49f, 3, .52f, .83f, 14, .29f, 1.0f,
      { root (.24f,1), swarm (.48f,.34f,3), pan (ring (.78f,.77f,.65f,.73f),.18f,.93f,.76f),
        pan (table (.58f,30,.8f,.14f),.13f,.88f,.69f), ice (.36f,.31f,.72f,.21f) } },

    { "Magnetband", 35, 7, { otaCascade, lowPass, 2 }, 1350, .45f, 4, .87f, .68f, 4, .26f, -1.9f,
      { root (.46f,3), table (.48f,11,.52f,.32f), pan (cloud (.88f,.69f,.53f,.36f,.91f),.13f,.92f,.79f),
        pan (swarm (.5f,.36f,1),.18f,.79f,.58f), partial (choir,.29f,.5f,.42f) } },
    { "Pendel aus Zinn", 44, 10, { otaCascade, bandPass, 3 }, 460, .29f, 4, .52f, 1.23f, 2, .18f, 0.4f,
      { root (.21f,2), partial (bowl,.5f,.33f,.56f), pan (pulse (.88f,.64f,.37f,.16f),.39f,1,.85f,.1f),
        pan (ring (.73f,.45f,.38f,.94f),.24f,.81f,.74f), table (.36f,50,.41f,.23f) } },
    { "Indigowind", 39, 3, { otaCascade, highPass, 3 }, 116, .33f, 3, .45f, .63f, 6, .31f, 1.9f,
      { root (.29f,3), partial (overtones,.56f,.44f), pan (partial (breath,.74f,.63f,.7f),.12f,.94f,.7f),
        pan (ice (.52f,.65f,.78f,.53f),.16f,.86f,.65f), table (.29f,36,.57f,.14f) } },
    { "Kupferwald", 37, 5, { otaCascade, lowPass, 3 }, 780, .58f, 5, .77f, .51f, 5, .29f, -0.5f,
      { root (.39f), partial (overtones,.49f,.36f,.48f), pan (ring (.8f,.28f,.73f,.44f),.114f,.95f,.83f),
        pan (partial (bowl,.52f,.34f,.32f),.16f,.73f,.47f), fm (.38f,2.5f,.31f,2,.7f) } },
    { "Fliegende Spulen", 50, 11, { otaCascade, bandPass, 1 }, 980, .37f, 4, .52f, 1.4f, 12, .23f, -1.0f,
      { root (.28f,1), swarm (.54f,.38f,2), pan (table (.84f,58,.68f,.71f,.83f),.23f,.95f,.84f,.32f),
        pan (pulse (.54f,.42f,.52f,.52f),.36f,.69f,.72f), cloud (.34f,.44f,.53f,.58f,.35f) } },

    { "Glocken unter Eis", 38, 1, { stateVariable, notch, 3 }, 430, .32f, 2, .85f, .48f, 13, .36f, 1.0f,
      { root (.33f), table (.49f,16,.22f,.09f), pan (partial (bowl,.72f,.46f,.74f),.09f,.91f,.7f),
        pan (ice (.57f,.69f,.84f,.51f),.148f,.85f,.74f), pitch (fm (.28f,3,.28f,2,.8f),12) } },
    { "Blauer Kreisel", 45, 9, { stateVariable, bandPass, 1 }, 560, .34f, 2, .72f, 1.1f, 17, .16f, -1.3f,
      { root (.26f,2), partial (overtones,.64f,.53f), pan (fm (.86f,3.5f,.51f,3,.45f),.3f,.98f,.79f),
        pan (pulse (.47f,.36f,.51f,.26f),.22f,.81f,.65f), ring (.39f,.49f,.52f,.63f) } },
    { "Kranichzug", 40, 8, { stateVariable, highPass, 1 }, 145, .23f, 1, .6f, .69f, 15, .32f, -1.2f,
      { partial (overtones,.28f,.38f), partial (choir,.56f,.46f,.67f), pan (ice (.7f,.53f,.65f,.36f),.16f,.97f,.71f),
        pan (swarm (.48f,.24f,3),.12f,.87f,.63f), cloud (.33f,.76f,.34f,.48f,.17f) } },
    { "Schwerelos im Schilf", 48, 4, { stateVariable, lowPass, 1 }, 1850, .21f, 2, .75f, .49f, 9, .38f, -2.0f,
      { root (.27f), partial (breath,.46f,.37f,.22f), pan (table (.74f,12,.45f,.24f),.105f,.9f,.66f),
        pan (cloud (.64f,.85f,.32f,.529f,.21f),.145f,.83f,.73f), partial (choir,.31f,.45f,.6f) } },
    { "Letztes Leuchtfeuer", 36, 0, { stateVariable, notch, 1 }, 720, .27f, 2, 1.29f, .38f, 7, .39f, -1.0f,
      { root (.43f), swarm (.49f,.17f,3), pan (ice (.72f,.31f,.79f,.42f),.105f,.93f,.75f),
        pan (pitch (ring (.63f,.68f,.85f,.67f),12),.137f,.78f,.81f), fm (.33f,2,.27f,1,.93f) } }
};
inline constexpr int count = (int) std::size (bank);
}
