#pragma once
#include "LayerGenerator.h"
#include <juce_core/juce_core.h>

// One persistent bank per source and layer. The five original granular IDs remain addressable.
namespace layerui
{
inline constexpr int space = drone::numSources; // additional control page shared by the models of a layer
inline constexpr const char* names[] = { "Klassisch", "Schwarm", "Obertöne", "Atem", "Chor", "Klangschale",
                                          "Granular", "Wavetable", "FM", "Resonator", "Pulsar", "Spectral Freeze" };
inline constexpr const char* english[] = { "Classic", "Swarm", "Overtones", "Breath", "Choir", "Bowl",
                                            "Granular", "Wavetable", "FM", "Resonator", "Pulsar", "Spectral Freeze" };
inline constexpr const char* stems[] = { "Classic", "Swarm", "Overtones", "Breath", "Choir", "Bowl",
                                          "Grain", "Table", "FM", "Resonator", "Pulsar", "Spectrum", "Stereo" };
inline constexpr const char* layers[] = { "Sub", "Grund", "Mitte", "Hoch", "Spitze" };
inline constexpr const char* grainIds[] = { "genPosition", "genSize", "genSpread", "genDensity", "genTune" };
struct Model
{
    const char* labels[8];
    const char* host[8];
    float initial[8];
    const char* presets[3];
};
inline constexpr Model models[] = {
    { { "Schwebung", "Weichheit", "Drift", "Breite", "Balance", "Pan-LFO", "Puls", "Tempo" },
      { "Beat", "Softness", "Drift", "Width", "Balance", "Pan LFO", "Pulse", "Rate" },
      { .5f, 0, .5f, 1, .5f, .5f, 0, .35f }, { "Quiet Pair", "Slow Current", "Wide Pulse" } },
    { { "Schwebung", "Weichheit", "Drift", "Breite", "Stimmen", "Pan-LFO", "Puls", "Tempo" },
      { "Beat", "Softness", "Drift", "Width", "Voices", "Pan LFO", "Pulse", "Rate" },
      { .5f, 0, .5f, 1, 1, .5f, 0, .35f }, { "Close Trio", "Seven Sails", "Shifting Air" } },
    { { "Neigung", "Weichheit", "Drift", "Breite", "Dehnung", "Pan-LFO", "Puls", "Tempo" },
      { "Tilt", "Softness", "Drift", "Width", "Stretch", "Pan LFO", "Pulse", "Rate" },
      { .5f, 0, .5f, 1, .5f, .5f, 0, .35f }, { "Felt", "Silver", "Glass Choir" } },
    { { "Neigung", "Weichheit", "Drift", "Breite", "Rauschen", "Pan-LFO", "Puls", "Tempo" },
      { "Tilt", "Softness", "Drift", "Width", "Noise", "Pan LFO", "Pulse", "Rate" },
      { .5f, 0, .5f, 1, .5f, .5f, 0, .35f }, { "Murmur", "Cold Air", "Storm Front" } },
    { { "Neigung", "Weichheit", "Drift", "Breite", "Vokal", "Pan-LFO", "Puls", "Tempo" },
      { "Tilt", "Softness", "Drift", "Width", "Vowel", "Pan LFO", "Pulse", "Rate" },
      { .5f, 0, .5f, 1, .5f, .5f, 0, .35f }, { "Hollow", "Vowels", "High Hall" } },
    { { "Neigung", "Weichheit", "Drift", "Breite", "Dehnung", "Pan-LFO", "Puls", "Tempo" },
      { "Tilt", "Softness", "Drift", "Width", "Stretch", "Pan LFO", "Pulse", "Rate" },
      { .5f, 0, .5f, 1, .5f, .5f, 0, .35f }, { "Bronze", "Porcelain", "Temple" } },
    { { "Position", "Korndauer", "Streuung", "Dichte", "Vorschub", "Tonstreuung", "Rückwärts", "Fenster" },
      { "Position", "Size", "Spray", "Density", "Scan", "Pitch scatter", "Reverse", "Window" },
      { .42f, .55f, .25f, .55f, .5f, 0, 0, .5f }, { "Dust", "Slow Cloud", "Rewind" } },
    { { "Morph", "Helligkeit", "Verstimmung", "Bewegung", "Warp", "Symmetrie", "Unison", "Breite" },
      { "Morph", "Brightness", "Detune", "Motion", "Warp", "Symmetry", "Unison", "Width" },
      { .42f, .55f, .25f, .55f, 0, .5f, 0, 1 }, { "Silk", "Orbit", "Prism" } },
    { { "Ratio 2", "Index", "Verstimmung", "Bewegung", "Feedback", "Ratio 3", "Ratio 4", "Zyklus" },
      { "Ratio 2", "Index", "Detune", "Motion", "Feedback", "Ratio 3", "Ratio 4", "Cycle" },
      { .42f, .55f, .25f, .55f, 0, .333333f, .777778f, .5f }, { "Bell", "Tines", "Deep Space" } },
    { { "Material", "Ausklang", "Verstimmung", "Anregung", "Körper", "Dämpfung", "Moden", "Impuls" },
      { "Material", "Decay", "Detune", "Excitation", "Body", "Damping", "Modes", "Impact" },
      { .42f, .55f, .25f, .55f, .5f, 0, 1, 0 }, { "Cedar", "Wire", "Crystal" } },
    { { "Pulsfrequenz", "Pulsbreite", "Verstimmung", "Bewegung", "Pulsform", "Maske", "Zufall", "Faltung" },
      { "Pulse pitch", "Width", "Detune", "Motion", "Shape", "Mask", "Random", "Fold" },
      { .42f, .55f, .25f, .55f, 0, 0, 0, 0 }, { "Flutter", "Needles", "Fragments" } },
    { { "Position", "Helligkeit", "Verstimmung", "Teiltöne", "Blur", "Harmonik", "Drift", "Formant" },
      { "Position", "Brightness", "Detune", "Partials", "Blur", "Harmonicity", "Drift", "Formant" },
      { .42f, .55f, .25f, .55f, 0, 0, 0, .5f }, { "Ice", "Harmonic Mist", "Mirage" } },
    { { "Verstimmung", "L/R-Phase", "Filterhub", "LFO-Tempo", "Cutoff", "Pegelhub", "Tonhub", "Breite" },
      { "Detune", "LR phase", "Filter depth", "LFO rate", "Cutoff", "Amp depth", "Pitch depth", "Width" },
      { .17f, .5f, .29f, .135f, .76f, .14f, .08f, 1 }, { "Slow Bloom", "Wide Orbit", "Tidal Pulse" } }
};

enum { tune = 8, pan, choice, opStart, opSize = 5, maxControls = opStart + 4 * opSize };
inline int count (int source)
{
    if (source == space) return 8;
    if (source == drone::fm) return maxControls;
    return source <= drone::swarm || source == drone::granular || source == drone::wavetable ? choice + 1 : choice;
}
inline juce::String id (int layer, int source, int index)
{
    if (source == drone::granular && (index < 4 || index == tune))
        return grainIds[index == tune ? 4 : index] + juce::String (layer + 1);
    return "gen" + juce::String (stems[source]) + juce::String (layer + 1) + "_" + juce::String (index);
}
inline juce::String hostName (int source, int index)
{
    if (index < 8) return models[source].host[index];
    if (index == tune) return "Tune";
    if (index == pan) return "Pan";
    if (index == choice && source == drone::granular) return "Material";
    if (index == choice) return source == drone::fm ? "Algorithm" : source == drone::wavetable ? "Table" : "Wave";
    const char* fields[] = { "Level", "Attack", "Decay", "Sustain", "Release" };
    return "OP" + juce::String (1 + (index - opStart) / opSize) + " " + fields[(index - opStart) % opSize];
}
inline float initial (int source, int index)
{
    if (index < 8) return models[source].initial[index];
    if (index < opStart) return 0;
    constexpr float env[] = { 1, .1f, .22f, 1, .2f };
    return env[(index - opStart) % opSize];
}
inline juce::String tableName (int table)
{
    static constexpr const char* family[] = { "Harmonic", "Reed", "Hollow", "Alloy", "Organ", "Bloom", "Glass", "Vowel" };
    return table == 64 ? "Import" : juce::String (family[table / 8]) + " " + juce::String (1 + table % 8).paddedLeft ('0', 2);
}
inline juce::StringArray choices (int source)
{
    if (source == drone::granular)
    {
        static const juce::StringArray materials = []
        {
            juce::StringArray labels { "Wave", "Far Voices", "Rain Glass", "Felt Notes", "Bowed Air", "Bell Swells" };
            for (auto& s : drone::atlas::sounds) labels.add (s.name);
            return labels;
        }();
        return materials;
    }
    if (source == drone::fm) return { "2 > 1", "4 > 3 > 2 > 1", "2 > 1 + 4 > 3", "2 + 3 + 4 > 1" };
    if (source != drone::wavetable) return { "Global", "Saw", "Square", "Triangle", "Sine" };
    juce::StringArray result;
    for (int i = 0; i <= 64; ++i) result.add (tableName (i));
    return result;
}
}
