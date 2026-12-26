#pragma once

#include "Fft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

// What the particle picture hears. No JUCE, no audio thread: the editor hands over the newest output samples
// and asks once per tick of its timer for the current values, whether a picture is drawn in that tick or not.
namespace particle
{
constexpr int numBands = 24;                  // 30 Hz .. 16 kHz on a logarithmic axis
constexpr float lowestHz = 30.0f, highestHz = 16000.0f;

/** One picture's worth of sound. All values 0 .. 1. */
struct Drive
{
    // Loudness is told twice in one value: where the sound stands in its own long-term level, times how it
    // swells or ebbs against the last seconds. A standing drone sits in the upper middle, every beat and every
    // swell of a few dB moves the value far, so the picture breathes with a sound that hardly changes its level.
    float level = 0.0f;        // loudness of the whole signal
    float bass = 0.0f;         // below 160 Hz
    float mid = 0.0f;          // 160 Hz .. 2 kHz
    float high = 0.0f;         // above 2 kHz
    float flux = 0.0f;         // onsets: how much the spectrum grew just now, gone after about half a second
    float motion = 0.0f;       // slow change of the spectrum over seconds, keeps a standing drone alive
    float centroid = 0.0f;     // brightness, 30 Hz = 0, 16 kHz = 1
    float width = 0.0f;        // side against mid, mono = 0, out of phase = 1
    float event = 0.0f;        // events in the Found Sounds, set by the caller
    float heat = 0.0f;         // saturation of the filter stages, set by the caller
    // An estimate, not a measurement: how much the sound is dying away like a reverb tail. The level has been
    // falling steadily for a moment, and the highs go faster than the lows. A level that only drops (a fader,
    // a quieter passage) gives less than half of the value.
    float tail = 0.0f;
    // How far the listener has lifted or lowered the sound to compare it with its own level: -12 dB is 0,
    // no change a third, +24 dB is 1. Whoever wants to know how the sound itself has changed takes it back.
    float gain = 1.0f / 3.0f;
    // The spectrum in six parts of four bands each, as it stands: lifted like the bands, but without their
    // swell against the last seconds and without their slow fall. The bands are made for the eye, and after
    // one loud note they stand low for some seconds. Whoever asks whether the sound has changed reads these.
    std::array<float, 6> parts {};
    std::array<float, numBands> bands {};
};

inline float bandEdgeHz (int edge) noexcept
{
    return lowestHz * std::pow (highestHz / lowestHz, (float) edge / (float) numBands);
}

class Listener
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate > 1000.0 ? sampleRate : 48000.0;
        int order = 12;                                       // about 85 ms at 48 kHz
        while (order < 15 && (double) (1 << order) < rate * 0.08) ++order;
        fft = std::make_unique<spectral::Fft> (order);
        size = (size_t) fft->size();
        left.assign (size, 0.0f);
        right.assign (size, 0.0f);
        window.resize (size);
        for (size_t i = 0; i < size; ++i)
            window[i] = 0.5f - 0.5f * std::cos (6.283185307f * (float) i / (float) size);
        work.resize (size);
        for (int b = 0; b <= numBands; ++b)
            edgeBin[(size_t) b] = (int) std::lround (bandEdgeHz (b) * (float) size / (float) rate);
        for (int b = 0; b < numBands; ++b)                    // every band owns at least one bin
            edgeBin[(size_t) b + 1] = std::clamp (std::max (edgeBin[(size_t) b + 1], edgeBin[(size_t) b] + 1),
                                                  1, (int) size / 2);
        edgeBin[0] = std::clamp (edgeBin[0], 1, (int) size / 2 - 1);
        reset();
    }

    void reset()
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        position = 0;
        fresh = 0;
        idle = 0.0;
        drive = {};
        slow.fill (0.0f);
        fast.fill (0.0f);
        for (auto& part : parts) part = {};
        reference = floorDb;
        referenceSet = false;
        fallKnown = false;
        fallAll = fallLow = fallTop = 0.0f;
    }

    /** The newest output samples, any block size. Not finite values count as silence. */
    void push (const float* l, const float* r, int count) noexcept
    {
        if (size == 0 || count <= 0) return;
        for (int i = 0; i < count; ++i)
        {
            const float a = l[i], b = r != nullptr ? r[i] : l[i];
            left[position] = std::isfinite (a) ? a : 0.0f;
            right[position] = std::isfinite (b) ? b : 0.0f;
            position = (position + 1) & (size - 1);
        }
        fresh += count;
    }

    /** One picture. dt is the time since the last call in seconds. */
    const Drive& analyse (double dt) noexcept
    {
        if (size == 0) return drive;
        dt = std::isfinite (dt) ? std::clamp (dt, 0.0, 0.25) : 0.0;      // a time that is no number moves nothing on

        // A host that stopped delivering blocks leaves old samples in the ring: let them go after a moment.
        if (fresh == 0)
        {
            idle += dt;
            if (idle > 0.2) { std::fill (left.begin(), left.end(), 0.0f); std::fill (right.begin(), right.end(), 0.0f); }
        }
        else idle = 0.0;
        fresh = 0;

        double midPower = 0.0, sidePower = 0.0;
        for (size_t i = 0; i < size; ++i)
        {
            const size_t at = (position + i) & (size - 1);
            // in double: the largest finite samples must not overflow on the way
            const double m = 0.5 * ((double) left[at] + (double) right[at]), s = 0.5 * ((double) left[at] - (double) right[at]);
            midPower += m * m;
            sidePower += s * s;
            // The picture follows the power of both channels, so a sound on one side only or out of phase is not lost.
            work[i] = { (double) (window[i] * left[at]), (double) (window[i] * right[at]) };
        }
        // Left in the real part and right in the imaginary part: one transform gives both spectra.
        fft->forward (work.data());

        const double scale = 16.0 / (3.0 * (double) size * (double) size);      // band power to mean square of a sine
        std::array<float, numBands> db {};
        std::array<bool, numBands> silent {};
        double total = 0.0, low = 0.0, middle = 0.0, top = 0.0;
        for (int b = 0; b < numBands; ++b)
        {
            double power = 0.0;
            for (int k = edgeBin[(size_t) b]; k < edgeBin[(size_t) b + 1]; ++k)
            {
                const auto p = work[(size_t) k], q = std::conj (work[size - (size_t) k]);
                const auto l = 0.5 * (p + q), r = std::complex<double> (0.0, -0.5) * (p - q);
                power += 0.5 * (std::norm (l) + std::norm (r));
            }
            power *= scale;
            total += power;
            const float centre = std::sqrt (bandEdgeHz (b) * bandEdgeHz (b + 1));
            (centre < 160.0f ? low : centre < 2000.0f ? middle : top) += power;
            // Natural sound falls towards the top: a gentle tilt lets the upper bands take part.
            const float tilt = 1.5f * std::max (0.0f, std::log2 (centre / 200.0f));
            // Silence is judged on the band as it is: the tilt and the lift must not turn nothing into something.
            silent[(size_t) b] = toDb (power) <= floorDb + 3.0f;
            db[(size_t) b] = toDb (power) + tilt;
        }

        // The picture compares the sound with its own long-term level, so a quiet setting still moves it.
        const float totalDb = toDb (total);
        if (totalDb > floorDb + 6.0f)
        {
            if (! referenceSet) { reference = totalDb; referenceSet = true; }
            // Up within a few seconds: a drone that fades in must not sit at the top of the range for long.
            const double tau = totalDb > reference ? 2.0 : 20.0;
            reference += (totalDb - reference) * (float) (1.0 - std::exp (-dt / tau));
        }
        const float lift = referenceSet ? std::clamp (targetDb - reference, -12.0f, 24.0f) : 0.0f;
        drive.gain = (lift + 12.0f) / 36.0f;

        const float up = coefficient (dt, 0.03), down = coefficient (dt, 0.25);
        float grown = 0.0f, drift = 0.0f, weight = 0.0f, moment = 0.0f;
        drive.parts.fill (0.0f);
        for (int b = 0; b < numBands; ++b)
        {
            const size_t i = (size_t) b;
            const float value = silent[i] ? 0.0f : unit ((db[i] + lift + 66.0f) / 54.0f);
            drive.parts[i / 4] += 0.25f * value;
            grown += std::max (0.0f, value - fast[i]);
            fast[i] += (value - fast[i]) * coefficient (dt, 0.12);
            slow[i] += (value - slow[i]) * coefficient (dt, 3.0);
            drift += std::abs (fast[i] - slow[i]);
            // The band as it stands, times its swell against its own last seconds (one unit of the range is 54 dB).
            const float shown = unit (value * breath ((fast[i] - slow[i]) * 54.0f));
            drive.bands[i] += (shown - drive.bands[i]) * (shown > drive.bands[i] ? up : down);
            if (value == 0.0f && drive.bands[i] < 1.0e-4f) drive.bands[i] = 0.0f;
            weight += drive.bands[i];
            moment += drive.bands[i] * (float) b;
        }
        follow (drive.level, parts[0].shown (totalDb, lift, 60.0f, dt), up, down);
        follow (drive.bass, low > 0.0 ? parts[1].shown (toDb (low), lift, 60.0f, dt) : parts[1].shown (floorDb, lift, 60.0f, dt), up, down);
        follow (drive.mid, parts[2].shown (toDb (middle), lift, 60.0f, dt), up, down);
        follow (drive.high, parts[3].shown (toDb (top), lift, 66.0f, dt), up, down);

        const float onset = unit (grown / (float) numBands * 9.0f);
        drive.flux = std::max (onset, drive.flux * (float) std::exp (-dt / 0.18));
        if (drive.flux < 1.0e-4f) drive.flux = 0.0f;
        const float moving = unit (drift / (float) numBands * 7.0f);
        drive.motion += (moving - drive.motion) * coefficient (dt, 0.8);
        const float bright = weight > 1.0e-4f ? moment / (weight * (float) (numBands - 1)) : drive.centroid;
        drive.centroid += (bright - drive.centroid) * coefficient (dt, 0.2);
        const double both = midPower + sidePower;
        const float wide = both > 1.0e-9 * (double) size && std::isfinite (both) ? unit ((float) (sidePower / both)) : 0.0f;
        drive.width += (wide - drive.width) * coefficient (dt, 0.3);

        // The tail: how fast the whole and its two ends fall, in dB a second, each read off a level that is
        // smoothed first. Nothing of this can be heard in a picture without time or below the floor.
        const float allDb = toDb (total), lowDb = toDb (low + middle * 0.25), topDb = toDb (top + middle * 0.25);
        if (dt > 0.0 && allDb > floorDb + 14.0f)
        {
            if (! fallKnown) { heldAll = allDb; heldLow = lowDb; heldTop = topDb; fallAll = fallLow = fallTop = 0.0f; fallKnown = true; }
            const float quick = coefficient (dt, 0.15), calm = coefficient (dt, 0.45);
            const float beforeAll = heldAll, beforeLow = heldLow, beforeTop = heldTop;
            heldAll += (allDb - heldAll) * quick;
            heldLow += (lowDb - heldLow) * quick;
            heldTop += (topDb - heldTop) * quick;
            fallAll += ((beforeAll - heldAll) / (float) dt - fallAll) * calm;
            fallLow += ((beforeLow - heldLow) / (float) dt - fallLow) * calm;
            fallTop += ((beforeTop - heldTop) / (float) dt - fallTop) * calm;
            // from 2 dB a second it counts, 12 dB a second is all of it, and the highs have to lead by some dB a second
            const float dying = unit ((fallAll - 2.0f) / 10.0f) * (0.4f + 0.6f * unit ((fallTop - fallLow) / 6.0f));
            drive.tail += (dying - drive.tail) * coefficient (dt, dying > drive.tail ? 0.3 : 1.0);
        }
        else if (dt > 0.0)
        {
            fallKnown = false;
            drive.tail *= (float) std::exp (-dt / 0.5);
            if (drive.tail < 1.0e-4f) drive.tail = 0.0f;
        }
        return drive;
    }

    const Drive& now() const noexcept { return drive; }
    int windowSize() const noexcept { return (int) size; }

private:
    static constexpr float floorDb = -96.0f, targetDb = -24.0f;
    static float toDb (double power) noexcept { return 10.0f * (float) std::log10 (power + 2.5e-10); }
    static float unit (float x) noexcept { return std::isfinite (x) ? std::clamp (x, 0.0f, 1.0f) : 0.0f; }
    static float coefficient (double dt, double tau) noexcept { return (float) (1.0 - std::exp (-dt / tau)); }
    static void follow (float& value, float target, float up, float down) noexcept
    {
        value += (target - value) * (target > value ? up : down);
        if (target == 0.0f && value < 1.0e-4f) value = 0.0f;
    }
    /** How far a swell of so many dB against the last seconds moves a value: 1 for a sound that stands, a fifth
        more or less for every dB. A drone moves by one or two dB at most, and that has to show: 2.5 dB more
        reach the top from two thirds of the range, 4 dB less leave little. */
    static float breath (float swellDb) noexcept
    {
        return std::isfinite (swellDb) ? std::clamp (1.0f + 0.2f * swellDb, 0.15f, 1.6f) : 1.0f;
    }
    /** One part of the sound (all of it, bass, mid, high) with its own memory of the last seconds. */
    struct Part
    {
        float quick = 0.0f, mean = 0.0f;
        double quiet = 0.0;
        bool known = false;

        float shown (float db, float lift, float offset, double dt) noexcept
        {
            if (! (db > floorDb + 3.0f))
            {
                quiet += dt;
                if (quiet > 1.0) known = false;         // after a second of silence the next sound starts afresh
                return 0.0f;
            }
            quiet = 0.0;
            if (! known) { quick = mean = db; known = true; }
            quick += (db - quick) * coefficient (dt, 0.06);
            mean += (db - mean) * coefficient (dt, 2.5);
            return unit ((db + lift + offset) / 54.0f * breath (quick - mean));
        }
    };

    double rate = 48000.0, idle = 0.0;
    size_t size = 0, position = 0;
    int fresh = 0;
    std::unique_ptr<spectral::Fft> fft;
    std::vector<float> left, right, window;
    std::vector<std::complex<double>> work;
    std::array<int, numBands + 1> edgeBin {};
    std::array<float, numBands> slow {}, fast {};
    std::array<Part, 4> parts {};
    float reference = floorDb;
    bool referenceSet = false;
    bool fallKnown = false;
    float heldAll = floorDb, heldLow = floorDb, heldTop = floorDb, fallAll = 0.0f, fallLow = 0.0f, fallTop = 0.0f;
    Drive drive;
};
}
