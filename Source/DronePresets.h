#pragma once
#include <cmath>
#include "DroneEngine.h"
#include "Nocturnes.h"
#include "FoundSounds.h"
#include "ReverbPresets.h"
#include "EqPresets.h"

/**
    A drone preset sets all drone controls, filter cutoff, resonance, drive, slope, bass compensation, Fat,
    Colour and EQ. Keep gain, solver and keyboard voice settings unchanged. The last EQ selection uses zero
    for bypass. Only 12 of the first 31 presets use measured EQ corrections (docs/codex-eq-2026-12-14.md).

    Calibrate levelDb before EQ. Adjusting it to compensate for EQ would change the drive into the Fat
    stage. See tests/preset_test.cpp for the level and peak measurements.
*/
struct DronePreset
{
    const char* name;                           // UTF-8

    int   root, octave, mood, wave;             // Indices such as droneRoot, droneOct, droneMood, droneWave
    int   src[5];                               // generator per layer (drone::Source): sub, ground, middle, high, air
    float move, tempo, beat, drift, filterMove, width, noise, noiseColor, levelDb;
    float layer[5];                             // Sub, ground, middle, high, air
    int   fugue, fugueMode;                     // 0 = no fugue, otherwise a value of droneFugue with a built-in piece (bach::fugue)
    float fugueCycle;

    float cutoff, resonance, driveDb;           // Filter A
    int   slope;
    float bassComp;
    float fat, fatColor;
    float binauralHz, binauralDb;               // binaural beat, 0 Hz = off
    int   reverb;                               // Reverb preset, 0 = off, otherwise 1..reverbPresets::count
    float reverbMix;
    int   lift = 0;                             // Location of the upper three layers in octaves (0 to 2)
    float smooth = 0.0f, air = 0.0f;            // Smooth and air
    int   eq = 0;                               // EQ preset: 0 = EQ off (bands in default setting), otherwise 1..eqPresets::count
    // Modifications from 14.12.2026, basic position: as before. A line without these fields thus retains its sound.
    float thin = 0.0f;                          // Unmask 0..1
    float saturation = 1.0f;                    // Saturation of the ladder 0..1 (1=transistor characteristic, 0=linear)
    float detune = 1.0f;                        // Detuning of the partials 0..1
    float fade = drone::follows;                // Fade 0..3, drone::follows = follows the beat
    float airLines = drone::follows;            // Sparkle 0..1, drone::follows = follows the air
    drone::EnsembleParams ensemble {};
    found::Soundscape soundscape {};
    int model = 0, type = 0;
    int wanderIndex = -1;

    const ReverbPreset& room() const noexcept
    {
        return wanderIndex < wander::count ? reverbPresets::get (reverb) : nocturne::bank[wanderIndex - wander::count].room;
    }

    /** Calls fn (parameter ID, value) for each parameter that the preset sets. */
    template <typename Function>
    void forEach (Function&& fn) const
    {
        fn ("droneRoot", (float) root);             fn ("droneOct", (float) octave);
        fn ("droneMood", (float) mood);             fn ("droneWave", (float) wave);
        fn ("droneMove", move);                     fn ("droneTempo", tempo);
        fn ("droneBeat", beat);                     fn ("droneDrift", drift);
        fn ("droneFilterMove", filterMove);         fn ("droneWidth", width);
        fn ("droneNoise", noise);                   fn ("droneNoiseColor", noiseColor);
        fn ("droneLevel", levelDb);
        fn ("droneL1", layer[0]);                   fn ("droneL2", layer[1]);
        fn ("droneL3", layer[2]);                   fn ("droneL4", layer[3]);
        fn ("droneL5", layer[4]);
        fn ("droneSrc1", (float) src[0]);           fn ("droneSrc2", (float) src[1]);
        fn ("droneSrc3", (float) src[2]);           fn ("droneSrc4", (float) src[3]);
        fn ("droneSrc5", (float) src[4]);
        fn ("droneFugue", (float) fugue);           fn ("droneFugueMode", (float) fugueMode);
        fn ("droneFugueCycle", fugueCycle);
        fn ("cutoff", cutoff);                      fn ("resonance", resonance);
        fn ("filterModel", (float) model); fn ("filterType", (float) type);
        fn ("drive", driveDb);                      fn ("slope", (float) slope);
        fn ("bassComp", bassComp);
        fn ("fat", fat);                            fn ("fatColor", fatColor);
        fn ("droneBinaural", binauralHz);           fn ("droneBinauralLevel", binauralDb);
        fn ("droneLift", (float) lift);             fn ("droneSmooth", smooth);
        fn ("droneAir", air);
        fn ("droneThin", thin);                     fn ("saturation", saturation);
        fn ("droneDetune", detune);                 fn ("droneFade", fade);
        fn ("droneAirLines", airLines);
        fn ("droneEnsemble", ensemble.enabled ? 1.0f : 0.0f);
        fn ("droneDensity", ensemble.density);       fn ("droneChange", ensemble.seconds);
        fn ("droneHold", ensemble.hold ? 1.0f : 0.0f);
        fn ("foundLink", soundscape.mask != 0 ? 1.0f : 0.0f);
        fn ("revMix", reverb > 0 ? reverbMix : 0.0f);
        room().forEach (fn);
        fn ("eqOn", eq > 0 ? 1.0f : 0.0f);
        eqPresets::get (eq).forEach (fn);
    }

    /** The same conversion as in the processor, for the test without JUCE. */
    DroneParams params() const noexcept
    {
        DroneParams p;
        p.on = true;
        p.rootMidi = 24 + 12 * octave + root;
        p.mood = mood;                  p.wave = wave;
        p.move = move;                  p.tempo = tempo;
        p.beat = beat;                  p.driftCents = drift;
        p.filterMoveOct = filterMove;   p.width = width;
        p.noise = noise;                p.noiseColorHz = noiseColor;
        p.levelGain = std::pow (10.0f, levelDb / 20.0f);
        p.layer = { layer[0], layer[1], layer[2], layer[3], layer[4] };
        p.source = { src[0], src[1], src[2], src[3], src[4] };
        p.fugue = fugue;                p.fugueMode = fugueMode;        p.fugueCycle = fugueCycle;
        p.cutoffHz = cutoff;            p.resonance = resonance;
        p.driveGain = std::pow (10.0f, driveDb / 20.0f);
        p.model = model; p.type = type;
        if (wanderIndex >= 0)
            for (size_t i = 0; i < p.source.size(); ++i)
            {
                const auto& layerVoice = nocturne::patch (wanderIndex).layers[i];
                p.source[i] = layerVoice.source;
                p.generators[i] = layerVoice.g;
            }
        p.slope = slope;                p.bassComp = bassComp;
        p.binauralHz = binauralHz;      p.binauralGain = std::pow (10.0f, binauralDb / 20.0f);
        p.lift = lift;                  p.smooth = smooth;              p.air = air;
        p.thin = thin;                  p.saturation = saturation;      p.detune = detune;
        p.ensemble = ensemble;
        p.fading = drone::isFollowing (fade) ? -1.0f : (fade < 0.0f ? 0.0f : fade);
        p.airLines = drone::isFollowing (airLines) ? -1.0f : (airLines < 0.0f ? 0.0f : airLines);
        return p;
    }

    /** Apply the reverb settings included in the preset. */
    ReverbParams reverbParams() const noexcept     { return room().params (reverb > 0 ? reverbMix : 0.0f); }

    /** Apply the EQ settings included in the preset (0 = off). */
    EqParams eqParams() const noexcept             { return eqPresets::get (eq).params (eq > 0); }
};

namespace dronePresets
{
    // Short aliases keep the table readable.
    enum { C, Cis, D, Dis, E, F, Fis, G, Gis, A, Ais, H };                                 // fundamental
    enum { Grund, Quinte, Moll, Dur, Sus2, Sus4, Dunkel, Moll7, DurMaj7, Dom7, Vermindert, DurAdd9 };   // Mood
    enum { Saw, Square, Tri, Sine };                                                       // Waves
    enum { Pol1, Pol2, Pol3, Pol4 };                                                       // tapping 6, 12, 18, 24 dB
    enum { Kl = drone::classic, Schw = drone::swarm, Ober = drone::overtones, Atem = drone::breath,
           Chor = drone::choir, Schale = drone::bowl };                                    // generator

    inline constexpr int ambientFirst = 190;
    inline constexpr int ambientLast = 215;
    inline constexpr int wanderFirst = ambientLast + 1;
    // 1..235 are stable recall IDs for saved projects. Only the new bank is published in menus.
    inline constexpr int first = wanderFirst + wander::count;
    inline constexpr int count = first - 1 + nocturne::count;

    constexpr DronePreset wanderPreset (int i)
    {
        const auto& scene = nocturne::patch (i);
        DronePreset p {};
        p.name = scene.name;
        p.root = scene.midi % 12; p.octave = scene.midi / 12 - 2; p.mood = scene.mood; p.wave = Tri;
        p.move = .46f; p.tempo = scene.pace; p.beat = .64f; p.drift = 2.8f;
        p.filterMove = scene.sweep; p.width = .86f; p.noiseColor = 850; p.levelDb = scene.level;
        p.fugueCycle = 120; p.binauralDb = -24;
        p.cutoff = scene.cutoff; p.resonance = scene.resonance; p.driveDb = scene.drive; p.bassComp = .46f;
        p.slope = scene.cell.slope; p.model = scene.cell.model; p.type = scene.cell.type;
        p.reverb = scene.hall; p.reverbMix = scene.mix; p.fatColor = .46f; p.airLines = 0;
        p.wanderIndex = i;
        if (i >= wander::count)
        {
            const auto& score = nocturne::bank[i - wander::count];
            p.move = .57f; p.beat = .67f; p.drift = 2.3f;
            p.smooth = score.smooth; p.detune = .65f; p.saturation = .18f;
            p.noise = score.noise; p.noiseColor = scene.cutoff * .88f;
            p.ensemble = { true, score.density, score.seconds, false };
        }
        for (size_t j = 0; j < scene.layers.size(); ++j)
        {
            const auto& v = scene.layers[j];
            p.src[j] = v.source < drone::granular ? v.source : drone::classic;
            p.layer[j] = v.gain;
        }
        return p;
    }
    static_assert (wander::count == 20);

    //   Name, root, octave, chord, waveform, layer sources, motion, tempo, beating, drift, filter motion, width, noise,
    //   colour, layer levels and effects.
    inline constexpr DronePreset all[count] = {
        { "Tiefer Grund",                     D,   1, Quinte,   Sine,   { Kl, Ober, Kl, Atem, Atem },      0.31f, 0.50f, 0.28f, 2.0f, 0.30f, 0.46f, 0.025f, 380.0f,  1.6f, { 0.86f, 0.76f, 0.28f, 0.18f, 0.00f }, 0, bach::both,        60.0f,  450.0f, 0.09f, -4.0f, Pol4, 0.35f, 0.0f,  0.0f,  0.0f, -24.0f, 6,  0.21f, 1, 0.90f, 0.06f, 0 },
        { "Kathedrale",                       C,   1, Quinte,   Sine,   { Kl, Ober, Chor, Chor, Atem },    0.48f, 0.44f, 0.50f, 2.5f, 0.50f, 0.82f, 0.035f, 1100.0f, 0.5f, { 0.32f, 0.70f, 0.38f, 0.82f, 0.29f }, 0, bach::both,        60.0f, 1550.0f, 0.13f, -2.0f, Pol3, 0.35f, 0.0f,  0.0f,  0.0f, -24.0f, 7,  0.36f, 1, 0.30f, 0.15f, 2 },
        { "Moll-Nebel",                       A,   0, Moll,     Sine,   { Kl, Ober, Atem, Atem, Chor },    0.53f, 0.55f, 0.46f, 2.8f, 0.45f, 0.78f, 0.12f,  850.0f,  3.3f, { 0.28f, 0.61f, 0.39f, 0.76f, 0.19f }, 0, bach::both,        60.0f,  830.0f, 0.12f, -2.0f, Pol4, 0.32f, 0.0f,  0.0f,  0.0f, -24.0f, 9,  0.32f, 1, 0.40f, 0.12f, 2 },
        { "Glasluft",                         E,   2, Sus2,     Sine,   { Kl, Ober, Kl, Schale, Atem },    0.48f, 0.70f, 0.55f, 2.0f, 0.40f, 0.96f, 0.06f, 4000.0f,  -1.2f, { 0.15f, 0.42f, 0.32f, 0.90f, 0.53f }, 0, bach::both,        60.0f, 2900.0f, 0.10f, -2.0f, Pol2, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 13, 0.22f, 0, 0.50f, 0.28f, 9 },
        { "Dunkle Reibung",                   D,   1, Dunkel,   Square, { Ober, Kl, Kl, Atem, Kl },        0.42f, 0.38f, 0.48f, 4.0f, 0.55f, 0.53f, 0.04f,  500.0f, -4.8f, { 0.56f, 0.65f, 0.42f, 0.28f, 0.00f }, 0, bach::both,        60.0f,  390.0f, 0.32f,  2.0f, Pol4, 0.35f, 0.11f, 0.08f, 0.0f, -24.0f, 4,  0.18f, 0, 0.90f, 0.00f, 0 },
        { "Stehende Welle",                   G,   1, Grund,    Sine, { Kl, Kl, Kl, Kl, Kl },    0.08f, 0.2f, 0.15f,  0.0f, 0.0f,  0.3f,  0.0f,  800.0f,  -10.4f, { 0.8f,  0.8f,  0.5f,  0.5f,  0.3f }, 0, bach::both,        60.0f, 2000.0f, 0.1f,   0.0f, Pol4, 0.5f, 0.0f,  0.3f, 0.0f, -24.0f, 0, 0.0f, 0, 0.0f, 0.0f, 0 },
        { "Schwebender Chor",                 F,   1, DurAdd9,  Sine,   { Kl, Ober, Chor, Atem, Chor },    0.57f, 0.72f, 0.46f, 2.4f, 0.32f, 0.95f, 0.00f, 2000.0f,   -0.3f, { 0.13f, 0.67f, 0.91f, 0.23f, 0.48f }, 0, bach::both,        60.0f, 2850.0f, 0.08f, -1.5f, Pol2, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 7,  0.33f, 2, 0.64f, 0.26f, 6 },
        { "Brennender Draht",                 E,   0, Quinte,   Saw,    { Ober, Ober, Schw, Kl, Atem },    0.68f, 1.35f, 0.48f, 5.0f, 1.05f, 0.72f, 0.05f, 1500.0f,  -4.5f, { 0.60f, 0.71f, 0.90f, 0.26f, 0.37f }, 0, bach::both,        60.0f, 1100.0f, 0.40f,  4.0f, Pol4, 0.35f, 0.14f, 0.18f, 0.0f, -24.0f, 4,  0.19f, 2, 0.74f, 0.08f, 0 },
        { "Wind über Stahl",                  Dis, 1, Sus4,     Tri,    { Kl, Atem, Atem, Schale, Atem },  0.90f, 1.20f, 0.68f, 4.0f, 1.20f, 0.90f, 0.56f, 1800.0f,  5.4f, { 0.30f, 0.25f, 0.20f, 0.51f, 0.15f }, 0, bach::both,        60.0f, 1100.0f, 0.72f, -2.0f, Pol4, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 8,  0.28f, 1, 0.48f, 0.10f, 0 },
        { "Sternenstaub",                     A,   1, DurMaj7,  Sine,   { Kl, Ober, Schale, Kl, Schale },  0.59f, 0.64f, 0.62f, 2.2f, 0.40f, 0.98f, 0.04f, 5000.0f,   0.0f, { 0.16f, 0.50f, 0.74f, 0.29f, 0.64f }, 0, bach::both,        60.0f, 3600.0f, 0.08f, -1.5f, Pol2, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 11, 0.26f, 1, 0.47f, 0.15f, 0 },
        { "Kunst der Fuge, sehr langsam",     D,   1, Quinte,   Sine,   { Kl, Ober, Kl, Chor, Atem },      0.38f, 0.50f, 0.36f, 1.8f, 0.38f, 0.72f, 0.02f,  900.0f,  1.6f, { 0.41f, 0.65f, 0.23f, 0.72f, 0.19f }, 1, bach::both,       180.0f, 1650.0f, 0.10f, -2.0f, Pol3, 0.32f, 0.0f,  0.0f,  0.0f, -24.0f, 16, 0.31f, 1, 0.55f, 0.11f, 0 },
        { "Passacaglia in der Tiefe",         C,   1, Quinte,   Sine,   { Kl, Ober, Kl, Ober, Atem },      0.32f, 0.43f, 0.32f, 1.5f, 0.28f, 0.56f, 0.015f, 500.0f,  0.7f, { 0.64f, 0.52f, 0.17f, 0.70f, 0.19f }, 7, bach::both,       120.0f,  780.0f, 0.10f, -3.0f, Pol4, 0.40f, 0.0f,  0.0f,  0.0f, -24.0f, 6,  0.23f, 0, 0.76f, 0.00f, 0 },
        { "Königliches Thema über Bordun",    C,   1, Quinte,   Tri,    { Kl, Ober, Atem, Chor, Ober },    0.42f, 0.50f, 0.48f, 2.5f, 0.40f, 0.78f, 0.035f, 1200.0f, -0.5f, { 0.56f, 0.57f, 0.22f, 0.79f, 0.39f }, 6, bach::melodyOnly, 240.0f, 1600.0f, 0.13f, -1.5f, Pol3, 0.38f, 0.0f,  0.0f,  0.0f, -24.0f, 5,  0.27f, 0, 0.46f, 0.10f, 0 },
        { "Toccata-Flimmern",                 D,   2, Grund,    Tri,    { Kl, Kl, Kl, Schale, Kl },        0.46f, 1.00f, 0.32f, 2.0f, 0.55f, 0.86f, 0.015f, 2500.0f, 0.7f, { 0.27f, 0.47f, 0.00f, 0.85f, 0.22f }, 5, bach::melodyOnly,  24.0f, 2350.0f, 0.15f, -2.0f, Pol3, 0.35f, 0.0f,  0.0f,  0.0f, -24.0f, 12, 0.16f, 0, 0.62f, 0.13f, 9 },
        // with binaural beat: only via headphones, beat and drift of the layers are kept small
        { "Delta 2 Hz (Kopfhörer)",          D,   1, Quinte,   Sine, { Kl, Kl, Kl, Kl, Kl },    0.25f, 0.3f, 0.2f,   0.0f, 0.4f,  0.6f,  0.1f,  300.0f, -11.2f, { 0.9f,  0.8f,  0.5f,  0.3f,  0.1f }, 0, bach::both,        60.0f,  500.0f, 0.15f,  0.0f, Pol4, 0.6f, 0.0f,  0.3f, 2.0f, -20.0f, 0, 0.0f, 0, 0.0f, 0.0f, 0 },
        { "Theta 6 Hz (Kopfhörer)",           A,   1, Sus2,     Sine,   { Kl, Kl, Kl, Kl, Kl },            0.32f, 0.40f, 0.18f, 0.8f, 0.30f, 0.66f, 0.05f,  900.0f,  -4.3f, { 0.38f, 0.66f, 0.46f, 0.32f, 0.13f }, 0, bach::both,        60.0f, 1050.0f, 0.08f, -3.0f, Pol4, 0.30f, 0.0f,  0.0f,  6.0f, -20.0f, 0,  0.00f, 1, 0.00f, 0.00f, 0 },
        { "Alpha 10 Hz (Kopfhörer)",          E,   1, Quinte,   Sine,   { Kl, Kl, Kl, Kl, Kl },            0.32f, 0.50f, 0.20f, 1.0f, 0.35f, 0.72f, 0.04f, 1500.0f,  -5.5f, { 0.32f, 0.66f, 0.24f, 0.55f, 0.34f }, 0, bach::both,        60.0f, 1300.0f, 0.08f, -3.0f, Pol4, 0.30f, 0.0f,  0.0f, 10.0f, -20.0f, 0,  0.00f, 0, 0.00f, 0.00f, 0 },
        { "Beta 18 Hz (Kopfhörer)",           G,   1, Quinte,   Tri,    { Kl, Kl, Kl, Kl, Kl },            0.40f, 0.70f, 0.20f, 1.0f, 0.42f, 0.80f, 0.04f, 2000.0f,  -3.4f, { 0.23f, 0.69f, 0.50f, 0.36f, 0.22f }, 0, bach::both,        60.0f, 1700.0f, 0.10f, -2.0f, Pol3, 0.32f, 0.0f,  0.0f, 18.0f, -20.0f, 0,  0.00f, 1, 0.78f, 0.00f, 0 },
        { "Gamma 40 Hz (Kopfhörer)",          C,   2, Sus2,     Sine,   { Kl, Kl, Kl, Kl, Kl },            0.44f, 0.80f, 0.19f, 1.0f, 0.35f, 0.87f, 0.04f, 3500.0f,  -4.5f, { 0.18f, 0.57f, 0.52f, 0.40f, 0.26f }, 0, bach::both,        60.0f, 2400.0f, 0.08f, -2.5f, Pol3, 0.30f, 0.0f,  0.0f, 40.0f, -20.0f, 0,  0.00f, 1, 0.00f, 0.00f, 0 },
        // Append only. Saved projects refer to presets by index.
        { "Ferner Bordun",                    C,   1, Moll7,    Sine,   { Kl, Ober, Ober, Atem, Chor },    0.48f, 0.47f, 0.43f, 2.0f, 0.36f, 0.72f, 0.02f,  600.0f,  2.6f, { 0.76f, 0.57f, 0.23f, 0.35f, 0.29f }, 0, bach::both,        60.0f,  920.0f, 0.09f, -3.0f, Pol4, 0.33f, 0.0f,  0.0f,  0.0f, -24.0f, 9,  0.36f, 2, 0.67f, 0.08f, 0 },
        { "Klangschalen",                     D,   2, Sus2,     Sine,   { Kl, Kl, Schale, Schale, Kl },    0.52f, 0.56f, 0.58f, 1.6f, 0.30f, 0.91f, 0.00f, 2000.0f,   -0.7f, { 0.22f, 0.39f, 0.89f, 0.67f, 0.00f }, 0, bach::both,        60.0f, 3100.0f, 0.07f, -1.5f, Pol2, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 16, 0.35f, 0, 0.42f, 0.00f, 0 },
        { "Atemraum",                         F,   1, Quinte,   Sine,   { Atem, Kl, Atem, Atem, Atem },    0.59f, 0.60f, 0.50f, 2.0f, 0.42f, 0.85f, 0.11f, 1600.0f,   1.0f, { 0.12f, 0.38f, 0.75f, 0.61f, 0.32f }, 0, bach::both,        60.0f, 2450.0f, 0.08f, -1.5f, Pol2, 0.32f, 0.0f,  0.0f,  0.0f, -24.0f, 8,  0.34f, 1, 0.68f, 0.32f, 0 },
        { "Obertongesang",                    A,   1, Grund,    Sine,   { Kl, Ober, Ober, Ober, Ober },    0.79f, 0.86f, 0.52f, 1.5f, 0.35f, 0.84f, 0.00f,  800.0f,  2.4f, { 0.23f, 0.85f, 0.64f, 0.56f, 0.27f }, 0, bach::both,        60.0f, 3100.0f, 0.09f, -2.0f, Pol2, 0.28f, 0.0f,  0.0f,  0.0f, -24.0f, 7,  0.29f, 1, 0.32f, 0.00f, 10 },
        { "Mönchschor",                       D,   1, Quinte,   Sine,   { Kl, Chor, Kl, Chor, Atem },      0.52f, 0.47f, 0.43f, 2.0f, 0.31f, 0.74f, 0.015f, 500.0f,   -0.7f, { 0.35f, 0.50f, 0.16f, 0.98f, 0.35f }, 0, bach::both,        60.0f, 1700.0f, 0.09f, -1.5f, Pol3, 0.32f, 0.0f,  0.0f,  0.0f, -24.0f, 16, 0.37f, 0, 0.55f, 0.12f, 2 },
        { "Schwarmlicht",                     G,   1, DurAdd9,  Tri,    { Kl, Ober, Schw, Kl, Atem },      0.49f, 0.83f, 0.18f, 1.7f, 0.43f, 0.98f, 0.02f, 2500.0f,   -1.7f, { 0.12f, 0.56f, 0.98f, 0.17f, 0.42f }, 0, bach::both,        60.0f, 2700.0f, 0.09f, -1.5f, Pol3, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 11, 0.24f, 1, 0.79f, 0.29f, 0 },
        // Light and airy (14.12.2026): little bass, the upper layers one or two octaves higher, few partials, hardly
        // any resonance, 12 dB tap wide open, plus air.
        { "Lichtung",                         D,   2, Quinte,   Sine,   { Kl, Ober, Ober, Atem, Ober },    0.50f, 0.60f, 0.60f, 3.0f, 0.50f, 1.00f, 0.00f,  800.0f,  -1.5f, { 0.25f, 0.90f, 0.70f, 0.80f, 0.35f }, 0, bach::both,        60.0f, 4200.0f, 0.12f, -1.5f, Pol2, 0.50f, 0.0f,  0.0f,  0.0f, -24.0f, 15, 0.28f, 1, 0.60f, 0.50f, 5 },
        { "Hauch",                            A,   1, Sus2,     Sine,    { Kl, Atem, Atem, Atem, Atem },  0.6f,  0.6f, 0.7f,   3.0f, 0.5f,  1.0f,  0.0f,  800.0f,  -3.7f, { 0.2f,  0.8f,  0.7f,  0.8f,  0.4f }, 0, bach::both,        60.0f, 3800.0f, 0.1f,   0.0f, Pol2, 0.5f, 0.0f,  0.1f, 0.0f, -24.0f, 15, 0.32f, 1, 0.7f, 0.7f, 0 },
        { "Glasharfe",                        E,   2, Quinte,   Sine,    { Kl, Schale, Ober, Schale, Schale }, 0.5f, 0.5f, 0.35f, 2.0f, 0.4f, 1.0f, 0.0f,  800.0f,  -2.3f, { 0.2f,  0.75f, 0.6f,  0.8f,  0.45f }, 0, bach::both,        60.0f, 4200.0f, 0.1f,   0.0f, Pol2, 0.5f, 0.0f,  0.1f, 0.0f, -24.0f, 15, 0.35f, 1, 0.5f, 0.4f, 5 },
        { "Morgennebel",                      F,   2, DurMaj7,  Sine,   { Kl, Ober, Atem, Chor, Atem },    0.56f, 0.50f, 0.48f, 2.0f, 0.44f, 1.00f, 0.00f,  800.0f,   0.7f, { 0.25f, 0.90f, 0.76f, 0.38f, 0.34f }, 0, bach::both,        60.0f, 2600.0f, 0.09f, -1.5f, Pol2, 0.35f, 0.0f,  0.0f,  0.0f, -24.0f, 15, 0.32f, 1, 0.80f, 0.60f, 9 },
        { "Hohe Weite",                       C,   2, Quinte,   Sine,    { Kl, Ober, Ober, Ober, Atem },  0.5f,  0.5f, 0.6f,   2.0f, 0.4f,  1.0f,  0.0f,  800.0f,  0.9f, { 0.25f, 0.7f,  0.6f,  0.4f,  0.15f }, 0, bach::both,        60.0f, 3800.0f, 0.1f,   0.0f, Pol2, 0.5f, 0.0f,  0.1f, 0.0f, -24.0f, 8, 0.3f, 2, 0.5f, 0.5f, 2 },
        { "Kunst der Fuge, licht",            D,   2, Quinte,   Sine,   { Kl, Ober, Ober, Atem, Ober },    0.40f, 0.50f, 0.43f, 1.5f, 0.40f, 0.90f, 0.00f,  800.0f,  -0.5f, { 0.25f, 0.77f, 0.39f, 1.00f, 0.25f }, 1, bach::both,       150.0f, 4200.0f, 0.10f, -1.5f, Pol2, 0.40f, 0.0f,  0.0f,  0.0f, -24.0f, 15, 0.27f, 1, 0.67f, 0.40f, 0 },
        // Gentle designs
        { "Segelflug",      E, 2, Sus4,   Sine,   { Kl, Kl, Kl, Kl, Kl },       0.26f, 0.65f, 0.18f, 0.8f, 0.10f, 0.94f, 0.0f,  800.0f, 0.8f, { 0.0f,  0.32f, 0.67f, 0.39f, 0.13f }, 0, bach::both,        60.0f, 4600.0f, 0.00f, -3.0f, Pol1, 0.0f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.32f, 1, 0.00f, 0.32f, 0 },
        { "Birkenholz",     A, 2, Grund,  Square, { Kl, Ober, Kl, Kl, Atem },   0.34f, 0.80f, 0.24f, 1.2f, 0.35f, 0.57f, 0.0f,  800.0f, 0.4f, { 0.0f,  0.70f, 0.52f, 0.20f, 0.0f  }, 0, bach::both,        60.0f, 1350.0f, 0.09f, -3.0f, Pol3, 0.4f, 0.03f, 0.02f, 0.0f, -24.0f,  2, 0.17f, 1, 0.92f, 0.13f, 0 },
        { "Vokalfaden",     H, 2, Quinte, Sine,   { Kl, Chor, Kl, Kl, Kl },     0.64f, 0.85f, 0.33f, 1.0f, 0.22f, 0.76f, 0.0f,  800.0f,  0.0f, { 0.08f, 0.98f, 0.0f,  0.42f, 0.26f }, 0, bach::both,        60.0f, 2900.0f, 0.06f, -1.5f, Pol2, 0.3f, 0.00f, 0.00f, 0.0f, -24.0f,  7, 0.29f, 0, 0.72f, 0.20f, 9 },
        { "Mondschale",     G, 2, Moll,   Sine,   { Kl, Kl, Schale, Kl, Kl },   0.48f, 0.46f, 0.45f, 1.4f, 0.18f, 0.90f, 0.0f,  800.0f,  1.4f, { 0.0f,  0.33f, 0.95f, 0.24f, 0.0f  }, 0, bach::both,        60.0f, 3600.0f, 0.04f, -2.0f, Pol2, 0.3f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.36f, 1, 0.46f, 0.00f, 7 },
        { "Zugvögel",       D, 2, Dur,    Tri,    { Kl, Kl, Schw, Kl, Atem },   0.36f, 1.25f, 0.14f, 1.5f, 0.32f, 1.00f, 0.0f,  800.0f, 0.0f, { 0.07f, 0.32f, 0.96f, 0.40f, 0.15f }, 0, bach::both,        60.0f, 2350.0f, 0.08f, -1.0f, Pol3, 0.5f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.24f, 1, 0.85f, 0.26f, 0 },
        { "Dünengras",      C, 2, Sus2,   Sine,   { Kl, Kl, Atem, Atem, Atem }, 0.57f, 0.72f, 0.52f, 2.0f, 0.42f, 0.98f, 0.16f, 2600.0f, 1.7f, { 0.0f,  0.32f, 0.94f, 0.36f, 0.12f }, 0, bach::both,        60.0f, 3200.0f, 0.03f, -1.5f, Pol2, 0.2f, 0.00f, 0.00f, 0.0f, -24.0f,  8, 0.30f, 2, 0.88f, 0.40f, 2 },
        { "Leere Saite",    F, 2, Quinte, Saw,    { Kl, Ober, Kl, Ober, Atem }, 0.52f, 0.94f, 0.19f, 1.0f, 0.58f, 0.83f, 0.0f,  800.0f, -0.8f, { 0.0f,  0.0f,  0.87f, 0.80f, 0.30f }, 0, bach::both,        60.0f, 1900.0f, 0.13f, -1.0f, Pol4, 0.5f, 0.06f, 0.00f, 0.0f, -24.0f, 17, 0.22f, 1, 0.70f, 0.17f, 9 },
        { "Wasserstufen",   C, 2, Grund,  Sine,   { Kl, Kl, Kl, Kl, Atem },     0.30f, 0.70f, 0.16f, 0.7f, 0.12f, 0.80f, 0.0f,  800.0f, -1.4f, { 0.0f,  0.22f, 0.52f, 0.68f, 0.14f }, 2, bach::melodyOnly, 144.0f, 3100.0f, 0.04f, -2.0f, Pol2, 0.3f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.21f, 1, 0.78f, 0.18f, 4 },
        // Under the rock
        { "Basaltbett",         C,   1, Grund,  Sine, { Ober, Kl, Kl, Kl, Kl }, 0.04f, 0.15f, 0.04f, 0.0f, 0.0f, 0.10f, 0.0f, 800.0f, 1.1f, { 0.98f, 0.065f, 0.0f, 0.0f, 0.0f }, 0, bach::both, 60.0f, 210.0f, 0.0f, -5.0f, Pol4, 0.0f, 0.0f, 0.0f, 0.0f, -24.0f, 0, 0.0f, 0, 1.00f, 0.0f, 0 },
        { "Kupferader",         Fis, 1, Quinte, Sine, { Kl, Ober, Ober, Kl, Kl }, 0.16f, 0.38f, 0.04f, 0.18f, 0.07f, 0.14f, 0.0f, 800.0f, -3.7f, { 0.95f, 0.30f, 0.20f, 0.0f, 0.0f }, 0, bach::both, 60.0f, 365.0f, 0.025f, -7.5f, Pol3, 0.08f, 0.0f, 0.0f, 0.0f, -24.0f, 0, 0.0f, 1, 0.97f, 0.0f, 0 },
        { "Im Salzstock",       D,   1, Sus4,   Sine, { Ober, Kl, Kl, Atem, Kl }, 0.21f, 0.42f, 0.13f, 0.53f, 0.10f, 0.35f, 0.0f, 800.0f, 2.9f, { 0.93f, 0.0f, 0.0f, 0.15f, 0.0f }, 0, bach::both, 60.0f, 340.0f, 0.02f, -4.5f, Pol3, 0.06f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.12f, 1, 0.98f, 0.0f, 0 },
        { "Ruhende Platte",     A,   1, Grund,  Sine, { Kl, Kl, Kl, Kl, Kl }, 0.06f, 0.24f, 0.04f, 0.0f, 0.0f, 0.13f, 0.0f, 800.0f, -2.6f, { 0.94f, 0.32f, 0.0f, 0.115f, 0.0f }, 0, bach::both, 60.0f, 265.0f, 0.0f, -8.0f, Pol4, 0.0f, 0.0f, 0.0f, 0.0f, -24.0f, 1, 0.08f, 0, 1.00f, 0.0f, 0 },
        { "Tonschiefer",        E,   1, Moll,   Sine, { Ober, Kl, Kl, Kl, Kl }, 0.14f, 0.32f, 0.075f, 0.24f, 0.055f, 0.22f, 0.0f, 800.0f, 2.7f, { 0.95f, 0.0f, 0.0f, 0.075f, 0.0f }, 0, bach::both, 60.0f, 240.0f, 0.015f, -5.0f, Pol4, 0.05f, 0.0f, 0.0f, 0.0f, -24.0f, 2, 0.07f, 0, 1.00f, 0.0f, 0 },
        { "Schacht ohne Ende",  Cis, 1, Quinte, Sine, { Ober, Kl, Kl, Kl, Kl }, 0.08f, 0.20f, 0.05f, 0.10f, 0.025f, 0.26f, 0.0f, 800.0f, 1.7f, { 0.98f, 0.0f, 0.065f, 0.0f, 0.0f }, 0, bach::both, 60.0f, 275.0f, 0.01f, -5.0f, Pol4, 0.02f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.055f, 1, 0.99f, 0.0f, 0 },
        { "Schwarzer Lehm",     G,   1, Grund,  Sine, { Ober, Ober, Kl, Kl, Kl }, 0.19f, 0.29f, 0.105f, 0.32f, 0.04f, 0.16f, 0.0f, 800.0f, 1.9f, { 0.97f, 0.10f, 0.0f, 0.0f, 0.0f }, 0, bach::both, 60.0f, 180.0f, 0.0f, -4.5f, Pol4, 0.0f, 0.0f, 0.0f, 0.0f, -24.0f, 0, 0.0f, 0, 1.00f, 0.0f, 0 },
        { "Verborgene Kluft",   Dis, 1, Dur,    Sine, { Ober, Kl, Kl, Ober, Kl }, 0.23f, 0.51f, 0.16f, 0.85f, 0.18f, 0.39f, 0.0f, 800.0f, 3.7f, { 0.94f, 0.0f, 0.0f, 0.19f, 0.0f }, 0, bach::both, 60.0f, 390.0f, 0.045f, -4.0f, Pol3, 0.15f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.10f, 1, 0.91f, 0.0f, 0 },
        { "Grauer Granit",      H,   1, Quinte, Sine, { Kl, Ober, Kl, Kl, Kl }, 0.09f, 0.46f, 0.04f, 0.0f, 0.015f, 0.11f, 0.0f, 800.0f, -3.9f, { 0.91f, 0.31f, 0.065f, 0.0f, 0.0f }, 0, bach::both, 60.0f, 300.0f, 0.01f, -7.0f, Pol3, 0.04f, 0.0f, 0.0f, 0.0f, -24.0f, 0, 0.0f, 0, 1.00f, 0.0f, 0 },
        { "Kreidegrund",        F,   1, Sus2,   Sine, { Ober, Kl, Kl, Atem, Kl }, 0.25f, 0.56f, 0.19f, 0.66f, 0.15f, 0.37f, 0.0f, 800.0f, 4.0f, { 0.91f, 0.0f, 0.0f, 0.085f, 0.0f }, 0, bach::both, 60.0f, 315.0f, 0.035f, -4.0f, Pol4, 0.12f, 0.0f, 0.0f, 0.0f, -24.0f, 1, 0.105f, 0, 0.94f, 0.0f, 0 },
        { "Hohler Berg",        Gis, 1, Grund,  Sine, { Ober, Kl, Kl, Ober, Kl }, 0.12f, 0.33f, 0.08f, 0.27f, 0.09f, 0.30f, 0.0f, 800.0f, 2.2f, { 0.96f, 0.0f, 0.0f, 0.18f, 0.0f }, 0, bach::both, 60.0f, 260.0f, 0.03f, -4.5f, Pol3, 0.10f, 0.0f, 0.0f, 0.0f, -24.0f, 2, 0.11f, 0, 0.96f, 0.0f, 0 },
        { "Erddruck",           D,   1, Grund,  Sine, { Ober, Kl, Kl, Kl, Kl }, 0.05f, 0.18f, 0.045f, 0.0f, 0.0f, 0.10f, 0.0f, 800.0f, 1.4f, { 1.00f, 0.0f, 0.0f, 0.0f, 0.0f }, 0, bach::both, 60.0f, 182.0f, 0.0f, -5.5f, Pol3, 0.0f, 0.0f, 0.0f, 0.0f, -24.0f, 0, 0.0f, 0, 1.00f, 0.0f, 0 },
        { "Weicher Tuff",       Ais, 1, Moll,   Sine, { Ober, Kl, Kl, Atem, Kl }, 0.27f, 0.65f, 0.17f, 0.76f, 0.14f, 0.44f, 0.0f, 800.0f, 4.4f, { 0.98f, 0.0f, 0.0f, 0.145f, 0.0f }, 0, bach::both, 60.0f, 375.0f, 0.02f, -4.0f, Pol3, 0.08f, 0.0f, 0.0f, 0.0f, -24.0f, 2, 0.15f, 0, 0.93f, 0.0f, 0 },
        { "Im Flöz",            E,   1, Quinte, Sine, { Kl, Ober, Ober, Kl, Kl }, 0.17f, 0.58f, 0.04f, 0.72f, 0.16f, 0.29f, 0.0f, 800.0f, -2.8f, { 0.92f, 0.27f, 0.17f, 0.0f, 0.0f }, 0, bach::both, 60.0f, 305.0f, 0.04f, -6.5f, Pol4, 0.12f, 0.0f, 0.0f, 0.0f, -24.0f, 2, 0.08f, 1, 0.95f, 0.0f, 0 },
        { "Fels im Schlaf",     C,   1, Sus4,   Sine, { Ober, Kl, Kl, Kl, Kl }, 0.11f, 0.26f, 0.06f, 0.14f, 0.12f, 0.32f, 0.0f, 800.0f, 1.4f, { 1.00f, 0.0f, 0.0f, 0.032f, 0.0f }, 0, bach::both, 60.0f, 220.0f, 0.01f, -4.0f, Pol4, 0.03f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.135f, 0, 0.99f, 0.0f, 0 },
        // Long tides
        { "Ebbe am Kai",        A,   0, Grund,  Sine, { Kl, Ober, Kl, Kl, Atem },     0.28f, 0.25f, 0.13f, 0.6f, 0.36f, 0.43f, 0.000f, 420.0f, 2.3f, { 0.0f, 0.97f, 0.15f, 0.21f, 0.00f }, 0, bach::both,        60.0f, 470.0f, 0.030f, -3.5f, Pol4, 0.25f, 0.0f, 0.0f, 0.0f, -24.0f,  2, 0.13f, 1, 1.00f, 0.021f, 0 },
        { "Erste Dünung",       D,   1, Quinte, Sine, { Kl, Kl, Atem, Atem, Kl },     0.46f, 0.48f, 0.15f, 0.9f, 0.45f, 0.53f, 0.008f, 570.0f, 2.7f, { 0.0f, 0.78f, 0.52f, 0.00f, 0.14f }, 0, bach::both,        60.0f, 720.0f, 0.064f, -5.2f, Pol3, 0.21f, 0.0f, 0.0f, 0.0f, -24.0f,  6, 0.22f, 1, 0.95f, 0.046f, 0 },
        { "Grünes Fahrwasser",  F,   1, Dur,    Sine, { Kl, Ober, Ober, Atem, Atem }, 0.39f, 0.63f, 0.26f, 1.3f, 0.39f, 0.50f, 0.006f, 840.0f, 3.7f, { 0.0f, 0.94f, 0.30f, 0.37f, 0.00f }, 0, bach::both,        60.0f, 845.0f, 0.064f, -3.1f, Pol3, 0.26f, 0.0f, 0.0f, 0.0f, -24.0f,  2, 0.17f, 1, 0.86f, 0.067f, 0 },
        { "Leine im Strom",     H,   0, Sus4,   Tri,  { Kl, Kl, Kl, Ober, Atem },     0.34f, 0.41f, 0.15f, 0.7f, 0.27f, 0.42f, 0.000f, 500.0f, 3.3f, { 0.0f, 0.78f, 0.32f, 0.36f, 0.00f }, 0, bach::both,        60.0f, 720.0f, 0.048f, -4.7f, Pol3, 0.18f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.18f, 1, 0.97f, 0.028f, 0 },
        { "Niedrigwasser",      G,   0, Quinte, Sine, { Kl, Ober, Kl, Ober, Atem },   0.31f, 0.29f, 0.12f, 0.5f, 0.20f, 0.42f, 0.000f, 350.0f, 2.9f, { 0.0f, 1.00f, 0.15f, 0.00f, 0.00f }, 0, bach::both,        60.0f, 575.0f, 0.025f, -3.6f, Pol4, 0.21f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.12f, 2, 1.00f, 0.015f, 0 },
        { "Unter dem Kiel",     Cis, 1, Moll,   Sine, { Kl, Ober, Kl, Atem, Atem },   0.51f, 0.37f, 0.22f, 1.1f, 0.44f, 0.47f, 0.012f, 380.0f, 4.0f, { 0.0f, 0.98f, 0.15f, 0.38f, 0.00f }, 0, bach::both,        60.0f, 555.0f, 0.040f, -3.0f, Pol4, 0.31f, 0.0f, 0.0f, 0.0f, -24.0f,  4, 0.17f, 1, 0.98f, 0.031f, 0 },
        { "Rücklauf",           E,   1, Sus2,   Sine, { Kl, Kl, Kl, Kl, Atem },       0.56f, 0.71f, 0.18f, 1.6f, 0.52f, 0.65f, 0.016f, 820.0f, 4.8f, { 0.0f, 0.78f, 0.31f, 0.38f, 0.00f }, 0, bach::both,        60.0f, 580.0f, 0.082f, -6.0f, Pol4, 0.20f, 0.0f, 0.0f, 0.0f, -24.0f,  6, 0.16f, 1, 0.90f, 0.062f, 3 },
        { "Breite Bucht",       G,   1, Grund,  Sine, { Kl, Ober, Ober, Ober, Atem }, 0.38f, 0.35f, 0.19f, 0.9f, 0.32f, 0.50f, 0.000f, 650.0f, 4.6f, { 0.0f, 0.94f, 0.52f, 0.23f, 0.00f }, 0, bach::both,        60.0f, 785.0f, 0.052f, -3.4f, Pol3, 0.28f, 0.0f, 0.0f, 0.0f, -24.0f,  8, 0.24f, 1, 0.92f, 0.055f, 0 },
        { "Sog im Priel",       Gis, 0, Moll7,  Sine, { Kl, Ober, Ober, Kl, Atem },   0.53f, 0.58f, 0.29f, 1.5f, 0.47f, 0.45f, 0.032f, 490.0f, 4.4f, { 0.0f, 1.00f, 0.15f, 0.23f, 0.00f }, 0, bach::both,        60.0f, 635.0f, 0.046f, -3.0f, Pol4, 0.27f, 0.0f, 0.0f, 0.0f, -24.0f,  6, 0.16f, 1, 0.99f, 0.037f, 0 },
        { "Watt bei Nacht",     Dis, 1, Moll,   Tri,  { Kl, Kl, Ober, Kl, Atem },     0.29f, 0.33f, 0.17f, 0.6f, 0.22f, 0.46f, 0.000f, 390.0f, 4.8f, { 0.0f, 0.78f, 0.23f, 0.21f, 0.00f }, 0, bach::both,        60.0f, 485.0f, 0.044f, -5.3f, Pol4, 0.14f, 0.0f, 0.0f, 0.0f, -24.0f,  4, 0.14f, 1, 1.00f, 0.018f, 0 },
        { "Hafenschlaf",        Ais, 0, Grund,  Sine, { Kl, Ober, Ober, Atem, Atem }, 0.33f, 0.27f, 0.14f, 0.5f, 0.24f, 0.43f, 0.000f, 450.0f, 3.1f, { 0.0f, 1.00f, 0.15f, 0.14f, 0.00f }, 0, bach::both,        60.0f, 530.0f, 0.020f, -3.3f, Pol4, 0.10f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.17f, 1, 0.99f, 0.024f, 0 },
        { "Flutmarke",          Fis, 1, Sus4,   Sine, { Kl, Kl, Kl, Kl, Atem },       0.48f, 0.79f, 0.17f, 1.4f, 0.43f, 0.76f, 0.010f, 900.0f, 3.2f, { 0.0f, 0.78f, 0.26f, 0.38f, 0.14f }, 0, bach::both,        60.0f, 835.0f, 0.078f, -5.7f, Pol3, 0.23f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.23f, 1, 0.87f, 0.080f, 0 },
        { "Außenriff",          C,   1, Quinte, Sine, { Kl, Ober, Ober, Atem, Atem }, 0.44f, 0.55f, 0.23f, 1.2f, 0.37f, 0.45f, 0.005f, 730.0f, 4.0f, { 0.0f, 0.94f, 0.49f, 0.00f, 0.14f }, 0, bach::both,        60.0f, 755.0f, 0.069f, -3.0f, Pol3, 0.30f, 0.0f, 0.0f, 0.0f, -24.0f,  6, 0.19f, 1, 0.94f, 0.049f, 3 },
        { "Gezeitenbogen",      E,   1, Dur,    Tri,  { Kl, Kl, Kl, Kl, Atem },       0.55f, 0.85f, 0.14f, 1.7f, 0.50f, 0.61f, 0.000f, 800.0f, 5.5f, { 0.0f, 0.78f, 0.30f, 0.38f, 0.00f }, 0, bach::both,        60.0f, 850.0f, 0.090f, -4.6f, Pol3, 0.27f, 0.0f, 0.0f, 0.0f, -24.0f,  2, 0.15f, 2, 0.85f, 0.058f, 0 },
        { "Die letzte Fähre",   A,   0, Sus2,   Sine, { Kl, Ober, Ober, Atem, Atem }, 0.36f, 0.46f, 0.20f, 1.0f, 0.34f, 0.46f, 0.000f, 610.0f, 2.4f, { 0.0f, 1.00f, 0.15f, 0.38f, 0.00f }, 0, bach::both,        60.0f, 660.0f, 0.034f, -3.0f, Pol3, 0.26f, 0.0f, 0.0f, 0.0f, -24.0f,  8, 0.23f, 1, 0.97f, 0.041f, 0 },
        // Wood and felt
        { "Erlenkern",         C,   2, Quinte, Tri,    { Ober, Ober, Kl, Ober, Ober },   0.24f, 0.52f, 0.16f, 0.7f, 0.21f, 0.38f, 0.003f,  760.0f, 2.5f, { 0.66f, 0.00f, 0.49f, 0.00f, 0.12f }, 0, bach::both, 60.0f, 1060.0f, 0.06f, -3.0f, Pol3, 0.25f, 0.010f, 0.02f, 0.0f, -24.0f,  2, 0.16f, 0, 0.98f, 0.06f, 0 },
        { "Filzhammer",        E,   2, Grund,  Square, { Ober, Ober, Kl, Ober, Atem },   0.18f, 0.68f, 0.12f, 0.5f, 0.13f, 0.36f, 0.011f,  820.0f, 2.3f, { 0.61f, 0.44f, 0.28f, 0.00f, 0.00f }, 0, bach::both, 60.0f,  875.0f, 0.05f, -3.6f, Pol4, 0.22f, 0.000f, 0.00f, 0.0f, -24.0f,  1, 0.10f, 1, 1.00f, 0.04f, 0 },
        { "Runde Bohrung",     D,   2, Sus4,   Square, { Ober, Ober, Ober, Kl, Atem },   0.32f, 0.61f, 0.21f, 1.2f, 0.30f, 0.48f, 0.008f,  960.0f, 4.0f, { 0.66f, 0.15f, 0.54f, 0.23f, 0.00f }, 0, bach::both, 60.0f, 1290.0f, 0.10f, -3.3f, Pol3, 0.30f, 0.012f, 0.02f, 0.0f, -24.0f,  2, 0.19f, 0, 0.92f, 0.07f, 0 },
        { "Buchsbaum",         G,   2, Dur,    Tri,    { Ober, Ober, Ober, Kl, Atem },   0.26f, 0.74f, 0.14f, 0.6f, 0.18f, 0.33f, 0.000f,  800.0f, 1.4f, { 0.75f, 0.39f, 0.61f, 0.35f, 0.00f }, 0, bach::both, 60.0f, 1120.0f, 0.08f, -2.8f, Pol4, 0.36f, 0.020f, 0.02f, 0.0f, -24.0f,  1, 0.13f, 0, 0.96f, 0.05f, 3 },
        { "Zedernspan",        Cis, 2, Moll,   Square, { Ober, Ober, Ober, Kl, Atem },   0.37f, 0.82f, 0.26f, 1.5f, 0.34f, 0.61f, 0.014f, 1150.0f, 4.5f, { 0.52f, 0.54f, 0.00f, 0.13f, 0.00f }, 0, bach::both, 60.0f, 1410.0f, 0.08f, -2.0f, Pol3, 0.21f, 0.000f, 0.00f, 0.0f, -24.0f, 17, 0.15f, 1, 0.90f, 0.11f, 0 },
        { "Wollfutter",        F,   2, Grund,  Tri,    { Ober, Ober, Ober, Ober, Ober }, 0.16f, 0.40f, 0.10f, 0.5f, 0.12f, 0.32f, 0.000f,  600.0f, 1.0f, { 0.57f, 0.00f, 0.69f, 0.32f, 0.00f }, 0, bach::both, 60.0f,  800.0f, 0.04f, -2.6f, Pol4, 0.19f, 0.000f, 0.00f, 0.0f, -24.0f,  1, 0.12f, 0, 1.00f, 0.03f, 0 },
        { "Helle Maserung",    Fis, 2, Quinte, Tri,    { Ober, Ober, Kl, Ober, Atem },   0.41f, 0.93f, 0.29f, 1.6f, 0.38f, 0.67f, 0.011f, 1300.0f, 4.3f, { 0.63f, 0.32f, 0.50f, 0.13f, 0.12f }, 0, bach::both, 60.0f, 1550.0f, 0.07f, -2.7f, Pol3, 0.23f, 0.000f, 0.00f, 0.0f, -24.0f, 17, 0.21f, 1, 0.82f, 0.14f, 0 },
        { "Dunkle Beize",      Dis, 2, Moll,   Sine,   { Ober, Ober, Ober, Kl, Ober },   0.22f, 0.48f, 0.15f, 0.8f, 0.17f, 0.40f, 0.000f,  660.0f, 3.5f, { 0.62f, 0.49f, 0.59f, 0.14f, 0.00f }, 0, bach::both, 60.0f,  950.0f, 0.06f, -3.4f, Pol4, 0.32f, 0.032f, 0.04f, 0.0f, -24.0f,  2, 0.14f, 1, 0.99f, 0.04f, 0 },
        { "Astloch",           G,   2, Sus2,   Square, { Ober, Ober, Ober, Kl, Atem },   0.35f, 0.77f, 0.23f, 1.3f, 0.27f, 0.55f, 0.005f, 1040.0f, 4.2f, { 0.70f, 0.00f, 0.42f, 0.30f, 0.00f }, 0, bach::both, 60.0f, 1360.0f, 0.11f, -4.2f, Pol3, 0.29f, 0.000f, 0.00f, 0.0f, -24.0f,  1, 0.16f, 0, 0.94f, 0.08f, 0 },
        { "Leim und Harz",     D,   2, Dur,    Tri,    { Ober, Ober, Kl, Kl, Atem },     0.30f, 0.59f, 0.11f, 0.6f, 0.23f, 0.37f, 0.000f,  800.0f, 3.9f, { 0.61f, 0.51f, 0.36f, 0.27f, 0.00f }, 0, bach::both, 60.0f, 1200.0f, 0.08f, -4.0f, Pol3, 0.28f, 0.015f, 0.01f, 0.0f, -24.0f,  2, 0.17f, 0, 0.95f, 0.07f, 3 },
        { "Unter dem Deckel",  C,   2, Grund,  Tri,    { Ober, Ober, Atem, Atem, Ober }, 0.20f, 0.44f, 0.13f, 0.7f, 0.16f, 0.35f, 0.006f,  600.0f, 1.4f, { 0.66f, 0.49f, 0.53f, 0.00f, 0.00f }, 0, bach::both, 60.0f,  835.0f, 0.05f, -2.4f, Pol4, 0.35f, 0.000f, 0.00f, 0.0f, -24.0f,  1, 0.11f, 1, 1.00f, 0.03f, 4 },
        { "Dünnes Furnier",    E,   2, Sus4,   Square, { Ober, Ober, Ober, Kl, Atem },   0.43f, 1.00f, 0.19f, 1.8f, 0.40f, 0.65f, 0.021f, 1250.0f, 6.0f, { 0.43f, 0.00f, 0.50f, 0.15f, 0.055f }, 0, bach::both, 60.0f, 1500.0f, 0.06f, -2.0f, Pol3, 0.18f, 0.000f, 0.00f, 0.0f, -24.0f, 17, 0.17f, 1, 0.85f, 0.13f, 0 },
        { "Weicher Kork",      F,   2, Moll,   Tri,    { Ober, Ober, Ober, Ober, Ober }, 0.29f, 0.57f, 0.25f, 1.1f, 0.24f, 0.50f, 0.000f,  880.0f, 2.6f, { 0.57f, 0.18f, 0.61f, 0.41f, 0.07f }, 0, bach::both, 60.0f, 1020.0f, 0.07f, -2.7f, Pol4, 0.24f, 0.000f, 0.00f, 0.0f, -24.0f, 17, 0.18f, 0, 0.97f, 0.06f, 0 },
        { "Eichendiele",       Cis, 2, Dom7,   Tri,    { Ober, Ober, Ober, Kl, Ober },   0.27f, 0.65f, 0.14f, 0.8f, 0.20f, 0.43f, 0.004f,  700.0f, 2.3f, { 0.74f, 0.50f, 0.25f, 0.45f, 0.055f }, 0, bach::both, 60.0f, 1190.0f, 0.07f, -3.1f, Pol4, 0.33f, 0.018f, 0.02f, 0.0f, -24.0f,  1, 0.14f, 1, 0.98f, 0.05f, 0 },
        { "Die alte Truhe",    Dis, 2, Quinte, Square, { Ober, Ober, Kl, Atem, Atem },   0.39f, 0.86f, 0.18f, 1.4f, 0.42f, 0.53f, 0.013f,  740.0f, 4.4f, { 0.68f, 0.45f, 0.32f, 0.00f, 0.00f }, 0, bach::both, 60.0f, 1080.0f, 0.09f, -2.8f, Pol4, 0.30f, 0.020f, 0.02f, 0.0f, -24.0f,  2, 0.22f, 1, 0.93f, 0.08f, 0 },
        // Voices in the Court
        { "Am Torbogen",           D,   2, Quinte,  Sine, { Kl, Chor, Kl, Kl, Kl },       0.48f, 0.62f, 0.28f, 1.1f, 0.19f, 0.80f, 0.000f, 1200.0f, 4.0f, { 0.00f, 1.00f, 0.00f, 0.00f, 0.105f }, 0, bach::both,        60.0f, 2480.0f, 0.045f, -1.8f, Pol2, 0.22f, 0.00f, 0.00f, 0.0f, -24.0f,  7, 0.31f, 0, 0.69f, 0.15f, 0 },
        { "Ein Mund voll Nacht",   C,   2, Moll,    Sine, { Kl, Chor, Kl, Atem, Kl },     0.41f, 0.46f, 0.23f, 0.8f, 0.17f, 0.61f, 0.009f,  900.0f, 6.0f, { 0.00f, 1.00f, 0.00f, 0.085f, 0.00f }, 0, bach::both,        60.0f, 1750.0f, 0.030f, -1.5f, Pol3, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.28f, 1, 0.73f, 0.08f, 0 },
        { "Ruf vom Brunnen",       G,   2, Sus4,    Sine, { Kl, Kl, Chor, Atem, Kl },     0.57f, 0.74f, 0.20f, 0.6f, 0.28f, 0.71f, 0.005f, 1470.0f, 3.3f, { 0.00f, 0.18f, 0.94f, 0.085f, 0.00f }, 0, bach::both,        60.0f, 2730.0f, 0.075f, -2.5f, Pol2, 0.23f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.26f, 0, 0.71f, 0.16f, 0 },
        { "Offene Küche",          A,   2, Dur,     Sine, { Kl, Chor, Kl, Kl, Kl },       0.63f, 0.98f, 0.41f, 1.4f, 0.24f, 0.49f, 0.013f, 1680.0f, 2.2f, { 0.00f, 1.00f, 0.00f, 0.075f, 0.00f }, 0, bach::both,        60.0f, 2940.0f, 0.040f, -1.7f, Pol2, 0.19f, 0.00f, 0.00f, 0.0f, -24.0f,  2, 0.17f, 1, 0.64f, 0.18f, 0 },
        { "Summen im Efeu",        F,   2, Grund,   Sine, { Kl, Atem, Chor, Atem, Kl },   0.51f, 0.67f, 0.34f, 1.3f, 0.16f, 0.74f, 0.018f, 1150.0f, 2.9f, { 0.00f, 0.18f, 0.92f, 0.11f, 0.00f }, 0, bach::both,        60.0f, 2250.0f, 0.038f, -3.1f, Pol3, 0.16f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.24f, 1, 0.86f, 0.21f, 9 },
        { "Vor der Schwelle",      Dis, 2, Sus2,    Sine, { Kl, Chor, Kl, Kl, Kl },       0.39f, 0.53f, 0.22f, 0.7f, 0.12f, 0.56f, 0.000f, 1250.0f, 4.6f, { 0.00f, 1.00f, 0.00f, 0.055f, 0.00f }, 0, bach::both,        60.0f, 2150.0f, 0.040f, -2.1f, Pol2, 0.20f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.22f, 1, 0.73f, 0.10f, 0 },
        { "Lippen im Licht",       H,   2, DurMaj7, Sine, { Kl, Chor, Kl, Atem, Ober },   0.68f, 1.04f, 0.37f, 1.7f, 0.32f, 0.78f, 0.007f, 1800.0f, -0.2f, { 0.00f, 1.00f, 0.00f, 0.075f, 0.105f }, 0, bach::both,        60.0f, 3100.0f, 0.034f, -1.5f, Pol2, 0.21f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.24f, 1, 0.62f, 0.24f, 0 },
        { "Hinter den Läden",      Cis, 2, Moll7,   Sine, { Kl, Ober, Chor, Ober, Atem }, 0.45f, 0.49f, 0.26f, 0.9f, 0.22f, 0.64f, 0.015f,  980.0f, 2.9f, { 0.00f, 0.26f, 0.94f, 0.07f, 0.08f }, 0, bach::both,        60.0f, 1820.0f, 0.052f, -2.2f, Pol3, 0.24f, 0.00f, 0.00f, 0.0f, -24.0f,  7, 0.32f, 0, 0.89f, 0.09f, 9 },
        { "Hoher Alt",             Ais, 2, Quinte,  Sine, { Kl, Ober, Chor, Kl, Kl },     0.59f, 0.86f, 0.30f, 1.6f, 0.27f, 0.54f, 0.000f, 1500.0f, 5.1f, { 0.00f, 0.18f, 0.93f, 0.00f, 0.00f }, 0, bach::both,        60.0f, 2860.0f, 0.043f, -3.5f, Pol2, 0.14f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.19f, 0, 0.67f, 0.17f, 9 },
        { "Steinerne Kehle",       E,   2, Grund,   Sine, { Kl, Chor, Kl, Kl, Kl },       0.36f, 0.40f, 0.20f, 0.6f, 0.10f, 0.65f, 0.000f, 1000.0f, 6.0f, { 0.00f, 1.00f, 0.00f, 0.15f, 0.00f }, 0, bach::both,        60.0f, 2010.0f, 0.080f, -2.0f, Pol3, 0.30f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.33f, 0, 0.75f, 0.08f, 0 },
        { "Wäsche im Hof",         Fis, 2, Dur,     Sine, { Kl, Ober, Chor, Atem, Kl },   0.72f, 1.10f, 0.44f, 2.0f, 0.36f, 0.84f, 0.019f, 1650.0f, 4.4f, { 0.00f, 0.22f, 0.94f, 0.145f, 0.00f }, 0, bach::both,        60.0f, 3010.0f, 0.049f, -2.6f, Pol2, 0.15f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.23f, 0, 0.74f, 0.23f, 9 },
        { "Im Treppenhaus",        Gis, 2, Dom7,    Sine, { Kl, Chor, Kl, Ober, Kl },     0.55f, 0.91f, 0.32f, 1.2f, 0.26f, 0.62f, 0.010f, 1380.0f, 2.1f, { 0.00f, 1.00f, 0.00f, 0.085f, 0.065f }, 0, bach::both,        60.0f, 2570.0f, 0.055f, -1.7f, Pol2, 0.27f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.20f, 0, 0.70f, 0.14f, 0 },
        { "Kleines Gebet",         F,   2, Sus4,    Sine, { Ober, Chor, Kl, Kl, Kl },     0.43f, 0.58f, 0.24f, 0.8f, 0.14f, 0.72f, 0.000f, 1100.0f, 5.0f, { 0.115f, 1.00f, 0.00f, 0.065f, 0.00f }, 0, bach::both,        60.0f, 2210.0f, 0.036f, -1.6f, Pol3, 0.20f, 0.00f, 0.00f, 0.0f, -24.0f,  7, 0.34f, 0, 0.78f, 0.12f, 0 },
        { "Eine Stimme bleibt",    A,   2, Grund,   Sine, { Kl, Chor, Kl, Kl, Kl },       0.66f, 0.77f, 0.35f, 1.5f, 0.20f, 0.48f, 0.006f, 1520.0f, 3.4f, { 0.045f, 1.00f, 0.00f, 0.00f, 0.00f }, 0, bach::both,        60.0f, 2660.0f, 0.025f, -1.8f, Pol2, 0.12f, 0.00f, 0.00f, 0.0f, -24.0f,  2, 0.17f, 0, 0.65f, 0.13f, 0 },
        { "Abendlied ohne Worte",  D,   2, Moll,    Sine, { Kl, Ober, Chor, Atem, Kl },   0.52f, 0.44f, 0.27f, 1.0f, 0.21f, 0.76f, 0.011f, 1060.0f, 1.5f, { 0.00f, 0.29f, 0.94f, 0.13f, 0.00f }, 0, bach::both,        60.0f, 1900.0f, 0.045f, -2.1f, Pol3, 0.26f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.32f, 0, 0.84f, 0.10f, 0 },
        // Passages
        { "Der erste Bogen",       D,   2, Quinte, Sine, { Kl, Kl, Kl, Kl, Kl },           0.18f, 0.46f, 0.11f, 0.4f, 0.06f, 0.65f, 0.000f,  800.0f, -1.3f, { 0.00f, 0.36f, 0.19f, 0.70f, 0.00f }, 1, bach::melodyOnly, 216.0f, 2450.0f, 0.015f, -3.6f, Pol2, 0.14f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.18f, 0, 0.92f, 0.00f, 0 },
        { "Säulenfolge",           F,   2, Grund,  Sine, { Kl, Kl, Ober, Ober, Ober },     0.26f, 0.53f, 0.16f, 0.7f, 0.13f, 0.61f, 0.000f,  800.0f,  2.0f, { 0.12f, 0.34f, 0.49f, 0.59f, 0.10f }, 1, bach::chordsOnly, 288.0f, 2360.0f, 0.035f, -2.8f, Pol3, 0.28f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.14f, 0, 0.91f, 0.00f, 0 },
        { "Licht auf Stufen",      G,   2, Dur,    Tri,  { Kl, Ober, Kl, Kl, Atem },       0.35f, 0.79f, 0.19f, 0.9f, 0.21f, 0.76f, 0.004f, 1480.0f,  0.9f, { 0.00f, 0.43f, 0.27f, 0.76f, 0.11f }, 2, bach::melodyOnly, 192.0f, 3150.0f, 0.045f, -2.4f, Pol2, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f,  2, 0.19f, 0, 0.80f, 0.08f, 0 },
        { "Geöffnete Tür",         E,   2, Grund,  Sine, { Ober, Ober, Ober, Kl, Ober },   0.24f, 0.65f, 0.13f, 0.6f, 0.18f, 0.79f, 0.000f,  800.0f,  0.6f, { 0.00f, 0.45f, 0.43f, 0.57f, 0.20f }, 2, bach::both,       240.0f, 3380.0f, 0.030f, -2.8f, Pol2, 0.16f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.23f, 1, 0.75f, 0.00f, 0 },
        { "Schritt zurück",        A,   2, Grund,  Sine, { Kl, Ober, Kl, Atem, Atem },     0.38f, 0.82f, 0.27f, 1.3f, 0.24f, 0.81f, 0.012f, 1380.0f,  1.8f, { 0.00f, 0.44f, 0.00f, 0.90f, 0.00f }, 3, bach::melodyOnly, 160.0f, 2910.0f, 0.040f, -2.1f, Pol3, 0.16f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.19f, 1, 0.84f, 0.05f, 9 },
        { "Im Seitenschiff",       Dis, 2, Grund,  Sine, { Ober, Ober, Chor, Ober, Ober }, 0.21f, 0.48f, 0.18f, 0.8f, 0.10f, 0.55f, 0.005f,  880.0f,  2.7f, { 0.09f, 0.52f, 0.17f, 0.72f, 0.00f }, 3, bach::chordsOnly, 224.0f, 2050.0f, 0.055f, -1.8f, Pol3, 0.32f, 0.00f, 0.00f, 0.0f, -24.0f,  2, 0.24f, 0, 0.94f, 0.00f, 4 },
        { "Zwei Geländer",         H,   2, Moll,   Sine, { Kl, Ober, Kl, Kl, Atem },       0.29f, 0.71f, 0.15f, 0.8f, 0.12f, 0.72f, 0.000f,  800.0f,  0.7f, { 0.00f, 0.46f, 0.17f, 0.72f, 0.055f }, 4, bach::melodyOnly, 192.0f, 2670.0f, 0.020f, -3.1f, Pol3, 0.19f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.21f, 0, 0.88f, 0.025f, 0 },
        { "Kleine Prozession",     G,   2, Grund,  Tri,  { Ober, Ober, Ober, Kl, Ober },   0.32f, 0.62f, 0.17f, 1.0f, 0.22f, 0.69f, 0.000f,  800.0f,  2.0f, { 0.06f, 0.50f, 0.32f, 0.69f, 0.18f }, 4, bach::both,       264.0f, 2610.0f, 0.050f, -2.1f, Pol3, 0.26f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.24f, 1, 0.87f, 0.00f, 0 },
        { "Pendel im Gang",        Fis, 2, Quinte, Sine, { Kl, Kl, Kl, Kl, Kl },           0.14f, 0.35f, 0.08f, 0.3f, 0.05f, 0.80f, 0.000f,  800.0f,  1.0f, { 0.00f, 0.33f, 0.16f, 0.63f, 0.00f }, 5, bach::melodyOnly, 120.0f, 3260.0f, 0.010f, -4.0f, Pol2, 0.10f, 0.00f, 0.00f, 0.0f, -24.0f,  1, 0.13f, 1, 0.94f, 0.00f, 0 },
        { "Zwischen den Pfeilern", D,   2, Grund,  Sine, { Ober, Ober, Ober, Ober, Ober }, 0.34f, 0.76f, 0.25f, 1.1f, 0.25f, 0.77f, 0.000f,  800.0f,  2.3f, { 0.00f, 0.52f, 0.61f, 0.63f, 0.16f }, 5, bach::chordsOnly, 168.0f, 3020.0f, 0.035f, -2.0f, Pol2, 0.22f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.19f, 1, 0.89f, 0.00f, 0 },
        { "Die Wendeltreppe",      C,   2, Grund,  Sine, { Kl, Kl, Kl, Atem, Atem },       0.23f, 0.42f, 0.14f, 0.5f, 0.09f, 0.59f, 0.006f, 1020.0f,  0.4f, { 0.00f, 0.26f, 0.00f, 0.88f, 0.00f }, 6, bach::melodyOnly, 384.0f, 2240.0f, 0.025f, -2.3f, Pol3, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.25f, 0, 0.93f, 0.00f, 4 },
        { "Versetzte Fenster",     Gis, 2, Grund,  Sine, { Kl, Kl, Ober, Kl, Kl },         0.31f, 0.57f, 0.10f, 0.7f, 0.14f, 0.82f, 0.000f,  800.0f,  1.2f, { 0.00f, 0.29f, 0.17f, 0.66f, 0.00f }, 6, bach::both,       320.0f, 2830.0f, 0.020f, -3.2f, Pol2, 0.12f, 0.00f, 0.00f, 0.0f, -24.0f,  2, 0.16f, 1, 0.90f, 0.00f, 9 },
        { "Weg ins Freie",         Ais, 2, Sus4,   Sine, { Kl, Kl, Ober, Ober, Atem },     0.42f, 0.90f, 0.23f, 1.4f, 0.28f, 0.78f, 0.000f,  800.0f,  2.6f, { 0.00f, 0.26f, 0.00f, 0.92f, 0.00f }, 7, bach::melodyOnly, 144.0f, 3450.0f, 0.060f, -1.7f, Pol2, 0.14f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.21f, 1, 0.70f, 0.12f, 0 },
        { "Stein um Stein",        Cis, 2, Grund,  Sine, { Kl, Kl, Kl, Kl, Kl },           0.27f, 0.51f, 0.12f, 0.6f, 0.11f, 0.63f, 0.000f,  800.0f,  0.8f, { 0.00f, 0.44f, 0.35f, 0.44f, 0.00f }, 7, bach::chordsOnly, 192.0f, 2510.0f, 0.025f, -3.0f, Pol2, 0.27f, 0.00f, 0.00f, 0.0f, -24.0f,  2, 0.18f, 1, 0.92f, 0.00f, 4 },
        { "Rückkehr zur Pforte",   E,   2, Grund,  Sine, { Kl, Ober, Kl, Atem, Ober },     0.16f, 0.39f, 0.20f, 0.4f, 0.07f, 0.48f, 0.003f, 1150.0f,  2.4f, { 0.05f, 0.46f, 0.29f, 0.53f, 0.08f }, 1, bach::both,        96.0f, 2310.0f, 0.030f, -2.5f, Pol3, 0.24f, 0.00f, 0.00f, 0.0f, -24.0f,  1, 0.15f, 0, 0.90f, 0.00f, 0 },
        // Silk trails
        { "Lose Litze",           C,   2, Quinte,  Tri,  { Kl, Ober, Schw, Kl, Kl },      0.23f, 0.78f, 0.151f, 0.8f, 0.24f, 0.89f, 0.000f, 1650.0f, 1.5f, { 0.00f, 0.32f, 0.96f, 0.00f, 0.00f }, 0, bach::both,        60.0f, 2580.0f, 0.055f, -1.8f, Pol2, 0.26f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.22f, 1, 0.87f, 0.17f, 0 },
        { "Weißer Kettfaden",     E,   2, Grund,   Sine, { Kl, Ober, Schw, Kl, Kl },      0.19f, 0.65f, 0.055f, 0.4f, 0.13f, 0.84f, 0.000f, 1750.0f, 3.4f, { 0.00f, 0.24f, 0.90f, 0.00f, 0.00f }, 0, bach::both,        60.0f, 2820.0f, 0.025f, -3.0f, Pol2, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.26f, 1, 0.97f, 0.15f, 0 },
        { "Wogender Saum",        F,   2, Sus4,    Tri,  { Kl, Kl, Schw, Atem, Kl },      0.43f, 1.24f, 0.176f, 1.4f, 0.44f, 0.99f, 0.012f, 1560.0f, 0.5f, { 0.03f, 0.22f, 1.00f, 0.16f, 0.00f }, 0, bach::both,        60.0f, 2190.0f, 0.088f, -1.6f, Pol3, 0.31f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.27f, 1, 0.81f, 0.22f, 0 },
        { "Feiner Köper",         A,   2, Moll,    Sine, { Kl, Ober, Schw, Kl, Kl },      0.32f, 0.93f, 0.093f, 0.7f, 0.18f, 0.88f, 0.000f, 1800.0f, 2.1f, { 0.00f, 0.31f, 0.93f, 0.11f, 0.00f }, 0, bach::both,        60.0f, 2500.0f, 0.045f, -2.7f, Pol3, 0.23f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.24f, 1, 0.93f, 0.16f, 0 },
        { "Schräger Schnitt",     Dis, 2, Dur,     Tri,  { Kl, Atem, Kl, Schw, Kl },      0.39f, 1.13f, 0.078f, 1.0f, 0.37f, 0.96f, 0.006f, 2200.0f, -0.2f, { 0.00f, 0.29f, 0.00f, 0.94f, 0.00f }, 0, bach::both,        60.0f, 2360.0f, 0.064f, -1.5f, Pol3, 0.21f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.21f, 1, 0.88f, 0.20f, 9 },
        { "Seide auf Wasser",     G,   2, Grund,   Sine, { Kl, Kl, Schw, Atem, Kl },      0.27f, 0.71f, 0.126f, 0.9f, 0.20f, 1.00f, 0.005f, 1450.0f, 3.5f, { 0.00f, 0.17f, 0.89f, 0.13f, 0.00f }, 0, bach::both,        60.0f, 2960.0f, 0.034f, -3.2f, Pol2, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.32f, 1, 0.91f, 0.26f, 0 },
        { "Schmale Falte",        H,   2, Quinte,  Tri,  { Kl, Ober, Schw, Kl, Kl },      0.21f, 0.86f, 0.062f, 0.5f, 0.15f, 0.78f, 0.000f, 1300.0f, 2.0f, { 0.00f, 0.27f, 0.92f, 0.07f, 0.00f }, 0, bach::both,        60.0f, 2050.0f, 0.049f, -2.1f, Pol3, 0.27f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.19f, 0, 0.95f, 0.14f, 0 },
        { "Sieben Fäden",         D,   2, Sus2,    Tri,  { Kl, Ober, Schw, Kl, Kl },      0.36f, 1.31f, 0.137f, 1.2f, 0.17f, 0.97f, 0.000f, 1950.0f, 0.6f, { 0.00f, 0.08f, 1.00f, 0.078f, 0.00f }, 0, bach::both,        60.0f, 1950.0f, 0.033f, -1.7f, Pol3, 0.17f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.20f, 1, 0.96f, 0.15f, 9 },
        { "Webstuhl im Schlaf",   Cis, 2, Moll7,   Sine, { Ober, Ober, Schw, Atem, Ober }, 0.25f, 0.75f, 0.103f, 0.6f, 0.22f, 0.82f, 0.004f, 1300.0f, -1.4f, { 0.06f, 0.36f, 0.95f, 0.035f, 0.075f }, 0, bach::both,        60.0f, 1950.0f, 0.073f, -3.1f, Pol3, 0.35f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.30f, 1, 0.97f, 0.13f, 7 },
        { "Gold im Schussfaden",  Fis, 2, DurMaj7, Sine, { Kl, Kl, Kl, Schw, Ober },      0.41f, 1.18f, 0.084f, 1.0f, 0.28f, 0.98f, 0.000f, 2150.0f, 1.2f, { 0.00f, 0.21f, 0.09f, 0.94f, 0.18f }, 0, bach::both,        60.0f, 3040.0f, 0.041f, -2.6f, Pol2, 0.20f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.27f, 1, 0.84f, 0.23f, 0 },
        { "Leichter Zug",         Gis, 2, Dur,     Tri,  { Kl, Ober, Schw, Ober, Atem },  0.48f, 1.55f, 0.118f, 1.5f, 0.41f, 1.00f, 0.016f, 2300.0f, 0.0f, { 0.00f, 0.26f, 0.99f, 0.12f, 0.21f }, 0, bach::both,        60.0f, 2840.0f, 0.079f, -1.8f, Pol2, 0.28f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.23f, 1, 0.76f, 0.27f, 9 },
        { "Tuch im Gegenlicht",   Ais, 2, Sus4,    Sine, { Kl, Kl, Schw, Ober, Kl },      0.34f, 1.02f, 0.097f, 0.8f, 0.23f, 0.96f, 0.000f, 2100.0f, 2.7f, { 0.00f, 0.09f, 0.92f, 0.16f, 0.00f }, 0, bach::both,        60.0f, 3200.0f, 0.031f, -2.8f, Pol2, 0.15f, 0.00f, 0.00f, 0.0f, -24.0f, 15, 0.31f, 1, 0.86f, 0.29f, 0 },
        { "Faltenwurf",           E,   2, Moll,    Sine, { Kl, Kl, Kl, Schw, Kl },        0.45f, 1.38f, 0.159f, 1.6f, 0.33f, 0.92f, 0.000f, 1550.0f, -0.4f, { 0.00f, 0.20f, 0.00f, 0.92f, 0.09f }, 0, bach::both,        60.0f, 2280.0f, 0.058f, -2.3f, Pol3, 0.30f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.25f, 0, 0.94f, 0.18f, 0 },
        { "Spule im Lauf",        G,   2, Sus2,    Tri,  { Kl, Kl, Schw, Ober, Kl },      0.28f, 1.49f, 0.081f, 0.7f, 0.31f, 0.86f, 0.007f, 1850.0f, 1.2f, { 0.00f, 0.24f, 0.96f, 0.22f, 0.00f }, 0, bach::both,        60.0f, 2730.0f, 0.092f, -1.4f, Pol2, 0.32f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.21f, 1, 0.83f, 0.19f, 0 },
        { "Offenes Gewebe",       F,   2, Quinte,  Sine, { Ober, Kl, Kl, Schw, Atem },    0.37f, 0.89f, 0.110f, 1.1f, 0.26f, 1.00f, 0.000f, 2000.0f, 0.3f, { 0.045f, 0.23f, 0.00f, 0.93f, 0.17f }, 0, bach::both,        60.0f, 3110.0f, 0.038f, -2.5f, Pol2, 0.22f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.26f, 1, 0.89f, 0.25f, 0 },
        // Porcelain
        { "Blauer Teller",         F,   2, Quinte,     Sine, { Kl, Kl, Schale, Kl, Kl },   0.28f, 0.47f, 0.28f, 0.7f, 0.13f, 0.97f, 0.0f, 800.0f, 0.8f, { 0.0f, 0.21f, 0.99f, 0.0f, 0.0f }, 0, bach::both,        60.0f, 3480.0f, 0.021f, -2.8f, Pol2, 0.10f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.31f, 1, 0.59f, 0.00f, 0 },
        { "Kleine Kuppel",         H,   2, Grund,      Sine, { Kl, Kl, Schale, Kl, Kl },   0.34f, 0.65f, 0.33f, 0.5f, 0.09f, 0.70f, 0.0f, 800.0f, 2.2f, { 0.0f, 0.0f, 0.96f, 0.095f, 0.0f }, 0, bach::both,        60.0f, 3720.0f, 0.036f, -2.5f, Pol2, 0.12f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.21f, 1, 0.53f, 0.00f, 0 },
        { "Wasser in der Schale",  D,   2, Sus2,       Sine, { Kl, Kl, Kl, Schale, Kl },   0.51f, 0.42f, 0.16f, 1.3f, 0.27f, 0.93f, 0.0f, 800.0f, 2.9f, { 0.0f, 0.22f, 0.0f, 0.94f, 0.0f }, 0, bach::both,        60.0f, 3180.0f, 0.027f, -2.5f, Pol2, 0.16f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.34f, 0, 0.57f, 0.00f, 0 },
        { "Dünne Wand",            E,   2, Dur,        Sine, { Kl, Kl, Kl, Schale, Kl },   0.26f, 0.54f, 0.21f, 0.4f, 0.11f, 0.86f, 0.0f, 800.0f, 1.1f, { 0.0f, 0.04f, 0.17f, 0.94f, 0.0f }, 0, bach::both,        60.0f, 4500.0f, 0.005f, -2.4f, Pol2, 0.00f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.23f, 1, 0.38f, 0.00f, 9 },
        { "Kelch aus Kaolin",      A,   2, Moll,       Sine, { Kl, Kl, Schale, Atem, Kl }, 0.39f, 0.72f, 0.30f, 0.9f, 0.16f, 0.78f, 0.0f, 800.0f, 2.5f, { 0.0f, 0.14f, 0.99f, 0.065f, 0.0f }, 0, bach::both,        60.0f, 2890.0f, 0.014f, -3.0f, Pol3, 0.12f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.24f, 1, 0.68f, 0.00f, 0 },
        { "Haarriss",              Fis, 2, Vermindert, Sine, { Kl, Kl, Schale, Kl, Kl },   0.43f, 0.57f, 0.44f, 1.6f, 0.15f, 0.90f, 0.0f, 800.0f, 1.4f, { 0.0f, 0.045f, 1.00f, 0.0f, 0.0f }, 0, bach::both,        60.0f, 3930.0f, 0.043f, -2.6f, Pol2, 0.06f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.22f, 1, 0.52f, 0.00f, 0 },
        { "Milchweiß",             C,   2, Grund,      Sine, { Kl, Kl, Kl, Schale, Kl },   0.22f, 0.35f, 0.19f, 0.3f, 0.06f, 0.82f, 0.0f, 800.0f, 0.9f, { 0.0f, 0.10f, 0.25f, 0.93f, 0.0f }, 0, bach::both,        60.0f, 2650.0f, 0.000f, -3.6f, Pol3, 0.00f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.29f, 1, 0.74f, 0.00f, 9 },
        { "Unter der Glasur",      Gis, 2, Sus4,       Sine, { Kl, Kl, Schale, Kl, Kl },   0.47f, 0.63f, 0.32f, 1.1f, 0.24f, 0.84f, 0.0f, 800.0f, 5.0f, { 0.0f, 0.0f, 1.00f, 0.22f, 0.0f }, 0, bach::both,        60.0f, 2760.0f, 0.018f, -2.7f, Pol3, 0.08f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.27f, 1, 0.71f, 0.00f, 0 },
        { "Glockenrand",           G,   2, Quinte,     Sine, { Kl, Kl, Kl, Schale, Kl },   0.57f, 0.92f, 0.52f, 1.2f, 0.28f, 0.96f, 0.0f, 800.0f, 2.8f, { 0.0f, 0.09f, 0.0f, 0.94f, 0.13f }, 0, bach::both,        60.0f, 4150.0f, 0.055f, -1.9f, Pol2, 0.15f, 0.00f, 0.00f, 0.0f, -24.0f,  3, 0.29f, 0, 0.43f, 0.00f, 0 },
        { "Gedrehter Ton",         Dis, 2, Dom7,       Sine, { Kl, Ober, Kl, Schale, Kl }, 0.45f, 0.81f, 0.36f, 1.0f, 0.22f, 0.71f, 0.0f, 800.0f, 2.2f, { 0.0f, 0.19f, 0.0f, 0.94f, 0.075f }, 0, bach::both,        60.0f, 3370.0f, 0.031f, -2.4f, Pol2, 0.13f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.25f, 1, 0.72f, 0.00f, 0 },
        { "Tasse im Schrank",      Ais, 2, Dur,        Sine, { Kl, Kl, Kl, Schale, Kl },   0.31f, 0.76f, 0.25f, 0.6f, 0.08f, 0.68f, 0.0f, 800.0f, 2.1f, { 0.0f, 0.19f, 0.095f, 0.91f, 0.0f }, 0, bach::both,        60.0f, 3010.0f, 0.022f, -3.3f, Pol3, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f,  3, 0.17f, 0, 0.63f, 0.00f, 0 },
        { "Schimmer im Becher",    Cis, 2, Sus2,       Sine, { Kl, Kl, Schale, Kl, Atem }, 0.53f, 0.69f, 0.39f, 1.4f, 0.23f, 0.95f, 0.0f, 800.0f, 1.8f, { 0.0f, 0.10f, 1.00f, 0.12f, 0.065f }, 0, bach::both,        60.0f, 4080.0f, 0.024f, -2.4f, Pol2, 0.05f, 0.00f, 0.00f, 0.0f, -24.0f, 15, 0.35f, 1, 0.49f, 0.00f, 9 },
        { "Matte Perle",           E,   2, Grund,      Sine, { Kl, Kl, Schale, Kl, Kl },   0.24f, 0.39f, 0.23f, 0.4f, 0.07f, 0.74f, 0.0f, 800.0f, 2.2f, { 0.0f, 0.0f, 1.00f, 0.03f, 0.0f }, 0, bach::both,        60.0f, 3150.0f, 0.009f, -3.2f, Pol3, 0.04f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.19f, 1, 0.74f, 0.00f, 7 },
        { "Leeres Gefäß",          H,   2, Moll,       Sine, { Kl, Kl, Kl, Schale, Kl },   0.21f, 0.32f, 0.18f, 0.3f, 0.08f, 0.89f, 0.0f, 800.0f, 0.8f, { 0.0f, 0.0f, 0.0f, 0.94f, 0.0f }, 0, bach::both,        60.0f, 3590.0f, 0.000f, -2.0f, Pol2, 0.00f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.37f, 0, 0.61f, 0.00f, 0 },
        { "Der letzte Tropfen",    G,   2, Sus4,       Sine, { Kl, Ober, Kl, Schale, Kl }, 0.49f, 0.51f, 0.17f, 0.8f, 0.19f, 0.91f, 0.0f, 800.0f, 2.1f, { 0.0f, 0.12f, 0.0f, 0.94f, 0.0f }, 0, bach::both,        60.0f, 4380.0f, 0.016f, -2.3f, Pol2, 0.06f, 0.00f, 0.00f, 0.0f, -24.0f, 15, 0.32f, 0, 0.45f, 0.00f, 0 },
        // Strings in the Light
        { "Am Steg",               D,   2, Quinte,  Saw,    { Ober, Ober, Kl, Ober, Ober },    0.42f, 0.85f, 0.16f, 0.9f, 0.36f, 0.83f, 0.0f, 800.0f,  1.5f, { 0.0f, 0.00f, 0.84f, 0.68f, 0.23f }, 0, bach::both, 60.0f, 2580.0f, 0.070f, -2.5f, Pol4, 0.16f, 0.01f, 0.00f, 0.0f, -24.0f, 17, 0.19f, 1, 0.84f, 0.22f, 9 },
        { "Heller Knoten",         A,   2, Grund,   Sine,   { Kl, Kl, Kl, Kl, Kl },            0.25f, 0.58f, 0.09f, 0.4f, 0.18f, 0.78f, 0.0f, 800.0f,  1.3f, { 0.0f, 0.00f, 0.71f, 0.46f, 0.17f }, 0, bach::both, 60.0f, 4050.0f, 0.025f, -3.5f, Pol2, 0.00f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.25f, 1, 0.78f, 0.19f, 0 },
        { "Dritte Teilung",        C,   2, Quinte,  Sine,   { Kl, Ober, Ober, Kl, Atem },      0.36f, 0.73f, 0.18f, 0.7f, 0.27f, 0.87f, 0.0f, 800.0f,  3.1f, { 0.0f, 0.00f, 1.00f, 0.29f, 0.14f }, 0, bach::both, 60.0f, 3100.0f, 0.045f, -2.0f, Pol2, 0.12f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.22f, 1, 0.68f, 0.25f, 0 },
        { "Über dem Griffbrett",   F,   2, Moll,    Tri,    { Kl, Kl, Kl, Ober, Ober },        0.47f, 0.96f, 0.26f, 1.6f, 0.41f, 0.98f, 0.0f, 800.0f,  1.1f, { 0.0f, 0.10f, 0.72f, 0.83f, 0.00f }, 0, bach::both, 60.0f, 3340.0f, 0.055f, -2.0f, Pol3, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f, 15, 0.26f, 1, 0.70f, 0.28f, 0 },
        { "Goldene Wicklung",      H,   2, Dur,     Square, { Ober, Ober, Kl, Ober, Ober },    0.33f, 0.81f, 0.14f, 0.8f, 0.24f, 0.74f, 0.0f, 800.0f, -0.1f, { 0.0f, 0.07f, 0.63f, 0.74f, 0.00f }, 0, bach::both, 60.0f, 2870.0f, 0.060f, -3.5f, Pol3, 0.10f, 0.02f, 0.00f, 0.0f, -24.0f,  3, 0.16f, 1, 0.86f, 0.21f, 7 },
        { "Flageolett am Fenster", E,   2, Sus4,    Sine,   { Kl, Ober, Kl, Ober, Atem },      0.28f, 0.64f, 0.10f, 0.5f, 0.20f, 0.91f, 0.0f, 800.0f,  1.8f, { 0.0f, 0.00f, 0.78f, 0.18f, 0.00f }, 0, bach::both, 60.0f, 3750.0f, 0.035f, -3.0f, Pol2, 0.05f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.28f, 2, 0.89f, 0.31f, 0 },
        { "Loser Wirbel",          Gis, 2, Sus2,    Tri,    { Kl, Ober, Kl, Atem, Ober },      0.56f, 1.12f, 0.29f, 1.9f, 0.47f, 0.94f, 0.0f, 800.0f,  -0.2f, { 0.0f, 0.08f, 0.82f, 0.59f, 0.12f }, 0, bach::both, 60.0f, 2980.0f, 0.080f, -1.5f, Pol3, 0.22f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.23f, 1, 0.76f, 0.26f, 0 },
        { "Langer Bogenstrich",    Dis, 2, Quinte,  Saw,    { Ober, Ober, Ober, Kl, Ober },    0.52f, 0.88f, 0.13f, 0.8f, 0.58f, 0.90f, 0.0f, 800.0f,  1.1f, { 0.0f, 0.00f, 0.98f, 0.71f, 0.00f }, 0, bach::both, 60.0f, 2440.0f, 0.100f, -1.5f, Pol4, 0.25f, 0.02f, 0.00f, 0.0f, -24.0f, 15, 0.24f, 1, 0.82f, 0.20f, 0 },
        { "Am Sattel",             Fis, 2, Grund,   Square, { Ober, Ober, Kl, Ober, Ober },    0.31f, 0.67f, 0.12f, 0.6f, 0.32f, 0.69f, 0.0f, 800.0f,  2.6f, { 0.0f, 0.00f, 0.60f, 0.56f, 0.00f }, 0, bach::both, 60.0f, 2200.0f, 0.045f, -4.0f, Pol4, 0.08f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.18f, 2, 0.89f, 0.18f, 0 },
        { "Sechster Teilton",      G,   2, Quinte,  Sine,   { Kl, Ober, Ober, Ober, Kl },      0.38f, 0.79f, 0.11f, 0.6f, 0.21f, 0.93f, 0.0f, 800.0f,  0.2f, { 0.0f, 0.00f, 0.48f, 0.18f, 0.45f }, 0, bach::both, 60.0f, 4200.0f, 0.040f, -1.0f, Pol2, 0.25f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.17f, 1, 0.82f, 0.24f, 0 },
        { "Nur der Nachklang",     Cis, 2, Moll,    Sine,   { Kl, Ober, Ober, Ober, Atem },    0.23f, 0.52f, 0.09f, 0.4f, 0.18f, 0.85f, 0.0f, 800.0f,  1.2f, { 0.0f, 0.00f, 0.97f, 0.68f, 0.00f }, 0, bach::both, 60.0f, 3040.0f, 0.035f, -1.5f, Pol3, 0.13f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.31f, 2, 0.88f, 0.19f, 0 },
        { "Schräges Licht",        Ais, 2, DurMaj7, Sine,   { Kl, Ober, Kl, Kl, Atem },        0.44f, 1.04f, 0.10f, 1.0f, 0.26f, 0.95f, 0.0f, 800.0f, -0.1f, { 0.0f, 0.00f, 0.53f, 0.78f, 0.09f }, 0, bach::both, 60.0f, 3650.0f, 0.045f, -3.0f, Pol2, 0.08f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.21f, 2, 0.81f, 0.26f, 9 },
        { "Saite ohne Boden",      F,   2, Sus2,    Tri,    { Kl, Ober, Ober, Kl, Atem },      0.35f, 0.91f, 0.15f, 1.1f, 0.35f, 0.81f, 0.0f, 800.0f,  2.2f, { 0.0f, 0.00f, 0.93f, 0.49f, 0.00f }, 0, bach::both, 60.0f, 3520.0f, 0.060f, -2.0f, Pol2, 0.20f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.24f, 2, 0.73f, 0.29f, 0 },
        { "Federkiel",             E,   2, DurAdd9, Saw,    { Ober, Ober, Ober, Kl, Ober },    0.58f, 1.23f, 0.12f, 1.2f, 0.51f, 0.89f, 0.0f, 800.0f, -0.3f, { 0.0f, 0.00f, 0.87f, 0.85f, 0.06f }, 0, bach::both, 60.0f, 3010.0f, 0.075f, -1.5f, Pol3, 0.20f, 0.00f, 0.00f, 0.0f, -24.0f, 17, 0.17f, 2, 0.87f, 0.20f, 9 },
        { "Sonnenfäden",           A,   2, Dur,     Sine,   { Kl, Ober, Ober, Atem, Kl },      0.49f, 0.75f, 0.22f, 1.3f, 0.39f, 0.97f, 0.0f, 800.0f,  -0.3f, { 0.0f, 0.00f, 1.00f, 0.53f, 0.19f }, 0, bach::both, 60.0f, 3980.0f, 0.050f, -1.5f, Pol2, 0.17f, 0.00f, 0.00f, 0.0f, -24.0f, 15, 0.30f, 1, 0.60f, 0.36f, 0 },
        // Reed wind
        { "Silberhalm",        D,   2, Quinte,  Sine, { Kl, Kl, Kl, Atem, Kl },        0.43f, 0.68f, 0.31f, 0.8f, 0.29f, 0.97f, 0.061f, 3100.0f, -0.1f, { 0.00f, 0.13f, 0.45f, 0.68f, 0.00f }, 0, bach::both, 60.0f, 4640.0f, 0.015f, -1.7f, Pol2, 0.04f, 0.00f, 0.00f, 0.0f, -24.0f, 15, 0.26f, 1, 0.91f, 0.41f, 0 },
        { "Luft im Rohr",      E,   2, Grund,   Sine, { Kl, Kl, Atem, Atem, Kl },      0.51f, 0.55f, 0.38f, 1.3f, 0.46f, 0.81f, 0.115f, 1400.0f, 2.2f, { 0.00f, 0.19f, 0.94f, 0.46f, 0.00f }, 0, bach::both, 60.0f, 3280.0f, 0.055f, -2.3f, Pol3, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.24f, 1, 0.80f, 0.30f, 0 },
        { "Südwind am Teich",  G,   2, Dur,     Sine, { Kl, Kl, Atem, Ober, Kl },      0.58f, 0.74f, 0.42f, 1.5f, 0.38f, 1.00f, 0.081f, 2150.0f, 3.2f, { 0.00f, 0.21f, 1.00f, 0.33f, 0.00f }, 0, bach::both, 60.0f, 3710.0f, 0.025f, -1.5f, Pol2, 0.13f, 0.00f, 0.00f, 0.0f, -24.0f,  8, 0.35f, 1, 0.88f, 0.36f, 0 },
        { "Schilfinsel",       C,   2, Sus4,    Sine, { Kl, Ober, Atem, Atem, Atem },  0.62f, 0.49f, 0.36f, 1.7f, 0.32f, 0.96f, 0.073f, 2350.0f, 3.0f, { 0.00f, 0.11f, 0.86f, 0.54f, 0.31f }, 0, bach::both, 60.0f, 4250.0f, 0.026f, -2.6f, Pol2, 0.06f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.31f, 1, 0.90f, 0.38f, 0 },
        { "Warmer Regen",      F,   2, Moll,    Sine, { Kl, Kl, Atem, Atem, Kl },      0.47f, 0.63f, 0.29f, 0.9f, 0.36f, 0.85f, 0.086f, 1700.0f, 2.0f, { 0.00f, 0.22f, 0.54f, 0.68f, 0.00f }, 0, bach::both, 60.0f, 3090.0f, 0.027f, -1.4f, Pol3, 0.15f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.29f, 1, 0.96f, 0.28f, 7 },
        { "Rascheln am Ufer",  A,   2, Sus2,    Sine, { Kl, Ober, Atem, Kl, Atem },    0.65f, 0.96f, 0.46f, 2.1f, 0.59f, 0.94f, 0.180f, 2700.0f, 3.8f, { 0.00f, 0.21f, 0.99f, 0.11f, 0.21f }, 0, bach::both, 60.0f, 3610.0f, 0.042f, -2.4f, Pol3, 0.10f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.22f, 1, 0.83f, 0.29f, 7 },
        { "Blattunterseite",   Cis, 2, Grund,   Sine, { Kl, Kl, Atem, Ober, Kl },      0.38f, 0.37f, 0.24f, 0.7f, 0.25f, 0.83f, 0.052f, 1200.0f, 1.1f, { 0.00f, 0.17f, 0.98f, 0.18f, 0.00f }, 0, bach::both, 60.0f, 3000.0f, 0.012f, -1.6f, Pol3, 0.04f, 0.00f, 0.00f, 0.0f, -24.0f,  9, 0.34f, 1, 0.98f, 0.27f, 7 },
        { "Libellenflug",      H,   2, Quinte,  Sine, { Kl, Kl, Atem, Ober, Atem },    0.46f, 1.15f, 0.64f, 0.9f, 0.34f, 1.00f, 0.041f, 3300.0f, 0.8f, { 0.00f, 0.17f, 0.93f, 0.21f, 0.17f }, 0, bach::both, 60.0f, 5100.0f, 0.014f, -1.5f, Pol2, 0.03f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.23f, 2, 0.94f, 0.40f, 9 },
        { "Kühler Durchzug",   Fis, 2, Moll7,   Sine, { Kl, Kl, Ober, Atem, Atem },    0.67f, 0.91f, 0.49f, 2.2f, 0.54f, 0.99f, 0.121f, 3500.0f, 2.1f, { 0.00f, 0.18f, 0.45f, 0.68f, 0.12f }, 0, bach::both, 60.0f, 4530.0f, 0.021f, -1.2f, Pol2, 0.08f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.27f, 2, 0.92f, 0.35f, 7 },
        { "Windstille Bucht",  Dis, 2, Dur,     Sine, { Kl, Kl, Ober, Atem, Kl },      0.40f, 0.43f, 0.25f, 0.7f, 0.27f, 0.87f, 0.035f, 1850.0f, 2.6f, { 0.00f, 0.16f, 0.57f, 0.67f, 0.00f }, 0, bach::both, 60.0f, 3820.0f, 0.018f, -2.0f, Pol2, 0.09f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.29f, 1, 0.95f, 0.32f, 0 },
        { "Samenflug",         Gis, 2, Sus4,    Sine, { Kl, Kl, Kl, Atem, Atem },      0.56f, 1.03f, 0.44f, 1.4f, 0.43f, 1.00f, 0.072f, 3800.0f, 1.4f, { 0.00f, 0.09f, 0.45f, 0.62f, 0.38f }, 0, bach::both, 60.0f, 4860.0f, 0.017f, -2.2f, Pol2, 0.04f, 0.00f, 0.00f, 0.0f, -24.0f, 15, 0.28f, 1, 0.87f, 0.47f, 0 },
        { "Im Binsengras",     Ais, 2, Grund,   Sine, { Kl, Kl, Atem, Atem, Kl },      0.73f, 0.79f, 0.39f, 1.8f, 0.67f, 0.91f, 0.129f, 2280.0f, 1.4f, { 0.00f, 0.21f, 0.93f, 0.63f, 0.00f }, 0, bach::both, 60.0f, 3300.0f, 0.061f, -2.0f, Pol3, 0.18f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.25f, 2, 0.78f, 0.32f, 9 },
        { "Offenes Ufer",      E,   2, DurAdd9, Sine, { Kl, Ober, Ober, Atem, Kl },    0.59f, 0.85f, 0.35f, 1.2f, 0.39f, 0.95f, 0.068f, 2920.0f, 3.2f, { 0.00f, 0.24f, 0.49f, 0.68f, 0.04f }, 0, bach::both, 60.0f, 4800.0f, 0.016f, -1.1f, Pol2, 0.05f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.26f, 2, 0.94f, 0.43f, 0 },
        { "Über dem Deich",    D,   2, Sus2,    Sine, { Kl, Kl, Atem, Atem, Atem },    0.69f, 0.61f, 0.45f, 2.3f, 0.62f, 0.98f, 0.165f, 2420.0f, 5.4f, { 0.00f, 0.20f, 0.83f, 0.51f, 0.22f }, 0, bach::both, 60.0f, 3530.0f, 0.037f, -2.1f, Pol3, 0.12f, 0.00f, 0.00f, 0.0f, -24.0f,  8, 0.34f, 2, 0.89f, 0.31f, 7 },
        { "Fern im Ried",      F,   2, Quinte,  Sine, { Kl, Kl, Atem, Kl, Kl },        0.44f, 0.39f, 0.27f, 0.8f, 0.28f, 0.93f, 0.048f, 1580.0f, -0.9f, { 0.00f, 0.19f, 1.00f, 0.14f, 0.00f }, 0, bach::both, 60.0f, 3240.0f, 0.016f, -1.3f, Pol3, 0.08f, 0.00f, 0.00f, 0.0f, -24.0f,  9, 0.37f, 1, 0.95f, 0.30f, 0 },
        // Above the clouds
        { "Himmelsfenster",       C,   2, Quinte,  Sine, { Kl, Kl, Kl, Kl, Kl },    0.19f, 0.47f, 0.088f, 0.45f, 0.04f, 0.84f, 0.0f, 800.0f, -0.5f, { 0.0f, 0.00f, 0.68f, 0.49f, 0.00f }, 0, bach::both, 60.0f, 6100.0f, 0.006f, -3.3f, Pol1, 0.00f, 0.0f, 0.0f, 0.0f, -24.0f, 15, 0.31f, 2, 0.00f, 0.56f, 0 },
        { "Blasse Sichel",        Fis, 2, Moll,    Sine, { Kl, Kl, Kl, Ober, Kl },  0.26f, 0.53f, 0.070f, 0.57f, 0.11f, 0.76f, 0.0f, 800.0f, 1.0f, { 0.0f, 0.12f, 0.79f, 0.24f, 0.00f }, 0, bach::both, 60.0f, 4700.0f, 0.017f, -3.0f, Pol2, 0.08f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.34f, 2, 0.84f, 0.48f, 0 },
        { "Flügel aus Licht",     E,   2, Sus4,    Sine, { Kl, Kl, Kl, Kl, Atem },  0.37f, 0.82f, 0.124f, 0.98f, 0.18f, 0.98f, 0.0f, 800.0f, 1.3f, { 0.0f, 0.00f, 0.69f, 0.38f, 0.085f }, 0, bach::both, 60.0f, 5200.0f, 0.012f, -3.5f, Pol2, 0.04f, 0.0f, 0.0f, 0.0f, -24.0f, 15, 0.36f, 2, 0.86f, 0.69f, 9 },
        { "Zwischen zwei Sonnen", A,   2, Grund,   Sine, { Kl, Kl, Kl, Kl, Kl },    0.14f, 0.36f, 0.061f, 0.28f, 0.00f, 0.80f, 0.0f, 800.0f, 4.7f, { 0.0f, 0.00f, 0.75f, 0.32f, 0.00f }, 0, bach::both, 60.0f, 4900.0f, 0.000f, -3.6f, Pol2, 0.00f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.37f, 2, 0.00f, 0.46f, 0 },
        { "Federweiß",            D,   2, Dur,     Sine, { Kl, Kl, Ober, Kl, Kl },  0.23f, 0.68f, 0.045f, 0.35f, 0.09f, 0.81f, 0.0f, 800.0f, 2.6f, { 0.0f, 0.095f, 0.79f, 0.33f, 0.00f }, 0, bach::both, 60.0f, 5500.0f, 0.021f, -2.5f, Pol2, 0.09f, 0.0f, 0.0f, 0.0f, -24.0f, 17, 0.26f, 2, 0.81f, 0.58f, 0 },
        { "Stilles Blau",         G,   2, Quinte,  Sine, { Kl, Kl, Kl, Kl, Kl },    0.12f, 0.32f, 0.082f, 0.25f, 0.00f, 0.78f, 0.0f, 800.0f, 1.4f, { 0.0f, 0.00f, 0.73f, 0.47f, 0.00f }, 0, bach::both, 60.0f, 4300.0f, 0.000f, -3.8f, Pol2, 0.00f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.32f, 1, 0.00f, 0.50f, 0 },
        { "Lücke im Weiß",        Cis, 2, Sus2,    Sine, { Kl, Kl, Kl, Kl, Atem },  0.31f, 0.71f, 0.154f, 0.86f, 0.13f, 0.90f, 0.0f, 800.0f, 0.4f, { 0.0f, 0.00f, 0.58f, 0.54f, 0.105f }, 0, bach::both, 60.0f, 6250.0f, 0.018f, -2.8f, Pol1, 0.05f, 0.0f, 0.0f, 0.0f, -24.0f, 17, 0.28f, 2, 0.78f, 0.62f, 0 },
        { "Sonnenhöhe",           H,   2, Grund,   Sine, { Kl, Kl, Kl, Ober, Kl },  0.35f, 0.89f, 0.186f, 1.10f, 0.22f, 0.87f, 0.0f, 800.0f, 2.3f, { 0.0f, 0.00f, 0.60f, 0.59f, 0.00f }, 0, bach::both, 60.0f, 6700.0f, 0.025f, -2.3f, Pol1, 0.06f, 0.0f, 0.0f, 0.0f, -24.0f,  5, 0.23f, 1, 0.75f, 0.73f, 0 },
        { "Über dem Wetter",      F,   2, DurMaj7, Sine, { Kl, Kl, Kl, Kl, Kl },    0.28f, 0.62f, 0.093f, 0.70f, 0.06f, 0.82f, 0.0f, 800.0f, 0.1f, { 0.0f, 0.00f, 0.72f, 0.43f, 0.055f }, 0, bach::both, 60.0f, 5750.0f, 0.008f, -3.7f, Pol1, 0.00f, 0.0f, 0.0f, 0.0f, -24.0f, 15, 0.33f, 2, 0.00f, 0.53f, 0 },
        { "Dunstkreis",           Gis, 2, Moll,    Sine, { Kl, Kl, Kl, Atem, Kl },  0.39f, 0.58f, 0.172f, 1.20f, 0.20f, 0.89f, 0.0f, 800.0f, 6.0f, { 0.0f, 0.15f, 0.78f, 0.22f, 0.00f }, 0, bach::both, 60.0f, 4450.0f, 0.034f, -3.1f, Pol2, 0.10f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.40f, 1, 0.88f, 0.61f, 0 },
        { "Heller als Schnee",    Dis, 2, Quinte,  Sine, { Kl, Kl, Kl, Kl, Kl },    0.20f, 0.56f, 0.108f, 0.52f, 0.025f, 0.86f, 0.0f, 800.0f, 1.0f, { 0.0f, 0.00f, 0.71f, 0.46f, 0.075f }, 0, bach::both, 60.0f, 7200.0f, 0.000f, -4.0f, Pol1, 0.00f, 0.0f, 0.0f, 0.0f, -24.0f,  5, 0.25f, 2, 0.00f, 0.76f, 0 },
        { "Licht ohne Schatten",  Ais, 2, Sus4,    Sine, { Kl, Kl, Ober, Kl, Kl },  0.33f, 0.94f, 0.115f, 0.92f, 0.16f, 0.79f, 0.0f, 800.0f, 4.3f, { 0.0f, 0.00f, 0.90f, 0.12f, 0.00f }, 0, bach::both, 60.0f, 4550.0f, 0.006f, -1.7f, Pol2, 0.00f, 0.0f, 0.0f, 0.0f, -24.0f, 17, 0.25f, 2, 0.88f, 0.55f, 9 },
        { "Weite über Eis",       E,   2, DurAdd9, Sine, { Kl, Kl, Kl, Kl, Kl },    0.42f, 0.78f, 0.140f, 1.05f, 0.14f, 0.91f, 0.0f, 800.0f, 2.5f, { 0.0f, 0.00f, 0.40f, 0.65f, 0.025f }, 0, bach::both, 60.0f, 5900.0f, 0.011f, -3.4f, Pol2, 0.03f, 0.0f, 0.0f, 0.0f, -24.0f, 15, 0.38f, 2, 0.00f, 0.66f, 0 },
        { "Fast durchsichtig",    A,   2, Grund,   Sine, { Kl, Kl, Kl, Atem, Kl },  0.17f, 0.41f, 0.097f, 0.40f, 0.05f, 0.77f, 0.0f, 800.0f, 2.3f, { 0.0f, 0.00f, 0.83f, 0.14f, 0.00f }, 0, bach::both, 60.0f, 5100.0f, 0.014f, -3.2f, Pol1, 0.04f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.35f, 1, 0.83f, 0.52f, 0 },
        { "Wo die Luft endet",    D,   2, Quinte,  Sine, { Kl, Kl, Kl, Kl, Kl },    0.15f, 0.34f, 0.052f, 0.20f, 0.00f, 0.83f, 0.0f, 800.0f, 4.3f, { 0.0f, 0.00f, 0.62f, 0.27f, 0.00f }, 0, bach::both, 60.0f, 6450.0f, 0.000f, -3.1f, Pol1, 0.00f, 0.0f, 0.0f, 0.0f, -24.0f, 16, 0.29f, 2, 0.00f, 0.78f, 0 },
        // Own ambient-outpost variations with the ensemble. No external recordings.
        { "Polarnacht", E, 1, Sus4, Tri, { Kl, Schw, Ober, Atem, Chor }, 0.442f, 0.533f, 0.314f, 1.855f, 0.11f, 0.98f, 0.218f, 488.8f, 3.0f, { 0.328f, 0.91f, 0.577f, 0.428f, 0.302f }, 0, bach::both, 60.0f, 467.0f, 0.014f, -1.2f, Pol3, 0.32f, 0.0f, 0.0f, 0.0f, -24.0f, 8, 0.455f, 0, 0.692f, 0.048f, 0, 0.36f, 0.341f, 0.378f, 0.455f, 0.0f, { true, 0.493f, 66.0f }, { found::sources (found::ice, found::roomTone, found::thunder), -14.0f, 0.84f, 1150.0f, 0.50f } },
        { "Treibende Küste", C, 1, Moll7, Sine, { Kl, Schw, Ober, Atem, Chor }, 0.496f, 0.589f, 0.26f, 2.438f, 0.139f, 0.98f, 0.347f, 405.6f, 1.2f, { 0.395f, 0.91f, 0.663f, 0.414f, 0.291f }, 0, bach::both, 60.0f, 439.0f, 0.013f, -2.5f, Pol3, 0.34f, 0.005f, 0.0f, 0.0f, -24.0f, 9, 0.405f, 0, 0.726f, 0.15f, 0, 0.50f, 0.412f, 0.387f, 0.592f, 0.0f, { true, 0.578f, 81.0f }, { found::sources (found::hydrophone, found::thunder, found::underwater), -10.0f, 0.93f, 1700.0f, 0.29f } },
        { "Erstes Licht", D, 1, DurAdd9, Sine, { Kl, Ober, Atem, Chor, Schale }, 0.333f, 0.335f, 0.118f, 1.272f, 0.084f, 0.96f, 0.024f, 858.0f, 3.1f, { 0.249f, 0.777f, 0.406f, 0.545f, 0.33f }, 0, bach::both, 60.0f, 690.0f, 0.018f, -2.0f, Pol4, 0.35f, 0.0f, 0.0f, 0.0f, -24.0f, 7, 0.435f, 0, 0.654f, 0.045f, 0, 0.41f, 0.461f, 0.267f, 0.307f, 0.0f, { true, 0.439f, 71.0f }, { found::sources (found::geophone, found::roomTone, found::thunder), -14.0f, 0.79f, 2300.0f, 0.32f } },
        { "Funkstille", D, 1, Quinte, Tri, { Kl, Atem, Schw, Ober, Schale }, 0.422f, 0.713f, 0.19f, 2.173f, 0.204f, 0.86f, 0.265f, 858.0f, 0.1f, { 0.384f, 0.688f, 0.562f, 0.414f, 0.196f }, 0, bach::both, 60.0f, 536.0f, 0.028f, -1.0f, Pol3, 0.32f, 0.019f, 0.12f, 0.0f, -24.0f, 16, 0.345f, 0, 0.687f, 0.099f, 0, 0.48f, 0.461f, 0.335f, 0.474f, 0.0f, { true, 0.323f, 61.0f }, { found::sources (found::shortwave, found::roomTone, found::factory), -13.0f, 0.78f, 1050.0f, 0.36f } },
        { "Tiefenströmung", C, 1, Moll, Sine, { Kl, Ober, Kl, Atem, Schw }, 0.286f, 0.316f, 0.143f, 1.06f, 0.11f, 0.94f, 0.163f, 358.8f, -5.0f, { 0.69f, 0.744f, 0.452f, 0.428f, 0.286f }, 0, bach::both, 60.0f, 331.0f, 0.013f, -3.0f, Pol3, 0.40f, 0.0f, 0.0f, 0.0f, -24.0f, 14, 0.375f, 0, 0.807f, 0.017f, 0, 0.54f, 0.305f, 0.271f, 0.215f, 0.0f, { true, 0.524f, 113.0f }, { found::sources (found::hydrophone, found::geophone, found::underwater), -11.0f, 0.92f, 700.0f, 0.53f } },
        { "Eisstation", Fis, 1, Sus2, Sine, { Kl, Schw, Chor, Schale, Atem }, 0.313f, 0.403f, 0.098f, 0.901f, 0.06f, 0.98f, 0.177f, 821.6f, 0.1f, { 0.373f, 0.91f, 0.452f, 0.241f, 0.33f }, 0, bach::both, 60.0f, 616.0f, 0.017f, -3.0f, Pol4, 0.34f, 0.0f, 0.0f, 0.0f, -24.0f, 11, 0.425f, 0, 0.745f, 0.063f, 0, 0.29f, 0.291f, 0.237f, 0.207f, 0.0f, { true, 0.37f, 92.0f }, { found::sources (found::ice, found::metal, found::bunker), -12.0f, 0.85f, 1900.0f, 0.45f } },

        // Gallery scenes 7–26 in embedded image order. Keep factory indices stable.
        { "Regenposten", D, 2, Moll7, Tri, { Kl, Schw, Ober, Atem, Chor }, 0.374f, 0.552f, 0.162f, 1.484f, 0.101f, 0.92f, 0.224f, 1055.6f, -0.1f, { 0.429f, 0.877f, 0.452f, 0.428f, 0.218f }, 0, bach::both, 60.0f, 536.0f, 0.019f, -1.0f, Pol3, 0.35f, 0.014f, 0.42f, 0.0f, -24.0f, 16, 0.395f, 0, 0.716f, 0.039f, 0, 0.32f, 0.341f, 0.267f, 0.3f, 0.0f, { true, 0.393f, 69.0f }, { found::sources (found::roomTone, found::thunder, found::shortwave), -14.0f, 0.75f, 1650.0f, 0.34f } },
        { "Salzmeer", A, 1, DurAdd9, Sine, { Kl, Ober, Kl, Schale, Chor }, 0.292f, 0.322f, 0.059f, 0.742f, 0.046f, 0.99f, 0.041f, 1456.0f, -1.1f, { 0.362f, 0.844f, 0.577f, 0.331f, 0.308f }, 0, bach::both, 60.0f, 661.0f, 0.01f, -2.0f, Pol4, 0.35f, 0.0f, 0.42f, 0.0f, -24.0f, 12, 0.445f, 0, 0.75f, 0.09f, 0, 0.55f, 0.234f, 0.185f, 0.178f, 0.0f, { true, 0.524f, 110.0f }, { found::sources (found::field, found::metal, found::roomTone), -19.0f, 0.44f, 2550.0f, 0.62f } },
        { "Nachtzug", Fis, 1, Moll, Tri, { Kl, Schw, Kl, Ober, Schale }, 0.462f, 0.911f, 0.462f, 1.643f, 0.154f, 0.72f, 0.15f, 317.2f, -3.2f, { 0.678f, 0.91f, 0.429f, 0.304f, 0.157f }, 0, bach::both, 60.0f, 399.0f, 0.025f, -1.0f, Pol3, 0.35f, 0.053f, 0.42f, 0.0f, -24.0f, 4, 0.305f, 0, 0.601f, 0.021f, 0, 0.28f, 0.561f, 0.318f, 0.696f, 0.0f, { true, 0.354f, 62.0f }, { found::sources (found::contact, found::metal, found::roomTone), -12.0f, 0.92f, 805.0f, 0.25f } },
        { "Basalt", C, 1, Dunkel, Saw, { Kl, Kl, Schw, Atem, Chor }, 0.401f, 0.391f, 0.216f, 2.809f, 0.214f, 0.88f, 0.252f, 228.8f, -2.1f, { 0.689f, 0.799f, 0.429f, 0.442f, 0.235f }, 0, bach::both, 60.0f, 296.0f, 0.024f, -1.0f, Pol3, 0.35f, 0.043f, 0.42f, 0.0f, -24.0f, 14, 0.475f, 0, 0.673f, 0.018f, 0, 0.38f, 0.611f, 0.357f, 0.34f, 0.0f, { true, 0.585f, 95.0f }, { found::sources (found::geophone, found::thunder, found::hydrophone), -14.0f, 0.82f, 625.0f, 0.5f } },
        { "Algenlabor", H, 1, Sus2, Sine, { Kl, Ober, Schw, Schale, Atem }, 0.49f, 0.694f, 0.238f, 2.491f, 0.192f, 0.96f, 0.163f, 988.0f, -0.9f, { 0.441f, 0.81f, 0.437f, 0.331f, 0.342f }, 0, bach::both, 60.0f, 507.0f, 0.029f, -1.0f, Pol3, 0.35f, 0.01f, 0.42f, 0.0f, -24.0f, 13, 0.415f, 0, 0.658f, 0.078f, 0, 0.44f, 0.305f, 0.361f, 0.47f, 0.0f, { true, 0.4f, 67.0f }, { found::sources (found::underwater, found::field, found::contact), -15.0f, 0.74f, 2300.0f, 0.39f } },
        { "Sternwarte", E, 2, DurMaj7, Sine, { Kl, Ober, Kl, Chor, Schale }, 0.252f, 0.279f, 0.039f, 0.477f, 0.05f, 0.97f, 0.034f, 2028.0f, 1.1f, { 0.294f, 0.766f, 0.445f, 0.428f, 0.241f }, 0, bach::both, 60.0f, 627.0f, 0.007f, -2.0f, Pol4, 0.35f, 0.0f, 0.42f, 0.0f, -24.0f, 9, 0.48f, 0, 0.783f, 0.108f, 0, 0.52f, 0.199f, 0.125f, 0.141f, 0.0f, { true, 0.277f, 128.0f }, { found::sources (found::shortwave, found::field, found::roomTone), -20.0f, 0.33f, 1350.0f, 0.64f } },
        { "Moorlicht", G, 1, Sus4, Tri, { Kl, Schw, Atem, Chor, Atem }, 0.469f, 0.415f, 0.115f, 2.544f, 0.163f, 0.87f, 0.204f, 603.2f, -2.2f, { 0.576f, 0.844f, 0.515f, 0.352f, 0.263f }, 0, bach::both, 60.0f, 445.0f, 0.017f, -1.0f, Pol3, 0.35f, 0.017f, 0.42f, 0.0f, -24.0f, 9, 0.435f, 0, 0.735f, 0.042f, 0, 0.33f, 0.391f, 0.31f, 0.218f, 0.0f, { true, 0.308f, 83.0f }, { found::sources (found::hydrophone, found::thunder, found::roomTone), -15.0f, 0.57f, 1095.0f, 0.4f } },
        { "Staubarchiv", Ais, 2, Dur, Tri, { Kl, Kl, Ober, Atem, Schale }, 0.265f, 0.49f, 0.09f, 0.583f, 0.079f, 0.68f, 0.102f, 691.6f, -1.1f, { 0.384f, 0.755f, 0.554f, 0.269f, 0.151f }, 0, bach::both, 60.0f, 559.0f, 0.012f, -1.0f, Pol4, 0.35f, 0.029f, 0.42f, 0.0f, -24.0f, 2, 0.295f, 0, 0.73f, 0.054f, 0, 0.42f, 0.454f, 0.116f, 0.211f, 0.0f, { true, 0.447f, 78.0f }, { found::sources (found::roomTone, found::contact, found::factory), -17.0f, 0.54f, 1550.0f, 0.18f } },
        { "Schmelzwasser", Cis, 2, Sus2, Sine, { Kl, Schw, Ober, Schale, Ober }, 0.415f, 0.651f, 0.148f, 1.272f, 0.115f, 0.97f, 0.129f, 1648.4f, 3.3f, { 0.452f, 0.722f, 0.484f, 0.317f, 0.308f }, 0, bach::both, 60.0f, 598.0f, 0.014f, -3.0f, Pol4, 0.35f, 0.0f, 0.42f, 0.0f, -24.0f, 11, 0.365f, 0, 0.73f, 0.096f, 0, 0.41f, 0.227f, 0.219f, 0.27f, 0.0f, { true, 0.485f, 70.0f }, { found::sources (found::ice, found::hydrophone, found::metal), -13.0f, 0.8f, 2700.0f, 0.42f } },
        { "Signalraum", Dis, 2, Sus4, Tri, { Kl, Schw, Schw, Kl, Ober }, 0.49f, 0.98f, 0.599f, 3.392f, 0.233f, 0.84f, 0.19f, 821.6f, 5.2f, { 0.35f, 0.655f, 0.406f, 0.283f, 0.157f }, 0, bach::both, 60.0f, 422.0f, 0.031f, -2.0f, Pol3, 0.35f, 0.029f, 0.42f, 0.0f, -24.0f, 17, 0.315f, 0, 0.649f, 0.03f, 0, 0.58f, 0.405f, 0.391f, 0.881f, 0.0f, { true, 0.269f, 58.0f }, { found::sources (found::shortwave, found::field, found::contact), -15.0f, 0.86f, 1745.0f, 0.26f } },
        { "Wolkenhafen", F, 1, DurMaj7, Tri, { Kl, Schw, Chor, Atem, Ober }, 0.367f, 0.366f, 0.106f, 1.219f, 0.103f, 1.0f, 0.129f, 884.0f, -0.6f, { 0.35f, 0.888f, 0.538f, 0.38f, 0.291f }, 0, bach::both, 60.0f, 581.0f, 0.011f, -1.0f, Pol4, 0.35f, 0.007f, 0.42f, 0.0f, -24.0f, 8, 0.48f, 0, 0.74f, 0.087f, 0, 0.46f, 0.327f, 0.249f, 0.281f, 0.0f, { true, 0.647f, 100.0f }, { found::sources (found::factory, found::field, found::thunder), -18.0f, 0.48f, 975.0f, 0.55f } },
        { "Tropenstation", A, 2, Moll7, Sine, { Kl, Ober, Atem, Chor, Schw }, 0.524f, 0.831f, 0.263f, 2.279f, 0.178f, 0.95f, 0.292f, 1825.2f, 0.1f, { 0.475f, 0.788f, 0.398f, 0.448f, 0.269f }, 0, bach::both, 60.0f, 484.0f, 0.022f, -1.0f, Pol3, 0.35f, 0.017f, 0.42f, 0.0f, -24.0f, 6, 0.355f, 0, 0.663f, 0.075f, 0, 0.48f, 0.469f, 0.284f, 0.418f, 0.0f, { true, 0.562f, 64.0f }, { found::sources (found::hydrophone, found::roomTone, found::thunder), -13.0f, 0.94f, 2825.0f, 0.28f } },
        { "Blaue Stunde", H, 1, DurAdd9, Tri, { Kl, Kl, Schw, Schw, Chor }, 0.333f, 0.453f, 0.075f, 0.5f, 0.065f, 0.98f, 0.205f, 700.0f, 0.8f, { 0.31f, 0.70f, 0.235f, 0.095f, 0.065f }, 0, bach::both, 60.0f, 325.0f, 0.0f, -1.0f, Pol4, 0.35f, 0.0f, 0.42f, 0.0f, -24.0f, 16, 0.32f, 0, 0.778f, 0.055f, 0, 0.44f, 0.248f, 0.24f, 0.155f, 0.0f, { true, 0.347f, 88.0f }, { found::sources (found::ice, found::thunder, found::geophone), -24.0f, 0.39f, 720.0f, 0.48f } },
        { "Unterstrom", D, 1, Quinte, Sine, { Kl, Kl, Ober, Atem, Schw }, 0.442f, 0.285f, 0.174f, 2.173f, 0.25f, 0.89f, 0.231f, 265.2f, -4.1f, { 0.69f, 0.799f, 0.476f, 0.483f, 0.246f }, 0, bach::both, 60.0f, 314.0f, 0.034f, -1.0f, Pol3, 0.35f, 0.034f, 0.42f, 0.0f, -24.0f, 14, 0.415f, 0, 0.706f, 0.024f, 0, 0.37f, 0.447f, 0.348f, 0.252f, 0.0f, { true, 0.508f, 112.0f }, { found::sources (found::underwater, found::hydrophone, found::geophone), -13.0f, 0.88f, 735.0f, 0.42f } },
        { "Antennenfeld", Gis, 1, Sus2, Tri, { Kl, Schw, Ober, Schale, Kl }, 0.367f, 0.732f, 0.37f, 2.915f, 0.163f, 0.97f, 0.102f, 1237.6f, 1.7f, { 0.475f, 0.799f, 0.437f, 0.221f, 0.202f }, 0, bach::both, 60.0f, 467.0f, 0.025f, -1.0f, Pol3, 0.35f, 0.012f, 0.42f, 0.0f, -24.0f, 12, 0.395f, 0, 0.692f, 0.054f, 0, 0.69f, 0.348f, 0.374f, 0.618f, 0.0f, { true, 0.185f, 61.0f }, { found::sources (found::shortwave, found::field, found::metal), -17.0f, 0.61f, 2100.0f, 0.53f } },
        { "Wintergarten", F, 2, DurMaj7, Sine, { Kl, Kl, Ober, Chor, Atem }, 0.258f, 0.409f, 0.073f, 0.636f, 0.055f, 0.78f, 0.082f, 634.4f, -4.6f, { 0.407f, 0.833f, 0.53f, 0.386f, 0.224f }, 0, bach::both, 60.0f, 673.0f, 0.007f, -1.0f, Pol4, 0.35f, 0.022f, 0.42f, 0.0f, -24.0f, 5, 0.335f, 0, 0.769f, 0.057f, 0, 0.37f, 0.348f, 0.159f, 0.17f, 0.0f, { true, 0.501f, 87.0f }, { found::sources (found::roomTone, found::ice, found::contact), -19.0f, 0.42f, 1640.0f, 0.23f } },
        { "Betonkanal", E, 1, Quinte, Saw, { Kl, Kl, Schale, Schw, Ober }, 0.456f, 0.57f, 0.302f, 1.431f, 0.209f, 0.93f, 0.156f, 369.2f, -0.5f, { 0.599f, 0.766f, 0.32f, 0.366f, 0.235f }, 0, bach::both, 60.0f, 370.0f, 0.035f, -1.0f, Pol3, 0.35f, 0.038f, 0.42f, 0.0f, -24.0f, 7, 0.48f, 0, 0.658f, 0.033f, 0, 0.31f, 0.575f, 0.288f, 0.574f, 0.0f, { true, 0.331f, 72.0f }, { found::sources (found::bunker, found::metal, found::hydrophone), -13.0f, 0.76f, 1035.0f, 0.68f } },
        { "Ascheregen", Cis, 1, Dunkel, Tri, { Kl, Schw, Chor, Atem, Kl }, 0.551f, 0.508f, 0.406f, 4.134f, 0.269f, 0.9f, 0.299f, 488.8f, -2.7f, { 0.69f, 0.788f, 0.429f, 0.455f, 0.19f }, 0, bach::both, 60.0f, 342.0f, 0.026f, -1.0f, Pol3, 0.35f, 0.062f, 0.42f, 0.0f, -24.0f, 8, 0.375f, 0, 0.625f, 0.036f, 0, 0.43f, 0.653f, 0.413f, 0.459f, 0.0f, { true, 0.601f, 76.0f }, { found::sources (found::geophone, found::factory, found::thunder), -14.0f, 0.76f, 920.0f, 0.44f } },
        { "Nachtschicht", G, 2, Moll7, Tri, { Kl, Schw, Ober, Kl, Atem }, 0.408f, 0.769f, 0.249f, 1.378f, 0.149f, 0.85f, 0.204f, 977.6f, 2.8f, { 0.418f, 0.799f, 0.413f, 0.324f, 0.314f }, 0, bach::both, 60.0f, 473.0f, 0.018f, -2.0f, Pol3, 0.35f, 0.019f, 0.42f, 0.0f, -24.0f, 4, 0.395f, 0, 0.678f, 0.063f, 0, 0.4f, 0.412f, 0.249f, 0.363f, 0.0f, { true, 0.431f, 66.0f }, { found::sources (found::shortwave, found::roomTone, found::thunder), -14.0f, 0.78f, 1425.0f, 0.32f } },
        { "Morgennebel am See", C, 2, DurAdd9, Sine, { Kl, Ober, Chor, Atem, Ober }, 0.306f, 0.298f, 0.048f, 0.848f, 0.125f, 1.0f, 0.129f, 1144.0f, -1.0f, { 0.373f, 0.844f, 0.562f, 0.373f, 0.325f }, 0, bach::both, 60.0f, 570.0f, 0.008f, -1.0f, Pol4, 0.35f, 0.0f, 0.42f, 0.0f, -24.0f, 15, 0.465f, 0, 0.793f, 0.099f, 0, 0.56f, 0.22f, 0.138f, 0.148f, 0.0f, { true, 0.624f, 118.0f }, { found::sources (found::hydrophone, found::roomTone, found::field), -20.0f, 0.4f, 1835.0f, 0.51f } },
        wanderPreset (0),  wanderPreset (1),  wanderPreset (2),  wanderPreset (3),  wanderPreset (4),
        wanderPreset (5),  wanderPreset (6),  wanderPreset (7),  wanderPreset (8),  wanderPreset (9),
        wanderPreset (10), wanderPreset (11), wanderPreset (12), wanderPreset (13), wanderPreset (14),
        wanderPreset (15), wanderPreset (16), wanderPreset (17), wanderPreset (18), wanderPreset (19),
        wanderPreset (20), wanderPreset (21), wanderPreset (22), wanderPreset (23), wanderPreset (24),
        wanderPreset (25), wanderPreset (26), wanderPreset (27), wanderPreset (28), wanderPreset (29),
        wanderPreset (30), wanderPreset (31), wanderPreset (32), wanderPreset (33), wanderPreset (34),
        wanderPreset (35), wanderPreset (36), wanderPreset (37), wanderPreset (38), wanderPreset (39),
        wanderPreset (40), wanderPreset (41), wanderPreset (42), wanderPreset (43),
        wanderPreset (44), wanderPreset (45), wanderPreset (46), wanderPreset (47),
        wanderPreset (48), wanderPreset (49), wanderPreset (50), wanderPreset (51),
        wanderPreset (52), wanderPreset (53), wanderPreset (54), wanderPreset (55),
        wanderPreset (56), wanderPreset (57), wanderPreset (58), wanderPreset (59),
        wanderPreset (60), wanderPreset (61), wanderPreset (62), wanderPreset (63),
        wanderPreset (64), wanderPreset (65), wanderPreset (66), wanderPreset (67),
        wanderPreset (68), wanderPreset (69), wanderPreset (70), wanderPreset (71),
        wanderPreset (72), wanderPreset (73), wanderPreset (74), wanderPreset (75),
        wanderPreset (76), wanderPreset (77), wanderPreset (78), wanderPreset (79),
        wanderPreset (80), wanderPreset (81), wanderPreset (82), wanderPreset (83),
        wanderPreset (84), wanderPreset (85), wanderPreset (86), wanderPreset (87),
    };

    /**
        Groups for the menu: Numbers from 1, including both boundaries. The groups cover the table without
        gaps (check tests/preset_test.cpp).
    */
    struct Group { const char* name; int first, last; };

    static_assert (nocturne::count == 68);
    inline constexpr Group groups[] = {
        { "Zwischenlicht", first, first + 4 },
        { "Nachtlinien", first + 5, first + 9 },
        { "Fernstimmen", first + 10, first + 14 },
        { "Tiefenfeld", first + 15, first + 19 },
        { drone::atlas::families[0], first + 20, first + 27 },
        { drone::atlas::families[1], first + 28, first + 35 },
        { drone::atlas::families[2], first + 36, first + 43 },
        { drone::atlas::families[3], first + 44, first + 51 },
        { drone::atlas::families[4], first + 52, first + 59 },
        { drone::atlas::families[5], first + 60, first + 67 },
    };
}
