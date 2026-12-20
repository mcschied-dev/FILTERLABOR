#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>
#include "SincResampler.h"

/**
    Found Sounds: Recordings from a local folder (loaded by freesound.org or put in it itself) that are slowly
    mixed in and out of the sound. This file is pure C++ without JUCE: the table of puffs and mixers for the
    audio thread. Loading, decoding and networking are in FoundLibrary (with JUCE).
*/
namespace found
{
struct Category
{
    const char* folder;         // Folder name in the cache
    const char* query;          // Search words for search
    const char* label;          // Name in the interface (UTF-8)
    const char* character;      // Sound Character (UTF-8)
};

inline constexpr int numCategories = 12;

enum CategoryIndex { hydrophone, geophone, field, contact, factory, roomTone, shortwave,
                     metal, ice, thunder, bunker, underwater };

struct Soundscape
{
    unsigned mask = 0;
    float levelDb = 0, density = 0.6f, toneHz = 8000, reverb = 0.35f;
};

constexpr unsigned sources (CategoryIndex a, CategoryIndex b, CategoryIndex c)
{
    return (1u << a) | (1u << b) | (1u << c);
}

// With three selected sources, each keeps its channel even if one folder is empty.
constexpr unsigned channelMask (unsigned allowed, bool linked, int slot)
{
    const unsigned mask = allowed & ((1u << numCategories) - 1);
    if (! linked || std::popcount (mask) != 3) return mask;
    unsigned remaining = mask;
    while (slot-- > 0) remaining &= remaining - 1;
    return remaining & (0u - remaining);
}

// Where the word search term with free license finds almost nothing (measured on 13.12.2026), the table searches
// wider.
inline constexpr Category categories[numCategories] = {
    { "hydrophone",            "hydrophone",            "Hydrophone",            "Mystische Unterwasserwelten" },
    { "geophone",              "geophone",              "Geophone",              "Tiefe organische Schwingungen" },
    { "electromagnetic-field", "electromagnetic field", "Electromagnetic field", "Futuristische Texturen" },
    { "contact-microphone",    "contact microphone",    "Contact microphone",    "Körperschall und Materialresonanzen" },
    { "abandoned-factory",     "abandoned factory",     "Abandoned factory",     "Düstere Industrieatmosphäre" },
    { "room-tone",             "room tone",             "Room tone",             "Subtile räumliche Tiefe" },
    { "shortwave-radio",       "shortwave radio",       "Shortwave radio",       "Analoge Kommunikation und Rauschen" },
    { "metal-resonance",       "metal resonance",       "Metal resonance",       "Metallische Drones" },
    { "ice-cracking",          "ice cracking",          "Ice cracking",          "Organische Mikroperkussion" },
    { "distant-thunder",       "distant thunder",       "Distant thunder",       "Tieffrequente Atmosphären" },
    { "bunker-ambience",       "bunker",                "Bunker ambience",       "Klaustrophobische Klangräume" },
    { "underwater-resonance",  "underwater ambience",   "Underwater resonance",  "Abstrakte organische Texturen" },
};

/** A completely decoded section is created in the loader and deleted, the audio thread only reads. */
struct Sample
{
    Sample()    { alive.fetch_add (1, std::memory_order_relaxed); }
    ~Sample()   { alive.fetch_sub (1, std::memory_order_relaxed); }
    Sample (const Sample&) = delete;
    Sample& operator= (const Sample&) = delete;

    std::vector<float> left, right;     // right empty = mono
    double sampleRate = 48000.0;
    int category = 0;
    bool curated = false;              // from the CC0 selection of the respective folder
    int command = 0;
    int token = 0;                      // Identifier for the display (which sound is running), greater than 0
    float gain = 1.0f;                  // Level compensation from the loader

    inline static std::atomic<int> alive { 0 };     // Test counter for leaked clips
};

/**
    Converts every channel of a clip to the host rate with the Kaiser windowed sinc of SincResampler.h and sets
    its rate, so the mixer reads it one to one (step exactly 1) instead of through its Hermite interpolation.
    Equal rates (within 0.01 Hz) and an unknown host rate (0) change nothing. Allocates: call only in the loader
    thread, never on the audio thread. The resampler counts samples outside the clip as zero, so the first and
    last 64 zero crossings (about 1.5 ms) fade slightly. The mixer fades every excerpt in and out over a much
    longer time, which covers that.

    cancel (optional) aborts a long conversion when the loader has to stop. Returns false when it was set: the
    sample is then left untouched (both channels are converted into temporaries and moved in only at the end).
*/
inline bool toRate (Sample& sample, double hostRate, const std::atomic<bool>* cancel = nullptr)
{
    const auto cancelled = [cancel] { return cancel != nullptr && cancel->load (std::memory_order_relaxed); };
    if (! (hostRate > 0.0) || ! (sample.sampleRate > 0.0) || std::abs (sample.sampleRate - hostRate) < 0.01)
        return ! cancelled();
    auto left = spectral::resample (sample.left, sample.sampleRate, hostRate, cancel);
    if (cancelled()) return false;
    std::vector<float> right;
    if (! sample.right.empty())
        right = spectral::resample (sample.right, sample.sampleRate, hostRate, cancel);
    if (cancelled()) return false;
    sample.left = std::move (left);
    sample.right = std::move (right);
    sample.sampleRate = hostRate;
    return true;
}

struct Strip
{
    float gain = 1.0f, highPass = 0.0f, lowPass = 20000.0f, send = 1.0f, variation = 0.0f;
};

struct MixParams
{
    bool  on = false;
    float level = 0.5f;                 // Linear gain
    float density = 0.6f;               // 0 = rare, long pauses. 1 = almost always three sounds at once
    float toneHz = 8000.0f;             // Low-pass on the sum of found sounds
    unsigned allowed = 0xfffu;          // Bit per category: may be played
    bool linked = false;               // coupled to drone, only curated CC0 recordings
    std::array<Strip, 3> strip {};
};

class Mixer
{
public:
    static constexpr int numSlots = 3;

    // 0 = automatic, -1 = empty, including new random selection, positive = fixed recording.
    std::array<std::atomic<int>, numSlots> commands {};
    Mixer() = default;
    ~Mixer()    { releaseAll(); }

    void prepare (double newRate)
    {
        sr = newRate > 1000.0 ? newRate : 48000.0;
        gateStep = (float) (1.0 / (3.0 * sr));          // Fade in or out over three seconds.
        highpass = (float) (1.0 - std::exp (-6.283185307179586 * 60.0 / sr));
        lowState = highState = {};
        slew = (float) (1.0 - std::exp (-1.0 / (0.03 * sr)));
        for (int i = 0; i < numSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            s.high = s.low = {};
            s.init = true;
            s.pause = (long) (sr * (0.2 + 2.5 * i));                     // Staggered use
            if (s.current != nullptr)
                s.step = s.current->sampleRate / sr;                     // Preserve pitch across sample rate changes.
        }
    }

    /** Call only after both the audio and loader threads have stopped. */
    void releaseAll()
    {
        for (auto& s : slots)
        {
            delete s.current;
            s.current = nullptr;
            delete s.incoming.exchange (nullptr);
            delete s.retired.exchange (nullptr);
        }
    }

    // --- side of the loader (a thread) ---

    /** Prepare a new sound only when the slot will need it within a few seconds. */
    bool wants (int slot) const noexcept
    {
        const auto& s = slots[(size_t) slot];
        return s.idle.load (std::memory_order_acquire) && s.soon.load (std::memory_order_relaxed)
            && s.incoming.load (std::memory_order_acquire) == nullptr;
    }

    /** Return false if the slot is occupied. Ownership then remains with the loader. */
    bool offer (int slot, Sample* sample) noexcept
    {
        Sample* expected = nullptr;
        return slots[(size_t) slot].incoming.compare_exchange_strong (expected, sample, std::memory_order_acq_rel);
    }

    /** Pick up a played sound for deletion, or nullptr. */
    Sample* collect (int slot) noexcept       { return slots[(size_t) slot].retired.exchange (nullptr, std::memory_order_acq_rel); }

    /** Prepare clips only while the mixer is active or fading out. */
    bool active() const noexcept              { return running.load (std::memory_order_relaxed); }

    // --- Audio thread ---

    /** Mix the found sounds to left and right. */
    void process (float* left, float* right, int numSamples, const MixParams& p,
                  float* sendL = nullptr, float* sendR = nullptr) noexcept
    {
        const float gateTarget = p.on ? 1.0f : 0.0f;
        if (gateTarget <= 0.0f && gate <= 0.0f)
        {
            running.store (false, std::memory_order_relaxed);
            for (int i = 0; i < numSlots; ++i)
                publish (i);
            return;
        }
        running.store (true, std::memory_order_relaxed);

        const float lowpass = (float) (1.0 - std::exp (-6.283185307179586 * std::min (0.45 * sr, std::max (100.0, (double) p.toneHz)) / sr));
        const float levelTarget = std::max (0.0f, p.level);

        if (p.linked && (p.allowed != lastMask || ! wasLinked))
            for (int i = 0; i < numSlots; ++i)
                if (! slots[i].current) slots[i].pause = std::min (slots[i].pause, (long) ((0.2 + 2.5 * i) * sr));
        lastMask = p.allowed;
        wasLinked = p.linked;

        for (int i = 0; i < numSlots; ++i)
        {
            auto& s = slots[(size_t) i];
            startAndStop (s, p, channelMask (p.allowed, p.linked, i), commands[i].load());
            const auto& channel = p.strip[(size_t) i];
            const auto coeff = [this] (double hz) { return (float) (1.0 - std::exp (-6.283185307179586 * std::min (0.45 * sr, hz) / sr)); };
            const float amount = channel.variation;
            s.target.gain = channel.gain * (1.0f + 0.5f * amount * s.randomGain);
            s.target.highPass = coeff (channel.highPass);
            s.target.lowPass = channel.lowPass >= 20000 && amount == 0 ? 1.0f
                            : coeff (channel.lowPass * std::exp2 (amount * s.randomTone));
            s.target.send = std::clamp (channel.send * (1.0f + 0.55f * amount * s.randomSpace), 0.0f, 1.0f);
            if (s.init) { s.now = s.target; s.init = false; }
        }

        for (int n = 0; n < numSamples; ++n)
        {
            gate += gate < gateTarget ? std::min (gateStep, gateTarget - gate) : -std::min (gateStep, gate - gateTarget);
            levelNow += 0.001f * (levelTarget - levelNow);

            float mix[4] {};
            for (auto& s : slots)
                if (s.current != nullptr && ! s.finished)
                {
                    float pair[2] {};
                    render (s, pair[0], pair[1]);
                    auto move = [this] (float& x, float goal) { x += slew * (goal - x); };
                    move (s.now.highPass, s.target.highPass);
                    move (s.now.lowPass, s.target.lowPass);
                    move (s.now.gain, s.target.gain);
                    move (s.now.send, s.target.send);
                    for (int c = 0; c < 2; ++c)
                    {
                        s.high[c] += s.now.highPass * (pair[c] - s.high[c]);
                        if (s.now.highPass < 1.0e-6f) s.high[c] *= 1.0f - slew;
                        const float x = pair[c] - s.high[c];
                        s.low[c] = s.now.lowPass == 1.0f ? x : s.low[c] + s.now.lowPass * (x - s.low[c]);
                        const float v = s.low[c] * s.now.gain;
                        mix[c] += v;
                        mix[c + 2] += v * s.now.send;
                    }
                }

            // High pass at 60 Hz (the bass belongs to the drone), then the color
            for (int c = 0; c < 4; ++c)
            {
                highState[c] += highpass * (mix[c] - highState[c]);
                lowState[c] += lowpass * ((mix[c] - highState[c]) - lowState[c]);
            }

            const float g = levelNow * gate * gate * (3.0f - 2.0f * gate);
            left[n]  += g * lowState[0];
            right[n] += g * lowState[1];
            if (sendL && sendR) { sendL[n] += g * lowState[2]; sendR[n] += g * lowState[3]; }
        }

        for (auto& s : slots)
        {
            if (s.current == nullptr && s.pause > 0)
                s.pause -= numSamples;
            s.soon.store (s.current == nullptr && s.pause <= (long) (5.0 * sr), std::memory_order_relaxed);
        }

        for (int i = 0; i < numSlots; ++i)
            publish (i);
    }

    /**
        Reads a clip between samples (4 point Hermite). Only the fallback for a clip whose rate differs from the
        host rate (a clip loaded before the host rate changed, or before it was known): clips converted with
        toRate are read with a step of exactly 1 from position 0, and at t = 0 the result is the sample itself.
        Public for the test.
    */
    static float hermite (const std::vector<float>& data, long i, float t) noexcept
    {
        const long last = (long) data.size() - 1;
        const float a = data[(size_t) std::max (0L, i - 1)];
        const float b = data[(size_t) std::min (last, i)];
        const float c = data[(size_t) std::min (last, i + 1)];
        const float d = data[(size_t) std::min (last, i + 2)];
        const float c1 = 0.5f * (c - a);
        const float c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
        const float c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * t + c2) * t + c1) * t + b;
    }

    // --- Display (read from the interface) ---
    std::array<std::atomic<int>, numSlots>   tokenNow {};       // which sound runs per place, 0 = none
    std::array<std::atomic<float>, numSlots> progressNow {};    // 0..1
    std::array<std::atomic<float>, numSlots> envelopeNow {};    // Enveloping curve 0..1

private:
    struct Slot
    {
        Sample* current = nullptr;                  // As long as it belongs to the audio thread
        std::atomic<Sample*> incoming { nullptr };  // Deposited from the loader
        std::atomic<Sample*> retired { nullptr };   // Played, waiting for the loader
        std::atomic<bool> idle { true };
        std::atomic<bool> soon { true };            // The break is almost over

        double pos = 0.0, step = 1.0, end = 0.0, fade = 1.0;
        float gainL = 0.0f, gainR = 0.0f, envelope = 0.0f;
        long pause = 0;
        int command = 0;
        bool looping = false, looped = false, retiring = false;
        float release = 1;
        bool finished = false, stereo = false, skipped = false;
        Strip now, target;
        std::array<float, 2> high {}, low {};
        float randomGain = 0, randomTone = 0, randomSpace = 0;
        bool init = true;
    };

    float random01() noexcept
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return (float) (seed >> 8) * (1.0f / 16777216.0f);
    }

    void publish (int i) noexcept
    {
        const auto& s = slots[(size_t) i];
        const bool sounding = s.current != nullptr && ! s.finished && gate > 0.0f;
        tokenNow[(size_t) i].store (sounding ? s.current->token : 0, std::memory_order_relaxed);
        progressNow[(size_t) i].store (sounding && s.end > 0.0 ? (float) (s.pos / s.end) : 0.0f, std::memory_order_relaxed);
        envelopeNow[(size_t) i].store (sounding ? s.envelope : 0.0f, std::memory_order_relaxed);
    }

    /**
        Once per block: return finished sounds, pick up new ones, fade out clips that are no longer
        allowed.
    */
    void startAndStop (Slot& s, const MixParams& p, unsigned mask, int command) noexcept
    {
        const bool fixed = command > 0;
        auto matches = [command] (const Sample* sample) {
            return command != -1 && (sample->command == command || sample->token == command);
        };
        if (s.command != command)
        {
            s.command = command;
            s.pause = 0;
            if (s.current && ! matches (s.current))
            {
                s.retiring = s.skipped = true;
                if (gate <= 0) s.finished = true;
            }
        }
        const auto permitted = [&] (const Sample* sample) {
            if (fixed) return true;
            return (mask & (1u << sample->category)) != 0 && (! p.linked || sample->curated);
        };
        if (s.current && ! s.finished && fixed && matches (s.current) && s.pos < s.end - s.fade)
            s.looping = true;
        if (s.current && ! s.finished && ! s.retiring && ! permitted (s.current))
        {
            if (gate <= 0.0f) s.finished = true;
            else s.end = std::min (s.end, s.pos + s.fade);
            if (p.linked) s.skipped = true;
        }
        if (s.current != nullptr && s.finished)
        {
            Sample* expected = nullptr;
            if (s.retired.compare_exchange_strong (expected, s.current, std::memory_order_acq_rel))
            {
                s.current = nullptr;
                s.finished = false;
                // Pause until the next sound: at density 1 about 1 s, at density 0 about one and a half minutes
                const float d = std::min (1.0f, std::max (0.0f, p.density));
                const double base = 1.0 + 90.0 * (double) ((1.0f - d) * (1.0f - d));
                s.pause = s.skipped || fixed ? 0 : (long) (sr * base * (0.5 + (double) random01()));
                s.skipped = false;
                s.idle.store (true, std::memory_order_release);
            }
        }

        if (s.current == nullptr && s.pause <= 0 && p.on)
        {
            Sample* next = s.incoming.exchange (nullptr, std::memory_order_acq_rel);
            if (next == nullptr)
                return;

            s.idle.store (false, std::memory_order_release);
            s.current = next;
            const double length = (double) next->left.size();
            if (length < 64.0 || ! matches (next) || ! permitted (next))
            {
                s.finished = true;                          // too short or deselected: return immediately,
                s.skipped = true;                           // and take the next one without a break
                return;
            }

            s.finished = false;
            s.looping = fixed;
            s.looped = false;
            s.retiring = false;
            s.release = 1;
            s.stereo = next->right.size() == next->left.size();
            s.high = s.low = {};
            s.init = true;
            auto bipolar = [this] {
                variationSeed ^= variationSeed << 13;
                variationSeed ^= variationSeed >> 17;
                variationSeed ^= variationSeed << 5;
                return (float) (variationSeed >> 8) * (2.0f / 16777216.0f) - 1.0f;
            };
            s.randomGain = bipolar(); s.randomTone = bipolar(); s.randomSpace = bipolar();
            s.pos = 0.0;
            s.step = next->sampleRate / sr;
            s.end = length - 1.0;
            const double seconds = length / next->sampleRate;
            s.fade = next->sampleRate * std::min (0.45 * seconds, 5.0 + 7.0 * (double) random01());
            if (fixed) s.fade = next->sampleRate * std::min (0.15, seconds * 0.25);
            const float pan = 1.4f * random01() - 0.7f;
            const float g = next->gain * (0.63f + 0.37f * random01());      // up to 4 dB quieter, more
            const float angle = 0.7853981634f * (1.0f + pan);
            // Preserve the stereo image and apply only mild panning.
            s.gainL = s.stereo ? g * (1.0f - 0.3f * std::max (0.0f, pan))  : g * std::cos (angle);
            s.gainR = s.stereo ? g * (1.0f - 0.3f * std::max (0.0f, -pan)) : g * std::sin (angle);
            s.envelope = 0.0f;
        }
    }

    void render (Slot& s, float& l, float& r) noexcept
    {
        const double overlap = s.looping ? std::min (s.current->sampleRate * 0.1, s.end * 0.2) : 0;
        if (s.looping && s.pos >= s.end) { s.pos += overlap - s.end; s.looped = true; }
        if (s.retiring) s.release = std::max (0.0f, s.release - (float) (1.0 / (0.065 * sr)));
        if (s.pos >= s.end || s.release <= 0)
        {
            s.finished = true;
            s.envelope = 0.0f;
            return;
        }

        const double in = s.looped ? 1.0 : s.pos / s.fade, out = s.looping ? 1.0 : (s.end - s.pos) / s.fade;
        const float x = (float) std::min (1.0, std::min (in, out));
        s.envelope = x * x * (3.0f - 2.0f * x) * s.release;

        auto read = [&] (const std::vector<float>& data) {
            auto at = [&] (double pos) { return hermite (data, (long) pos, (float) (pos - (long) pos)); };
            const float v = at (s.pos);
            const double start = s.pos - (s.end - overlap);
            if (start <= 0) return v;
            const float t = (float) (start / overlap);
            return v + (at (start) - v) * (t * t * (3 - 2 * t));
        };
        const float a = read (s.current->left);
        const float b = s.stereo ? read (s.current->right) : a;
        l += s.envelope * s.gainL * a;
        r += s.envelope * s.gainR * b;
        s.pos += s.step;
    }

    std::array<Slot, numSlots> slots;
    std::array<float, 4> lowState {}, highState {};
    float slew = 0.001f;
    uint32_t variationSeed = 0x7d34bacfu;
    std::atomic<bool> running { false };
    double sr = 48000.0;
    float gate = 0.0f, gateStep = 1.0e-5f, highpass = 0.01f, levelNow = 0.0f;
    uint32_t seed = 0x51f15e5du;
    bool wasLinked = false;
    unsigned lastMask = 0;
};
}
