#pragma once
#include "WanderBank.h"
#include "ReverbPresets.h"

// A sound is made of five playable voices, its own room and a score for the two upper layers.
// No preset-specific processing runs in the audio path. All values are editable in the studio.
namespace nocturne
{
using wander::Voice;
using wander::tone;
using wander::pitch;
using fmodel::linear;
using fmodel::ladder;
using fmodel::stateVariable;
using fmodel::otaCascade;

constexpr Voice bed (float level, int wave = 4, float softness = .76f)
{
    return tone (drone::classic, level, .17f, softness, .16f, .52f, .14f, .18f, 0, .04f, wave);
}
constexpr Voice strings (float level, float detune, int wave = 3)
{
    return tone (drone::swarm, level, detune, .41f, .31f, .82f, .85f, .32f, .13f, .035f, wave);
}
constexpr Voice veil (int source, float level, float colour, float rise = .18f)
{
    return tone (source, level, .40f, .31f, .37f, .85f, colour, .42f, rise, .042f);
}
constexpr Voice silk (float level, int table, float light, float position = .22f)
{
    return tone (drone::wavetable, level, position, light, .135f, .48f, .04f, .5f, .58f, .82f, table);
}
constexpr Voice mist (float level, float position)
{
    return tone (drone::spectralFreeze, level, position, .54f, .22f, .31f, .19f, .88f, .08f, .35f);
}
constexpr Voice voices (float level, float position, float scan = .534f)
{
    return tone (drone::granular, level, position, .945f, .053f, .49f, scan, .006f, .18f, .56f, 1);
}
constexpr Voice rain (float level, float position)
{
    return tone (drone::granular, level, position, .72f, .54f, .31f, .643f, .13f, .19f, .32f, 2);
}
constexpr Voice felt (float level, float speed, float scatter = .014f)
{
    return tone (drone::granular, level, .049f, .855f, scatter, .61f, speed, .0008f, .02f, .41f, 3);
}
constexpr Voice bowed (float level, float scan, float position = .26f)
{
    return tone (drone::granular, level, position, .965f, .12f, .56f, scan, .002f, .15f, .57f, 4);
}
constexpr Voice swell (float level, float scan, float position)
{
    return tone (drone::granular, level, position, .95f, .036f, .55f, scan, .001f, .01f, .51f, 5);
}
constexpr Voice counter (float level, int table, float shift = 0)
{
    // A more distant wavetable with its own offset, less unison and more movement.
    return pitch (tone (drone::wavetable, level, .64f, .58f, .09f, .83f, .015f, .48f, .25f, .87f, table), shift);
}
constexpr Voice tide (Voice v, float rate, float depth, float tune = .064f)
{
    v.g.paired = true;
    v.g.stereo = { tune, .72f, .48f, rate, .57f, depth, .043f, .75f };
    return v;
}
constexpr Voice echo (float level, float cycle, float index = .13f)
{
    auto v = wander::fm (level, 2, index, 0, cycle);
    v.g.spread = .04f;
    v.g.operators = {{ {1, .34f, .92f, .05f, .96f}, {.51f, .22f, .41f, .12f, .63f},
                       {0, .1f, .5f, .4f, .46f}, {0, .1f, .5f, .4f, .46f} }};
    return v;
}
constexpr Voice stone (float level, float rise)
{
    return tone (drone::resonator, level, .08f, .86f, .17f, .12f, .5f, .73f, .39f, rise);
}
constexpr Voice flicker (float level)
{
    return tone (drone::pulsar, level, .075f, .89f, .083f, .21f, .02f, .18f, .06f, .023f);
}

struct Score
{
    wander::Patch patch;
    ReverbPreset room;
    float seconds, density, smooth, noise;
    int picture;
};

constexpr Score scene (const char* name, int picture, int note, int harmony, int model, int slope, float cutoff,
                       float sweep, float pace, float smooth, float noise, float seconds, float density,
                       float decay, float size, float damp, float low, float mod, float mix, float gain,
                       std::array<Voice, 5> layers)
{
    return { { name, note, harmony, { model, fmodel::phaseRow (model) ? fmodel::poles : fmodel::lowPass, slope }, cutoff,
               model == fmodel::allpass || model == fmodel::phaser ? .045f : .115f,
               model == fmodel::lowPassGate ? 6.2f : model == fmodel::diodeLadder ? 5.1f : 1.6f, sweep, pace,
               8, mix, gain, layers },
             { name, Reverb::wide, decay, size, 9 + size * 9, .98f, damp, low * .5f, mod, .85f, .08f, Reverb::octaveUp },
             seconds, density, smooth, noise, picture };
}

using drone::breath;
using drone::choir;
using drone::bowl;
using drone::overtones;

// Image, MIDI root, chord. Filter and drift. Ensemble. Decay, size, damping, low cut, modulation,
// wet fraction and calibration in dB. The layer order is sub, root, middle, high, top.
inline constexpr Score original[] {
    // Suspended chords. The top voices arrive one at a time.
    scene ("Erstes Licht im Tal", 25, 45, 11, linear, 2, 1480, .35f, .78f, .62f, 0.14f, 15, .81f,
           21, 1.94f, 3300, 115, .34f, .68f, 2.6f,
           { bed (0.15f), bowed (.9f,.534f), tide (silk (.50f,46,.71f),.065f,.29f), veil (choir,.43f,.43f), mist (.34f,.46f) }),
    scene ("Licht durch Leinen", 21, 48, 8, otaCascade, 1, 1200, .46f, .66f, .72f, 0.135f, 22, .76f,
           18, 1.72f, 3040, 122, .27f, .62f, 5.6f,
           { bed (0.19f,3), silk (.53f,6,.76f), tide (counter (.42f,42,.026f),.08f,.32f), voices (.31f,.65f), strings (.39f,.35f) }),
    scene ("Wolken über dem See", 7, 41, 4, stateVariable, 3, 1060, .38f, .88f, .66f, 0.22f, 17, .7f,
           27, 2.12f, 2480, 108, .43f, .74f, 5.1f,
           { bed (0.16f), bowed (.88f,.462f,.68f), tide (counter (.39f,23,-.03f),.093f,.33f), silk (.5f,16,.47f), echo (.27f,.83f) }),
    scene ("Blassgold", 4, 50, 5, fmodel::lowPassGate, 1, 1590, .42f, .76f, .61f, 0.1f, 13, .86f,
           16, 1.64f, 3550, 127, .35f, .61f, -.55f,
           { bed (0.19f), strings (.56f,.41f,1), tide (mist (.52f,.18f),.056f,.22f), veil (bowl,.22f,.33f), silk (.37f,40,.61f) }),
    scene ("Nach dem Sommer", 12, 43, 7, linear, 1, 1120, .55f, .79f, .69f, 0.19f, 24, .69f,
           25, 2.1f, 2730, 112, .31f, .72f, 3.0f,
           { bed (0.17f), tide (bowed (.93f,.57f,.44f),.076f,.26f), veil (choir,.61f,.22f), mist (.35f,.48f), voices (.3f,.32f,.471f) }),

    // Fragments of a performance behind a held harmony.
    scene ("Fähre im Dunst", 8, 43, 4, ladder, 1, 1300, .42f, .93f, .53f, 0.116f, 14, .82f,
           17, 1.72f, 3210, 130, .32f, .59f, -.3f,
           { bed (0.16f), pitch (felt (.98f,.697f),12), tide (strings (.42f,.37f,1),.073f,.31f), silk (.43f,43,.56f), veil (choir,.35f,.3f) }),
    scene ("Post aus dem Orbit", 11, 46, 2, otaCascade, 2, 1640, .49f, .9f, .61f, 0.13f, 18, .8f,
           19, 1.82f, 3500, 98, .36f, .63f, 4.1f,
           { bed (0.21f,3), bowed (.78f,.548f,.58f), tide (echo (.6f,.27f),.1f,.32f), strings (.32f,.27f), pitch (swell (.42f,.647f,.38f),12) }),
    scene ("Langsame Kreise", 16, 40, 1, fmodel::diodeLadder, 2, 1590, .45f, .65f, .64f, 0.16f, 16, .83f,
           23, 1.91f, 3150, 103, .23f, .66f, -.85f,
           { bed (0.21f), tide (strings (.52f,.42f,1),.064f,.25f), pitch (felt (.91f,.65f),12), swell (.35f,.57f,.63f), veil (overtones,.54f,.38f) }),
    scene ("Ferne Fenster", 24, 49, 7, stateVariable, 1, 1260, .38f, .91f, .6f, 0.1f, 11, .77f,
           15, 1.62f, 3300, 144, .27f, .58f, 2.3f,
           { bed (0.19f), tide (bowed (.9f,.466f),.105f,.28f), veil (choir,.5f,.39f), pitch (swell (.45f,.723f,.53f),12), felt (.56f,.71f,.032f) }),
    scene ("Zwei Uhren", 15, 42, 4, otaCascade, 3, 1460, .44f, .88f, .62f, 0.14f, 21, .85f,
           18, 1.9f, 2870, 125, .32f, .64f, 4.7f,
           { bed (0.16f), tide (silk (.58f,42,.82f),.08f,.22f), echo (.74f,.282f,.22f), echo (.69f,.355f), counter (.34f,2,-.048f) }),

    // Soft human and environmental traces. The voices have no intelligible words.
    scene ("Zwischen den Stimmen", 18, 47, 7, fmodel::allpass, 2, 1210, .35f, .53f, .67f, 0.12f, 16, .81f,
           24, 2.14f, 2820, 123, .34f, .71f, 0.0f,
           { bed (0.17f), strings (.52f,.52f,1), tide (voices (.4f,.39f),.065f,.24f), mist (.42f,.29f), veil (choir,.53f,.63f) }),
    scene ("Regen im Treppenhaus", 6, 43, 5, fmodel::lowPassGate, 0, 1870, .22f, .67f, .54f, 0.258f, 27, .61f,
           19, 2.02f, 2560, 136, .4f, .6f, 6.0f,
           { bed (0.077f,3), bowed (.90f,.547f,.16f), tide (silk (.52f,58,.6f),.06f,.32f), voices (.24f,.12f), rain (.35f,.32f) }),
    scene ("Unter der Eisdecke", 14, 38, 1, stateVariable, 1, 1040, .36f, .55f, .76f, 0.225f, 23, .79f,
           32, 2.24f, 2050, 84, .48f, .77f, 3.6f,
           { bed (0.16f), tide (mist (.46f,.21f),.046f,.32f), stone (.48f,.17f), rain (.17f,.42f), veil (choir,.43f,.28f) }),
    scene ("Offene Frequenz", 20, 45, 2, fmodel::phaser, 0, 1620, .57f, .72f, .62f, 0.178f, 20, .84f,
           26, 2.28f, 2700, 121, .33f, .68f, .7f,
           { bed (0.14f), tide (bowed (.84f,.44f,.67f),.059f,.27f), veil (overtones,.45f,.35f), voices (.39f,.62f,.458f), mist (.47f,.56f) }),
    scene ("Stiller Innenhof", 2, 51, 11, linear, 1, 1730, .29f, .8f, .7f, 0.192f, 14, .73f,
           20, 1.96f, 3450, 130, .33f, .65f, 5.8f,
           { bed (0.15f), tide (silk (.47f,40,.62f),.086f,.21f), rain (.22f,.61f), strings (.48f,.42f,1), voices (.23f,.78f) }),

    // Subdued, industrial and very slow. Keep the low voice central.
    scene ("Unter dem Sendeturm", 23, 38, 1, fmodel::diodeLadder, 3, 1290, .55f, .69f, .68f, 0.305f, 28, .59f,
           28, 2.3f, 1880, 82, .37f, .72f, 3.4f,
           { bed (0.23f), tide (strings (.64f,.49f,1),.058f,.34f), veil (breath,.74f,.65f), stone (.52f,.06f), rain (.32f,.82f) }),
    scene ("Tiefe Strömung", 19, 40, 5, linear, 3, 590, .49f, .68f, .77f, 0.247f, 34, .71f,
           36, 2.42f, 1600, 78, .43f, .79f, 5.9f,
           { bed (0.22f), bowed (.83f,.527f,.5f), tide (veil (choir,.57f,.17f),.039f,.32f), strings (.34f,.55f), voices (.19f,.32f) }),
    scene ("Verlassene Schleuse", 22, 37, 7, otaCascade, 2, 865, .56f, .57f, .68f, 0.251f, 19, .74f,
           31, 2.24f, 1970, 86, .29f, .74f, 4.7f,
           { bed (0.21f,3), tide (silk (.50f,20,.7f),.061f,.27f), stone (.48f,.13f), flicker (.11f), veil (bowl,.37f,.21f) }),
    scene ("Schnee im Radar", 9, 41, 4, fmodel::diodeLadder, 2, 1540, .33f, .84f, .75f, 0.26f, 26, .71f,
           24, 2.2f, 1820, 94, .37f, .69f, 5.9f,
           { bed (0.21f), bowed (.88f,.46f,.31f), tide (mist (.39f,.44f),.066f,.26f), rain (.22f,.73f), pitch (felt (.63f,.56f,.058f),-12) }),
    scene ("Bis das Signal erlischt", 13, 36, 1, linear, 2, 680, .63f, .59f, .74f, 0.23f, 39, .73f,
           42, 2.45f, 1720, 74, .41f, .81f, 3.9f,
           { bed (0.22f), tide (veil (overtones,.78f,.28f),.042f,.32f), strings (.72f,.51f,1), voices (.34f,.55f,.48f), stone (.57f,.21f) })
};
inline constexpr int originalCount = (int) std::size (original);

// Each material takes the root voice. The supporting parts, filter and space follow its phrasing.
constexpr Score atlasScene (int i)
{
    const auto& s = drone::atlas::sounds[i];
    const int family = i / 8, j = s.phrase;
    constexpr int notes[] { 45, 50, 41, 47, 43, 48, 40, 46 };
    constexpr int chords[] { 11, 5, 1, 8, 4, 2, 7, 11 };
    constexpr int models[] { linear, ladder, stateVariable, otaCascade, fmodel::lowPassGate, fmodel::diodeLadder,
                             fmodel::phaser, fmodel::allpass };
    constexpr int slopes[] { 1, 2, 1, 2, 0, 3, 0, 2 };
    constexpr float scans[] { .534f, .622f, .443f, .681f, .55f, .388f, .573f, .474f };
    // Trim measured after the room. Keep the output fader in range and add input drive only as needed.
    constexpr float levels[48] {
        3.0f, 4.7f, 0.8f, 7.0f, 2.3f, 4.2f, 5.1f, 5.9f,
        6.6f, 1.8f, 7.3f, 9.1f, 5.1f, 3.9f, 2.6f, 3.8f,
        8.0f, 4.3f, 9.1f, 4.3f, 3.3f, 7.3f, 7.6f, 10.0f,
        6.2f, 6.7f, 6.7f, 6.7f, 8.5f, 6.6f, 3.4f, 7.7f,
        4.2f, 4.7f, 4.0f, 4.4f, 6.3f, 4.1f, 6.9f, 6.2f,
        2.7f, 5.3f, 4.1f, 2.5f, 6.9f, 3.6f, 4.2f, 3.9f,
    };
    const int filter = (i + 3 * family) % 8;
    const float point = .09f + .11f * ((i * 3 + j) % 8);
    const auto root = tide (tone (drone::granular, .96f, point, .978f - s.speed, .027f + .091f * s.motion,
                                  .39f + s.colour * .24f, scans[j], .0009f + s.detune * .006f,
                                  .025f * j, .42f + .27f * s.motion, drone::atlas::first + i),
                            .038f + .32f * s.speed, .22f + .18f * s.motion, .027f + .06f * s.detune);
    std::array<Voice, 5> layers { bed (.137f), root, {}, {}, {} };
    switch (family)
    {
        case 0: layers[2] = silk (.29f, 16 + j, s.colour, point);
                layers[3] = mist (.24f, point); layers[4] = swell (.15f, scans[j], .39f); break;
        case 1: layers[2] = veil (choir, .27f, .23f + .32f * s.colour);
                layers[3] = echo (.15f, s.speed, .057f); layers[4] = felt (.19f, scans[j]); break;
        case 2: layers[2] = tide (strings (.23f, s.detune), .13f, .33f);
                layers[3] = counter (.17f, 32 + j); layers[4] = voices (.16f, point); break;
        case 3: layers[2] = veil (overtones, .26f, s.colour);
                layers[3] = bowed (.23f, scans[j], point); layers[4] = stone (.13f, .71f); break;
        case 4: layers[0] = bed (.105f); layers[2] = mist (.28f, point);
                layers[3] = rain (.17f, point); layers[4] = veil (breath, .12f, .22f); break;
        default: layers[2] = silk (.23f, 40 + j, .32f, point);
                 layers[3] = swell (.18f, scans[j], point); layers[4] = veil (choir, .19f, s.colour); break;
    }
    auto result = scene (s.name, (7 * i + 3) % 26, notes[(j + family) % 8] - (family == 4 ? 5 : 0),
                  chords[(j + 3 * family) % 8], models[filter], slopes[filter],
                  (family == 4 ? 590.f : 960.f) + 108.f * j + 270 * s.colour,
                  .24f + .35f * s.motion, .48f + 1.42f * s.speed, .61f + .17f * s.colour,
                  .10f + .024f * j, 11.f + 3 * j + family, .61f + .22f * s.motion,
                  17.f + 2 * j + family, 1.65f + .38f * s.motion, 2300 + 1450 * s.colour,
                  112.f + 9 * j, .25f + .3f * s.motion, .61f + .17f * s.motion, std::min (5.8f, levels[i]), layers);
    result.patch.drive += 4.0f + 2.2f * std::max (0.f, levels[i] - 5.8f);
    return result;
}

inline constexpr auto bank = []
{
    std::array<Score, originalCount + drone::atlas::count> result {};
    for (int i = 0; i < originalCount; ++i) result[i] = original[i];
    for (int i = 0; i < drone::atlas::count; ++i) result[originalCount + i] = atlasScene (i);
    return result;
}();
inline constexpr int count = (int) std::size (bank);
constexpr const wander::Patch& patch (int index)
{
    return index < wander::count ? wander::bank[index] : bank[index - wander::count].patch;
}
}
