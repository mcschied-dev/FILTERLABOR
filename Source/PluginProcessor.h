#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "SynthVoice.h"
#include "Fattener.h"
#include "DroneEngine.h"
#include "DronePresets.h"
#include "FoundLibrary.h"
#include "Equalizer.h"
#include "AirLayer.h"

// Die Effekt-Fassung ("Filterlabor FX") ist dasselbe Plugin mit einem Stereo-Eingang: CMake setzt FILTERLABOR_FX=1
#ifndef FILTERLABOR_FX
 #define FILTERLABOR_FX 0
#endif

class FilterlaborProcessor final : public juce::AudioProcessor
{
public:
    /** effectVersion: mit Stereo-Eingang, fremdes Audio laeuft durch Filter, Fett-Stufe, Hall und EQ. */
    explicit FilterlaborProcessor (bool effectVersion = FILTERLABOR_FX != 0);
    ~FilterlaborProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void reset() override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                          { return true; }

    const juce::String getName() const override              { return effect ? "Filterlabor FX" : "Filterlabor"; }
    bool isEffect() const noexcept                           { return effect; }
    bool acceptsMidi() const override                        { return true; }
    bool producesMidi() const override                       { return false; }
    bool isMidiEffect() const override                       { return false; }
    double getTailLengthSeconds() const override;

    int getNumPrograms() override                            { return 1; }
    int getCurrentProgram() override                         { return 0; }
    void setCurrentProgram (int) override                    {}
    const juce::String getProgramName (int) override         { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // Eine eigene Vorhoerstimme, damit das Loslassen einer Taste im Lab keine
    // gleich hohe MIDI-Note des Hosts beendet. 0 bedeutet loslassen.
    void previewNote (int note) noexcept { previewRequest.store (note, std::memory_order_relaxed); }

    // --- Daten fuer die Oberflaeche (vom Audio-Thread geschrieben, von der Oberflaeche gelesen) ---
    std::array<std::atomic<float>, 4> stageSat {};            // Saettigung je Stufe, 0..1
    std::atomic<float> fatActivity { 0.0f };                  // wie stark die Fett-Stufe begrenzt, 0..1
    DroneEngine drone;                                        // Anzeige liest drone.layerNow und drone.cutoffNow
    std::atomic<float> reverbLevel { 0.0f };                  // Pegel des Halls (Spitze)
    std::atomic<float> outPeak { 0.0f };                      // hoechste Spitze am Ausgang im letzten Block
    std::atomic<float> inPeak { 0.0f };                       // Effekt: hoechste Spitze am Eingang im letzten Block (vor dem Regler)
    std::atomic<float> outGuard { 0.0f };                     // 1, wenn der Schutz am Ausgang im letzten Block eingegriffen hat
    /** Fuer die Anzeige: hoechste Spitze und Schutz seit dem letzten Abholen (zwischen zwei Bildern liegen viele Bloecke). */
    float takeOutPeak() noexcept                              { return outPeakHold.exchange (0.0f, std::memory_order_relaxed); }
    bool  takeOutGuard() noexcept                             { return outGuardHold.exchange (false, std::memory_order_relaxed); }
    // Fundklaenge: der Mischer (Audio-Thread) und die Bibliothek dazu (Ordner, Hintergrund-Threads, freesound.org).
    // Reihenfolge wichtig: die Bibliothek wird zuerst abgebaut, ihre Threads greifen auf den Mischer zu.
    found::Mixer foundMixer;
    FoundLibrary foundLibrary { foundMixer };
    unsigned foundCategoryMask() const;                       // welche Toepfe angehakt sind (Bit je Topf)
    inline static constexpr const char* stripIds[3][5] {
        { "sample1Gain", "sample1HP", "sample1LP", "sample1Send", "sample1Random" },
        { "sample2Gain", "sample2HP", "sample2LP", "sample2Send", "sample2Random" },
        { "sample3Gain", "sample3HP", "sample3LP", "sample3Send", "sample3Random" }
    };
    static constexpr int scopeSize = 16384;
    /** Holt neue Ausgangssamples fuer das Spektrum ab (nur von der Oberflaeche aufrufen, ein Leser). Liefert die Anzahl. */
    int readScope (float* dest, int maxSamples);
    /** Dasselbe fuer beide Kanaele einzeln (ein nur rechts anliegendes Signal fehlt sonst im Spektrum). */
    int readScope (float* destLeft, float* destRight, int maxSamples);

    // --- Drone-Presets (nur vom Message-Thread aufrufen) ---
    /** Werkspreset laden: 0 = Grundeinstellung (Standardwerte), 1..dronePresets::count = Preset. Stellt die Regler um. */
    void applyDronePreset (int choice, bool switchDroneOn);
    int  dronePresetChoice() const;                           // zuletzt geladenes Werkspreset (0, solange ein eigenes gewaehlt ist)
    bool dronePresetChanged();                                // wurde seit dem Laden an den Reglern gedreht?
    static juce::StringArray dronePresetNames();              // Grundeinstellung und Werkspresets

    // --- Hall-Presets (nur vom Message-Thread aufrufen). Kein eigener Zustand: es gilt, was zu den Reglern passt. ---
    void applyReverbPreset (int choice);                      // 0 = Grundeinstellung, 1..reverbPresets::count. Mix und Halten bleiben.
    int  matchingReverbPreset() const;                        // Preset, das genau den Reglern entspricht, sonst -1
    static juce::StringArray reverbPresetNames();

    void applyEqPreset (int choice);                          // 0 = Grundeinstellung, 1..eqPresets::count. Der Schalter "EQ an" bleibt.
    int  matchingEqPreset() const;                            // Preset, das genau den Baendern entspricht, sonst -1
    static juce::StringArray eqPresetNames();
    ReverbParams currentReverbParams() const;                 // fuer die Anzeige der Nachhallkurve

    /** Eigene Presets: je eine XML-Datei im Ordner userDronePresetFolder(), der Dateiname ist der Name. */
    static juce::File userDronePresetFolder();
    static void setUserDronePresetFolder (const juce::File&); // nur fuer Tests
    static juce::StringArray userDronePresetNames();
    static juce::String legalDronePresetName (const juce::String&);
    bool saveUserDronePreset (const juce::String& name);      // aktuelle Reglerstellung sichern, gleicher Name ueberschreibt
    bool applyUserDronePreset (const juce::String& name, bool switchDroneOn);
    bool deleteUserDronePreset (const juce::String& name);    // legt die Datei in den Papierkorb
    juce::String userDronePreset() const;                     // Name des gewaehlten eigenen Presets, sonst leer
    juce::String dronePresetName() const;                     // Name der aktuellen Auswahl fuer die Anzeige
    void reapplyDronePreset();                                // Reset: aktuelle Auswahl wieder auf ihre gespeicherten Werte

    // --- Eigene Fuge aus einer MIDI-Datei (Eintrag "Eigene MIDI-Datei" bei den Bach-Fugen) ---
    struct MidiFugueInfo
    {
        juce::String name, key;             // Dateiname ohne Endung, erkannte Tonart ("D-Moll")
        int notes = 0, chords = 0;          // Toene der Melodie und Akkorde nach der Umsetzung
        int sourceNotes = 0;                // Noten in der Datei
        double beats = 0.0, seconds = 0.0;  // Laenge in Vierteln und im Tempo der Datei
        bool truncated = false;
        bool loaded() const noexcept        { return notes > 0; }
    };
    /** Liest eine MIDI-Datei und macht sie zur eigenen Fuge: waehlt sie aus und stellt den Durchlauf auf ihre Dauer.
        Vom Message-Thread aufrufen. Liefert false, wenn die Datei nicht lesbar ist oder keine Noten enthaelt,
        message nennt dann den Grund, sonst was erkannt wurde. Die Noten stehen danach im Zustand des Plugins,
        die Datei selbst wird nicht mehr gebraucht. */
    bool loadMidiFugue (const juce::File&, juce::String& message);
    MidiFugueInfo midiFugueInfo() const;

    EqParams currentEqParams() const;                        // fuer die Anzeige der Kurve

    static constexpr int numVoices = 8;
    static constexpr int oversamplingStages = 2;             // 2 Stufen = 4-fach

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (bool effectVersion);

    using PresetValues = std::vector<std::pair<juce::String, float>>;      // Parameter-ID und normierter Wert
    PresetValues factoryPresetValues (int choice, bool withSamples = false) const;
    PresetValues userPresetValues (const juce::String& name) const;
    void applyPresetValues (const PresetValues&, bool switchDroneOn);
    juce::String cachedUserName;                              // eigenes Preset, dessen Werte gerade im Speicher liegen
    PresetValues cachedUserValues;
    std::atomic<bool> userCacheStale { false };               // nach dem Laden eines Projekts: Werte neu von der Platte holen
    void readParameters();
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&, bool bypassed);
    void silence (bool keepDry);                               // Stimmen, Hall und alle Speicher leeren (Audio-Thread)
    void playMidi (const juce::MidiMessageMetadata&);
    float value (const char* id) const                       { return apvts.getRawParameterValue (id)->load(); }

    VoiceParams voiceParams;
    DroneParams droneParams;
    LabSynth synth;
    LabVoice previewVoice { voiceParams };
    std::atomic<int> previewRequest { -1 }; // -1 = kein neuer Auftrag
    Fattener fattener;
    Reverb reverb;
    ReverbParams reverbParams;
    found::MixParams foundParams;
    float foundReverb = 0.0f;                                 // Anteil der Fundklaenge im Hall, 0..1
    juce::AudioBuffer<float> foundScratch;                    // die Fundklaenge eines Teilblocks, vor dem Hall
    long foundHallSamples = 0;                                // so lange gilt ihr Hall-Anteil nach dem Ausblenden weiter
    const bool effect;                                        // Effekt-Fassung mit Stereo-Eingang
    AirLayer air;                                             // "Luft" des Drones, im Takt des Hosts vor dem Hall
    juce::AudioBuffer<float> inputScratch;                    // der hochgetaktete Eingang eines Teilblocks
    Equalizer equalizer;
    EqParams eqParams;
    mutable juce::CriticalSection midiLock;                           // schuetzt midiInfo und die Uebergabe an den Drone (nie im Audio-Thread)
    MidiFugueInfo midiInfo;
    void restoreMidiFugue();                                  // aus dem Zustand des Plugins
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::MidiBuffer emptyMidi;                               // bleibt leer: die Ereignisse gehen einzeln an den Synth
    int maxBlock = 512;
    float lastGain = -1.0f;                                   // unter 0: der naechste Block uebernimmt Gain ohne Rampe

    // Bypass und Reset. Der Host darf reset() von einem anderen Thread rufen: es wird nur vorgemerkt.
    std::atomic<bool> resetPending { false };
    float bypassMix = 0.0f;                                   // 0 = Plugin, 1 = Bypass, dazwischen wird ueber 10 ms ueberblendet
    juce::AudioBuffer<float> dryScratch;                      // Effekt: der Eingang des Blocks, um die gemeldete Latenz verzoegert
    std::array<std::array<float, 32>, 2> dryRing {};          // die letzten Samples des Eingangs
    int dryPos = 0, dryDelay = 4;
    std::atomic<bool> foundTail { false };                    // der Nachhall der Fundklaenge klingt noch (fuer getTailLengthSeconds)
    std::atomic<float> outPeakHold { 0.0f };
    std::atomic<bool> outGuardHold { false };

    // Der Audio-Thread schreibt, die Oberflaeche liest. Ist der Puffer voll, verwirft der Audio-Thread die Anzeigedaten.
    juce::AbstractFifo scopeFifo { scopeSize };
    std::array<float, scopeSize> scope {}, scopeRight {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FilterlaborProcessor)
};
