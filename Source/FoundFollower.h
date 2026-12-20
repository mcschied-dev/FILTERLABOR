#pragma once
#include <cmath>

namespace found
{
/**
    Listens to the Found Sounds and reports events: how far their envelope stands above its own course of the last
    half minute, as a value from 0 to 1. A steady recording gives 0, and so does one that crackles evenly. A
    thunderclap, a crack louder than the others or a recording that fades in gives up to 1 and recedes again once
    the sound has become the new normal.

    The reference is the average of the envelope itself, not the average power: against the power an evenly
    crackling recording stood at full drive all the time (measured on real recordings: ice 67 to 80 % on average,
    with this reference 7 to 9 %).

    It compares the sound with itself, so the level controls of the Found Sounds do not change the result. Measures
    in windows of fixed length, so the block size of the host does not change it either. No memory allocation: made
    for the audio thread.
*/
class Follower
{
public:
    static constexpr double windowSeconds = 0.01;       // the level is measured in windows of this length
    static constexpr double attackSeconds = 0.15;       // how fast the level of the moment rises
    static constexpr double releaseSeconds = 1.0;       // and falls (the drone adds its own tail)
    static constexpr double memorySeconds = 20.0;       // the course of the envelope that counts as normal
    static constexpr double deadZoneDb = 2.0;           // a steady noise wobbles this much by itself
    static constexpr double rangeDb = 6.0;              // from the dead zone to full drive
    static constexpr double floorPower = 1.0e-8;        // below -80 dB nothing counts as an event

    void prepare (double sampleRate) noexcept
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        window = (int) (windowSeconds * sr + 0.5);
        if (window < 1) window = 1;
        const double seconds = (double) window / sr;
        attack = 1.0 - std::exp (-seconds / attackSeconds);
        release = 1.0 - std::exp (-seconds / releaseSeconds);
        memory = 1.0 - std::exp (-seconds / memorySeconds);
        reset();
    }

    void reset() noexcept
    {
        fast = slow = sum = 0.0;
        count = 0;
        drive = 0.0f;
    }

    /** Takes one block of both channels (null means silence) and returns the drive, 0 to 1. */
    float process (const float* left, const float* right, int numSamples) noexcept
    {
        const bool silent = left == nullptr || right == nullptr;
        for (int i = 0; i < numSamples; ++i)
        {
            if (! silent)
                sum += (double) left[i] * (double) left[i] + (double) right[i] * (double) right[i];
            if (++count >= window)
            {
                measure (std::isfinite (sum) ? 0.5 * sum / (double) window : 0.0);
                sum = 0.0;
                count = 0;
            }
        }
        return drive;
    }

    float value() const noexcept    { return drive; }

private:
    /** One window of fixed length is complete: the result does not depend on the block size of the host. */
    void measure (double power) noexcept
    {
        fast += (power > fast ? attack : release) * (power - fast);
        slow += memory * (fast - slow);
        if (fast < 1.0e-20) fast = 0.0;                 // no denormals in a long silence
        if (slow < 1.0e-20) slow = 0.0;

        if (fast <= floorPower)
        {
            drive = 0.0f;
            return;
        }
        const double overDb = 10.0 * std::log10 (fast / (slow > floorPower ? slow : floorPower)) - deadZoneDb;
        drive = (float) (overDb <= 0.0 ? 0.0 : (overDb >= rangeDb ? 1.0 : overDb / rangeDb));
    }

    double sr = 48000.0, fast = 0.0, slow = 0.0, sum = 0.0;
    double attack = 0.0, release = 0.0, memory = 0.0;
    int window = 480, count = 0;
    float drive = 0.0f;
};
}
