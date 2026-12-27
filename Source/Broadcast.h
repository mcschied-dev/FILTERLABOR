#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "ParticleField.h"
#include <vector>

// The audio callback is the sole producer. Blocking writes, encoder startup
// and network failures are isolated from the device and the UI.
class Broadcast final : private juce::Thread
{
public:
    struct Settings
    {
        int height = 1080, kbps = 14000, art = 0;
        bool animate = true;
        juce::String picture;
        bool particles = false;
        int particleColour = 0; // 0 follows Ambient, 1..4 are fixed palettes
        bool valid() const;
    };
    Broadcast();
    ~Broadcast() override;
    static juce::File helper();
    static bool artwork (const Settings&, std::vector<uint8_t>&);
    static juce::Image image (const Settings&);
    juce::Result start (const Settings&, double rate, const juce::String& key, const juce::File& recording);
    void stop();
    void push (const juce::AudioBuffer<float>&, double rate) noexcept;
    juce::String status() const;
    bool running() const { return isThreadRunning(); }
    bool sendingToYouTube() const { return running() && streaming; }
    bool live() const { return sendingToYouTube() && state == 2; }
    juce::String indicator() const;
    int seconds() const { return elapsed.load(); }
    int lost() const { return dropped.load(); }
    // Called from the two views, never from the audio thread.
    void ambientFrame (const particle::Frame&);
    particle::Frame particleFrame (int colour) const;
    juce::File output;
private:
    static constexpr int capacity = 1048576;
    juce::AbstractFifo queue { capacity };
    std::vector<float> audio;
    std::vector<unsigned char> background;
    std::atomic<bool> accepting { false }, streaming { false }, writing { false };
    std::atomic<int> elapsed { 0 }, dropped { 0 }, state { 0 };
    Settings options;
    mutable juce::CriticalSection frameLock;
    particle::Frame ambient;
    double frameTime = 0, particleStart = 0;
    int sampleRate = 0;
    juce::String secret;
    void run() override;
};
