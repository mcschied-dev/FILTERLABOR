#pragma once

// Player of the sound surface ("Klangflaeche"): plays the finished loops (PadLoop.h) on the audio thread without
// clicks. A loop fades in, repeats without end, is replaced by an equal power cross fade when a new loop arrives,
// and fades out when the surface is switched off or cleared. Every loop goes back to the loader thread through one
// atomic slot and is deleted there, never on the audio thread.
//
// Threads:
//   loader thread (exactly one): offer, collect, clear
//   audio thread:                process, reset
//   any thread:                  loaded, position
//   prepare only from prepareToPlay (it writes plain audio thread state while process does not run)
//
// Clear against offer: clear counts up an atomic epoch, offer stamps each loop with the epoch it saw
// (Loop::clearEpoch). When the audio thread sees a new epoch, it fades out and gives back only loops with an older
// stamp. A loop offered after a clear is always played, even when the audio thread took it in the same block in
// which it still read the old epoch: it then plays as the new voice, and the old voice leaves by the cross fade.
//
// Gains, all computed per sample from integer counters, so the output does not depend on the block size:
//   cross fade:  new voice sin (x * pi / 2), old voice cos (x * pi / 2), x from 0 to 1 over fadeSeconds
//                (equal power: two uncorrelated loops keep their level). The first loop fades in the same way.
//   on gain:     raised cosine 0.5 - 0.5 cos (pi * y), y from 0 to 1 over fadeSeconds. The on gain scales the
//                same signal, so an amplitude ramp with zero slope at both ends is the right curve here.

#include "PadLoop.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace pad
{

class Player
{
public:
    static constexpr double fadeSeconds = 3.0;

    Player() noexcept = default;
    Player (const Player&) = delete;
    Player& operator= (const Player&) = delete;

    // Not on the audio thread: deletes everything the player still holds.
    ~Player()
    {
        delete waiting.exchange (nullptr);
        delete retired.exchange (nullptr);
        delete cur.loop;
        delete old.loop;
        for (int i = 0; i < pendingCount; ++i) delete pending[(size_t) i];
        for (int i = 0; i < stashCount; ++i) delete stash[(size_t) i];
    }

    // Only from prepareToPlay: writes plain audio thread state, process must not run at the same time. Voices at a
    // different rate are silenced at once and given back by the next blocks (the host restarts audio after a change
    // of rate anyway). Running fades keep their progress: the counters are rescaled to the new fade length.
    void prepare (double newRate) noexcept
    {
        rate = newRate > 0.0 ? newRate : 48000.0;
        const int64_t before = fadeLength;
        fadeLength = std::max<int64_t> (1, (int64_t) std::llround (fadeSeconds * rate));
        const auto rescale = [&] (int64_t count) {
            if (count >= before) return fadeLength;     // a finished fade stays finished
            return std::min (fadeLength, (int64_t) ((double) count * (double) fadeLength / (double) before));
        };
        xfade = rescale (xfade);
        onCount = rescale (onCount);
        if ((cur.loop != nullptr && ! fits (cur.loop)) || (old.loop != nullptr && ! fits (old.loop)))
        {
            clearing = true;
            onCount = 0;
        }
    }

    // Audio thread: positions and fades back to the start, loops are kept. This is a hard cut to silence (the on gain
    // jumps to 0, meant for a host reset where the stream restarts anyway); the output then rises with the on gain.
    // A running cross fade starts again from its beginning.
    void reset() noexcept
    {
        cur.pos = 0;
        old.pos = 0;
        onCount = 0;
        if (xfade < fadeLength)
            xfade = 0;
        position01.store (0.0f, std::memory_order_relaxed);
    }

    // Loader thread. Takes the loop over (never null). Returns a loop that was still waiting and is replaced by this
    // one (the caller deletes it), or nullptr.
    Loop* offer (Loop* loop) noexcept
    {
        loop->clearEpoch = epochOfLoader;           // published by the release of the exchange
        return waiting.exchange (loop, std::memory_order_acq_rel);
    }

    // Loader thread: a loop the player is done with, or nullptr. Call until it returns nullptr. Waiting loops taken
    // by clear come first (last in, first out among them), then the loops given back by the audio thread.
    Loop* collect() noexcept
    {
        if (stashCount > 0)
            return stash[(size_t) --stashCount];
        return retired.exchange (nullptr, std::memory_order_acq_rel);
    }

    // Loader thread: fade out over fadeSeconds and give back everything. The waiting loop is taken here and comes
    // back through collect. Only what the player held or had waiting before this call goes back: a later offer is
    // always played (after the fade out, or at once when the audio thread had already taken it, see the top).
    // Returns the number of loops deleted here (0 or 1: a waiting loop when the stash is full) and so never come
    // back through collect; a loader that counts its loops in flight subtracts it.
    int clear() noexcept
    {
        int deleted = 0;
        if (Loop* w = waiting.exchange (nullptr, std::memory_order_acq_rel))
        {
            if (stashCount < (int) stash.size())
                stash[(size_t) stashCount++] = w;
            else
            {
                delete w;       // only after more clears than collects; this is the loader thread
                deleted = 1;
            }
        }
        clearEpoch.store (++epochOfLoader, std::memory_order_release);
        return deleted;
    }

    // Audio thread: writes the sound surface into left and right (overwrites). Returns false when it wrote only zeros.
    bool process (float* left, float* right, int numSamples, bool on) noexcept
    {
        if (numSamples <= 0)
            return false;

        flushPending();
        const unsigned epoch = clearEpoch.load (std::memory_order_acquire);
        if (epoch != epochOfAudio)
        {
            epochOfAudio = epoch;
            if (cur.loop != nullptr && cur.loop->clearEpoch != epoch)
                clearing = true;                        // the playing loop is from before the clear: fade all out
            else if (old.loop != nullptr && onCount == 0)
                oldDone = true;                         // a newer loop plays, the old one is silent: give it back now
            // otherwise the old voice leaves by the running cross fade, as from before the clear
        }
        if (clearing && onCount == 0)
            finishClear();
        if (oldDone)
            retireOld();

        const bool target = on && ! clearing;
        if (cur.loop == nullptr && old.loop == nullptr)
            onCount = target ? fadeLength : 0;          // nothing plays: the on gain may jump, a new loop fades in alone
#ifdef PADPLAYER_WINDOW_HOOK
        PADPLAYER_WINDOW_HOOK;                          // tests only: loader calls between reading the epoch and taking
#endif
        takeWaiting();

        const double invFade = 1.0 / (double) fadeLength;
        bool wrote = false;

        for (int i = 0; i < numSamples; ++i)
        {
            if (target) { if (onCount < fadeLength) ++onCount; }
            else if (onCount > 0) --onCount;

            double gOn = 1.0;
            if (onCount < fadeLength)
            {
                gOn = 0.5 - 0.5 * std::cos (pi * (double) onCount * invFade);
                if (! target && gOn < 1.0e-6) { onCount = 0; gOn = 0.0; }
            }

            if (gOn == 0.0 || cur.loop == nullptr)
            {
                left[i] = 0.0f;
                right[i] = 0.0f;
                continue;
            }

            double l, r;
            const size_t pc = (size_t) cur.pos;
            if (xfade < fadeLength)
            {
                const double x = (double) xfade * invFade;
                const double gNew = std::sin (halfPi * x);
                l = gNew * (double) cur.loop->left[pc];
                r = gNew * (double) cur.loop->right[pc];
                if (old.loop != nullptr && ! oldDone)
                {
                    double gOld = std::cos (halfPi * x);
                    if (gOld < 1.0e-6) gOld = 0.0;
                    const size_t po = (size_t) old.pos;
                    l += gOld * (double) old.loop->left[po];
                    r += gOld * (double) old.loop->right[po];
                    if (++old.pos >= old.loop->length()) old.pos = 0;
                }
                if (++xfade >= fadeLength && old.loop != nullptr)
                    oldDone = true;
            }
            else
            {
                l = (double) cur.loop->left[pc];
                r = (double) cur.loop->right[pc];
            }
            if (++cur.pos >= cur.loop->length()) cur.pos = 0;

            left[i] = (float) (gOn * l);
            right[i] = (float) (gOn * r);
            wrote = true;
        }

        if (clearing && onCount == 0)
            finishClear();
        if (oldDone)
            retireOld();

        position01.store (cur.loop != nullptr ? (float) cur.pos / (float) cur.loop->length() : 0.0f,
                          std::memory_order_relaxed);
        playing.store (cur.loop != nullptr, std::memory_order_release);

        return wrote;
    }

    // Any thread: a loop is playing or waiting.
    bool loaded() const noexcept
    {
        return playing.load (std::memory_order_acquire) || waiting.load (std::memory_order_acquire) != nullptr;
    }

    // Any thread: 0 .. 1 inside the playing loop (0 without one).
    float position() const noexcept      { return position01.load (std::memory_order_relaxed); }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr double halfPi = 0.5 * pi;
    static constexpr int pendingPlaces = 4;

    struct Voice
    {
        Loop* loop = nullptr;
        int pos = 0;
    };

    bool fits (const Loop* l) const noexcept
    {
        return l->length() > 0 && l->right.size() == l->left.size() && std::fabs (l->sampleRate - rate) <= 0.5;
    }

    // Audio thread. Hands a loop to the slot, or to the fixed array when the slot is still occupied (oldest first).
    // Returns false when both are full: the caller keeps the loop and tries again in the next block.
    bool giveBack (Loop* l) noexcept
    {
        if (pendingCount == 0)
        {
            Loop* expected = nullptr;
            if (retired.compare_exchange_strong (expected, l, std::memory_order_acq_rel))
                return true;
        }
        if (pendingCount < pendingPlaces)
        {
            pending[(size_t) pendingCount++] = l;
            return true;
        }
        return false;
    }

    // Audio thread: moves the oldest waiting loop of the array into the free slot.
    void flushPending() noexcept
    {
        if (pendingCount == 0)
            return;
        Loop* expected = nullptr;
        if (retired.compare_exchange_strong (expected, pending[0], std::memory_order_acq_rel))
        {
            for (int i = 1; i < pendingCount; ++i)
                pending[(size_t) (i - 1)] = pending[(size_t) i];
            pending[(size_t) --pendingCount] = nullptr;
        }
    }

    // Audio thread: the old voice has faded out and goes back.
    void retireOld() noexcept
    {
        if (old.loop == nullptr || giveBack (old.loop))
        {
            old = {};
            oldDone = false;
        }
    }

    // Audio thread: the clear has faded out, both voices go back. The clear ends when the player is empty.
    void finishClear() noexcept
    {
        if (old.loop != nullptr && giveBack (old.loop)) { old = {}; oldDone = false; }
        if (cur.loop != nullptr && giveBack (cur.loop)) cur = {};
        if (cur.loop == nullptr && old.loop == nullptr)
        {
            clearing = false;
            xfade = fadeLength;
        }
    }

    // Audio thread: takes the waiting loop when no cross fade runs, no clear runs and the array has room for the loop
    // that will be given back later. A loop at a wrong rate goes straight back.
    void takeWaiting() noexcept
    {
        if (clearing || old.loop != nullptr || xfade < fadeLength || pendingCount >= pendingPlaces)
            return;
        if (waiting.load (std::memory_order_relaxed) == nullptr)
            return;
        playing.store (true, std::memory_order_release);      // no gap for loaded() between slot and voice
        Loop* next = waiting.exchange (nullptr, std::memory_order_acq_rel);
        if (next == nullptr)
            return;
        if (! fits (next))
        {
            giveBack (next);                                    // always succeeds: the array has room
            return;
        }
        old = cur;
        oldDone = false;
        cur = { next, 0 };
        xfade = 0;
    }

    // Shared between threads
    std::atomic<Loop*> waiting { nullptr };     // loader writes, audio takes
    std::atomic<Loop*> retired { nullptr };     // audio writes, loader takes
    std::atomic<unsigned> clearEpoch { 0 };     // number of clears, loader writes, audio reads
    std::atomic<bool> playing { false };        // audio writes, any thread reads
    std::atomic<float> position01 { 0.0f };     // audio writes, any thread reads

    static_assert (std::atomic<Loop*>::is_always_lock_free, "the handover must not lock");
    static_assert (std::atomic<unsigned>::is_always_lock_free, "the clear epoch must not lock");
    static_assert (std::atomic<bool>::is_always_lock_free, "the flags must not lock");
    static_assert (std::atomic<float>::is_always_lock_free, "the position must not lock");

    // Loader thread only
    std::array<Loop*, 4> stash {};              // waiting loops taken by clear, collect returns the last one first
    int stashCount = 0;
    unsigned epochOfLoader = 0;                 // the loader's copy of clearEpoch, stamped into offered loops

    // Audio thread only (prepare touches them while process does not run)
    unsigned epochOfAudio = 0;                  // the last clearEpoch the audio thread acted on
    double rate = 48000.0;
    int64_t fadeLength = (int64_t) (fadeSeconds * 48000.0);
    Voice cur, old;                             // playing voice, voice fading out
    bool oldDone = false;                       // old has faded out and waits for a place to go back
    int64_t xfade = (int64_t) (fadeSeconds * 48000.0);   // samples into the cross fade, fadeLength when none runs
    int64_t onCount = 0;                        // samples into the on ramp, 0 silent, fadeLength full
    bool clearing = false;
    std::array<Loop*, pendingPlaces> pending {};
    int pendingCount = 0;
};

} // namespace pad
