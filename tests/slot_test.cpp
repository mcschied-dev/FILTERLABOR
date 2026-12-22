// Test of the filter slot (Source/FilterSlot.h): one filter channel for every cell of the matrix, with fades.
//   cmake --build build/filter --target slot_test && ./build/filter/slot_test
//
// Measured at 192 kHz (48 kHz times 4, the rate the filter really runs at). Gains are the amplitude of a settled
// sine, demodulated at its own frequency with a Hann window (as in tests/filtermodels_test.cpp).
#include "../Source/FilterSlot.h"
#include <algorithm>
#include <chrono>
#include <iterator>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <vector>

using namespace fmodel;

static const double PI = 3.14159265358979323846;
static const double FS = 192000.0;
static int fails = 0;

static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what);
    if (! ok) ++fails;
}

static double dB (double x) { return 20.0 * std::log10 (x + 1e-300); }

/** Deterministic noise from -1 to 1 (xorshift), the same on every platform. */
struct Noise
{
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    double next() noexcept
    {
        state ^= state << 13; state ^= state >> 7; state ^= state << 17;
        return (double) (state >> 11) * (1.0 / 9007199254740992.0) * 2.0 - 1.0;
    }
};

/** Amplitude of the fundamental at f behind step for an input sine of amplitude level, relative to level. */
template <class Step>
static double sineGain (Step&& step, double f, double fs, double level, double settle)
{
    const int skip = (int) (settle * fs);
    const int m = (int) (std::fmax (0.25, 20.0 / f) * fs);
    double re = 0.0, im = 0.0, wsum = 0.0;
    const double w = 2.0 * PI * f / fs;
    for (int i = 0; i < skip + m; ++i)
    {
        const double y = step (level * std::sin (w * i));
        if (i >= skip)
        {
            const int n = i - skip;
            const double win = 0.5 - 0.5 * std::cos (2.0 * PI * (n + 0.5) / m);
            re += win * y * std::cos (w * i);
            im += win * y * std::sin (w * i);
            wsum += win;
        }
    }
    return 2.0 * std::sqrt (re * re + im * im) / wsum / level;
}

/** A slot driven the way the callers will drive it: the legacy ladder gets x (1 + bass k), everything else x. */
struct Rig
{
    Slot slot;
    double fc = 1000.0, res = 0.5, sat = 1.0, bass = 0.5;

    explicit Rig (int iterations = 2)
    {
        slot.prepare (FS);
        slot.setIterations (iterations);
        slot.ladderFilter().setSaturation (sat);
    }
    void setSat (double s)  { sat = s; slot.ladderFilter().setSaturation (s); }
    double step (double x)
    {
        const double g = LadderFilter::coefficient (fc, FS);
        const double k = LadderFilter::maxFeedback (sat) * res;
        return slot.process (x * (1.0 + bass * k), x, g, k, res, sat, bass);
    }
};

static Cell allCells[64];
static int numCells = 0;

static const char* cellName (const Cell& c)
{
    static char buf[8][64];
    static int n = 0;
    char* b = buf[n++ & 7];
    std::snprintf (b, 64, "%s %s", modelName (c.model), displayResponse (c));
    return b;
}

/** Fade measurement of tests 4 and 5. dipDb: lowest RMS over 5 ms windows (1 ms apart) during the fade against the
    lower of the two steady RMS levels (100 ms). dipWindowDb: the same against the lowest 5 ms window of the steady
    parts, which removes the ripple of 5 ms windows over a slow waveform.
    Against the ideal crossfade: two warm reference slots fixed on a and on b run on the same input from the start,
    ideal = (1 - w) yA + w yB with the slot's smoothstep over the same number of samples.
      devDb:     largest |y - ideal| during the fade against the steady peak (largest |y| before and after)
      d2Ratio:   largest second difference |y[n] - 2 y[n-1] + y[n-2]| during the fade, slot against ideal
      levelDb:   lowest 5 ms level of the slot against the lowest 5 ms level of the ideal crossfade
    gainChanges: the fade stays within one core and the input gain changes (Linear and OTA cascade, low pass against
    another response, bass above 0), so the slot is not the ideal crossfade by construction (review 3.6). */
struct FadeResult { double stepRatio, dipDb, dipWindowDb, devDb, d2Ratio, levelDb; bool gainChanges; };

static double lowestWindow (const std::vector<double>& v)
{
    const int win = (int) (0.005 * FS), hop = (int) (0.001 * FS);
    double lowest = 1e300;
    for (size_t s = 0; s + (size_t) win <= v.size(); s += (size_t) hop)
    {
        double ss = 0.0;
        for (int i = 0; i < win; ++i)
            ss += v[s + (size_t) i] * v[s + (size_t) i];
        lowest = std::fmin (lowest, std::sqrt (ss / win));
    }
    return lowest;
}

static double rmsOf (const std::vector<double>& v)
{
    double ss = 0.0;
    for (double y : v) ss += y * y;
    return std::sqrt (ss / (double) v.size());
}

template <class Source>
static FadeResult measureFade (const Cell& a, const Cell& b, Source&& src, const char* sig, double fc = 1000.0, double res = 0.5)
{
    Rig rig, refA, refB;
    for (Rig* r : { &rig, &refA, &refB }) { r->fc = fc; r->res = res; }
    rig.slot.select (a.model, a.type, a.slope);
    refA.slot.select (a.model, a.type, a.slope);
    refB.slot.select (b.model, b.type, b.slope);
    // Warm the optical reference through its long release before comparing the two paths.
    const int settle = (int) ((a.model == lowPassGate || b.model == lowPassGate ? 3.2 : 0.6) * FS);
    const int steady = (int) (0.1 * FS);
    const int length = (int) std::lround (Slot::fadeSeconds * FS);
    const int warm = phaseRow (b.model) && (! phaseRow (a.model) || a.slope != b.slope)
                     ? (int) std::lround (PhaseChain::preRollSeconds * FS) : 0;
    std::vector<double> pre, fade, ideal, post;
    double prev = 0.0, prev2 = 0.0, iprev = 0.0, iprev2 = 0.0, stepBefore = 0.0, stepFade = 0.0, stepAfter = 0.0;
    double peak = 0.0, dev = 0.0, d2 = 0.0, id2 = 0.0;
    for (int i = 0; i < settle; ++i)
    {
        const double x = src();
        const double y = rig.step (x), ya = refA.step (x);
        refB.step (x);
        if (i >= settle - steady) { stepBefore = std::fmax (stepBefore, std::fabs (y - prev)); pre.push_back (y); peak = std::fmax (peak, std::fabs (y)); }
        prev2 = prev; prev = y;
        iprev2 = iprev; iprev = ya;
    }
    rig.slot.select (b.model, b.type, b.slope);
    int n = 0;
    while (rig.slot.fading())
    {
        const double x = src();
        const double y = rig.step (x), ya = refA.step (x), yb = refB.step (x);
        ++n;
        const double t = std::clamp ((double) (n - warm) / length, 0., 1.);
        const double w = t * t * (3 - 2 * t);
        const double id = ya + w * (yb - ya);
        stepFade = std::fmax (stepFade, std::fabs (y - prev));
        dev = std::fmax (dev, std::fabs (y - id));
        d2 = std::fmax (d2, std::fabs (y - 2.0 * prev + prev2));
        id2 = std::fmax (id2, std::fabs (id - 2.0 * iprev + iprev2));
        fade.push_back (y);
        ideal.push_back (id);
        prev2 = prev; prev = y;
        iprev2 = iprev; iprev = id;
    }
    for (int i = 0; i < settle; ++i)
    {
        const double y = rig.step (src());
        if (i >= settle - steady) { stepAfter = std::fmax (stepAfter, std::fabs (y - prev)); post.push_back (y); peak = std::fmax (peak, std::fabs (y)); }
        prev = y;
    }
    const double lowest = lowestWindow (fade), before = rmsOf (pre), after = rmsOf (post);
    const bool gainChanges = a.model == b.model && (a.model == linear || a.model == otaCascade)
                             && usesBassCompensation (a.model, a.type) != usesBassCompensation (b.model, b.type) && rig.bass > 0.0;
    const FadeResult r { stepFade / std::fmax (stepBefore, stepAfter), dB (lowest / std::fmin (before, after)),
                         dB (lowest / std::fmin (lowestWindow (pre), lowestWindow (post))),
                         dB (dev / peak), d2 / id2, dB (lowest / lowestWindow (ideal)), gainChanges };
    std::printf ("  %-24s -> %-24s %-5s step %.5f (before %.5f, after %.5f) ratio %.3f, level %.4f / %.4f, lowest 5 ms %.4f "
                 "(%+.2f dB, %+.2f dB against the steady 5 ms windows)\n"
                 "    against the ideal crossfade: deviation %+.1f dB of the peak %.4f, second difference x%.3f, lowest 5 ms %+.2f dB%s\n",
                 cellName (a), cellName (b), sig, stepFade, stepBefore, stepAfter, r.stepRatio, before, after, lowest,
                 r.dipDb, r.dipWindowDb, r.devDb, peak, r.d2Ratio, r.levelDb, gainChanges ? " (input gain changes)" : "");
    return r;
}

/** Worst cases against the ideal crossfade over several fades. */
struct IdealWorst
{
    double dev = -1e300, d2 = 0.0, level = 0.0;
    Cell devA, devB, d2A, d2B, levelA, levelB;
    const char* devSig = ""; const char* d2Sig = ""; const char* levelSig = "";
    bool anyDev = false, anyGain = false;
    void add (const FadeResult& r, const Cell& a, const Cell& b, const char* sig)
    {
        if (! r.gainChanges)
        {
            anyDev = true;
            if (r.devDb > dev) { dev = r.devDb; devA = a; devB = b; devSig = sig; }
        }
        else
        {
            anyGain = true;
            if (r.d2Ratio > d2) { d2 = r.d2Ratio; d2A = a; d2B = b; d2Sig = sig; }
            if (std::fabs (r.levelDb) > std::fabs (level)) { level = r.levelDb; levelA = a; levelB = b; levelSig = sig; }
        }
    }
    void judge (bool judged)
    {
        char what[256];
        if (anyDev)
        {
            std::snprintf (what, sizeof what, "fades without a change of input gain follow the ideal crossfade of two warm filters: "
                           "worst %+.1f dB of the steady peak (%s -> %s, %s)", dev, cellName (devA), cellName (devB), devSig);
            if (judged) check (dev <= -60.0, what); else std::printf ("  printed, not judged: %s\n", what);
        }
        if (anyGain)
        {
            std::snprintf (what, sizeof what, "input gain changing within a core: second difference at most 1.5 times the ideal "
                           "crossfade's (worst x%.3f, %s -> %s, %s)", d2, cellName (d2A), cellName (d2B), d2Sig);
            check (d2 <= 1.5, what);
            std::snprintf (what, sizeof what, "input gain changing within a core: lowest 5 ms level within 3 dB of the ideal "
                           "crossfade's (worst %+.2f dB, %s -> %s, %s)", level, cellName (levelA), cellName (levelB), levelSig);
            check (std::fabs (level) <= 3.0, what);
        }
    }
};

struct Saw
{
    double phase = 0.0, inc = 220.0 / FS, level = 0.5;
    explicit Saw (double hz = 220.0) : inc (hz / FS) {}
    double operator()() { const double y = level * (2.0 * phase - 1.0); phase += inc; if (phase >= 1.0) phase -= 1.0; return y; }
};
struct Sine
{
    double phase = 0.0, inc = 1000.0 / FS, level = 0.5;
    explicit Sine (double hz = 1000.0) : inc (hz / FS) {}
    double operator()() { const double y = level * std::sin (2.0 * PI * phase); phase += inc; if (phase >= 1.0) phase -= 1.0; return y; }
};

// Compare with two fully settled filters, including the 1.5 s after the slot says it is done.
// The ideal weight is independent of the slot's implementation.
static void lowPhaseEntry()
{
    for (double cutoff : { 50., 300. })
        for (int model : { allpass, phaser })
        {
            Rig slot, old, target;
            for (auto* r : { &slot, &old, &target }) r->fc = cutoff;
            slot.slot.select (ladder, lowPass, 3);
            old.slot.select (ladder, lowPass, 3);
            target.slot.select (model, poles, 3);
            Sine sine (55.);
            const int pre = (int) std::lround (PhaseChain::preRollSeconds * FS);
            const int length = (int) std::lround (Slot::fadeSeconds * FS);
            const int tail = (int) (1.5 * FS);
            std::vector<double> actual, ideal, before, after;
            double dev = 0, residual = 0, peak = 0, step = 0, refStep = 0, prev = 0, prevRef = 0;
            for (int i = -(int) (3 * FS); i < 0; ++i)
            {
                const double x = sine();
                prev = slot.step (x);
                prevRef = old.step (x);
                const double b = target.step (x);
                if (i >= -(int) (.1 * FS))
                {
                    before.push_back (prev);
                    peak = std::max ({ peak, std::abs (prev), std::abs (b) });
                }
            }
            slot.slot.select (model, poles, 3);
            int n = 0, end = 0;
            bool exact = true;
            while (n < pre + length + tail + 1)
            {
                ++n;
                const double x = sine(), a = old.step (x), b = target.step (x), y = slot.step (x);
                const double t = std::clamp ((n - pre) / (double) length, 0., 1.);
                const double w = t * t * (3 - 2 * t);
                const double id = n <= pre ? a : n >= pre + length ? b : a + w * (b - a);
                if (n <= pre) exact &= y == a;
                step = std::max (step, std::abs (y - prev));
                refStep = std::max (refStep, std::abs (id - prevRef));
                prev = y; prevRef = id;
                if (! end)
                {
                    if (n > pre) { actual.push_back (y); ideal.push_back (id); }
                    dev = std::max (dev, std::abs (y - id));
                    if (! slot.slot.fading()) end = n;
                }
                else
                {
                    residual = std::max (residual, std::abs (y - b));
                    if (n > end + tail - (int) (.1 * FS)) after.push_back (y);
                    if (n == end + tail) break;
                }
            }
            const double level = std::min (rmsOf (before), rmsOf (after));
            const double dip = dB (lowestWindow (actual) / level), refDip = dB (lowestWindow (ideal) / level);
            std::printf ("  55 Hz -> %s 12P fc %.0f Hz: %d samples, deviation %.2f dB, next 1.5 s %.2f dB, "
                         "5 ms dip %.2f dB (ideal %.2f), step x%.4f\n", modelName (model), cutoff, end,
                         dB (dev / peak), dB (residual / peak), dip, refDip, step / refStep);
            const double limit = cutoff == 50 ? -24.0 : -90.0;
            check (end == pre + length && exact && n == end + tail && ! slot.slot.fading()
                   && dB (dev / peak) < limit && dB (residual / peak) < limit && std::abs (dip - refDip) < .5
                   && step <= 1.1 * refStep, "low phase entry follows warm references through the tail");
        }
}

static void phaseTiming()
{
    const int ms = (int) (FS / 1000);
    // Repeated selects simulate the block-by-block snapshots in the synth. A queued
    // change, a reversal and a switch to the other mode must agree with the bare core.
    Rig rig;
    PhaseChain reference;
    reference.prepare (FS);
    Noise noise;
    bool audio = true, state = true;
    const struct { int time, model, slope; } moves[] {
        { 0, allpass, 2 }, { 40, phaser, 2 }, { 115, phaser, 3 }, { 215, phaser, 2 },
        { 250, allpass, 0 }, { 410, phaser, 0 }, { 560, phaser, 2 }, { 610, allpass, 1 },
        { 1070, phaser, 3 }, { 1210, allpass, 3 }, { 1520, phaser, 3 }, { 1710, allpass, 0 }
    };
    int j = 0;
    for (int n = 0; n < 3000 * ms; ++n)
    {
        if (j + 1 < (int) std::size (moves) && n == moves[j+1].time * ms) ++j;
        const auto c = moves[j];
        if (n % ms == 0) rig.slot.select (c.model, poles, c.slope);
        if (n == c.time * ms) reference.select (c.model == phaser ? PhaseChain::phaserMode : PhaseChain::allpassMode, c.slope);
        const double x = noise.next();
        const double g = LadderFilter::coefficient (rig.fc, FS);
        audio &= rig.step (x) == reference.process (x, g, rig.res, rig.sat);
        state &= rig.slot.fading() == reference.fading() && rig.slot.runningCores() == 1
              && rig.slot.stages() == PhaseChain::poles (reference.slope());
    }
    check (audio && state && ! rig.slot.fading(), "12 phase selections match the bare chain for all 576000 samples and states");

    Rig entry, original;
    for (int n = 0; n < 100 * ms; ++n) { const auto x = noise.next(); entry.step (x); original.step (x); }
    entry.slot.select (allpass, poles, 0);
    bool exact = true;
    for (int n = 0; n < 400 * ms; ++n)
    {
        if (n == 20 * ms) entry.slot.select (phaser, poles, 3);
        if (n == 310 * ms) entry.slot.select (ladder, lowPass, 3);
        const double x = noise.next();
        exact &= entry.step (x) == original.step (x);
        exact &= entry.slot.fading() == (n < 310 * ms) && entry.slot.runningCores() == (n < 310 * ms ? 2 : 1);
    }
    check (exact, "new pole count restarts silent entry, cancelling at 310 ms leaves the ladder bit-identical");
}

// Compare both the external warm start and the chain's own input ramp on a pole change.
static void startupDefaults()
{
    Slot bare, prepared;
    prepared.prepare (FS);
    constexpr double sat = 1., bass = .5, res = .6;
    const double g = LadderFilter::coefficient (1500., FS);
    const double k = LadderFilter::maxFeedback (sat) * res;
    Noise noise;
    int different = 0, samples = 0;
    bool sameState = true;
    auto play = [&] (Cell cell, int ms)
    {
        for (auto* s : { &bare, &prepared })
            s->select (cell.model, cell.type, cell.slope);
        for (int i = 0; i < ms * (int) (FS / 1000); ++i)
        {
            const double x = .5 * noise.next(), in = x * (1. + bass * k);
            const double a = bare.process (in, x, g, k, res, sat, bass);
            const double b = prepared.process (in, x, g, k, res, sat, bass);
            if (! std::isfinite (a) || std::memcmp (&a, &b, sizeof a) != 0) ++different;
            sameState &= bare.fading() == prepared.fading();
            ++samples;
        }
    };
    play ({ ladder, lowPass, 3 }, 100);
    play ({ otaCascade, lowPass, 3 }, 200);
    play ({ lowPassGate, lowPass, 1 }, 200);
    play ({ allpass, poles, 3 }, 600);
    play ({ ladder, lowPass, 3 }, 200);
    std::printf ("Default vs prepared slot: %d of %d samples differ\n", different, samples);
    check (different == 0 && sameState && ! bare.fading(), "defaults match prepare (192000) across cores");
    bare.reset();
    prepared.reset();
    different = 0;
    sameState = true;
    play ({ phaser, poles, 0 }, 400);
    play ({ phaser, poles, 3 }, 500);
    check (different == 0 && sameState && ! bare.fading(), "default internal phase ramp matches prepare (192000)");

    Slot first;
    first.select (allpass, poles, 0);
    const bool direct = ! first.fading();
    first.select (phaser, poles, 0);
    const bool secondFades = first.fading();
    first.reset();
    first.select (ladder, lowPass, 3);
    const bool afterReset = ! first.fading();
    first.prepare (FS);
    first.process (0., 0., g, k, res, sat, bass);
    first.select (otaCascade, lowPass, 3);
    check (direct && secondFades && afterReset && first.fading(),
           "only the first selection before processing takes effect immediately");
}

static void responseLimits()
{
    constexpr double fc = 1000.;
    const Cell ota { otaCascade, lowPass, 3 };
    bool finite = true;
    double peak = 0.;
    for (double sat : { 0., .4, .5, 1. })
        for (double res : { .1, .9, .9875, std::min (1., 4. / OtaCascade::maxFeedback (sat)), 1. })
            for (int type : { lowPass, bandPass, highPass })
                for (int s = 0; s < 4; ++s)
                {
                    const Cell c { otaCascade, type, s };
                    const double r = curveResonance (c, res, sat);
                    const double k = OtaCascade::feedback (r, sat);
                    const double gain = inputGain (c, r, sat, 1.) * magnitude (c, fc, fc, r, sat, FS);
                    peak = std::max (peak, gain);
                    finite &= std::isfinite (gain) && std::abs (k - std::min (3.9, OtaCascade::feedback (res, sat))) < 1.e-12;
                }
    std::printf ("OTA at cutoff, highest plotted gain %.2f dB\n", dB (peak));
    check (finite && peak < 200., "OTA response and compensation use the same capped feedback, including k = 4");
    check (curveResonance ({ ladder, lowPass, 3 }, 1., .5) == 1.
           && curveResonance (ota, 1., .5) < 1. && curveResonance ({ phaser, poles, 3 }, 1., 1.) == 1.
           && curveResonance ({ diodeLadder, lowPass, 3 }, 1., 1.) == 1.,
           "model-specific plotting limits leave other models unchanged");
    check (std::isinf (ringSeconds (ota, fc, 1., .5, FS))
           && std::isfinite (ringSeconds (ota, fc, .98, .5, FS)),
           "OTA tail uses actual feedback even above the display limit");
}

int main()
{
    startupDefaults();
    responseLimits();
    phaseTiming();
    lowPhaseEntry();
    for (int m = 0; m < numModels; ++m)
        for (int t = 0; t < numTypes; ++t)
            for (int s = 0; s < 4; ++s)
                if (has (m, t, s))
                    allCells[numCells++] = Cell { m, t, s };
    {
        char what[96];
        std::snprintf (what, sizeof what, "the matrix has 58 cells (counted %d)", numCells);
        check (numCells == 58, what);
    }

    // 1. Bit identity of the legacy path
    std::printf ("\n1. Bit identity with a plain LadderFilter, 10 s at 192 kHz per slope\n");
    for (int slope = 0; slope < 4; ++slope)
    {
        const int iterations = 1 + slope % 3;
        const bool moveSat = slope >= 2;
        LadderFilter plain;
        plain.setIterations (iterations);
        Slot slot;
        slot.prepare (FS);
        slot.setIterations (iterations);
        slot.select (ladder, lowPass, slope);
        Noise nz;
        const int n = (int) (10.0 * FS);
        long long differ = 0;
        double peak = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double time = i / FS;
            const double fc = 30.0 * std::pow (500.0, 0.5 + 0.5 * std::sin (2.0 * PI * 0.37 * time));
            const double sat = moveSat ? 0.5 + 0.5 * std::sin (2.0 * PI * 0.11 * time) : 1.0;
            const double res = 0.5 + 0.5 * std::sin (2.0 * PI * 0.23 * time);
            const double k = LadderFilter::maxFeedback (sat) * res;
            const double g = LadderFilter::coefficient (fc, FS);
            const double x = 2.0 * nz.next();
            const double in = x * (1.0 + 0.5 * k);
            if (moveSat)
            {
                plain.setSaturation (sat);
                slot.ladderFilter().setSaturation (sat);
            }
            plain.process (in, g, k);
            const double a = plain.stage (slope);
            const double b = slot.process (in, x, g, k, res, sat, 0.5);
            if (! (a == b)) ++differ;
            peak = std::fmax (peak, std::fabs (a));
        }
        char what[160];
        std::snprintf (what, sizeof what, "LP %d: %lld of %d samples differ (iterations %d, saturation %s, peak %.3f)",
                       6 * (slope + 1), differ, n, iterations, moveSat ? "moving" : "1", peak);
        check (differ == 0, what);
    }
    {
        // The tap fade of the drone today: a linear float ramp over 60 ms, raw = mix * stage (now) + (1 - mix) * stage (old).
        LadderFilter plain;
        Slot slot;
        slot.prepare (FS);
        slot.select (ladder, lowPass, 3);
        Noise nz;
        const double g = LadderFilter::coefficient (800.0, FS), k = 4.3 * 0.6;
        float mix = 1.0f;
        const float stepF = (float) (1.0 / (0.06 * FS));
        double largest = 0.0, maxOut = 0.0;
        bool identical = true;
        for (int i = 0; i < (int) (0.5 * FS); ++i)
        {
            if (i == (int) (0.2 * FS)) { slot.select (ladder, lowPass, 1); mix = 0.0f; }
            const double x = nz.next();
            plain.process (x, g, k);
            const double a = mix >= 1.0f ? plain.stage (1) : (double) mix * plain.stage (1) + (double) (1.0f - mix) * plain.stage (3);
            const double b = slot.process (x, x, g, k, 0.6, 1.0, 0.0);
            mix = mix + stepF < 1.0f ? mix + stepF : 1.0f;
            if (i >= (int) (0.2 * FS))
            {
                largest = std::fmax (largest, std::fabs (a - b));
                maxOut = std::fmax (maxOut, std::fabs (a));
                identical = identical && a == b;
            }
        }
        std::printf ("  tap fade LP 24 -> LP 12 against the drone's linear float ramp: %s, largest difference %.5f "
                     "(signal peak %.3f)\n",
                     identical ? "bit identical" : "not bit identical (smoothstep instead of a linear ramp)", largest, maxOut);
        // after both fades are done the two must agree bit for bit again (same ladder state, same tap)
        bool after = true;
        for (int i = 0; i < 10000; ++i)
        {
            const double x = nz.next();
            plain.process (x, g, k);
            after = after && plain.stage (1) == slot.process (x, x, g, k, 0.6, 1.0, 0.0);
        }
        check (after, "after a tap fade of the legacy ladder the slot is bit identical to the plain ladder again");
    }

    // A third request during an internal phase change must queue behind it.
    {
        Rig rig;
        rig.slot.select (allpass, poles, 0);
        for (int i = 0; i < 2048; ++i) rig.step (.01);
        rig.slot.select (phaser, poles, 3);
        for (int i = 0; i < 512; ++i) rig.step (.01);
        bool valid = rig.slot.fading() && rig.slot.runningCores() == 1 && rig.slot.stages() == 12;
        rig.slot.select (lowPassGate, lowPass, 1);
        const int switchAt = (int) std::lround ((PhaseChain::preRollSeconds + PhaseChain::fadeSeconds) * FS) - 512;
        const int end = switchAt + (int) std::lround (Slot::fadeSeconds * FS);
        for (int i = 0; i < end; ++i)
        {
            valid &= rig.slot.fading() && rig.slot.runningCores() == (i < switchAt ? 1 : 2);
            const double out = rig.step (.01);
            valid &= std::isfinite (out) && std::abs (out) < .20 && rig.slot.runningCores() <= 2;
        }
        check (valid && ! rig.slot.fading() && rig.slot.cell().model == lowPassGate && rig.slot.stages() == 2,
               "Allpass to Phaser to gate never overlaps three cores");
    }

    // 2. Every cell against magnitude at small level
    std::printf ("\n2. Every cell at small level (input 1e-4) against magnitude, cutoff 1 kHz, res 0.5, 8 frequencies\n");
    for (int ci = 0; ci < numCells; ++ci)
    {
        const Cell c = allCells[ci];
        double worst = 0.0, worstF = 0.0;
        for (int j = 0; j < 8; ++j)
        {
            const double f = 1000.0 * std::pow (2.0, -2.0 + 4.0 * j / 7.0);
            Rig rig;
            rig.bass = 0.0;
            rig.slot.select (c.model, c.type, c.slope);
            const double settle = 0.1 + 12.0 * ringSeconds (c, rig.fc, rig.res, rig.sat, FS);
            const double meas = sineGain ([&] (double x) { return rig.step (x); }, f, FS, 1e-4, settle);
            const double want = magnitude (c, f, rig.fc, rig.res, rig.sat, FS);
            const double e = std::fabs (dB (meas) - dB (want));
            if (e > worst) { worst = e; worstF = f; }
        }
        char what[160];
        std::snprintf (what, sizeof what, "%-28s largest deviation %.4f dB (at %.0f Hz)", cellName (c), worst, worstF);
        check (worst < 0.05, what);
    }
    for (int m = 0; m < numModels; ++m)
    {
        // bass compensation 1: the low pass cell gains inputGain, a high pass cell does not
        for (int type : { (int) lowPass, (int) highPass })
        {
            const Cell c = nearest (m, type, 3);
            const double f = type == lowPass ? 250.0 : 4000.0;
            Rig rig;
            rig.bass = 1.0;
            rig.slot.select (c.model, c.type, c.slope);
            const double meas = sineGain ([&] (double x) { return rig.step (x); }, f, FS, 1e-4, 0.3);
            const double want = inputGain (c, rig.res, rig.sat, 1.0) * magnitude (c, f, rig.fc, rig.res, rig.sat, FS);
            char what[160];
            std::snprintf (what, sizeof what, "%-28s bass 1: input gain %.3f, deviation %.4f dB", cellName (c),
                           inputGain (c, rig.res, rig.sat, 1.0), std::fabs (dB (meas) - dB (want)));
            check (std::fabs (dB (meas) - dB (want)) < 0.05, what);
        }
    }

    // 3. Idle models cost nothing
    std::printf ("\n3. Speed, 2 iterations, noise, cutoff moving, best of 7 runs of 2 s at 192 kHz\n");
    {
        std::vector<double> input (65536), gs (4096);
        Noise nz;
        for (double& x : input) x = nz.next();
        for (size_t i = 0; i < gs.size(); ++i)
            gs[i] = LadderFilter::coefficient (200.0 * std::pow (20.0, 0.5 + 0.5 * std::sin (2.0 * PI * (double) i / 4096.0)), FS);
        const int n = (int) (2.0 * FS);
        const double k = 4.3 * 0.6;
        auto timePlain = [&] (double& acc)
        {
            LadderFilter f;
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                const double x = input[(size_t) (i & 65535)];
                f.process (x * 1.5, gs[(size_t) ((i >> 4) & 4095)], k);
                acc += f.stage (3);
            }
            return std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        auto timeSlot = [&] (const Cell& c, double& acc, bool fadeAll)
        {
            Slot s;
            s.prepare (FS);
            s.select (c.model, c.type, c.slope);
            const Cell other = c.model == linear ? Cell { otaCascade, lowPass, 3 } : Cell { linear, lowPass, 3 };
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                if (fadeAll && ! s.fading())
                {
                    const Cell next = (i / 11520) % 2 ? c : other;
                    s.select (next.model, next.type, next.slope);
                }
                const double x = input[(size_t) (i & 65535)];
                acc += s.process (x * 1.5, x, gs[(size_t) ((i >> 4) & 4095)], k, 0.6, 1.0, 0.5);
            }
            return std::chrono::duration<double, std::nano> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        double acc = 0.0, plainBest = 1e9, slotBest = 1e9;
        const Cell legacy { ladder, lowPass, 3 };
        for (int r = 0; r < 7; ++r)
        {
            plainBest = std::fmin (plainBest, timePlain (acc));
            slotBest = std::fmin (slotBest, timeSlot (legacy, acc, false));
        }
        char what[160];
        std::snprintf (what, sizeof what, "plain LadderFilter %.2f ns per sample, slot with Transistor Ladder LP 24 %.2f ns "
                       "(ratio %.3f)", plainBest, slotBest, slotBest / plainBest);
        check (slotBest <= 1.05 * plainBest, what);
        for (const Cell c : { Cell { ladder, highPass, 3 }, Cell { linear, lowPass, 3 }, Cell { otaCascade, lowPass, 3 },
                              Cell { stateVariable, lowPass, 3 } })
        {
            double best = 1e9;
            for (int r = 0; r < 3; ++r) best = std::fmin (best, timeSlot (c, acc, false));
            std::printf ("  slot with %-28s %.2f ns per sample\n", cellName (c), best);
        }
        {
            double best = 1e9;
            for (int r = 0; r < 3; ++r) best = std::fmin (best, timeSlot (Cell { otaCascade, lowPass, 3 }, acc, true));
            std::printf ("  slot fading all the time between OTA Cascade LP 24 and Linear LP 24: %.2f ns per sample\n", best);
        }
        std::printf ("  (checksum %.3f)\n", acc);
    }

    // 4. Fades between cores at LP 24
    std::printf ("\n4. Fades between every pair of models at LP 24, cutoff 1 kHz, res 0.5, bass 0.5, saw 220 Hz and sine 1 kHz (level 0.5)\n");
    {
        double worstStep = 0.0, worstDip = 1e300, worstWindow = 1e300;
        IdealWorst ideal;
        for (int a = 0; a < numModels; ++a)
            for (int b = 0; b < numModels; ++b)
                if (a != b)
                    for (int sig = 0; sig < 2; ++sig)
                    {
                        Saw saw; Sine sine;
                        const Cell ca = nearest (a, lowPass, 3), cb = nearest (b, lowPass, 3);
                        const FadeResult r = sig == 0 ? measureFade (ca, cb, saw, "saw") : measureFade (ca, cb, sine, "sine");
                        worstStep = std::fmax (worstStep, r.stepRatio);
                        worstDip = std::fmin (worstDip, r.dipDb);
                        worstWindow = std::fmin (worstWindow, r.dipWindowDb);
                        ideal.add (r, ca, cb, sig == 0 ? "saw" : "sine");
                    }
        char what[192];
        std::snprintf (what, sizeof what, "largest step during a fade at most 1.5 times the steady one (worst %.3f), "
                       "lowest level %+.2f dB (%+.2f dB against the steady windows)", worstStep, worstDip, worstWindow);
        check (worstStep <= 1.5, what);
        ideal.judge (true);

        std::printf ("  printed, not judged: cutoff 100 Hz, res 0.9, saw 55 Hz (a fade of 60 ms is short against the ringing)\n");
        double worstStepLow = 0.0, worstWindowLow = 1e300;
        IdealWorst idealLow;
        for (int a = 0; a < numModels; ++a)
            for (int b = 0; b < numModels; ++b)
                if (a != b)
                {
                    Saw saw (55.0);
                    const Cell ca = nearest (a, lowPass, 3), cb = nearest (b, lowPass, 3);
                    const FadeResult r = measureFade (ca, cb, saw, "saw", 100.0, 0.9);
                    worstStepLow = std::fmax (worstStepLow, r.stepRatio);
                    worstWindowLow = std::fmin (worstWindowLow, r.dipWindowDb);
                    idealLow.add (r, ca, cb, "saw");
                }
        std::printf ("  at 100 Hz, res 0.9: worst step ratio %.3f, lowest level %+.2f dB against the steady windows\n",
                     worstStepLow, worstWindowLow);
        idealLow.judge (false);
    }

    // 5. Fades between cells of one model
    std::printf ("\n5. Fades within one model: LP 24 -> HP 24 and LP 24 -> BP 12, same signals\n");
    {
        double worstStep = 0.0, worstDip = 1e300, worstWindow = 1e300;
        IdealWorst ideal;
        for (int m = 0; m < numModels; ++m)
            for (int type : { (int) highPass, (int) bandPass })
                for (int sig = 0; sig < 2; ++sig)
                {
                    if (! has (m, type, 3)) continue;
                    const Cell a { m, lowPass, 3 }, b { m, type, type == highPass ? 3 : 1 };
                    Saw saw; Sine sine;
                    const FadeResult r = sig == 0 ? measureFade (a, b, saw, "saw") : measureFade (a, b, sine, "sine");
                    worstStep = std::fmax (worstStep, r.stepRatio);
                    worstDip = std::fmin (worstDip, r.dipDb);
                    worstWindow = std::fmin (worstWindow, r.dipWindowDb);
                    ideal.add (r, a, b, sig == 0 ? "saw" : "sine");
                }
        char what[192];
        std::snprintf (what, sizeof what, "largest step during a fade at most 1.5 times the steady one (worst %.3f), "
                       "lowest level %+.2f dB (%+.2f dB against the steady windows)", worstStep, worstDip, worstWindow);
        check (worstStep <= 1.5, what);
        ideal.judge (true);
    }

    // 6. Random selections
    std::printf ("\n6. 2000 random selections, one every 10 ms, noise level 4, res 1, bass 1, cutoff jumping\n");
    {
        Rig rig;
        rig.res = 1.0; rig.bass = 1.0;
        Noise nz, pick;
        bool finite = true;
        double peak = 0.0;
        int maxCores = 0, waits = 0;
        const int every = (int) (0.010 * FS);
        for (int sel = 0; sel < 2000; ++sel)
        {
            const int m = (int) ((pick.next() * 0.5 + 0.5) * 4.0) % 4;
            const int t = (int) ((pick.next() * 0.5 + 0.5) * 4.0) % 4;
            const int s = (int) ((pick.next() * 0.5 + 0.5) * 4.0) % 4;
            const bool wasFading = rig.slot.fading();
            rig.slot.select (m, t, s);
            if (wasFading && rig.slot.fading()) ++waits;
            rig.fc = 20.0 * std::pow (1000.0, pick.next() * 0.5 + 0.5);
            if (sel % 7 == 0) rig.setSat (pick.next() * 0.5 + 0.5);
            for (int i = 0; i < every; ++i)
            {
                const double y = rig.step (4.0 * nz.next());
                finite = finite && std::isfinite (y);
                peak = std::fmax (peak, std::fabs (y));
                if (rig.slot.runningCores() > maxCores) maxCores = rig.slot.runningCores();
            }
        }
        char what[160];
        std::snprintf (what, sizeof what, "finite: %s, peak %.2f, selections during a running fade %d", finite ? "yes" : "no", peak, waits);
        check (finite, what);
        std::snprintf (what, sizeof what, "never more than two cores at once (largest %d)", maxCores);
        check (maxCores <= 2, what);
    }

    // 7. Silence after reset
    std::printf ("\n7. After reset the output from silence is exactly zero\n");
    {
        bool allZero = true;
        for (int ci = 0; ci < numCells; ++ci)
        {
            const Cell c = allCells[ci];
            const Cell other = allCells[(ci + 17) % numCells];
            Rig rig;
            rig.res = 0.9;
            rig.slot.select (c.model, c.type, c.slope);
            Noise nz;
            for (int i = 0; i < 20000; ++i) rig.step (nz.next());
            rig.slot.select (other.model, other.type, other.slope);   // reset in the middle of a fade
            for (int i = 0; i < 3000; ++i) rig.step (nz.next());
            rig.slot.reset();
            for (int i = 0; i < 5000; ++i) allZero = allZero && rig.step (0.0) == 0.0;
            rig.slot.select (c.model, c.type, c.slope);
            for (int i = 0; i < 5000; ++i) allZero = allZero && rig.step (0.0) == 0.0;
        }
        check (allZero, "every cell, reset during a fade: 10000 samples of silence are exactly 0");
    }

    // 8. magnitude and ringSeconds against the formulas of today
    std::printf ("\n8. Ladder magnitude and ringSeconds against the formulas used today\n");
    {
        // ResponseView::responseDb: |(1 + comp k) G^n / (1 + k G^4)|, G = 1 / (1 + j hz / fc), k = min (3.9, maxFeedback (sat) res)
        // DroneEngine::ladderGain: the same without comp (k limited to 3.9)
        double worstRaw = 0.0, worstWarped = 0.0, worstRawLow = 0.0;
        for (double sat : { 0.0, 0.5, 1.0 })
            for (double res = 0.0; res <= 1.0001; res += 0.1)
                for (double comp : { 0.0, 0.5, 1.0 })
                    for (int slope = 0; slope < 4; ++slope)
                        for (double fc = 20.0; fc <= 20000.0; fc *= 1.5)
                            for (double hz = 20.0; hz <= 20000.0; hz *= 1.2)
                            {
                                const double k = LadderFilter::maxFeedback (sat) * res;
                                if (k > 3.9) continue;
                                auto today = [&] (double ratio)
                                {
                                    const std::complex<double> G = 1.0 / std::complex<double> (1.0, ratio);
                                    const auto G2 = G * G, G4 = G2 * G2;
                                    std::complex<double> Gn = G;
                                    for (int i = 1; i < slope + 1; ++i) Gn *= G;
                                    return std::abs ((1.0 + comp * k) * Gn / (1.0 + k * G4));
                                };
                                const Cell c { ladder, lowPass, slope };
                                const double ours = inputGain (c, res, sat, comp) * magnitude (c, hz, fc, res, sat, FS);
                                const double warped = std::tan (PI * hz / FS) / LadderFilter::coefficient (fc, FS);
                                const double eRaw = std::fabs (dB (ours) - dB (today (hz / fc)));
                                worstRaw = std::fmax (worstRaw, eRaw);
                                if (hz <= 5000.0 && fc <= 5000.0) worstRawLow = std::fmax (worstRawLow, eRaw);
                                worstWarped = std::fmax (worstWarped, std::fabs (dB (ours) - dB (today (warped))));
                            }
        std::printf ("  magnitude (with inputGain) against responseDb, grid 20 Hz to 20 kHz, fc 20 Hz to 20 kHz, res 0 to 1 "
                     "(k <= 3.9), sat 0, 0.5, 1, bass 0, 0.5, 1, 4 slopes:\n");
        std::printf ("    largest difference %.4f dB (warping of the trapezoidal rule at 192 kHz), %.4f dB below 5 kHz\n",
                     worstRaw, worstRawLow);
        char what[160];
        std::snprintf (what, sizeof what, "with the same warped frequency the formulas agree: largest difference %.2e dB", worstWarped);
        check (worstWarped < 1e-9, what);

        // ladderGain of the drone
        double worstDrone = 0.0;
        for (int pole = 0; pole < 4; ++pole)
            for (double k = 0.0; k <= 3.9; k += 0.3)
                for (double fc = 50.0; fc <= 10000.0; fc *= 2.0)
                    for (double hz = 20.0; hz <= 20000.0; hz *= 1.3)
                    {
                        const double x = std::tan (PI * hz / FS) / LadderFilter::coefficient (fc, FS), x2 = x * x;
                        const double re = 1.0 - 6.0 * x2 + x2 * x2 + k, im = 4.0 * x - 4.0 * x * x2;
                        const double den = std::sqrt (re * re + im * im);
                        const double drone = std::pow (1.0 + x2, 0.5 * (3 - pole)) / den;
                        const double sat = 1.0, res = k / LadderFilter::maxFeedback (sat);
                        worstDrone = std::fmax (worstDrone, std::fabs (dB (drone) - dB (magnitude (Cell { ladder, lowPass, pole }, hz, fc, res, sat, FS))));
                    }
        std::snprintf (what, sizeof what, "DroneEngine::ladderGain (with the warped frequency) equals magnitude: largest difference %.2e dB", worstDrone);
        check (worstDrone < 1e-9, what);

        // tail of the effect input: 6.9 / (2 pi fc (1 - (k / 4)^(1/4)))
        double worstTail = 0.0, worstTailLow = 0.0;
        for (double fc = 5.0; fc <= 20000.0; fc *= 1.5)
            for (double res = 0.0; res <= 0.9; res += 0.05)
            {
                const double k = LadderFilter::maxFeedback (1.0) * res;
                if (k >= 3.9) continue;
                const double today = 6.9 / (2.0 * PI * fc * (1.0 - std::pow (k / 4.0, 0.25)));
                const double ours = ringSeconds (Cell { ladder, lowPass, 3 }, fc, res, 1.0, FS);
                const double e = std::fabs (ours / today - 1.0);
                worstTail = std::fmax (worstTail, e);
                if (fc <= 2000.0) worstTailLow = std::fmax (worstTailLow, e);
            }
        std::printf ("  ringSeconds against the tail formula of getTailLengthSeconds: largest relative difference %.4f "
                     "(%.4f up to 2 kHz; 6.9 against ln 1000 = 6.9078 is 0.0011 of it)\n", worstTail, worstTailLow);
        std::snprintf (what, sizeof what, "ringSeconds within 1 percent of the tail formula up to 2 kHz (%.4f)", worstTailLow);
        check (worstTailLow < 0.01, what);
        const double inf = ringSeconds (Cell { ladder, lowPass, 3 }, 1000.0, 1.0, 1.0, FS);
        check (std::isinf (inf), "ringSeconds of the ladder at res 1, sat 1 (k 4.3) is infinite");
    }

    // 9. Selections during a fade
    std::printf ("\n9. Selections during a fade\n");
    {
        const int fadeLen = (int) std::ceil (Slot::fadeSeconds * FS);
        // back to the source after 20 ms: the ramp turns, the fade ends 20 ms later
        {
            Rig rig;
            rig.slot.select (ladder, lowPass, 3);
            Saw saw;
            for (int i = 0; i < 20000; ++i) rig.step (saw());
            rig.slot.select (linear, lowPass, 3);
            const int turn = (int) (0.020 * FS);
            double prev = 0.0, step = 0.0;
            for (int i = 0; i < turn; ++i) prev = rig.step (saw());
            rig.slot.select (ladder, lowPass, 3);
            int n = 0;
            bool twoCores = true;
            while (rig.slot.fading())
            {
                twoCores = twoCores && rig.slot.runningCores() == 2;
                const double y = rig.step (saw());
                step = std::fmax (step, std::fabs (y - prev));
                prev = y;
                ++n;
            }
            char what[160];
            std::snprintf (what, sizeof what, "back to the source after %d samples: the fade ends %d samples later "
                           "(largest step %.5f), target is the source", turn, n, step);
            check (std::abs (n - turn) <= 1 && rig.slot.cell().model == ladder && twoCores, what);
            check (rig.slot.runningCores() == 1, "after the reversed fade one core runs");
        }
        // a third cell waits for the running fade, the latest request wins, the running target cancels it
        {
            Rig rig;
            rig.slot.select (ladder, lowPass, 3);
            Saw saw;
            for (int i = 0; i < 20000; ++i) rig.step (saw());
            rig.slot.select (linear, lowPass, 3);
            const int t1 = (int) (0.020 * FS);
            for (int i = 0; i < t1; ++i) rig.step (saw());
            rig.slot.select (otaCascade, lowPass, 3);
            rig.slot.select (stateVariable, highPass, 1);
            check (rig.slot.cell().model == stateVariable && rig.slot.cell().type == highPass, "cell() reports the waiting request");
            int n1 = t1, maxCores = 0;
            while (rig.slot.fading())
            {
                rig.step (saw());
                maxCores = std::max (maxCores, rig.slot.runningCores());
                ++n1;
                if (n1 == fadeLen) break;   // the first fade is done: the waiting one starts at once
            }
            const bool started = rig.slot.fading();
            int n2 = 0;
            while (rig.slot.fading()) { rig.step (saw()); maxCores = std::max (maxCores, rig.slot.runningCores()); ++n2; }
            char what[160];
            std::snprintf (what, sizeof what, "the first fade takes %d samples, the waiting one starts at once (%s) and takes %d, "
                           "at most %d cores", n1, started ? "yes" : "no", n2, maxCores);
            check (n1 == fadeLen && started && n2 == fadeLen && maxCores == 2 && rig.slot.cell().model == stateVariable, what);

            rig.slot.select (linear, lowPass, 3);
            for (int i = 0; i < 1000; ++i) rig.step (saw());
            rig.slot.select (otaCascade, lowPass, 3);
            rig.slot.select (linear, lowPass, 3);   // the running target again: the waiting request is dropped
            int n3 = 0;
            while (rig.slot.fading()) { rig.step (saw()); ++n3; }
            std::snprintf (what, sizeof what, "the running target again cancels the waiting request (fade ends after %d more samples, "
                           "target %s)", n3, modelName (rig.slot.cell().model));
            check (rig.slot.cell().model == linear && n3 == fadeLen - 1000, what);
        }
        // the first select after prepare applies at once
        {
            Rig rig;
            rig.slot.select (otaCascade, highPass, 2);
            check (! rig.slot.fading() && rig.slot.cell().model == otaCascade, "the first select after prepare applies without a fade");
            rig.slot.select (otaCascade, highPass, 2);
            check (! rig.slot.fading(), "selecting the running cell again starts nothing");
            rig.slot.select (stateVariable, lowPass, 0);
            check (rig.slot.cell().slope == 1, "an invalid request becomes the nearest valid cell (State Variable LP 6 -> LP 12)");
        }
        // a select after audio has run since a reset fades (a voice resets its filter at note start)
        {
            auto steadyStep = [] (const Cell& c)
            {
                Rig r; r.fc = 5000.0;
                r.slot.select (c.model, c.type, c.slope);
                Saw saw;
                double prev = 0.0, step = 0.0;
                for (int i = 0; i < (int) (0.3 * FS); ++i)
                {
                    const double y = r.step (saw());
                    if (i > (int) (0.2 * FS)) step = std::fmax (step, std::fabs (y - prev));
                    prev = y;
                }
                return step;
            };
            const Cell a { ladder, lowPass, 0 }, b { otaCascade, lowPass, 3 };
            const double bound = std::fmax (steadyStep (a), steadyStep (b));
            for (int withReset = 0; withReset < 2; ++withReset)
            {
                Rig rig; rig.fc = 5000.0;
                Saw saw;
                if (withReset)
                {
                    rig.slot.select (a.model, a.type, a.slope);
                    for (int i = 0; i < 20000; ++i) rig.step (saw());
                    rig.slot.reset();
                }
                rig.slot.select (a.model, a.type, a.slope);
                double prev = 0.0, step = 0.0, last = 0.0;
                for (int i = 0; i < 100; ++i) prev = last = rig.step (saw());
                rig.slot.select (b.model, b.type, b.slope);
                const bool fades = rig.slot.fading();
                while (rig.slot.fading())
                {
                    const double y = rig.step (saw());
                    step = std::fmax (step, std::fabs (y - prev));
                    prev = y;
                }
                char what[224];
                std::snprintf (what, sizeof what, "%s, select A, 100 samples (last output %.4f), select B: fades (%s), largest step "
                               "%.5f against the steady %.5f (ratio %.3f)", withReset ? "reset" : "prepare", last,
                               fades ? "yes" : "no", step, bound, step / bound);
                check (fades && step <= 1.5 * bound, what);
            }
        }
        // stages
        {
            Slot s; s.prepare (FS);
            s.select (stateVariable, bandPass, 1);
            const int a = s.stages();
            s.reset(); s.select (stateVariable, bandPass, 3);
            const int b = s.stages();
            s.reset(); s.select (otaCascade, highPass, 0);
            const int c = s.stages();
            char what[96];
            std::snprintf (what, sizeof what, "stages: State Variable 12 dB %d, 24 dB %d, OTA Cascade %d", a, b, c);
            check (a == 2 && b == 4 && c == 4, what);
        }
    }

    // 10. Non finite input
    std::printf ("\n10. A non finite input clears the sounding core and gives 0\n");
    {
        bool ok = true;
        for (int ci = 0; ci < numCells; ++ci)
        {
            const Cell c = allCells[ci];
            Rig rig;
            rig.slot.select (c.model, c.type, c.slope);
            Noise nz;
            for (int i = 0; i < 2000; ++i) rig.step (nz.next());
            const double bad = rig.step (std::numeric_limits<double>::quiet_NaN());
            const double inf = rig.step (std::numeric_limits<double>::infinity());
            ok = ok && bad == 0.0 && inf == 0.0;
            for (int i = 0; i < 100; ++i) ok = ok && rig.step (0.0) == 0.0;   // cleared: silence stays exactly 0
            for (int i = 0; i < 2000; ++i) ok = ok && std::isfinite (rig.step (nz.next()));
        }
        check (ok, "every cell: NaN and infinity give 0, then silence is exactly 0 and noise is finite again");
        // during a fade between two cores
        Rig rig;
        rig.slot.select (ladder, lowPass, 3);
        Noise nz;
        for (int i = 0; i < 2000; ++i) rig.step (nz.next());
        rig.slot.select (otaCascade, bandPass, 1);
        for (int i = 0; i < 1000; ++i) rig.step (nz.next());
        const double bad = rig.step (std::numeric_limits<double>::quiet_NaN());
        bool fine = bad == 0.0;
        for (int i = 0; i < 30000; ++i) fine = fine && std::isfinite (rig.step (nz.next()));
        check (fine, "during a fade: NaN gives 0, afterwards finite");
    }

    std::printf (fails ? "\n%d test(s) failed\n" : "\nAll tests passed\n", fails);
    return fails ? 1 : 0;
}
