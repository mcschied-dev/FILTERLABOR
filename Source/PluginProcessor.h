#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#if JUCE_PLUGINHOST_VST3
 #include "MasterRack.h"
 #include "LiveStudio.h"
#endif
#include "SynthVoice.h"
#include "Fattener.h"
#include "DroneEngine.h"
#include "DronePresets.h"
#include "FoundLibrary.h"
#include "FoundFollower.h"
#include "Equalizer.h"
#include "AirLayer.h"
#include "ResonanceControl.h"
#include "Evolution.h"
#include "Mutation.h"
#include "PadPlayer.h"
#include "PadSource.h"
#include "LayerMaterials.h"
#include "LayerControls.h"
#include <deque>
#include <memory>
#include <thread>

// The effect version ("FILTERLABOR FX") is the same plugin with a stereo input: CMake sets FILTERLABOR_FX=1
#ifndef FILTERLABOR_FX
 #define FILTERLABOR_FX 0
#endif

class FilterlaborProcessor final : public juce::AudioProcessor,
                                   private juce::Timer
{
public:
    /** effectVersion routes stereo input through the filter, Fat stage, reverb and EQ. */
    explicit FilterlaborProcessor (bool effectVersion = FILTERLABOR_FX != 0);
    ~FilterlaborProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
   #if JUCE_PLUGINHOST_VST3
    std::unique_ptr<MasterRack> masterRack;
    std::unique_ptr<LiveStudio> studio;
    float globalGainDb() const { return value ("gain"); }
    std::unique_ptr<juce::XmlElement> masterProfile() const;
    juce::Result loadMasterProfile (const juce::XmlElement&);
   #endif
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

    // A dedicated listening voice so that releasing a key in the lab does not end an equally high MIDI note of the
    // host. 0 means releasing.
    void previewNote (int note) noexcept { previewRequest.store (note, std::memory_order_relaxed); }

    // --- data for the interface (written by the audio thread, read by the interface) ---
    std::array<std::atomic<float>, 4> stageSat {};            // Saturation per stage, 0..1
    std::atomic<float> fatActivity { 0.0f };                  // how much the Fat stage is limited, 0..1
    DroneEngine drone;                                        // Read drone.layerNow and drone.cutoffNow
    std::atomic<float> reverbLevel { 0.0f };                  // Level of the reverb (top)
    std::atomic<float> responseNow { 0.0f };                  // how far the Found Sounds drive the drone right now, 0..1
    std::atomic<float> foundEventNow { 0.0f };                // what the follower hears in the Found Sounds right now, 0..1 (Ambient weather)
    std::atomic<float> outPeak { 0.0f };                      // Highest peak at the exit in the last block
    std::atomic<float> inPeak { 0.0f };                       // Effect: Highest peak at the input in the last block (in front of the control)
    std::atomic<float> outGuard { 0.0f };                     // 1, if the protection at the output has intervened in the last block
    /**
        For the display: highest tip and protection since the last pickup (there are many blocks between two
        pictures).
    */
    float takeOutPeak() noexcept                              { return outPeakHold.exchange (0.0f, std::memory_order_relaxed); }
    bool  takeOutGuard() noexcept                             { return outGuardHold.exchange (false, std::memory_order_relaxed); }
    // Found Sounds: the mixer (audio thread) and the library (folder, background threads, freesound.org).
    // Order important: the library is mined first, its threads access the mixer.
    found::Mixer foundMixer;
    FoundLibrary foundLibrary { foundMixer };
    unsigned foundCategoryMask() const;                       // Bit mask of selected sample categories

    // Sound surface: the player (audio thread) and its loader (background thread). Order important: the loader is
    // destroyed first, its thread talks to the player.
    pad::Player padPlayer;
    PadSource padSource { padPlayer, apvts };
    LayerMaterials materials;
    bool freezeLayer (size_t layer, int seconds = 10, bool spectral = false);
    /** The parameters the two pads of the filter can move, in the order of their menus. */
    inline static constexpr const char* filterPadIds[] {
        "cutoff", "resonance", "drive", "saturation", "droneFilterMove", "droneWidth", "droneMove", "droneTempo"
    };
    /** Message thread: where the first pad of the filter stands, 0 .. 1 on both axes, read from the two
        parameters its axes are assigned to. False if they cannot be found. */
    bool filterPadPosition (float& x, float& y) const;
    /** Message thread: the file of the surface (an empty File removes it), kept in the state as "morphSource". */
    void setPadSource (const juce::File&);

    inline static constexpr const char* stripIds[3][5] {
        { "sample1Gain", "sample1HP", "sample1LP", "sample1Send", "sample1Random" },
        { "sample2Gain", "sample2HP", "sample2LP", "sample2Send", "sample2Random" },
        { "sample3Gain", "sample3HP", "sample3LP", "sample3Send", "sample3Random" }
    };
    static constexpr int scopeSize = 16384;
    /** Pick up new samples for the spectrum (call only from the interface, one reader). */
    int readScope (float* dest, int maxSamples);
    /** The same for both channels individually (an only right-handed signal is missing in the spectrum). */
    int readScope (float* destLeft, float* destRight, int maxSamples);

    // --- Drone presets (call only from the message thread) ---
    /** Load factory preset: 0 = default settings, 1..dronePresets::count = preset. */
    void applyDronePreset (int choice, bool switchDroneOn);
    int  dronePresetChoice() const;                           // last loaded factory preset (0, as long as your own is selected)
    bool dronePresetChanged();                                // has been shot on the regulators since the loading?
    static juce::StringArray dronePresetNames();              // Basic settings and factory presets

    // --- reverb presets (call only from the message thread). No own state: it applies what fits the controls. ---
    void applyReverbPreset (int choice);                      // 0 = default setting, 1..reverbPresets::count. Mix and hold.
    int  matchingReverbPreset() const;                        // Preset that corresponds exactly to the controls, otherwise -1
    static juce::StringArray reverbPresetNames();

    static constexpr const char* focusIds[] { "resFocus1", "resFocus2", "resFocus3", "resFocus4", "resFocus5" };
    EqParams liveCuts() const noexcept { return resonanceControl.display(); }
    void applyEqPreset (int choice);                          // 0 = default setting, 1..eqPresets::count.
    int  matchingEqPreset() const;                            // Preset that exactly corresponds to the bands, otherwise -1
    static juce::StringArray eqPresetNames();
    ReverbParams currentReverbParams() const;                 // For displaying the reverberation curve

    /** Own presets: an XML file in the userDronePresetFolder() folder, the filename is the name. */
    static juce::File userDronePresetFolder();
    static void setUserDronePresetFolder (const juce::File&); // Only for tests
    static juce::StringArray userDronePresetNames();
    static juce::String legalDronePresetName (const juce::String&);
    bool saveUserDronePreset (const juce::String& name);      // Secure current control position, overwrite the same name
    bool applyUserDronePreset (const juce::String& name, bool switchDroneOn);
    bool renameUserDronePreset (const juce::String& name, const juce::String& next);
    bool deleteUserDronePreset (const juce::String& name);    // Put the file in the trash
    juce::String userDronePreset() const;                     // Name of the chosen own preset, otherwise empty
    juce::String dronePresetName() const;                     // Name of the current selection for display
    void reapplyDronePreset();                                // Reset: current selection back to their stored values

    // --- Own fugue from a MIDI file (entry "Own MIDI file" in the Bach fugues) ---
    struct MidiFugueInfo
    {
        juce::String name, key;             // File name without ending, recognized key ("D minor")
        int notes = 0, chords = 0;          // Tones of melody and chords after implementation
        int sourceNotes = 0;                // Notes in the file
        double beats = 0.0, seconds = 0.0;  // Longitude in quarters and at the pace of the file
        bool truncated = false;
        bool loaded() const noexcept        { return notes > 0; }
    };
    /**
        Read a MIDI file and make it your own fugue: selects it and sets the pass on its own. Call from the
        message thread. Delivers false, if the file is not readable or contains no notes, message then
        indicates the reason, otherwise what was detected. The notes are then in the state of the plugin, the
        file itself is no longer needed.
    */
    bool loadMidiFugue (const juce::File&, juce::String& message);
    MidiFugueInfo midiFugueInfo() const;

    fmodel::Cell currentFilter() const
    {
        return fmodel::nearest ((int) value ("filterModel"), (int) value ("filterType"), (int) value ("slope"));
    }
    EqParams currentEqParams() const;                        // For the display of the curve

    // --- Evolution: the sound travels to a preset over 1 to 60 minutes (message thread unless noted) ---
    /** choice as in applyDronePreset. false for a preset that does not exist, then nothing changes. */
    bool startEvolution (int choice, double minutes);
    bool startEvolutionToUser (const juce::String& name, double minutes);
    void stopEvolution();                                    // the parameters stay where they are
    bool evolutionRunning() const noexcept                   { return evolutionActive.load(); }          // any thread
    float evolutionProgress() const noexcept                 { return (float) evolutionClock.progress(); } // any thread, 0..1
    double evolutionSecondsLeft() const noexcept             { return evolutionClock.secondsLeft(); }     // any thread
    juce::String evolutionTargetName() const                 { return evolutionTarget; }
    /** Writes the values of the journey. Called by an own timer five times a second, public for the tests. */
    void evolutionTick();

    // --- Mutation: a related sound out of the current one (message thread unless noted) ---
    /** Synchronous: compute, level, apply. false when nothing was applied. locks are mutate::Lock bits. seconds and
        prerollSeconds: the window over which parent and child are matched (mutate::matched). The asynchronous mutate
        uses the defaults; tests pass a short window for speed. */
    bool mutateNow (float amount, unsigned locks, uint32_t seed, double seconds = 20.0, double prerollSeconds = 5.0);
    /** Asynchronous: a worker thread computes, the result is applied on the message thread. Ignored while busy. */
    void mutate (float amount, unsigned locks);
    bool mutationBusy() const noexcept                       { return mutationWorking.load(); }         // any thread
    /** false also while a project loaded off the message thread still waits to clear the stack (see stateRequest). */
    bool canUndoMutation() const noexcept                    { return ! stateRequest.load() && ! undoStack.empty(); }
    void undoMutation();
    /** The last journey ran to its target (not stopped, not a target that equalled the sound already). Reset by a
        preset, a loaded project and a new start. Message thread. */
    bool evolutionCompleted() const noexcept                 { return evolutionArrived.load(); }

    static constexpr int numVoices = 8;
    static constexpr int oversamplingStages = 2;             // 2 steps = 4 times

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout (bool effectVersion);

    using PresetValues = std::vector<std::pair<juce::String, float>>;      // Parameter ID and normalized value
    PresetValues factoryPresetValues (int choice, bool withSamples = false) const;
    PresetValues dronePresetValues (const DronePreset&) const;              // every parameter that the preset sets
    PresetValues userPresetValues (const juce::String& name) const;
    void applyPresetValues (const PresetValues&, bool switchDroneOn);
    void setNormalised (juce::RangedAudioParameter&, float normalised);    // one gesture, skipped when already there
    void selectDronePreset (int choice, const juce::String& user);         // stores the selection (factory or own)

    // Evolution
    struct EvolutionLane
    {
        juce::RangedAudioParameter* param = nullptr;
        evolve::Lane lane;
        float written = 0.0f;                                 // what the journey wrote last (or from)
        bool alive = true;                                    // false once somebody else moved the parameter
    };
    bool beginEvolution (const PresetValues& target, double minutes);
    void finishEvolution();
    void timerCallback() override                            { evolutionTick(); }
    evolve::Clock evolutionClock;                            // advanced by render in samples of the host
    std::vector<EvolutionLane> evolutionLanes;
    uint32_t evolutionSeed = 1, evolutionCounter = 0;
    std::atomic<bool> evolutionActive { false };
    bool evolutionFinishSeen = false;                         // the clock said finished at the last tick already
    std::atomic<bool> evolutionArrived { false };             // see evolutionCompleted()
    // A project loaded off the message thread must not touch evolutionLanes or undoStack (the timer may iterate the
    // lanes right then): it stops the clock and sets this flag, the message thread then stops the journey and clears
    // the undo stack (takeStateRequest, at the start of the next tick and of every function that uses them).
    std::atomic<bool> stateRequest { false };
    void takeStateRequest();
    int evolutionChoice = 0;                                // factory target, used when evolutionUser is empty
    juce::String evolutionUser, evolutionTarget;
    PresetValues evolutionUserValues;                         // values of an own target, for the star afterwards

    // Mutation
    struct MutationParent
    {
        bool extended = false;
        DronePreset preset = dronePresets::all[0];             // every field is overwritten from the parameters
        bool reverbMatched = true, eqMatched = true;          // false: the controls match no hall or EQ preset
    };
    MutationParent currentDronePreset() const;               // the current sound, read from the parameters
    /** cancel: see mutate::matched. A cancelled child is the unlevelled child and must not be applied. */
    static DronePreset mutatedChild (const MutationParent&, float amount, unsigned locks, uint32_t seed,
                                     double seconds = 20.0, double prerollSeconds = 5.0,
                                     const std::atomic<bool>* cancel = nullptr);
    /** Every parameter whose value differs from snapshot (the values when the mutation was asked for) by more than
        the journey's tolerance was moved meanwhile and keeps its value: the user wins. */
    bool applyMutation (const MutationParent&, const DronePreset& child, const PresetValues& snapshot);
    PresetValues parameterSnapshot (const MutationParent&) const;   // current values of every ID the child could set
    std::deque<PresetValues> undoStack;                       // newest at the back, at most 16
    std::thread mutationWorker;
    std::atomic<bool> mutationWorking { false };
    std::atomic<bool> mutationCancel { false };               // set by the destructor before it joins the worker
    // Bumped by everything that replaces the sound (presets, projects, journeys, undo, a synchronous mutation): an
    // asynchronous mutation applies its child only if the generation is still the one it started from.
    std::atomic<uint32_t> mutationGeneration { 0 };
    std::shared_ptr<std::atomic<bool>> aliveFlag { std::make_shared<std::atomic<bool>> (true) };
    uint32_t mutationCounter = 0;
    juce::String cachedUserName;                              // own preset whose values are currently in memory
    PresetValues cachedUserValues;
    juce::NamedValueSet savedPadSettings;
    std::atomic<bool> userCacheStale { false };               // Retrieve preset values from disk after loading a project.
    void readParameters();
    void render (juce::AudioBuffer<float>&, juce::MidiBuffer&, bool bypassed);
    void silence (bool keepDry);                               // Voices, reverb and all memory empty (audio thread)
    void playMidi (const juce::MidiMessageMetadata&);
    float value (const char* id) const                       { return apvts.getRawParameterValue (id)->load(); }

    VoiceParams voiceParams;
    DroneParams droneParams;
    using Bank = std::array<std::atomic<float>*, layerui::maxControls>;
    std::array<std::array<Bank, drone::numSources + 1>, 5> banks {};
    std::array<std::atomic<float>*, 5> generatorModes {}, pairSwitches {};
    PresetValues bankDefaults;
    // Offsets into the complete defaults list, so every preset writes each host ID exactly once.
    std::array<std::array<size_t, layerui::space + 1>, 5> bankOffsets {};
    std::array<size_t, 5> modeOffsets {};
    LabSynth synth;
    LabVoice previewVoice { voiceParams };
    std::atomic<int> previewRequest { -1 }; // -1 = no new order
    Fattener fattener;
    Reverb reverb;
    ReverbParams reverbParams;
    found::MixParams foundParams;
    float foundReverb = 0.0f;                                 // Share of Found Sounds in reverb, 0..1
    found::Follower foundFollower;                            // Events in the Found Sounds drive the drone
    float foundResponse = 0.0f, foundDrive = 0.0f;            // the control 0..1 and what the follower reported last
    juce::AudioBuffer<float> foundScratch;                    // the found sounds of a sub-block, in front of the reverb
    long foundHallSamples = 0;                                // As long as their reverb portion continues after hiding
    const bool effect;                                        // Effect mount with stereo input
    AirLayer air;                                             // Drone air layer at the host sample rate before reverb
    juce::AudioBuffer<float> inputScratch;                    // the high-clocked input of a subblock,
    // Sound surface on the audio thread: its own oversampler (only the way up), the host rate and oversampled buffers
    std::unique_ptr<juce::dsp::Oversampling<float>> padOversampling;
    juce::AudioBuffer<float> padHost, padScratch;
    bool padOn = false;                                       // morphOn
    float padLevel = 0.5f, padGainNow = 0.5f, padCoeff = 0.001f; // target gain, smoothed gain (20 ms), coefficient
    bool padFresh = true;                                     // the first block after preparation takes the level without a ramp
    long padHold = 0, padHoldLength = 24000;                  // the surface still feeds the drone this long after it fell silent
    ResonanceControl resonanceControl;
    Equalizer equalizer;
    EqParams eqParams;
    mutable juce::CriticalSection midiLock;                           // protects midiInfo and the transfer to the drone (never in the audio thread)
    MidiFugueInfo midiInfo;
    void restoreMidiFugue();                                  // from the state of the plugin
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::MidiBuffer emptyMidi;                               // remains empty: the events go individually to the synth
    int maxBlock = 512;
    float lastGain = -1.0f;                                   // below 0: the next block takes over Gain without ramp

    // The host is allowed to call reset() from another thread: it is only pre-registered.
    std::atomic<bool> resetPending { false };
    float bypassMix = 0.0f;                                   // 0 = plugin, 1 = bypass, in between is overlaid over 10 ms
    juce::AudioBuffer<float> dryScratch;                      // Effect: the input of the block to delay the reported latency
    std::array<std::array<float, 32>, 2> dryRing {};          // The last samples of the input
    int dryPos = 0, dryDelay = 4;
    std::atomic<bool> foundTail { false };                    // the reverberation of the Found Sounds still sounds (for getTailLengthSeconds)
    std::atomic<float> outPeakHold { 0.0f };
    std::atomic<bool> outGuardHold { false };

    // If the buffer is full, the audio thread discards the display data.
    juce::AbstractFifo scopeFifo { scopeSize };
    std::array<float, scopeSize> scope {}, scopeRight {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FilterlaborProcessor)
};
