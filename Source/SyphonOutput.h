#pragma once
#include "Broadcast.h"
#include "SyphonPort.h"

// Independent, video-only output. Only a fixed-size copy touches the audio
// callback. No encoder, microphone, disk output or stream key is involved.
class SyphonOutput final : private juce::Thread
{
public:
    explicit SyphonOutput (Broadcast& source) : Thread ("Syphon Out"), ambient (source) {}
    ~SyphonOutput() override { stop(); }
    juce::Result start (const Broadcast::Settings&, const char* name = "Filterlabor Live");
    void stop();
    void push (const juce::AudioBuffer<float>&, double sampleRate) noexcept;
    bool running() const { return isThreadRunning(); }
    bool connected() const { return clients; }
    bool error() const { return failed; }
    int frames() const { return sent; }
private:
    juce::CriticalSection lifecycle;
    Broadcast& ambient;
    std::unique_ptr<SyphonPort> port;
    Broadcast::Settings options;
    std::vector<uint8_t> photo;
    static constexpr int capacity = 32768;
    juce::AbstractFifo fifo { capacity };
    float samples[2][capacity] {};
    std::atomic<int> rate { 48000 }, sent { 0 };
    std::atomic<bool> listen { false }, clients { false }, failed { false };
    void run() override;
    void render();
};
