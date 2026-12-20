#pragma once

// Loader of the sound surface ("Klangflaeche"): owns the background thread that turns one audio file into loops for
// pad::Player. It decodes the file (at most the first 180 s), converts it to the host rate, removes the bass below
// 60 Hz, renders a seamless loop in the chord of the drone (SpectralPad.h) and hands it to the player. When the
// root, the chord, the rate or one of the three surface controls changes, it renders anew and the player cross
// fades. The audio thread never touches this class, it only talks to pad::Player.
//
// Threads: the public functions run on the message thread unless noted. The loader thread is the only one that
// calls pad::Player::offer, collect and clear.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include "PadPlayer.h"

#include <atomic>
#include <vector>

class PadSource final : private juce::Thread,
                        private juce::AudioProcessorValueTreeState::Listener
{
public:
    PadSource (pad::Player&, juce::AudioProcessorValueTreeState&);
    ~PadSource() override;                          // stops the thread, gives every loop back and deletes it

    /** An empty File removes the surface. A file that is not acceptable (see acceptable) is kept for its name, but
        nothing is read: the state is failed at once and the surface stays silent. The same file again is read
        again when it failed before or when its size or modification time changed. */
    void setFile (const juce::File&);
    juce::File file() const;
    juce::String name() const;                      // file name without extension, empty when none

    enum class State { empty, rendering, ready, failed };
    State state() const noexcept;                   // any thread
    std::vector<double> notes() const;              // chord tones in Hz of the loop that plays (for the display)
    /** From prepareToPlay. May be called from any thread except the audio thread: the rate and the stop request are
        atomics, but waking the loader (notify) takes the mutex of a juce::WaitableEvent. */
    void setSampleRate (double) noexcept;
    /** Whether an own MIDI fugue is loaded (the entry "Own MIDI File" then plays chords like a built-in piece). May be
        called from any thread except the audio thread, for the same reason as setSampleRate. */
    void setUserFugueLoaded (bool) noexcept;
    static constexpr double loopSeconds = 40.0;

    /** A path the surface may open: not a network path ("//" or "\\\\"), a regular file (no FIFO, device or
        directory), 1 byte to 2 GB, with an extension one of the audio formats knows. Any thread. */
    bool acceptable (const juce::File&) const;

    // For the tests: renders started, renders that produced a loop, finished decodes of the file, renders stopped
    // because something changed, and whether a decoded source is held.
    int renderStarts() const noexcept               { return starts.load(); }
    int renderFinishes() const noexcept             { return finishes.load(); }
    int decodeCount() const noexcept                { return decodes.load(); }
    int renderCancels() const noexcept              { return cancels.load(); }
    bool sourceLoaded() const noexcept              { return holdsSource.load(); }

    /** The chord tones the surface takes for these drone settings (the raw parameter values), sorted, without
        duplicates. Public for the test. */
    static std::vector<double> chordTones (int root, int octave, int mood, int lift, int fugue, int fugueMode, bool userFugueLoaded);

private:
    struct Wanted
    {
        juce::String path;
        int generation = 0;
        bool refused = false;
        double rate = 0.0;
        float tonal = 0.0f, stretch = 0.0f, width = 0.0f;
        std::vector<double> notes;
        bool operator== (const Wanted&) const = default;
    };

    void run() override;
    void parameterChanged (const juce::String&, float) override;
    Wanted wanted() const;
    void collectAll();
    bool decode (const juce::File&, double rate);   // fills sourceL, sourceR; false when unreadable or stopped
    void forget();                                  // empty file: fade out, give everything back, free the source
    void freeSource();
    void publish (State, int forGeneration);        // writes the state only while that request is still the current one

    pad::Player& player;
    juce::AudioProcessorValueTreeState& apvts;
    std::atomic<float>* on;
    std::atomic<float>* tonal;
    std::atomic<float>* stretch;
    std::atomic<float>* width;
    std::atomic<float>* root;
    std::atomic<float>* octave;
    std::atomic<float>* mood;
    std::atomic<float>* lift;
    std::atomic<float>* fugue;
    std::atomic<float>* fugueMode;

    mutable juce::CriticalSection lock;             // currentFile, generation, refused, stamp, playingNotes, stateNow writes
    juce::File currentFile;
    int generation = 0;                             // counts setFile calls that ask for a new read
    bool refused = false;                           // currentFile is not acceptable
    juce::int64 stampTime = 0, stampSize = 0;       // modification time and size of currentFile when it was set
    std::vector<double> playingNotes;

    std::atomic<int> stateNow { (int) State::empty };
    std::atomic<double> hostRate { 0.0 };
    std::atomic<bool> userFugue { false };
    std::atomic<bool> stopNow { false };            // the file or the rate changed, or the thread stops
    std::atomic<bool> lookAgain { false };          // a watched parameter moved: compare the wanted loop again
    std::atomic<int> starts { 0 }, finishes { 0 }, decodes { 0 }, cancels { 0 };
    std::atomic<bool> holdsSource { false };

    // Loader thread only
    juce::AudioFormatManager formats;
    std::vector<float> sourceL, sourceR;            // decoded, at sourceRate, high passed
    juce::String sourcePath;
    int sourceGeneration = -1;
    double sourceRate = 0.0;
    bool sourceFailed = false;
    Wanted done;                                    // signature of the last finished (or failed) render
    bool doneValid = false, doneFailed = false;
    Wanted pending;                                 // signature waiting to be stable
    double pendingSince = 0.0;
    double offSince = -1.0;                         // loader clock when the surface was seen switched off, below 0 while on
    bool playerHolds = false;                       // a loop was offered since the last clear
    int outstanding = 0;                            // loops offered to the player and not yet collected and deleted

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadSource)
};
