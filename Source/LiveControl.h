#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>

class FilterlaborProcessor;

// Standalone only. The stdio MCP adapter connects once per request. All
// socket work and parameter gestures run on JUCE's message thread.
class LiveControl final : private juce::Timer
{
public:
    explicit LiveControl (FilterlaborProcessor&);
    ~LiveControl() override;
    juce::Result start (juce::File directory = {});
    void stop();
    bool active() const { return listener >= 0; }
    juce::String lastAction;
    void measure (const juce::AudioBuffer<float>&, bool guarded, double rate) noexcept;
private:
    struct Meter
    {
        double left = 0, right = 0, cross = 0;
        float peakL = 0, peakR = 0;
        int n = 0;
        bool guarded = false;
    };
    Meter accumulating, recent;
    std::array<Meter, 8> history {};
    juce::AbstractFifo fifo { (int) history.size() };
    std::atomic<bool> measuring { false };
    double lastMeterTime = 0;

    struct Ramp
    {
        juce::String target, id;
        double start, duration;
        float from, to, last;
    };
    std::map<juce::String, Ramp> ramps;
    FilterlaborProcessor& app;
    int listener = -1, peer = -1, lockFile = -1;
    juce::File socketFile;
    std::string input, output;
    double deadline = 0;
    void closePeer();
    void timerCallback() override;
    void serve (double);
    void advance (double);
    juce::AudioProcessor* processor (const juce::String&) const;
    juce::AudioProcessorParameter* resolve (const juce::String&, const juce::String&) const;
    juce::var dispatch (const juce::String&, const juce::var&);
};
