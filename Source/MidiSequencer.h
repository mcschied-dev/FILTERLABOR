#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

// One transport for four independent instrument lanes. Positions are zero-based
// sixteenths internally. Only the UI and MCP adapter use one-based positions.
class MidiSequencer
{
public:
    static constexpr int lanes = 4, limit = 96, stepsPerBar = 16;
    struct Note
    {
        int step = 0, pitch = 60, length = 1, velocity = 60;
    };
    struct Clip
    {
        std::array<Note, limit> notes {};
        int count = 0;
        bool add (Note n)
        {
            if (count >= limit) return false;
            notes[(size_t) count++] = n;
            return true;
        }
        void remove (int i)
        {
            if (i < 0 || i >= count) return;
            for (++i; i < count; ++i) notes[(size_t) i - 1] = notes[(size_t) i];
            --count;
        }
        const Note* begin() const { return notes.data(); }
        const Note* end() const { return begin() + count; }
    };
    struct Score
    {
        int bpm = 60, bars = 4;
        bool loop = true;
        std::array<Clip, lanes> clips;
        int steps() const { return bars * stepsPerBar; }
        bool empty() const;
        juce::Result validate() const;
        std::unique_ptr<juce::XmlElement> snapshot() const;
        juce::Result read (const juce::XmlElement&, unsigned allowedLanes);
    };
    // Control thread.
    const Score& score() const { return edited; }
    unsigned revision() const { return version.load(); }
    juce::Result set (const Score&);
    juce::Result start();
    void stop() { command.fetch_and (~1u); }
    bool playing() const { return (command.load() & 1u) != 0; }
    double position() const { return playing() ? cursor.load() : 0.; }

    // Audio thread. Buffers are reserved when the device is prepared.
    void prepare (double sampleRate, int maxBlock);
    void render (int samples);
    const juce::MidiBuffer& midi (int lane) const { return events[(size_t) lane]; }
    int tempo() const { return current.bpm; }
private:
    Score edited, current;
    juce::SpinLock publish;
    std::atomic<unsigned> version { 1 }, command { 0 };
    std::atomic<double> cursor { 0 };
    unsigned seen = 0, transport = 0;
    double rate = 0, untilNext = 0;
    int step = -1;
    std::array<juce::MidiBuffer, lanes> events;
    std::array<std::array<bool, 128>, lanes> sounding {};
    void reconcile (int offset, bool boundary);
};
