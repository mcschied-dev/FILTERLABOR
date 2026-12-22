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

private:
    struct Request
    {
        juce::String path, audio;
        double rate = 0, reference = 110;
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
};
