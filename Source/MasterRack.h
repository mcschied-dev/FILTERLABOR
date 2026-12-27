#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "LiveControl.h"
#include <array>
#include <atomic>
#include <memory>
#include <vector>

void showPluginEditor (std::unique_ptr<juce::DocumentWindow>&, const juce::String&, juce::AudioPluginInstance&);

// Instrument tracks and effect racks share VST3 discovery and instantiation.
class Vst3Library
{
public:
    juce::StringArray bundles();
    juce::OwnedArray<juce::PluginDescription> inspect (const juce::String& path);
    std::unique_ptr<juce::AudioPluginInstance> create (const juce::PluginDescription&, double, int, juce::String&);
private:
    juce::VST3PluginFormat format;
};

// Only the standalone wrapper owns a rack. All control operations run on the
// message thread. Device changes can arrive on a different thread.
class MasterRack final : private juce::AsyncUpdater
{
public:
    static constexpr int capacity = 8;
    MasterRack();
    ~MasterRack() override;
    void prepare (double rate, int block);
    void release();
    int process (juce::AudioBuffer<float>&); // applied insert latency, including bypass
    void meterOutput (const juce::AudioBuffer<float>&, bool guarded) noexcept;
    // Monitoring is local to this run. Keep the master and its meters live while muted.
    std::atomic<bool> monitorMuted { false };
    void applyMonitor (juce::AudioBuffer<float>&) noexcept;

    Vst3Library library;
    std::unique_ptr<LiveControl> live;
    // Message thread only. The token follows a slot across moves and expires on removal.
    juce::String token (int i) const;
    juce::AudioPluginInstance& processor (int i) const;
    unsigned revision = 0;
    int size() const { return (int) slots.size(); }
    juce::String name (int i) const;
    bool bypassed (int i) const;
    void bypass (int i, bool);
    bool fault (int i) const;
    int latency (int i) const;
    double latencyMs() const;
    juce::Result openEditor (int i);
    void closeEditors();
    juce::Result add (const juce::PluginDescription&);
    void remove (int i);
    void move (int from, int to);
    std::unique_ptr<juce::XmlElement> snapshot() const;
    juce::Result restore (const juce::XmlElement&);
    juce::Result resumePrevious();
    juce::Result addBroadcastChain();
    std::atomic<float> trimDb { 0 };
    std::atomic<bool> bypassAll { false };
    std::array<std::atomic<float>, 2> peaks {};
    std::atomic<bool> guard { false };
    // A project may come from another machine. Never load code on startup.
    std::unique_ptr<juce::XmlElement> previous;

    // Also accepts an in-memory instance for processor tests.
    juce::Result insert (std::unique_ptr<juce::AudioPluginInstance>, const juce::PluginDescription&);

private:
    struct Slot;
    using Chain = std::vector<std::unique_ptr<Slot>>;
    Chain slots;
    juce::CriticalSection graph;
    double sampleRate = 44100;
    int blockSize = 512;
    float lastGain = 1;
    juce::SmoothedValue<float> monitorGain { 1.f };
    double requestedRate = 0;
    int requestedSize = 0;
    bool ready = false;
    void handleAsyncUpdate() override;
    juce::Result build (Chain&, const juce::PluginDescription&, const juce::MemoryBlock&, bool);
    juce::Result stage (Chain&, std::unique_ptr<juce::AudioPluginInstance>, const juce::PluginDescription&,
                        const juce::MemoryBlock&, bool);
    void append (Chain&);
};
