#pragma once
#include "LayerGenerator.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <bit>
#include <mutex>

// One rolling stereo history, independent immutable granular, wavetable and spectral materials. Only record() and beginBlock()
// touch the audio thread. The UI copies a snapshot on demand and a worker analyses it.
class LayerMaterials final : private juce::Thread
{
public:
    enum class State { internal, loading, file, frozen, failed };
    struct Preview
    {
        std::array<float, 512> peak {};
        drone::Material data; // only the cycles and spectral peaks, no audio buffers
    };
    struct Info { State state; juce::String name; double seconds; std::shared_ptr<const Preview> preview {}; };
    static constexpr size_t slot (size_t layer, int source)
    {
        return layer + (source == drone::wavetable ? 5 : source == drone::spectralFreeze ? 10 : 0);
    }

    LayerMaterials();
    ~LayerMaterials() override;
    void prepare (double sampleRate);
    void record (const float* l, const float* r, int frames) noexcept;
    void beginBlock (std::array<drone::GeneratorParams, 5>&) noexcept;
    void forgetHistory() noexcept { clearRequested.store (true); }

    bool freeze (size_t layer, double reference, int seconds = 10);
    void load (size_t layer, const juce::File& file);
    Info info (size_t layer) const;
    void save (juce::XmlElement& xml) const;
    void restore (const juce::XmlElement* xml);
    std::atomic<bool> changed { false };

    /** How many live captures have succeeded since the plugin was loaded: a capture taken from the running
        sound with freeze() that the worker has turned into a material which is still the wanted one. A
        capture that found nothing to take, one that could not be read, one that was replaced meanwhile and
        anything a project or a preset brings along do not count. Any thread. */
    uint32_t liveCaptures() const noexcept { return liveCapture().count; }
    /** The number of the last of them and how long ago it succeeded, read as one: the two always belong to
        the same capture. The age is in milliseconds and huge when there was none. */
    struct Capture { uint32_t count = 0; double ageMs = 1.0e12; };
    Capture liveCapture() const noexcept
    {
        const uint64_t stamp = captureStamp.load (std::memory_order_acquire);
        const uint32_t count = (uint32_t) (stamp >> stampTimeBits);
        const uint64_t at = stamp & stampTimeMask;
        // forty bits of milliseconds last for thirty years: an old capture never looks new again
        return { count, count == 0 ? 1.0e12 : (double) ((stampNow() - at) & stampTimeMask) };
    }
    /** Up to which capture the picture has shown them (or let them pass as too old). It is kept here and not
        in the view, which is built anew with every editor: a capture is not shown again because a window was
        closed and opened. It is no part of a project. The message thread. */
    uint32_t liveCapturesShown() const noexcept { return capturesShown.load (std::memory_order_acquire); }
    void liveCapturesShownUpTo (uint32_t count) noexcept { capturesShown.store (count, std::memory_order_release); }

private:
    struct Request
    {
        juce::String path, audio;
        double rate = 0, reference = 110;
        bool live = false;      // taken from the running sound just now, not restored from a project or a preset
    };
    void submit (size_t, Request, bool edit);
    void run() override;
    static bool decode (const Request&, drone::Material&, juce::AudioFormatManager&, bool table);

    struct Slot
    {
        Request request;
        Info display { State::internal, {}, 0 };
        uint64_t generation = 0;
        bool queued = false;
        // Worker -> audio -> worker. An empty material selects the built-in source.
        std::atomic<drone::Material*> pending { nullptr }, retired { nullptr };
        drone::Material* playing = nullptr;
        uint64_t revision = 0;
    };
    std::array<Slot, 15> slots;
    mutable std::mutex requests, history;
    std::unique_ptr<std::atomic<uint64_t>[]> ring;
    size_t capacity = 0;
    double rate = 0;
    std::atomic<uint64_t> end { 0 };
    std::atomic<bool> clearRequested { false };
    // written by the worker only, read by the picture: the count of live captures in the upper half, the
    // millisecond counter at the last one in the lower half
    // the number of the capture in the upper 24 bits, the time it succeeded in the lower 40
    static constexpr int stampTimeBits = 40;
    static constexpr uint64_t stampTimeMask = (uint64_t (1) << stampTimeBits) - 1;
    static uint64_t stampNow() noexcept { return (uint64_t) juce::Time::getMillisecondCounterHiRes() & stampTimeMask; }
    std::atomic<uint64_t> captureStamp { 0 };
    std::atomic<uint32_t> capturesShown { 0 };
};
