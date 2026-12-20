#pragma once

// One finished loop of the sound surface ("Klangflaeche"): a field recording turned into an endless,
// seamless stereo sound in the key of the drone. The renderer (SpectralPad.h) builds it in a background
// thread, the player (PadPlayer.h) plays it on the audio thread, and it is deleted only outside the
// audio thread. The counter of living loops lets a test prove that none is left behind.

#include <atomic>
#include <vector>

namespace pad
{

struct Loop
{
    Loop() noexcept                 { alive().fetch_add (1, std::memory_order_relaxed); }
    ~Loop()                         { alive().fetch_sub (1, std::memory_order_relaxed); }
    Loop (const Loop&) = delete;
    Loop& operator= (const Loop&) = delete;

    std::vector<float> left, right;     // same length, the last sample is followed by the first without a seam
    double sampleRate = 48000.0;        // rate the loop was rendered for
    unsigned clearEpoch = 0;            // written by pad::Player::offer: the number of clears before this offer

    int length() const noexcept     { return (int) left.size(); }

    static std::atomic<int>& alive() noexcept
    {
        static std::atomic<int> count { 0 };
        return count;
    }
};

} // namespace pad
