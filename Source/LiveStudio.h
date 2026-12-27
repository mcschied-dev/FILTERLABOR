#pragma once
#include "MasterRack.h"
#include "Broadcast.h"
#include "SyphonOutput.h"
#include "Reverb.h"
#include "MidiSequencer.h"

class FilterlaborProcessor;

// MIDI instruments are sources, independent of the chain on the master bus.
class InstrumentMixer final : private juce::AsyncUpdater
{
public:
    static constexpr int capacity = MidiSequencer::lanes;
    MidiSequencer sequencer;
    struct Track
    {
        juce::PluginDescription description;
        juce::String token = juce::Uuid().toString();
        std::unique_ptr<juce::AudioPlayHead> head;
        std::unique_ptr<juce::AudioPluginInstance> processor;
        std::unique_ptr<juce::DocumentWindow> window;
        MasterRack effects;
        std::unique_ptr<juce::DocumentWindow> fxWindow;
        std::atomic<float> level { -18 }, peak { 0 }, pan { 0 }, hall { 0 };
        std::atomic<bool> solo { false };
        std::atomic<int> channel { 1 }, heldNote { -1 }, latency { 0 };
        std::atomic<bool> muted { false }, panic { false }, failed { false };
        int playing = -1, lastChannel = 1, position = 0;
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> audio, delay;
        juce::SmoothedValue<float> volume, balance, send;
        bool prepared = false;
        ~Track();
        void prepare (double, int);
        void run (const juce::MidiBuffer&, int offset, int n, const juce::MidiBuffer& sequence, int bpm);
    };
    explicit InstrumentMixer (Vst3Library&);
    ~InstrumentMixer() override;
    void prepare (double, int);
    void process (juce::AudioBuffer<float>&, const juce::MidiBuffer&, int synthLatency, const ReverbParams&);
    bool routes (int ch) const { return (channelMask.load() & (1u << ch)) != 0; }
    void updateRouting();
    Track* at (int i) const { return juce::isPositiveAndBelow (i, capacity) ? tracks[(size_t) i].get() : nullptr; }
    Track* find (const juce::String& token) const;
    juce::Result add (const juce::PluginDescription&);
    void remove (int i);
    void open (int i);
    void panic();
    void closeEditors();
    std::unique_ptr<juce::XmlElement> snapshot() const;
    juce::Result restore (const juce::XmlElement&);
    unsigned revision = 0;
private:
    Vst3Library& library;
    using Bank = std::array<std::unique_ptr<Track>, capacity>;
    Bank tracks;
    std::atomic<unsigned> channelMask { 0 };
    juce::CriticalSection graph;
    double rate = 0, pendingRate = 0;
    int block = 0, pendingSize = 0, dryPosition = 0;
    bool ready = false;
    juce::AudioBuffer<float> dryDelay, wet;
    Reverb room;
    int64_t tail = 0;
    void handleAsyncUpdate() override;
    juce::Result build (std::unique_ptr<Track>&, const juce::PluginDescription&, const juce::MemoryBlock&);
};

std::unique_ptr<juce::Component> makeSequencerView (InstrumentMixer&);

struct Direction
{
    // One edit every interval seconds. A dwell of zero disables preset changes.
    int depth = 14, interval = 65, dwell = 0, fade = 60;
    bool valid() const;
};

class Conductor final : private juce::Timer
{
public:
    explicit Conductor (FilterlaborProcessor&);
    ~Conductor() override;
    juce::Result start (Direction);
    juce::Result cue (int preset, int seconds);
    void stop();
    void prepare (double, int);
    void process (juce::AudioBuffer<float>&);
    void observe (float peak, bool guarded) noexcept;
    bool running() const { return automatic; }
    bool fading() const { return destination != 0; }
    juce::String status() const;
    void manual (const juce::String& id);
    Direction settings;
private:
    FilterlaborProcessor& app;
    struct Lane
    {
        juce::RangedAudioParameter* p;
        float anchor, from, last, target;
        double start = 0, length = 0;
        bool manual = false;
    };
    std::vector<Lane> lanes;
    juce::Random rng;
    juce::String selected, action;
    bool automatic = false;
    int destination = 0, lastPreset = 0, lastLane = -1;
    double nextEdit = 0, nextPreset = 0, quietUntil = 0;
    std::atomic<double> clock { 0 };
    std::atomic<bool> loud { false }, active { false };
    std::atomic<int> generation { 0 };
    std::atomic<int> device { 0 };
    struct Transition;
    juce::CriticalSection lock;
    std::unique_ptr<Transition> transition;
    void anchor();
    void timerCallback() override;
    void update (double now);
    void drift (double now);
    juce::Result begin (int preset, int seconds);
};

class LiveStudio
{
public:
    explicit LiveStudio (FilterlaborProcessor&);
    FilterlaborProcessor& owner;
    InstrumentMixer instruments;
    Conductor conductor;
    Broadcast broadcast;
    SyphonOutput syphon { broadcast };
    struct Profile
    {
        Direction direction;
        Broadcast::Settings video;
    } profile;
    static juce::StringArray profiles();
    static juce::File directory();
    juce::Result load (const juce::String&);
    juce::Result save (const juce::String&) const;
    juce::Result saveTracks (const juce::File&) const;
    juce::Result loadTracks (const juce::File&);
    void showWindow();
    std::unique_ptr<juce::DocumentWindow> window;
    unsigned revision = 0;
};
std::unique_ptr<juce::DocumentWindow> makeLiveWindow (FilterlaborProcessor&);
std::unique_ptr<juce::Component> makeLivePanel (FilterlaborProcessor&, int page = 0);
