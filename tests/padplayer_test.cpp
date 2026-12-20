// Test of the player of the sound surface:
// c++ -O2 -std=c++20 -Wall -Wextra tests/padplayer_test.cpp -o build/padplayer_test && ./build/padplayer_test
// Fade in, seamless looping, equal power cross fade, off and on, wrong rate, clear, pressure on the give back slot,
// independence of the block size, position, and time. The loops are built by hand.
// Lets test 14e call clear and offer inside process, between reading the clear epoch and taking the waiting loop:
// the window of the race between the loader thread and the audio thread, hit deterministically.
static void (*windowHook) () = nullptr;
#define PADPLAYER_WINDOW_HOOK do { if (windowHook != nullptr) { auto* h = windowHook; windowHook = nullptr; h(); } } while (false)
#include "../Source/PadPlayer.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <atomic>
#include <random>
#include <thread>
#include <vector>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what); if (! ok) ++fails; }

constexpr double rate = 48000.0;
constexpr int sr = 48000;
constexpr double twoPi = 6.283185307179586;

pad::Loop* constantLoop (int length, float value, double loopRate = rate)
{
    auto* l = new pad::Loop;
    l->left.assign ((size_t) length, value);
    l->right.assign ((size_t) length, value);
    l->sampleRate = loopRate;
    return l;
}

pad::Loop* noiseLoop (int length, double rms, unsigned seed)
{
    auto* l = new pad::Loop;
    l->left.resize ((size_t) length);
    l->right.resize ((size_t) length);
    std::mt19937 gen (seed);
    std::normal_distribution<double> dist (0.0, 1.0);
    std::vector<double> a ((size_t) length), b ((size_t) length);
    double sa = 0.0, sb = 0.0;
    for (int i = 0; i < length; ++i) { a[(size_t) i] = dist (gen); b[(size_t) i] = dist (gen); sa += a[(size_t) i] * a[(size_t) i]; sb += b[(size_t) i] * b[(size_t) i]; }
    const double ka = rms / std::sqrt (sa / length), kb = rms / std::sqrt (sb / length);
    for (int i = 0; i < length; ++i) { l->left[(size_t) i] = (float) (a[(size_t) i] * ka); l->right[(size_t) i] = (float) (b[(size_t) i] * kb); }
    l->sampleRate = rate;
    return l;
}

// Plays numSamples in blocks of blockSize and appends the output. Returns true when any block reported sound.
bool run (pad::Player& p, int numSamples, int blockSize, bool on, std::vector<float>& outL, std::vector<float>& outR)
{
    std::vector<float> l ((size_t) blockSize), r ((size_t) blockSize);
    bool any = false;
    for (int done = 0; done < numSamples; done += blockSize)
    {
        const int n = std::min (blockSize, numSamples - done);
        std::fill (l.begin(), l.end(), 1.0f);
        std::fill (r.begin(), r.end(), 1.0f);
        any = p.process (l.data(), r.data(), n, on) || any;
        outL.insert (outL.end(), l.begin(), l.begin() + n);
        outR.insert (outR.end(), r.begin(), r.begin() + n);
    }
    return any;
}

bool run (pad::Player& p, int numSamples, int blockSize = 256, bool on = true)
{
    std::vector<float> l, r;
    return run (p, numSamples, blockSize, on, l, r);
}

double largestStep (const std::vector<float>& x, size_t from = 1)
{
    double m = 0.0;
    for (size_t i = std::max<size_t> (from, 1); i < x.size(); ++i)
        m = std::max (m, (double) std::fabs (x[i] - x[i - 1]));
    return m;
}

// Deletes everything the player gives back now, returns the number of loops.
int drain (pad::Player& p)
{
    int n = 0;
    while (pad::Loop* l = p.collect()) { delete l; ++n; }
    return n;
}

const int fadeSamples = (int) (pad::Player::fadeSeconds * rate);

// Clears and processes until everything is back, collecting after every block. Returns the number of loops.
int clearAll (pad::Player& p, int blockSize = 256)
{
    p.clear();
    int n = 0;
    for (int done = 0; done < fadeSamples + sr; done += blockSize)
    {
        n += drain (p);
        run (p, blockSize, blockSize);
    }
    return n + drain (p);
}
} // namespace

int main()
{
    // 1. No loop: zeros and false, the buffers are overwritten
    {
        pad::Player p;
        p.prepare (rate);
        std::vector<float> l (512, 1.0f), r (512, 1.0f);
        const bool sound = p.process (l.data(), r.data(), 512, true);
        bool zeros = true;
        for (int i = 0; i < 512; ++i) zeros = zeros && l[(size_t) i] == 0.0f && r[(size_t) i] == 0.0f;
        check (! sound && zeros, "1  ohne Loop: process liefert false und schreibt Nullen");
        std::vector<float> one (4, 1.0f);
        const bool zero = p.process (one.data(), one.data(), 0, true);
        check (! zero && one[0] == 1.0f, "1  numSamples 0 tut nichts");
        check (! p.loaded() && p.position() == 0.0f, "1  ohne Loop: loaded false, position 0");
    }

    // 2. Fade in
    {
        pad::Player p;
        p.prepare (rate);
        p.offer (constantLoop (sr, 0.5f));
        std::vector<float> l, r;
        run (p, fadeSamples + sr / 5, 256, true, l, r);
        const float at01 = l[(size_t) (sr / 10)];
        const float atEnd = l[(size_t) (fadeSamples + sr / 10)];
        std::printf ("     nach 0,1 s %.5f, nach %.1f s %.7f, groesster Schritt %.3e (Grenze %.3e)\n",
                     at01, pad::Player::fadeSeconds + 0.1, atEnd, largestStep (l), 0.5 / (0.1 * rate));
        check (at01 < 0.05f && r[(size_t) (sr / 10)] == at01, "2  nach 0,1 s unter 0,05");
        check (std::fabs (atEnd - 0.5f) < 1.0e-4f && r[(size_t) (fadeSamples + sr / 10)] == atEnd, "2  nach fadeSeconds + 0,1 s bei 0,5 auf 1e-4");
        check (largestStep (l) < 0.5 / (0.1 * rate) && largestStep (r) < 0.5 / (0.1 * rate), "2  groesster Schritt unter 0,5 / (0,1 * 48000)");
        check (l[0] == 0.0f, "2  der erste Wert ist 0");
        check (std::fabs (at01 - 0.5 * std::sin (1.5707963267948966 * (sr / 10) / (double) fadeSamples)) < 1.0e-6,
               "2  Einblenden genau nach sin (x * pi / 2), ohne zweite Rampe");
        delete p.collect();
    }

    // 3. Looping
    {
        const int L = 12000;
        pad::Player p;
        p.prepare (rate);
        auto* loop = new pad::Loop;
        loop->left.resize ((size_t) L);
        loop->right.resize ((size_t) L);
        for (int n = 0; n < L; ++n) { loop->left[(size_t) n] = (float) n / (float) L; loop->right[(size_t) n] = 1.0f - (float) n / (float) L; }
        p.offer (loop);
        run (p, fadeSamples + 1000, 256);
        std::vector<float> l, r;
        run (p, L * 7 / 2, 256, true, l, r);
        bool same = true, inRange = true, isRamp = true;
        for (size_t n = 0; n + (size_t) L < l.size(); ++n)
            same = same && l[n] == l[n + (size_t) L] && r[n] == r[n + (size_t) L];
        for (size_t n = 0; n < l.size(); ++n)
        {
            inRange = inRange && l[n] >= 0.0f && l[n] <= 1.0f && r[n] >= 0.0f && r[n] <= 1.0f;
            // Each output sample is one sample of the loop (no interpolation): n / L for a whole number n
            const float k = l[n] * (float) L;
            isRamp = isRamp && std::fabs (k - std::round (k)) < 0.01f;
        }
        check (same, "3  out[n] == out[n + L] exakt ueber 3,5 Looplaengen");
        check (inRange, "3  Ausgang bleibt in 0 .. 1");
        check (isRamp, "3  Rampe ohne Interpolation, Sprung nur an der Naht");
        delete p.collect();
        drain (p);
    }

    // 4. Cross fade
    {
        pad::Player p;
        p.prepare (rate);
        pad::Loop* a = noiseLoop (4 * sr, 0.1, 1);
        pad::Loop* b = noiseLoop (5 * sr, 0.1, 2);
        p.offer (a);
        run (p, fadeSamples + sr, 256);
        p.offer (b);
        std::vector<float> l, r;
        // Blocks of 256 with the offer at a block boundary: b starts with the first sample of the next block
        run (p, fadeSamples, 256, true, l, r);
        double worst = 0.0;
        const int win = sr / 10;
        for (int w = 0; w + win <= fadeSamples; w += win)
        {
            double sl = 0.0, sr2 = 0.0;
            for (int i = w; i < w + win; ++i) { sl += (double) l[(size_t) i] * l[(size_t) i]; sr2 += (double) r[(size_t) i] * r[(size_t) i]; }
            const double dl = 20.0 * std::log10 (std::sqrt (sl / win) / 0.1);
            const double dr = 20.0 * std::log10 (std::sqrt (sr2 / win) / 0.1);
            worst = std::max ({ worst, std::fabs (dl), std::fabs (dr) });
        }
        std::printf ("     groesste Abweichung des RMS in 100 ms waehrend der Ueberblendung: %.3f dB\n", worst);
        check (worst < 1.0, "4  RMS waehrend der Ueberblendung innerhalb 1 dB von 0,1");
        pad::Loop* back = nullptr;
        std::vector<float> l2, r2;
        run (p, sr, 256, true, l2, r2);
        back = p.collect();
        bool equal = true;
        for (int i = 0; i < sr; ++i)
        {
            const size_t k = (size_t) ((fadeSamples + i) % b->length());
            equal = equal && l2[(size_t) i] == b->left[k] && r2[(size_t) i] == b->right[k];
        }
        check (equal, "4  danach exakt der zweite Loop");
        check (back == a, "4  collect liefert den ersten Loop");
        delete back;
        check (p.collect() == nullptr, "4  danach nichts mehr");
        check (clearAll (p) == 1 && pad::Loop::alive() == 0, "4  clear gibt den zweiten zurueck, kein Loop mehr am Leben");
    }

    // 5. A third loop replaces the waiting one
    {
        pad::Player p;
        p.prepare (rate);
        pad::Loop* a = constantLoop (sr, 0.1f);
        pad::Loop* b = constantLoop (sr, 0.2f);
        pad::Loop* c = constantLoop (sr, 0.3f);
        check (p.offer (a) == nullptr, "5  erstes offer gibt nullptr");
        run (p, sr);
        check (p.offer (b) == nullptr, "5  zweites offer wartet, gibt nullptr");
        pad::Loop* returned = p.offer (c);
        check (returned == b, "5  drittes offer gibt den wartenden zurueck");
        delete returned;
        run (p, 2 * fadeSamples + sr);
        std::vector<float> l, r;
        run (p, 4800, 256, true, l, r);
        check (l.front() == 0.3f && l.back() == 0.3f, "5  danach spielt der dritte");
        check (p.collect() == a, "5  der erste kommt zurueck");
        delete a;
        clearAll (p);
        check (pad::Loop::alive() == 0, "5  kein Loop mehr am Leben");
    }

    // 6. Off and on
    {
        pad::Player p;
        p.prepare (rate);
        auto* sine = new pad::Loop;
        sine->left.resize ((size_t) sr);
        sine->right.resize ((size_t) sr);
        for (int n = 0; n < sr; ++n)
        {
            sine->left[(size_t) n] = (float) (0.5 * std::sin (twoPi * 220.0 * n / rate));
            sine->right[(size_t) n] = (float) (0.5 * std::cos (twoPi * 220.0 * n / rate));
        }
        double sineStep = 0.0;
        for (int n = 0; n < sr; ++n)
        {
            const size_t m = (size_t) ((n + 1) % sr);
            sineStep = std::max ({ sineStep, (double) std::fabs (sine->left[m] - sine->left[(size_t) n]),
                                   (double) std::fabs (sine->right[m] - sine->right[(size_t) n]) });
        }
        p.offer (sine);
        run (p, fadeSamples + sr);
        std::vector<float> l, r;
        run (p, fadeSamples + sr / 10, 256, false, l, r);
        std::vector<float> l2, r2;
        const bool sound = run (p, sr, 256, false, l2, r2);
        bool zeros = true;
        for (size_t i = 0; i < l2.size(); ++i) zeros = zeros && l2[i] == 0.0f && r2[i] == 0.0f;
        check (zeros && ! sound, "6  aus: nach fadeSeconds + 0,1 s exakt Nullen, process liefert false");
        check (l.back() == 0.0f, "6  aus: schon nach fadeSeconds + 0,1 s still");
        const float posOff = p.position();
        run (p, sr, 256, false);
        check (p.position() == posOff, "6  aus: die Position steht");
        std::vector<float> l3, r3;
        run (p, fadeSamples + sr, 256, true, l3, r3);
        float peak = 0.0f;
        for (size_t i = l3.size() - (size_t) sr; i < l3.size(); ++i) peak = std::max (peak, std::fabs (l3[i]));
        check (std::fabs (peak - 0.5f) < 1.0e-3f, "6  an: kommt wieder auf 0,5");

        std::vector<float> lt, rt;
        for (int k = 0; k < 20; ++k)
            run (p, sr / 2, 480, (k % 2) == 1, lt, rt);
        // Include the seam to the part before
        std::vector<float> lj (l3.end() - 1, l3.end()), rj (r3.end() - 1, r3.end());
        lj.insert (lj.end(), lt.begin(), lt.end());
        rj.insert (rj.end(), rt.begin(), rt.end());
        const double step = std::max (largestStep (lj), largestStep (rj));
        std::printf ("     Umschalten alle 0,5 s: groesster Schritt %.6f, Sinus selbst %.6f (Faktor %.3f)\n", step, sineStep, step / sineStep);
        check (step <= 1.2 * sineStep, "6  Umschalten alle 0,5 s ueber 10 s: groesster Schritt hoechstens 1,2 mal der des Sinus");
        clearAll (p);
        check (pad::Loop::alive() == 0, "6  kein Loop mehr am Leben");
    }

    // 7. Wrong rate
    {
        pad::Player p;
        p.prepare (rate);
        pad::Loop* w = constantLoop (sr, 0.5f, 44100.0);
        p.offer (w);
        std::vector<float> l, r;
        const bool sound = run (p, fadeSamples, 256, true, l, r);
        bool zeros = true;
        for (float v : l) zeros = zeros && v == 0.0f;
        check (! sound && zeros, "7  Loop mit 44100 Hz bei 48000 Hz wird nie gespielt");
        check (p.collect() == w, "7  er kommt ueber collect zurueck");
        delete w;
        check (! p.loaded(), "7  danach nichts geladen");
        pad::Loop* near = constantLoop (sr, 0.5f, 48000.4);
        p.offer (near);
        run (p, fadeSamples + sr, 256, true, l, r);
        check (l.back() == 0.5f, "7  0,4 Hz daneben wird gespielt");
        clearAll (p);
        check (pad::Loop::alive() == 0, "7  kein Loop mehr am Leben");
    }

    // 8. clear
    {
        pad::Player p;
        p.prepare (rate);
        pad::Loop* a = noiseLoop (2 * sr, 0.1, 3);
        pad::Loop* b = noiseLoop (2 * sr, 0.1, 4);
        pad::Loop* c = constantLoop (sr, 0.25f);
        p.offer (a);
        run (p, fadeSamples + sr);
        p.offer (b);
        run (p, sr);                              // b fades in, a fades out
        p.offer (c);                              // waits
        p.clear();
        std::vector<float> l, r;
        run (p, fadeSamples + sr / 10, 256, true, l, r);
        std::vector<float> l2, r2;
        const bool sound = run (p, sr, 256, true, l2, r2);
        bool zeros = true;
        for (size_t i = 0; i < l2.size(); ++i) zeros = zeros && l2[i] == 0.0f && r2[i] == 0.0f;
        check (zeros && ! sound, "8  clear: danach exakt Nullen");
        int back = 0;
        bool seenA = false, seenB = false, seenC = false;
        for (int k = 0; k < 4; ++k)               // the audio thread hands one loop per block to the slot
        {
            while (pad::Loop* x = p.collect()) { seenA = seenA || x == a; seenB = seenB || x == b; seenC = seenC || x == c; delete x; ++back; }
            run (p, 256);
        }
        check (back == 3 && seenA && seenB && seenC, "8  beide Stimmen und der wartende kommen zurueck");
        check (! p.loaded() && pad::Loop::alive() == 0, "8  loaded ist false, kein Loop mehr am Leben");
        p.offer (constantLoop (sr, 0.5f));
        check (p.loaded(), "8  neues offer: loaded");
        run (p, fadeSamples + sr, 256, true, l, r);
        check (l.back() == 0.5f, "8  neues offer spielt wieder");
        clearAll (p);
        check (pad::Loop::alive() == 0, "8  kein Loop mehr am Leben");
    }

    // 9. Slot pressure
    {
        pad::Player p;
        p.prepare (rate);
        bool finite = true;
        int deleted = 0;
        const int block = sr / 5;
        std::vector<float> l, r;
        for (int k = 0; k < 12; ++k)
        {
            if (pad::Loop* old = p.offer (noiseLoop (sr / 2, 0.1, 100 + (unsigned) k))) { delete old; ++deleted; }
            l.clear(); r.clear();
            run (p, block, block, true, l, r);
            for (float v : l) finite = finite && std::isfinite (v);
        }
        int quiet = 0, collected = 0;
        while (quiet < 50)
        {
            l.clear(); r.clear();
            run (p, block, block, true, l, r);
            for (float v : l) finite = finite && std::isfinite (v);
            const int n = drain (p);
            collected += n;
            quiet = n > 0 ? 0 : quiet + 1;
        }
        std::printf ("     12 Loops: %d von offer zurueck, %d von collect, %d noch am Leben\n", deleted, collected, pad::Loop::alive().load());
        check (pad::Loop::alive() == 1 && p.loaded(), "9  ohne collect: danach hat der Player noch genau einen Loop");
        p.clear();
        run (p, 4 * sr, block);
        collected += drain (p);
        check (pad::Loop::alive() == 0 && deleted + collected == 12, "9  nach clear: alle 12 zurueck, keiner mehr am Leben");
        check (finite, "9  Ausgang endlich");

        // Array full: loops at the wrong rate are given back at once, the slot and the 4 places fill up
        for (int k = 0; k < 8; ++k)
        {
            if (pad::Loop* old = p.offer (constantLoop (1000, 0.5f, 44100.0))) delete old;
            run (p, 960, 960);
        }
        check (pad::Loop::alive() == 6 && p.loaded(), "9  voll: 1 im Slot, 4 im Feld, 1 wartet, der Rest kam von offer zurueck");
        int got = 0;
        for (int k = 0; k < 20; ++k) { got += drain (p); run (p, 960, 960); }
        check (got == 6 && pad::Loop::alive() == 0 && ! p.loaded(), "9  voll: alle sechs kommen in Folge zurueck");
    }

    // 10. Block sizes
    {
        auto scenario = [] (int block, std::vector<float>& l, std::vector<float>& r)
        {
            pad::Player p;
            p.prepare (rate);
            p.offer (noiseLoop (3 * sr, 0.1, 7));
            const int first = 192 * 1024;            // 4.096 s, a common block boundary
            run (p, first, block, true, l, r);
            p.offer (noiseLoop (2 * sr + 17, 0.1, 8));
            run (p, first, block, true, l, r);
            clearAll (p, block);
        };
        std::vector<float> l1, r1, l64, r64, l1024, r1024;
        scenario (1, l1, r1);
        scenario (64, l64, r64);
        scenario (1024, l1024, r1024);
        const bool equal = l1 == l64 && r1 == r64 && l1 == l1024 && r1 == r1024;
        check (equal && ! l1.empty(), "10 Bloecke von 1, 64 und 1024 Samples: bitgleich");
        check (pad::Loop::alive() == 0, "10 kein Loop mehr am Leben");
    }

    // 11. position and loaded
    {
        pad::Player p;
        p.prepare (rate);
        check (! p.loaded(), "11 vor dem offer: nicht geladen");
        p.offer (constantLoop (sr, 0.5f));
        check (p.loaded(), "11 loaded ab dem offer");
        bool inRange = true;
        int wraps = 0;
        float last = 0.0f, lo = 1.0f, hi = 0.0f;
        for (int k = 0; k < 3 * sr / 256; ++k)
        {
            run (p, 256);
            const float pos = p.position();
            inRange = inRange && pos >= 0.0f && pos < 1.0f;
            if (pos < last) ++wraps;
            lo = std::min (lo, pos); hi = std::max (hi, pos);
            last = pos;
            if (! p.loaded()) inRange = false;
        }
        std::printf ("     Position von %.4f bis %.4f, %d mal umgebrochen in 3 s\n", lo, hi, wraps);
        check (inRange && lo < 0.01f && hi > 0.99f, "11 position laeuft von 0 bis 1 und bleibt unter 1");
        check (wraps == 2 || wraps == 3, "11 position bricht einmal je Loop um");
        clearAll (p);
    }

    // 12. Time
    {
        pad::Player p;
        p.prepare (rate);
        p.offer (noiseLoop (10 * sr, 0.1, 9));
        std::vector<float> l (256), r (256);
        pad::Loop* second = noiseLoop (10 * sr, 0.1, 10);
        double sum = 0.0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < 60 * sr / 256; ++k)
        {
            if (k == 20 * sr / 256) { if (pad::Loop* old = p.offer (second)) delete old; }
            p.process (l.data(), r.data(), 256, true);
            sum += l[0];
        }
        const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        std::printf ("     60 s Stereo in %.4f s, %.2f ns je Sample (Pruefsumme %.3f)\n", s, s * 1.0e9 / (60.0 * rate), sum);
        check (s < 0.2, "12 60 s Stereo in Bloecken von 256 unter 0,2 s");
        clearAll (p);
        check (pad::Loop::alive() == 0, "12 kein Loop mehr am Leben");
    }

    // 13. reset and a change of rate (not in the brief, they are part of the interface)
    {
        pad::Player p;
        p.prepare (rate);
        p.offer (constantLoop (sr, 0.5f));
        run (p, fadeSamples + sr);
        p.reset();
        std::vector<float> l, r;
        run (p, fadeSamples + sr / 10, 256, true, l, r);
        std::printf ("     nach reset: erster Wert %.3e, groesster Schritt %.3e\n", l[0], largestStep (l));
        check (l[0] < 1.0e-6f && largestStep (l) < 0.5 / (0.1 * rate) && l.back() == 0.5f, "13 reset: beginnt still und blendet ohne Sprung ein");
        check (p.collect() == nullptr && p.loaded(), "13 reset: der Loop bleibt");
        p.prepare (96000.0);
        std::vector<float> l2, r2;
        bool silent = ! run (p, 2048, 256, true, l2, r2);
        for (float v : l2) silent = silent && v == 0.0f;
        int back = 0;
        for (int k = 0; k < 4; ++k) { back += drain (p); run (p, 256); }
        check (silent && back == 1 && ! p.loaded() && pad::Loop::alive() == 0, "13 neue Rate: der Loop von 48 kHz verstummt und kommt zurueck");
    }

    // 14. clear against offer, single threaded: a loop offered after a clear is played, only older loops come back
    {
        // Plays until the last block is exactly `value` in both channels (at most `seconds`), collecting after every
        // block. Returns true when reached; sets `leaked` when `keep` comes back on the way.
        auto playsUntil = [] (pad::Player& p, float value, const pad::Loop* keep, double seconds,
                              std::vector<pad::Loop*>& back, bool& leaked)
        {
            std::vector<float> l, r;
            for (int done = 0; done < (int) (seconds * rate); done += 256)
            {
                while (pad::Loop* x = p.collect()) { if (x == keep) leaked = true; back.push_back (x); }
                l.clear(); r.clear();
                run (p, 256, 256, true, l, r);
                bool all = true;
                for (size_t i = 0; i < l.size(); ++i) all = all && l[i] == value && r[i] == value;
                if (all) return true;
            }
            return false;
        };
        auto contains = [] (const std::vector<pad::Loop*>& v, const pad::Loop* x) { return std::find (v.begin(), v.end(), x) != v.end(); };

        // a) one loop playing, then clear and offer between two blocks
        {
            pad::Player p;
            p.prepare (rate);
            pad::Loop* a = constantLoop (sr, 0.25f);
            pad::Loop* w2 = constantLoop (sr, 0.375f);
            p.offer (a);
            run (p, fadeSamples + sr);
            p.clear();
            p.offer (w2);
            std::vector<pad::Loop*> back;
            bool leaked = false;
            const bool plays = playsUntil (p, 0.375f, w2, 10.0, back, leaked);
            run (p, 256);
            while (pad::Loop* x = p.collect()) { if (x == w2) leaked = true; back.push_back (x); }
            check (plays && ! leaked && p.loaded(), "14a clear, dann offer: der neue Loop spielt und bleibt");
            check (back.size() == 1 && back[0] == a, "14a nur der alte Loop kommt zurueck");
            for (auto* x : back) delete x;
            const int n = clearAll (p);
            check (n == 1 && pad::Loop::alive() == 0, "14a erst ein spaeteres clear gibt den neuen zurueck");
        }
        // b) during a cross fade (both voices from before the clear)
        {
            pad::Player p;
            p.prepare (rate);
            pad::Loop* a = noiseLoop (sr, 0.1, 21);
            pad::Loop* b = noiseLoop (sr, 0.1, 22);
            pad::Loop* w2 = constantLoop (sr, 0.375f);
            p.offer (a);
            run (p, fadeSamples + sr);
            p.offer (b);
            run (p, sr);
            p.clear();
            p.offer (w2);
            std::vector<pad::Loop*> back;
            bool leaked = false;
            const bool plays = playsUntil (p, 0.375f, w2, 10.0, back, leaked);
            for (int k = 0; k < 4; ++k) { while (pad::Loop* x = p.collect()) { if (x == w2) leaked = true; back.push_back (x); } run (p, 256); }
            check (plays && ! leaked, "14b clear und offer waehrend der Ueberblendung: der neue spielt");
            check (back.size() == 2 && contains (back, a) && contains (back, b), "14b beide alten Stimmen kommen zurueck");
            for (auto* x : back) delete x;
            check (clearAll (p) == 1 && pad::Loop::alive() == 0, "14b ein spaeteres clear gibt den neuen zurueck");
        }
        // c) two clears in a row, each followed by an offer: the first new one is replaced, the last one plays
        {
            pad::Player p;
            p.prepare (rate);
            pad::Loop* a = constantLoop (sr, 0.25f);
            pad::Loop* w2 = constantLoop (sr, 0.375f);
            pad::Loop* w3 = constantLoop (sr, 0.125f);
            p.offer (a);
            run (p, fadeSamples + sr);
            p.clear();
            p.offer (w2);
            p.clear();
            p.offer (w3);
            std::vector<pad::Loop*> back;
            bool leaked = false;
            const bool plays = playsUntil (p, 0.125f, w3, 10.0, back, leaked);
            for (int k = 0; k < 4; ++k) { while (pad::Loop* x = p.collect()) { if (x == w3) leaked = true; back.push_back (x); } run (p, 256); }
            check (plays && ! leaked, "14c zweimal clear und offer: der letzte spielt");
            check (back.size() == 2 && contains (back, a) && contains (back, w2), "14c der alte und der ersetzte kommen zurueck");
            for (auto* x : back) delete x;
            check (clearAll (p) == 1 && pad::Loop::alive() == 0, "14c ein spaeteres clear gibt den letzten zurueck");
        }
        // d) clear and offer while switched off and silent: the old loop goes back without waiting for on
        {
            pad::Player p;
            p.prepare (rate);
            pad::Loop* a = constantLoop (sr, 0.25f);
            pad::Loop* w2 = constantLoop (sr, 0.375f);
            p.offer (a);
            run (p, fadeSamples + sr);
            run (p, fadeSamples + sr, 256, false);
            p.clear();
            p.offer (w2);
            std::vector<pad::Loop*> back;
            for (int k = 0; k < 8; ++k) { run (p, 256, 256, false); while (pad::Loop* x = p.collect()) back.push_back (x); }
            check (back.size() == 1 && back[0] == a, "14d aus: der alte kommt ohne Einschalten zurueck");
            bool leaked = false;
            const bool plays = playsUntil (p, 0.375f, w2, 10.0, back, leaked);
            check (plays && ! leaked, "14d wieder an: der neue spielt");
            for (auto* x : back) delete x;
            check (clearAll (p) == 1 && pad::Loop::alive() == 0, "14d kein Loop mehr am Leben");
        }
        // e) inside the window: the audio thread has read the epoch, then clear and offer happen, then it takes W2
        {
            static pad::Player* hp = nullptr;
            static pad::Loop* hw = nullptr;
            pad::Player p;
            p.prepare (rate);
            pad::Loop* a = constantLoop (sr, 0.25f);
            pad::Loop* w2 = constantLoop (sr, 0.375f);
            p.offer (a);
            run (p, fadeSamples + sr);
            hp = &p;
            hw = w2;
            windowHook = [] { hp->clear(); hp->offer (hw); };
            std::vector<float> l, r;
            run (p, 256, 256, true, l, r);
            const bool hookRan = windowHook == nullptr;
            std::vector<pad::Loop*> back;
            bool leaked = false;
            const bool plays = playsUntil (p, 0.375f, w2, 10.0, back, leaked);
            for (int k = 0; k < 4; ++k) { while (pad::Loop* x = p.collect()) { if (x == w2) leaked = true; back.push_back (x); } run (p, 256); }
            check (hookRan && plays && ! leaked && p.loaded(), "14e im Fenster: der neue Loop spielt und bleibt");
            check (back.size() == 1 && back[0] == a, "14e im Fenster: nur der alte kommt zurueck");
            for (auto* x : back) delete x;
            check (clearAll (p) == 1 && pad::Loop::alive() == 0, "14e ein spaeteres clear gibt den neuen zurueck");
        }
    }

    // 15. Two threads: a loader offers, collects and clears at random while the audio thread processes blocks of 64
    {
        pad::Player p;
        p.prepare (rate);
        std::atomic<bool> loaderDone { false };
        std::atomic<int> offers { 0 }, clears { 0 }, collected { 0 };
        pad::Loop* finalLoop = constantLoop (2000, 0.375f);
        std::thread loader ([&]
        {
            std::mt19937 gen (1234);
            std::uniform_int_distribution<int> what (0, 9), sleepUs (0, 2000), len (500, 6000);
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds (3);
            unsigned seed = 1000;
            while (std::chrono::steady_clock::now() < end)
            {
                const int w = what (gen);
                if (w < 5)
                {
                    pad::Loop* l = w == 0 ? constantLoop (len (gen), 0.5f, 44100.0) : noiseLoop (len (gen), 0.1, seed++);
                    if (pad::Loop* old = p.offer (l)) delete old;
                    ++offers;
                }
                else if (w < 9)
                {
                    while (pad::Loop* x = p.collect()) { delete x; ++collected; }
                }
                else
                {
                    p.clear();
                    ++clears;
                    if (what (gen) < 5) { if (pad::Loop* old = p.offer (noiseLoop (len (gen), 0.1, seed++))) delete old; ++offers; }
                }
                std::this_thread::sleep_for (std::chrono::microseconds (sleepUs (gen)));
            }
            // The last two operations without a pause: this offer must play
            p.clear();
            if (pad::Loop* old = p.offer (finalLoop)) delete old;
            loaderDone.store (true);
        });
        std::vector<float> l (64), r (64);
        bool finite = true;
        long blocks = 0;
        while (! loaderDone.load())
        {
            p.process (l.data(), r.data(), 64, true);
            for (int i = 0; i < 64; ++i) finite = finite && std::isfinite (l[(size_t) i]) && std::isfinite (r[(size_t) i]);
            ++blocks;
        }
        loader.join();
        // From here the main thread is the loader thread
        bool leaked = false, plays = false;
        for (int done = 0; done < 10 * sr && ! plays; done += 64)
        {
            while (pad::Loop* x = p.collect()) { if (x == finalLoop) leaked = true; else delete x; }
            p.process (l.data(), r.data(), 64, true);
            bool all = true;
            for (int i = 0; i < 64; ++i) { all = all && l[(size_t) i] == 0.375f && r[(size_t) i] == 0.375f; finite = finite && std::isfinite (l[(size_t) i]); }
            plays = all;
        }
        std::printf ("     %d offer, %d clear, %d von collect, %ld Bloecke zu 64 im Audio-Thread\n", offers.load(), clears.load(), collected.load(), blocks);
        check (plays && ! leaked, "15 das letzte offer nach einem clear spielt");
        int back = 0;
        p.clear();
        for (int done = 0; done < 4 * sr; done += 64)
        {
            while (pad::Loop* x = p.collect()) { delete x; ++back; }
            p.process (l.data(), r.data(), 64, true);
        }
        while (pad::Loop* x = p.collect()) { delete x; ++back; }
        check (back >= 1 && pad::Loop::alive() == 0 && ! p.loaded(), "15 nach clear und 4 s: kein Loop mehr am Leben");
        check (finite, "15 Ausgang die ganze Zeit endlich");
        check (blocks > 1000, "15 der Audio-Thread lief waehrenddessen");
    }

    // 16. The count of loops in flight, kept as PadSource keeps it (offer +1, collect -1, minus what clear deleted
    //     itself): six offers each followed by a clear without collect fill the stash of four, the fifth and sixth
    //     waiting loops are deleted by clear. After everything has come back the count is 0, not 2.
    {
        pad::Player p;
        p.prepare (rate);
        int outstanding = 0, deletedByClear = 0;
        for (int i = 0; i < 6; ++i)
        {
            ++outstanding;
            if (pad::Loop* back = p.offer (constantLoop (sr, 0.1f * (float) (i + 1)))) { delete back; --outstanding; }
            const int deleted = p.clear();
            deletedByClear += deleted;
            outstanding -= deleted;
        }
        for (int k = 0; k < 40; ++k)
        {
            while (pad::Loop* x = p.collect()) { delete x; --outstanding; }
            run (p, 256);
        }
        while (pad::Loop* x = p.collect()) { delete x; --outstanding; }
        char line[200];
        std::snprintf (line, sizeof line, "16 clear mit vollem Zwischenlager: %d Loops von clear geloescht, Zaehler danach %d (0), keiner mehr am Leben",
                       deletedByClear, outstanding);
        check (deletedByClear == 2 && outstanding == 0 && pad::Loop::alive() == 0, line);
    }

    std::printf ("%s: %d Fehler\n", fails ? "FEHLER" : "Alles bestanden", fails);
    return fails ? 1 : 0;
}
