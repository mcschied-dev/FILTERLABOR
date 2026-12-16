#pragma once
#include <cmath>
#include "DroneEngine.h"
#include "FoundSounds.h"
#include "ReverbPresets.h"
#include "EqPresets.h"

/**
    Presets fuer den Drone-Generator. Reines C++ ohne JUCE (siehe tests/preset_test.cpp).

    Ein Preset stellt alles, was den Klang des Drones bestimmt: die Regler des Drone-Panels, vom
    Filter A Cutoff, Resonance, Drive, Slope und Bass-Kompensation, dazu Fett und Farbe. Gain,
    Solver und die Regler der gespielten Stimmen bleiben, wie sie sind.

    Seit dem 14.12.2026 bringt ein Preset auch den Equalizer mit (letztes Feld: Nummer des EQ-Presets, 0 = EQ aus).
    Nur 12 der ersten 31 Presets haben eine Kurve: wo die Messung keinen Grund zeigt, bleibt der EQ aus
    (docs/codex-eq-2026-12-14.md).
    Der Pegel (levelDb) ist ohne den EQ abgeglichen: der Regler sitzt vor der Fett-Stufe, ein Ausgleich fuer den EQ
    wuerde also die Saettigung verstellen.

    Die Werte sind nach Messungen abgestimmt (Pegel, Spitzen, siehe Test), nicht nach Gehoer.
*/
struct DronePreset
{
    const char* name;                           // UTF-8

    int   root, octave, mood, wave;             // Indizes wie die Parameter droneRoot, droneOct, droneMood, droneWave
    int   src[5];                               // Tongenerator je Schicht (drone::Source): Sub, Grund, Mitte, Hoch, Luft
    float move, tempo, beat, drift, filterMove, width, noise, noiseColor, levelDb;
    float layer[5];                             // Sub, Grund, Mitte, Hoch, Luft
    int   fugue, fugueMode;                     // 0 = keine Fuge, sonst 1..bach::numFugues
    float fugueCycle;

    float cutoff, resonance, driveDb;           // Filter A
    int   slope;
    float bassComp;
    float fat, fatColor;
    float binauralHz, binauralDb;               // binaurale Schwebung, 0 Hz = aus
    int   reverb;                               // Hall-Preset: 0 = kein Hall, sonst 1..reverbPresets::count
    float reverbMix;
    int   lift = 0;                             // Lage der oberen drei Schichten in Oktaven (0 bis 2)
    float smooth = 0.0f, air = 0.0f;            // Glaette und Luft
    int   eq = 0;                               // EQ-Preset: 0 = EQ aus (Baender in Grundeinstellung), sonst 1..eqPresets::count
    // Umbauten vom 14.12.2026, Grundstellung: wie bisher. Eine Zeile ohne diese Felder behaelt damit ihren Klang.
    float thin = 0.0f;                          // Entflechten 0..1
    float saturation = 1.0f;                    // Saettigung des Ladders 0..1 (1 = Transistor-Kennlinie, 0 = linear)
    float detune = 1.0f;                        // Verstimmung der Teiltoene 0..1
    float fade = drone::follows;                // Schwinden 0..3, drone::follows = folgt der Schwebung
    float airLines = drone::follows;            // Glanz 0..1, drone::follows = folgt der Luft
    drone::EnsembleParams ensemble {};
    found::Soundscape soundscape {};

    /** Ruft fn (Parameter-ID, Wert) fuer jeden Parameter auf, den das Preset stellt. */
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
        reverbPresets::get (reverb).forEach (fn);
        fn ("eqOn", eq > 0 ? 1.0f : 0.0f);
        eqPresets::get (eq).forEach (fn);
    }

    /** Dieselbe Umrechnung wie im Processor, fuer den Test ohne JUCE. */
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
        p.slope = slope;                p.bassComp = bassComp;
        p.binauralHz = binauralHz;      p.binauralGain = std::pow (10.0f, binauralDb / 20.0f);
        p.lift = lift;                  p.smooth = smooth;              p.air = air;
        p.thin = thin;                  p.saturation = saturation;      p.detune = detune;
        p.ensemble = ensemble;
        p.fading = drone::isFollowing (fade) ? -1.0f : (fade < 0.0f ? 0.0f : fade);
        p.airLines = drone::isFollowing (airLines) ? -1.0f : (airLines < 0.0f ? 0.0f : airLines);
        return p;
    }

    /** Der Hall, den das Preset mitbringt. */
    ReverbParams reverbParams() const noexcept     { return reverbPresets::get (reverb).params (reverb > 0 ? reverbMix : 0.0f); }

    /** Der Equalizer, den das Preset mitbringt (bei 0 ist er aus). */
    EqParams eqParams() const noexcept             { return eqPresets::get (eq).params (eq > 0); }
};

namespace dronePresets
{
    // Kuerzel, damit die Tabelle lesbar bleibt
    enum { C, Cis, D, Dis, E, F, Fis, G, Gis, A, Ais, H };                                 // Grundton
    enum { Grund, Quinte, Moll, Dur, Sus2, Sus4, Dunkel, Moll7, DurMaj7, Dom7, Vermindert, DurAdd9 };   // Stimmung
    enum { Saw, Square, Tri, Sine };                                                       // Welle
    enum { Pol1, Pol2, Pol3, Pol4 };                                                       // Abgriff 6, 12, 18, 24 dB
    enum { Kl = drone::classic, Schw = drone::swarm, Ober = drone::overtones, Atem = drone::breath,
           Chor = drone::choir, Schale = drone::bowl };                                    // Tongenerator

    inline constexpr int count = 195;

    //   Name                                 Ton  Okt Stimmung  Welle    Quelle je Schicht                Bew.   Tempo Schweb. Drift FiltBew Breite Rausch Farbe  Pegel   Sub    Grund  Mitte  Hoch   Spitze   Fuge Art            Durchl.  Cutoff  Res    Drive Abgriff BassK  Fett   Farbe  Binaural Hz, dB  Hall, Mix, Lage, Glaette, Luft, EQ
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
        // mit binauraler Schwebung: nur ueber Kopfhoerer, Schwebung und Drift der Schichten sind klein gehalten
        { "Delta 2 Hz (Kopfhörer)",          D,   1, Quinte,   Sine, { Kl, Kl, Kl, Kl, Kl },    0.25f, 0.3f, 0.2f,   0.0f, 0.4f,  0.6f,  0.1f,  300.0f, -11.2f, { 0.9f,  0.8f,  0.5f,  0.3f,  0.1f }, 0, bach::both,        60.0f,  500.0f, 0.15f,  0.0f, Pol4, 0.6f, 0.0f,  0.3f, 2.0f, -20.0f, 0, 0.0f, 0, 0.0f, 0.0f, 0 },
        { "Theta 6 Hz (Kopfhörer)",           A,   1, Sus2,     Sine,   { Kl, Kl, Kl, Kl, Kl },            0.32f, 0.40f, 0.18f, 0.8f, 0.30f, 0.66f, 0.05f,  900.0f,  -4.3f, { 0.38f, 0.66f, 0.46f, 0.32f, 0.13f }, 0, bach::both,        60.0f, 1050.0f, 0.08f, -3.0f, Pol4, 0.30f, 0.0f,  0.0f,  6.0f, -20.0f, 0,  0.00f, 1, 0.00f, 0.00f, 0 },
        { "Alpha 10 Hz (Kopfhörer)",          E,   1, Quinte,   Sine,   { Kl, Kl, Kl, Kl, Kl },            0.32f, 0.50f, 0.20f, 1.0f, 0.35f, 0.72f, 0.04f, 1500.0f,  -5.5f, { 0.32f, 0.66f, 0.24f, 0.55f, 0.34f }, 0, bach::both,        60.0f, 1300.0f, 0.08f, -3.0f, Pol4, 0.30f, 0.0f,  0.0f, 10.0f, -20.0f, 0,  0.00f, 0, 0.00f, 0.00f, 0 },
        { "Beta 18 Hz (Kopfhörer)",           G,   1, Quinte,   Tri,    { Kl, Kl, Kl, Kl, Kl },            0.40f, 0.70f, 0.20f, 1.0f, 0.42f, 0.80f, 0.04f, 2000.0f,  -3.4f, { 0.23f, 0.69f, 0.50f, 0.36f, 0.22f }, 0, bach::both,        60.0f, 1700.0f, 0.10f, -2.0f, Pol3, 0.32f, 0.0f,  0.0f, 18.0f, -20.0f, 0,  0.00f, 1, 0.78f, 0.00f, 0 },
        { "Gamma 40 Hz (Kopfhörer)",          C,   2, Sus2,     Sine,   { Kl, Kl, Kl, Kl, Kl },            0.44f, 0.80f, 0.19f, 1.0f, 0.35f, 0.87f, 0.04f, 3500.0f,  -4.5f, { 0.18f, 0.57f, 0.52f, 0.40f, 0.26f }, 0, bach::both,        60.0f, 2400.0f, 0.08f, -2.5f, Pol3, 0.30f, 0.0f,  0.0f, 40.0f, -20.0f, 0,  0.00f, 1, 0.00f, 0.00f, 0 },
        // gebaut um die neuen Tongeneratoren. Neue Presets immer hinten anhaengen: die Nummer steht in gespeicherten Projekten
        { "Ferner Bordun",                    C,   1, Moll7,    Sine,   { Kl, Ober, Ober, Atem, Chor },    0.48f, 0.47f, 0.43f, 2.0f, 0.36f, 0.72f, 0.02f,  600.0f,  2.6f, { 0.76f, 0.57f, 0.23f, 0.35f, 0.29f }, 0, bach::both,        60.0f,  920.0f, 0.09f, -3.0f, Pol4, 0.33f, 0.0f,  0.0f,  0.0f, -24.0f, 9,  0.36f, 2, 0.67f, 0.08f, 0 },
        { "Klangschalen",                     D,   2, Sus2,     Sine,   { Kl, Kl, Schale, Schale, Kl },    0.52f, 0.56f, 0.58f, 1.6f, 0.30f, 0.91f, 0.00f, 2000.0f,   -0.7f, { 0.22f, 0.39f, 0.89f, 0.67f, 0.00f }, 0, bach::both,        60.0f, 3100.0f, 0.07f, -1.5f, Pol2, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 16, 0.35f, 0, 0.42f, 0.00f, 0 },
        { "Atemraum",                         F,   1, Quinte,   Sine,   { Atem, Kl, Atem, Atem, Atem },    0.59f, 0.60f, 0.50f, 2.0f, 0.42f, 0.85f, 0.11f, 1600.0f,   1.0f, { 0.12f, 0.38f, 0.75f, 0.61f, 0.32f }, 0, bach::both,        60.0f, 2450.0f, 0.08f, -1.5f, Pol2, 0.32f, 0.0f,  0.0f,  0.0f, -24.0f, 8,  0.34f, 1, 0.68f, 0.32f, 0 },
        { "Obertongesang",                    A,   1, Grund,    Sine,   { Kl, Ober, Ober, Ober, Ober },    0.79f, 0.86f, 0.52f, 1.5f, 0.35f, 0.84f, 0.00f,  800.0f,  2.4f, { 0.23f, 0.85f, 0.64f, 0.56f, 0.27f }, 0, bach::both,        60.0f, 3100.0f, 0.09f, -2.0f, Pol2, 0.28f, 0.0f,  0.0f,  0.0f, -24.0f, 7,  0.29f, 1, 0.32f, 0.00f, 10 },
        { "Mönchschor",                       D,   1, Quinte,   Sine,   { Kl, Chor, Kl, Chor, Atem },      0.52f, 0.47f, 0.43f, 2.0f, 0.31f, 0.74f, 0.015f, 500.0f,   -0.7f, { 0.35f, 0.50f, 0.16f, 0.98f, 0.35f }, 0, bach::both,        60.0f, 1700.0f, 0.09f, -1.5f, Pol3, 0.32f, 0.0f,  0.0f,  0.0f, -24.0f, 16, 0.37f, 0, 0.55f, 0.12f, 2 },
        { "Schwarmlicht",                     G,   1, DurAdd9,  Tri,    { Kl, Ober, Schw, Kl, Atem },      0.49f, 0.83f, 0.18f, 1.7f, 0.43f, 0.98f, 0.02f, 2500.0f,   -1.7f, { 0.12f, 0.56f, 0.98f, 0.17f, 0.42f }, 0, bach::both,        60.0f, 2700.0f, 0.09f, -1.5f, Pol3, 0.30f, 0.0f,  0.0f,  0.0f, -24.0f, 11, 0.24f, 1, 0.79f, 0.29f, 0 },
        // leicht und luftig (14.12.2026): wenig Bass, die oberen Schichten eine oder zwei Oktaven hoeher, wenige Teiltoene,
        // kaum Resonanz, 12 dB Abgriff weit offen, dazu Luft.
        { "Lichtung",                         D,   2, Quinte,   Sine,   { Kl, Ober, Ober, Atem, Ober },    0.50f, 0.60f, 0.60f, 3.0f, 0.50f, 1.00f, 0.00f,  800.0f,  -1.5f, { 0.25f, 0.90f, 0.70f, 0.80f, 0.35f }, 0, bach::both,        60.0f, 4200.0f, 0.12f, -1.5f, Pol2, 0.50f, 0.0f,  0.0f,  0.0f, -24.0f, 15, 0.28f, 1, 0.60f, 0.50f, 5 },
        { "Hauch",                            A,   1, Sus2,     Sine,    { Kl, Atem, Atem, Atem, Atem },  0.6f,  0.6f, 0.7f,   3.0f, 0.5f,  1.0f,  0.0f,  800.0f,  -3.7f, { 0.2f,  0.8f,  0.7f,  0.8f,  0.4f }, 0, bach::both,        60.0f, 3800.0f, 0.1f,   0.0f, Pol2, 0.5f, 0.0f,  0.1f, 0.0f, -24.0f, 15, 0.32f, 1, 0.7f, 0.7f, 0 },
        { "Glasharfe",                        E,   2, Quinte,   Sine,    { Kl, Schale, Ober, Schale, Schale }, 0.5f, 0.5f, 0.35f, 2.0f, 0.4f, 1.0f, 0.0f,  800.0f,  -2.3f, { 0.2f,  0.75f, 0.6f,  0.8f,  0.45f }, 0, bach::both,        60.0f, 4200.0f, 0.1f,   0.0f, Pol2, 0.5f, 0.0f,  0.1f, 0.0f, -24.0f, 15, 0.35f, 1, 0.5f, 0.4f, 5 },
        { "Morgennebel",                      F,   2, DurMaj7,  Sine,   { Kl, Ober, Atem, Chor, Atem },    0.56f, 0.50f, 0.48f, 2.0f, 0.44f, 1.00f, 0.00f,  800.0f,   0.7f, { 0.25f, 0.90f, 0.76f, 0.38f, 0.34f }, 0, bach::both,        60.0f, 2600.0f, 0.09f, -1.5f, Pol2, 0.35f, 0.0f,  0.0f,  0.0f, -24.0f, 15, 0.32f, 1, 0.80f, 0.60f, 9 },
        { "Hohe Weite",                       C,   2, Quinte,   Sine,    { Kl, Ober, Ober, Ober, Atem },  0.5f,  0.5f, 0.6f,   2.0f, 0.4f,  1.0f,  0.0f,  800.0f,  0.9f, { 0.25f, 0.7f,  0.6f,  0.4f,  0.15f }, 0, bach::both,        60.0f, 3800.0f, 0.1f,   0.0f, Pol2, 0.5f, 0.0f,  0.1f, 0.0f, -24.0f, 8, 0.3f, 2, 0.5f, 0.5f, 2 },
        { "Kunst der Fuge, licht",            D,   2, Quinte,   Sine,   { Kl, Ober, Ober, Atem, Ober },    0.40f, 0.50f, 0.43f, 1.5f, 0.40f, 0.90f, 0.00f,  800.0f,  -0.5f, { 0.25f, 0.77f, 0.39f, 1.00f, 0.25f }, 1, bach::both,       150.0f, 4200.0f, 0.10f, -1.5f, Pol2, 0.40f, 0.0f,  0.0f,  0.0f, -24.0f, 15, 0.27f, 1, 0.67f, 0.40f, 0 },
        // Sanfte Entwürfe
        { "Segelflug",      E, 2, Sus4,   Sine,   { Kl, Kl, Kl, Kl, Kl },       0.26f, 0.65f, 0.18f, 0.8f, 0.10f, 0.94f, 0.0f,  800.0f, 0.8f, { 0.0f,  0.32f, 0.67f, 0.39f, 0.13f }, 0, bach::both,        60.0f, 4600.0f, 0.00f, -3.0f, Pol1, 0.0f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.32f, 1, 0.00f, 0.32f, 0 },
        { "Birkenholz",     A, 2, Grund,  Square, { Kl, Ober, Kl, Kl, Atem },   0.34f, 0.80f, 0.24f, 1.2f, 0.35f, 0.57f, 0.0f,  800.0f, 0.4f, { 0.0f,  0.70f, 0.52f, 0.20f, 0.0f  }, 0, bach::both,        60.0f, 1350.0f, 0.09f, -3.0f, Pol3, 0.4f, 0.03f, 0.02f, 0.0f, -24.0f,  2, 0.17f, 1, 0.92f, 0.13f, 0 },
        { "Vokalfaden",     H, 2, Quinte, Sine,   { Kl, Chor, Kl, Kl, Kl },     0.64f, 0.85f, 0.33f, 1.0f, 0.22f, 0.76f, 0.0f,  800.0f,  0.0f, { 0.08f, 0.98f, 0.0f,  0.42f, 0.26f }, 0, bach::both,        60.0f, 2900.0f, 0.06f, -1.5f, Pol2, 0.3f, 0.00f, 0.00f, 0.0f, -24.0f,  7, 0.29f, 0, 0.72f, 0.20f, 9 },
        { "Mondschale",     G, 2, Moll,   Sine,   { Kl, Kl, Schale, Kl, Kl },   0.48f, 0.46f, 0.45f, 1.4f, 0.18f, 0.90f, 0.0f,  800.0f,  1.4f, { 0.0f,  0.33f, 0.95f, 0.24f, 0.0f  }, 0, bach::both,        60.0f, 3600.0f, 0.04f, -2.0f, Pol2, 0.3f, 0.00f, 0.00f, 0.0f, -24.0f, 16, 0.36f, 1, 0.46f, 0.00f, 7 },
        { "Zugvögel",       D, 2, Dur,    Tri,    { Kl, Kl, Schw, Kl, Atem },   0.36f, 1.25f, 0.14f, 1.5f, 0.32f, 1.00f, 0.0f,  800.0f, 0.0f, { 0.07f, 0.32f, 0.96f, 0.40f, 0.15f }, 0, bach::both,        60.0f, 2350.0f, 0.08f, -1.0f, Pol3, 0.5f, 0.00f, 0.00f, 0.0f, -24.0f,  6, 0.24f, 1, 0.85f, 0.26f, 0 },
        { "Dünengras",      C, 2, Sus2,   Sine,   { Kl, Kl, Atem, Atem, Atem }, 0.57f, 0.72f, 0.52f, 2.0f, 0.42f, 0.98f, 0.16f, 2600.0f, 1.7f, { 0.0f,  0.32f, 0.94f, 0.36f, 0.12f }, 0, bach::both,        60.0f, 3200.0f, 0.03f, -1.5f, Pol2, 0.2f, 0.00f, 0.00f, 0.0f, -24.0f,  8, 0.30f, 2, 0.88f, 0.40f, 2 },
        { "Leere Saite",    F, 2, Quinte, Saw,    { Kl, Ober, Kl, Ober, Atem }, 0.52f, 0.94f, 0.19f, 1.0f, 0.58f, 0.83f, 0.0f,  800.0f, -0.8f, { 0.0f,  0.0f,  0.87f, 0.80f, 0.30f }, 0, bach::both,        60.0f, 1900.0f, 0.13f, -1.0f, Pol4, 0.5f, 0.06f, 0.00f, 0.0f, -24.0f, 17, 0.22f, 1, 0.70f, 0.17f, 9 },
        { "Wasserstufen",   C, 2, Grund,  Sine,   { Kl, Kl, Kl, Kl, Atem },     0.30f, 0.70f, 0.16f, 0.7f, 0.12f, 0.80f, 0.0f,  800.0f, -1.4f, { 0.0f,  0.22f, 0.52f, 0.68f, 0.14f }, 2, bach::melodyOnly, 144.0f, 3100.0f, 0.04f, -2.0f, Pol2, 0.3f, 0.00f, 0.00f, 0.0f, -24.0f,  5, 0.21f, 1, 0.78f, 0.18f, 4 },
        // Unter dem Fels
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
        // Lange Gezeiten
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
        // Holz und Filz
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
        // Stimmen im Hof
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
        // Wandelgänge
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
        // Seidenzüge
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
        // Porzellan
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
        // Saiten im Licht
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
        // Schilfwind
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
        // Über den Wolken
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
        // Eigene Ambient-Outpost-Variationen mit dem Ensemble. Keine externen Aufnahmen.
        { "Polarnacht", E, 1, Sus4, Tri, { Kl, Schw, Ober, Atem, Chor }, 0.65f, 0.86f, 1.12f, 3.5f, 0.46f, 0.98f, 0.32f, 940.0f, 5.9f, { 0.29f, 0.84f, 0.74f, 0.62f, 0.54f }, 0, bach::both, 60.0f, 860.0f, 0.12f, -1.2f, Pol3, 0.32f, 0.0f, 0.0f, 0.0f, -24.0f, 8, 0.40f, 0, 0.65f, 0.16f, 0, 0.36f, 0.48f, 0.88f, 1.23f, 0.025f, { true, 0.64f, 21.0f }, { found::sources (found::ice, found::roomTone, found::thunder), -8.0f, 0.84f, 2300.0f, 0.50f } },
        { "Treibende Küste", C, 1, Moll7, Sine, { Kl, Schw, Ober, Atem, Chor }, 0.73f, 0.95f, 0.93f, 4.6f, 0.58f, 0.98f, 0.51f, 780.0f, 2.5f, { 0.35f, 0.84f, 0.85f, 0.60f, 0.52f }, 0, bach::both, 60.0f, 1030.0f, 0.11f, -2.5f, Pol3, 0.34f, 0.02f, 0.0f, 0.0f, -24.0f, 9, 0.35f, 0, 0.72f, 0.50f, 0, 0.50f, 0.58f, 0.90f, 1.6f, 0.015f, { true, 0.75f, 37.0f }, { found::sources (found::hydrophone, found::thunder, found::underwater), -4.0f, 0.93f, 3400.0f, 0.29f } },
        { "Erstes Licht", D, 1, DurAdd9, Sine, { Kl, Ober, Atem, Chor, Schale }, 0.49f, 0.54f, 0.42f, 2.4f, 0.35f, 0.96f, 0.035f, 1650.0f, 5.9f, { 0.22f, 0.70f, 0.52f, 0.79f, 0.59f }, 0, bach::both, 60.0f, 1860.0f, 0.15f, -2.0f, Pol3, 0.35f, 0.0f, 0.0f, 0.0f, -24.0f, 7, 0.38f, 1, 0.57f, 0.15f, 0, 0.41f, 0.65f, 0.62f, 0.83f, 0.085f, { true, 0.57f, 26.0f }, { found::sources (found::geophone, found::roomTone, found::thunder), -8.0f, 0.79f, 4600.0f, 0.32f } },
        { "Funkstille", D, 1, Quinte, Tri, { Kl, Atem, Schw, Ober, Schale }, 0.62f, 1.15f, 0.68f, 4.1f, 0.85f, 0.86f, 0.39f, 1650.0f, 6.0f, { 0.34f, 0.62f, 0.72f, 0.60f, 0.35f }, 0, bach::both, 60.0f, 1380.0f, 0.23f, -1.0f, Pol3, 0.32f, 0.08f, 0.12f, 0.0f, -24.0f, 16, 0.29f, 0, 0.64f, 0.33f, 0, 0.48f, 0.65f, 0.78f, 1.28f, 0.00f, { true, 0.42f, 16.0f }, { found::sources (found::shortwave, found::roomTone, found::factory), -7.0f, 0.78f, 2100.0f, 0.36f } },
        { "Tiefenströmung", C, 1, Moll, Sine, { Kl, Ober, Kl, Atem, Schw }, 0.42f, 0.51f, 0.51f, 2.0f, 0.46f, 0.94f, 0.24f, 690.0f, 0.4f, { 0.76f, 0.67f, 0.58f, 0.62f, 0.51f }, 0, bach::both, 60.0f, 490.0f, 0.11f, -3.0f, Pol4, 0.40f, 0.0f, 0.0f, 0.0f, -24.0f, 14, 0.32f, 0, 0.89f, 0.055f, 0, 0.54f, 0.43f, 0.63f, 0.58f, 0.015f, { true, 0.68f, 71.0f }, { found::sources (found::hydrophone, found::geophone, found::underwater), -5.0f, 0.92f, 1400.0f, 0.53f } },
        { "Eisstation", Fis, 1, Sus2, Sine, { Kl, Schw, Chor, Schale, Atem }, 0.46f, 0.65f, 0.35f, 1.7f, 0.25f, 0.98f, 0.26f, 1580.0f, 6.0f, { 0.33f, 0.84f, 0.58f, 0.35f, 0.59f }, 0, bach::both, 60.0f, 1620.0f, 0.14f, -3.0f, Pol3, 0.34f, 0.00f, 0.0f, 0.0f, -24.0f, 11, 0.37f, 1, 0.76f, 0.21f, 0, 0.29f, 0.41f, 0.55f, 0.56f, 0.075f, { true, 0.48f, 48.0f }, { found::sources (found::ice, found::metal, found::bunker), -6.0f, 0.85f, 3800.0f, 0.45f } },
    };

    /** Gruppen fuer das Menue: Nummern ab 1, beide Grenzen einschliesslich. Die Gruppen decken die Tabelle lueckenlos ab
        (prueft tests/preset_test.cpp). Kommt ein Preset dazu, waechst die letzte Gruppe oder es entsteht eine neue. */
    struct Group { const char* name; int first, last; };

    inline constexpr Group groups[] = {
        { "Klassiker",              1, 14 },
        { "Kopfhörer (binaural)",  15, 19 },
        { "Tongeneratoren",        20, 25 },
        { "Hell und leicht",       26, 31 },
        { "Sanfte Entwürfe", 32, 39 },
        { "Unter dem Fels", 40, 54 },
        { "Lange Gezeiten", 55, 69 },
        { "Holz und Filz", 70, 84 },
        { "Stimmen im Hof", 85, 99 },
        { "Wandelgänge", 100, 114 },
        { "Seidenzüge", 115, 129 },
        { "Porzellan", 130, 144 },
        { "Saiten im Licht", 145, 159 },
        { "Schilfwind", 160, 174 },
        { "Über den Wolken", 175, 189 },
        { "Ambient Out", 190, 195 },
    };
}
