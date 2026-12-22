#pragma once
#include "FilterModels.h"
#include "LadderFilter.h"
#include "OtaCascade.h"
#include "StateVariable.h"
#include "DiodeLadder.h"
#include "LowPassGate.h"
#include "PhaseChain.h"
#include <cmath>
#include <complex>
#include <limits>

/**
    One filter channel that can be any cell of the matrix (model x response x slope), tested in tests/slot_test.cpp.
    Independent of JUCE.

    Eight cores, one instance each:
      legacy   the ladder of today, only its low pass taps, fed with ladderIn and k exactly as the callers compute them
      mixed    a second ladder for the band pass and high pass cells of the Transistor Ladder (pole mixer on its taps)
      linear   LinearCascade
      ota      OtaCascade
      svf      StateVariable
      diode    DiodeLadder
      gate     LowPassGate
      phase    Allpass and Phaser share one PhaseChain. It owns its internal transitions.
    With Transistor Ladder and low pass and no fade running, process() is exactly
        ladder.process (ladderIn, g, k);  return ladder.stage (slope);
    plus one test for a non finite result that does not touch the arithmetic. Nothing else is computed.

    Selection (review docs/codex-filtermodelle-2026-12-22.md, sections 3.6 and 8.5):
    - A new cell fades over fadeSeconds with a smoothstep ramp w. On entry from a different core, the
      phase chain first runs unheard for preRollSeconds with a soft input attack. During this interval a new
      pole count restarts the warm-up and returning to the source cancels it without affecting the output.
    - Within the phase rows PhaseChain owns selection, reversals and timing. A request to leave these rows
      waits for the internal transition. The two chains inside PhaseChain count as one slot core.
    - Within one core there is one instance: the pole mixer weights and the input gain are interpolated,
      c = (1 - w) cA + w cB, which equals mixing the two outputs as long as the input gain stays (section 3.6). The
      legacy ladder mixes two of its taps, the state variable filter two of its outputs.
    - Between two cores both run on the same input and their outputs are mixed linearly in amplitude,
      y = (1 - w) yOld + w yNew (not equal power: it is the same signal through two filters). The new core starts
      from silence: handing over the stage voltages (section 8.5, "Zustandsuebernahme") was measured in a copy of the
      headers and was not better (tests/slot_test.cpp prints the dips, the report of Task 4 has both numbers).
    - A core that is neither the target nor the fading source is not computed. When a fade ends, the core that
      fell silent is reset, so that it starts from silence the next time.
    - A further select during a fade: back to the source reverses the ramp (smoothstep (1 - t) = 1 - smoothstep (t),
      so the output stays continuous), the running target again cancels a waiting request, any other cell waits and
      starts when the running fade is done (only the latest request is kept). Never more than two cores run.

    Input gain of the cores other than the legacy ladder: x (1 + bass k) for a low pass cell of a four pole core,
    with k the feedback that core uses. The diode ladder splits this gain equally before and after the
    core. Other cells take x. Within a core this gain is interpolated together with the mixer weights.

    Call prepare with the internal sample rate before processing. A non-finite audio sample clears the
    affected core. Invalid controls may be handled locally, e.g. by treating resonance as zero. A finite
    output in that case need not be silent.
*/
namespace fmodel
{
/** Feedback k a four pole cell uses for res and sat (Transistor Ladder: LadderFilter::maxFeedback (sat) * res).
    0 for the state variable filter, which has no bass compensation. */
inline double cellFeedback (int model, double res, double sat) noexcept
{
    const double r = res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res);
    switch (model)
    {
        case ladder:     return LadderFilter::maxFeedback (sat) * r;
        case linear:     return LinearCascade::maxFeedback() * r;
        case otaCascade: return OtaCascade::feedback (r, sat);
        case diodeLadder: return DiodeLadder::feedback (r, sat);
        default:      return 0.0;
    }
}

/** Limit the small-signal estimate near self-oscillation. The real filter and the host
    tail calculation need the full feedback. Other models have their own limits. */
inline double curveResonance (const Cell& c, double res, double sat) noexcept
{
    if (c.model != ladder && c.model != otaCascade) return res;
    const double maxK = c.model == otaCascade ? OtaCascade::displayFeedback : 3.9;
    const double limit = maxK / cellFeedback (c.model, 1.0, sat);
    return res > limit ? limit : res;
}

/** Input gain of a cell from the driven signal x: 1 + bass k for the low pass cells of the four pole models, 1 for
    every other cell. For the legacy ladder the callers compute the same factor themselves (ladderIn).
    For a response plot, pass curveResonance to both inputGain and magnitude, then multiply them. */
inline double inputGain (const Cell& c, double res, double sat, double bass) noexcept
{
    return usesBassCompensation (c.model, c.type) ? 1.0 + bass * cellFeedback (c.model, res, sat) : 1.0;
}

class Slot
{
public:
    /** Length of a fade between two cells. */
    static constexpr double fadeSeconds = 0.060;
    static constexpr double phaseTransitionSeconds = PhaseChain::preRollSeconds + fadeSeconds;

    static double blendWeight (double t) noexcept { return t * t * (3.0 - 2.0 * t); }

    /** The rate the filter runs at (oversampled). Resets every core. */
    void prepare (double sampleRate) noexcept
    {
        const double fs = sampleRate > 1.0 ? sampleRate : 1.0;
        gateCore.prepare (fs);
        phaseCore.prepare (fs);
        fadeLength = (int) std::lround (fadeSeconds * fs);
        if (fadeLength < 1) fadeLength = 1;
        preLength = (int) std::lround (PhaseChain::preRollSeconds * fs);
        rampLength = (int) std::lround (PhaseChain::inputRampSeconds * fs);
        if (rampLength < 1) rampLength = 1;
        rampInv = 1.0 / rampLength;
        fadeInv = 1.0 / fadeLength;
        reset();
    }

    /** Clears every core. A running fade jumps to its target (a waiting request included). A select before the next
        process applies without a fade. */
    void reset() noexcept
    {
        legacyFilter.reset();
        mixLadder.reset();
        linearCore.reset();
        otaCore.reset();
        svfCore.reset();
        diodeCore.reset();
        gateCore.reset();
        settleGate = false;
        if (waiting)
            to = make (pending);
        phaseCore.reset();
        if (to.core == kPhase) selectPhase (to.cell);
        from = to;
        fadingNow = false;
        waiting = false;
        pos = 0;
        fresh = true;
    }

    void setIterations (int n) noexcept
    {
        legacyFilter.setIterations (n);
        mixLadder.setIterations (n);
        otaCore.setIterations (n);
        svfCore.setIterations (n);
        diodeCore.setIterations (n);
    }

    /** The ladder of the legacy path (Transistor Ladder, low pass). The callers keep their existing code for its
        saturation smoothing (setSaturation). */
    LadderFilter& ladderFilter() noexcept                  { return legacyFilter; }

    /** Only the first select after construction, prepare or reset can switch directly, and only before
        the first process call. Later changes follow the transition rules above. */
    void select (int model, int type, int slope) noexcept
    {
        const Cell c = nearest (model, type, slope);
        if (fresh)
        {
            fresh = false;
            const Target next = make (c);
            if (next.core != to.core)
                clear (to.core);                           // silent anyway, kept clean
            to = from = next;
            if (to.core == kPhase)
            {
                phaseCore.reset();
                selectPhase (c);
            }
            fadingNow = waiting = false;
            pos = 0;
            return;
        }
        if (to.core == kPhase && phaseRow (c.model))
        {
            waiting = false;
            if (same (c, to.cell)) return;
            if (pos < 0 && c.slope != to.cell.slope)
            {
                // A different pole count while still unheard gets a full warm start.
                phaseCore.reset();
                pos = -preLength;
            }
            selectPhase (c);
            to.cell = c;
            return;
        }
        if (fading())
        {
            if (same (c, to.cell))
                waiting = false;                           // the running target again: forget a waiting request
            else if (fadingNow && same (c, from.cell))
            {
                if (pos < 0)
                {
                    clear (kPhase);
                    to = from;
                    pos = 0;
                    fadingNow = waiting = false;
                    return;
                }
                const Target swap = from;                  // back to the source: reverse the ramp
                from = to;
                to = swap;
                pos = fadeLength - pos;
                waiting = false;
            }
            else
            {
                pending = c;                               // a third cell starts when this fade is done
                waiting = true;
            }
            return;
        }
        if (! same (c, to.cell))
            begin (c);
    }

    /** The target: the latest request. */
    Cell cell() const noexcept                             { return waiting ? pending : to.cell; }
    bool isSilent() const noexcept                        { return to.core == kGate && ! fadingNow && gateCore.isSilent(); }
    bool fading() const noexcept                           { return fadingNow || (to.core == kPhase && phaseCore.fading()); }
    /** Number of cores computed per sample: 1, or 2 during a fade between two cores (never more). */
    int runningCores() const noexcept                      { return fadingNow && from.core != to.core ? 2 : 1; }

    /** One sample.
        ladderIn: input for the legacy ladder exactly as the caller computes it today (drive, bass compensation)
        x:        the driven signal without bass compensation, for everything else
        g:        tan(pi fc / fs)
        k:        feedback for the legacy ladder exactly as today (the second ladder uses it as well)
        res, sat, bass: 0 to 1, already smoothed by the caller. sat also sets the saturation of the second ladder,
                  the caller sets the one of the legacy ladder through ladderFilter(). sat must be the same smoothed
                  value the caller gives to ladderFilter().setSaturation, already stepped with
                  LadderFilter::saturationStep: a raw jump from 0 brings back the known impulse (2026-12-14) in the
                  second ladder, the OTA cascade and the state variable filter. */
    double process (double ladderIn, double x, double g, double k, double res, double sat, double bass) noexcept
    {
        if (fresh) fresh = false;                          // a sample has run: from now on every select fades
        if (! fadingNow && to.core == kLegacy)
        {
            legacyFilter.process (ladderIn, g, k);
            const double y = legacyFilter.stage (to.cell.slope);
            if (std::isfinite (y + legacyFilter.stage (3)))
                return y;
            legacyFilter.reset();
            return 0.0;
        }

        return processOther (ladderIn, x, g, k, res, sat, bass);
    }

private:
    // Keep the steady ladder path small enough to inline in the audio loop.
    double processOther (double ladderIn, double x, double g, double k, double res, double sat, double bass) noexcept
    {
        if (! fadingNow)
        {
            const double y = run (to, to, 1.0, ladderIn, x, g, k, res, sat, bass);
            if (waiting && ! phaseCore.fading()) begin (pending);
            return y;
        }

        // Negative positions warm the incoming phase core. Return the source sample directly,
        // so cancelling even a long pre-roll is bit-identical to never having requested it.
        if (pos < 0)
        {
            const int age = preLength + (++pos);
            const double gain = age < rampLength ? blendWeight (age * rampInv) : 1.0;
            phaseCore.process (gain * x, g, res, sat);
            return run (from, from, 1.0, ladderIn, x, g, k, res, sat, bass);
        }
        const bool done = ++pos >= fadeLength;
        const double w = done ? 1.0 : blendWeight (pos * fadeInv);

        double y;
        if (from.core == to.core)
            y = run (from, to, w, ladderIn, x, g, k, res, sat, bass);
        else
        {
            const double a = run (from, from, 1.0, ladderIn, x, g, k, res, sat, bass);
            const double b = run (to, to, 1.0, ladderIn, x, g, k, res, sat, bass);
            y = done ? b : a + w * (b - a);
        }

        if (done)
            finish();
        return y;
    }

public:
    /** Saturation of stage i (0 to 3) of the selected model, for the display (0 = linear). */
    double stageSaturation (int i) const noexcept
    {
        if (i < 0 || i > 3)
            return 0.0;
        switch (to.core)
        {
            case kLegacy: return legacyFilter.saturation (i);
            case kMixed:  return mixLadder.saturation (i);
            case kOta:    return otaCore.stageSaturation (i);
            case kSvf:    return svfCore.stageSaturation (i);
            case kDiode:  return diodeCore.stageSaturation (i);
            default:      return 0.0;
        }
    }

    /** Number of active filter stages. Nonlinear stage meters have at most four channels. */
    int stages() const noexcept
    {
        if (to.core == kPhase) return PhaseChain::poles (phaseCore.slope());
        if (to.core == kGate) return to.cell.slope + 1;
        return to.cell.model == stateVariable && to.cell.slope != 3 ? 2 : 4;
    }

private:
    enum Core { kLegacy = 0, kMixed = 1, kLinear = 2, kOta = 3, kSvf = 4, kDiode, kGate, kPhase };

    struct Target
    {
        Cell cell;
        int core = kLegacy;
        Mix mix { { 0.0, 0.0, 0.0, 0.0, 1.0 } };
        bool bassComp = true;
    };

    static bool same (const Cell& a, const Cell& b) noexcept
    {
        return a.model == b.model && a.type == b.type && a.slope == b.slope;
    }

    static Target make (const Cell& c) noexcept
    {
        Target r;
        r.cell = c;
        switch (c.model)
        {
            case linear:        r.core = kLinear; break;
            case otaCascade:    r.core = kOta; break;
            case stateVariable: r.core = kSvf; break;
            case diodeLadder:   r.core = kDiode; break;
            case lowPassGate:   r.core = kGate; break;
            case allpass:
            case phaser:        r.core = kPhase; break;
            default:            r.core = c.type == lowPass ? kLegacy : kMixed; break;
        }
        if (r.core == kMixed || r.core == kOta || r.core == kLinear) r.mix = poleMix (c.type, c.slope);
        r.bassComp = usesBassCompensation (c.model, c.type);
        return r;
    }

    void selectPhase (const Cell& c) noexcept
    {
        phaseCore.select (c.model == phaser ? PhaseChain::phaserMode : PhaseChain::allpassMode, c.slope);
    }

    void begin (const Cell& c) noexcept
    {
        from = to;
        to = make (c);
        // Joining a sustained tone should not re-trigger the optical attack.
        settleGate = to.core == kGate && from.core != kGate;
        pos = 0;
        if (to.core == kPhase)
        {
            phaseCore.reset();
            selectPhase (c);
            pos = -preLength;
        }
        fadingNow = true;
        waiting = false;
    }

    void finish() noexcept
    {
        if (from.core != to.core)
            clear (from.core);
        from = to;
        fadingNow = false;
        pos = 0;
        // A pole change requested during the audible part can outlast the slot ramp.
        if (waiting && ! phaseCore.fading()) begin (pending);
    }

    void clear (int core) noexcept
    {
        switch (core)
        {
            case kLegacy: legacyFilter.reset(); break;
            case kMixed:  mixLadder.reset(); break;
            case kLinear: linearCore.reset(); break;
            case kOta:    otaCore.reset(); break;
            case kDiode:  diodeCore.reset(); break;
            case kGate:   gateCore.reset(); break;
            case kPhase:  phaseCore.reset(); break;
            default:      svfCore.reset(); break;
        }
    }

    /** One sample of the core of a and b (the same core), mixing cell a with weight 1 - w and cell b with weight w. */
    double run (const Target& a, const Target& b, double w, double ladderIn, double x, double g, double k,
                double res, double sat, double bass) noexcept
    {
        double y;
        switch (b.core)
        {
            case kLegacy:
            {
                legacyFilter.process (ladderIn, g, k);
                const double ya = legacyFilter.stage (a.cell.slope), yb = legacyFilter.stage (b.cell.slope);
                y = ya + w * (yb - ya);
                if (std::isfinite (y + legacyFilter.stage (3)))
                    return y;
                break;
            }
            case kMixed:
            {
                // Only band pass and high pass cells live here, none has bass compensation.
                mixLadder.setSaturation (sat);
                mixLadder.process (x, g, k);
                const Mix m = blend (a.mix, b.mix, w);
                y = mixLadder.mixed (m.c);
                if (std::isfinite (y))
                    return y;
                break;
            }
            case kLinear:
            {
                const double kk = LinearCascade::maxFeedback() * (res < 0.0 ? 0.0 : (res > 1.0 ? 1.0 : res));
                const double gain = blendGain (a, b, w, bass * kk);
                y = linearCore.process (gain * x, g, res, blend (a.mix, b.mix, w));
                if (std::isfinite (y))
                    return y;
                break;
            }
            case kOta:
            {
                const double gain = blendGain (a, b, w, bass * OtaCascade::feedback (res, sat));
                y = otaCore.process (gain * x, g, res, sat, blend (a.mix, b.mix, w));
                if (std::isfinite (y))
                    return y;
                break;
            }
            case kDiode:
            {
                // Split compensation across the input and output to preserve headroom at high feedback.
                const double gain = std::sqrt (1.0 + bass * DiodeLadder::feedback (res, sat));
                diodeCore.process (x * gain, g, res, sat);
                const double ya = diodeCore.output (a.cell.slope);
                y = gain * (ya + w * (diodeCore.output (b.cell.slope) - ya));
                if (std::isfinite (y)) return y;
                break;
            }
            case kGate:
            {
                if (settleGate) { gateCore.settle (g); settleGate = false; }
                gateCore.process (x, g, res, sat);
                const double ya = gateCore.output (a.cell.slope);
                y = ya + w * (gateCore.output (b.cell.slope) - ya);
                if (std::isfinite (y)) return y;
                break;
            }
            case kPhase:
            {
                y = phaseCore.process (x, g, res, sat);
                if (std::isfinite (y)) return y;
                break;
            }
            default:
            {
                svfCore.process (x, g, res, sat);
                const double ya = svfCore.output (a.cell.type, a.cell.slope);
                y = w >= 1.0 ? svfCore.output (b.cell.type, b.cell.slope)
                             : ya + w * (svfCore.output (b.cell.type, b.cell.slope) - ya);
                if (std::isfinite (y))
                    return y;
                break;
            }
        }
        clear (b.core);
        return 0.0;
    }

    static Mix blend (const Mix& a, const Mix& b, double w) noexcept
    {
        Mix m;
        for (int i = 0; i < 5; ++i)
            m.c[i] = a.c[i] + w * (b.c[i] - a.c[i]);
        return m;
    }

    /** Input gain 1 + bass k of the low pass cells, 1 for the others, interpolated from a to b. */
    static double blendGain (const Target& a, const Target& b, double w, double bassK) noexcept
    {
        const double ga = a.bassComp ? 1.0 + bassK : 1.0;
        const double gb = b.bassComp ? 1.0 + bassK : 1.0;
        return ga + w * (gb - ga);
    }

    LadderFilter legacyFilter;
    LadderFilter mixLadder;
    LinearCascade linearCore;
    OtaCascade otaCore;
    StateVariable svfCore;
    DiodeLadder diodeCore;
    LowPassGate gateCore;
    bool settleGate = false;
    PhaseChain phaseCore;

    Target from, to;
    Cell pending;
    // Match the gate and PhaseChain before prepare() at the default internal rate of 192 kHz.
    int pos = 0, fadeLength = 11520, preLength = 57600, rampLength = 9600;
    double fadeInv = 1.0 / fadeLength;
    double rampInv = 1.0 / rampLength;
    bool fadingNow = false, waiting = false, fresh = true;
};

/** Small signal gain (linear, not dB) of any cell from the input of its core (for bass compensation
    see inputGain), with the frequency warping of the trapezoidal rule. For plots pass curveResonance to
    both functions so the small-signal gain and bass compensation agree near self-oscillation. The OTA
    core also bounds its own magnitude when called directly. */
inline double magnitude (const Cell& c, double hz, double cutoffHz, double res, double sat, double sampleRate) noexcept
{
    const Cell v = nearest (c.model, c.type, c.slope);
    switch (v.model)
    {
        case linear:        return LinearCascade::magnitude (v.type, v.slope, hz, cutoffHz, res, sampleRate);
        case otaCascade:    return OtaCascade::magnitude (v.type, v.slope, hz, cutoffHz, res, sat, sampleRate);
        case diodeLadder:   return DiodeLadder::magnitude (v.slope, hz, cutoffHz, res, sat, sampleRate);
        case lowPassGate:   return LowPassGate::magnitude (v.slope, hz, cutoffHz, res, sampleRate);
        case allpass:
        case phaser:        return PhaseChain::magnitude (v.model == phaser ? PhaseChain::phaserMode : PhaseChain::allpassMode,
                                                          v.slope, hz, cutoffHz, res, sampleRate);
        case stateVariable: return StateVariable::magnitude (v.type, v.slope, hz, cutoffHz, res, sat, sampleRate);
        default:
        {
            const double k   = cellFeedback (ladder, res, sat);
            const double fny = 0.4999999 * sampleRate;
            const double f   = hz < 0.0 ? 0.0 : (hz > fny ? fny : hz);
            const double w   = std::tan (3.14159265358979323846 * f / sampleRate) / LadderFilter::coefficient (cutoffHz, sampleRate);
            const Mix m      = poleMix (v.type, v.slope);
            const std::complex<double> L = 1.0 / std::complex<double> (1.0, w);
            const std::complex<double> L2 = L * L;
            std::complex<double> num = m.c[4];
            for (int i = 3; i >= 0; --i)
                num = num * L + m.c[i];
            return std::abs (num / (1.0 + k * L2 * L2));
        }
    }
}

/** Seconds until the resonant peak of any cell has decayed by 60 dB in the small signal (slowest pole, review
    section 4.5). Use the actual resonance here. The host tail applies its own guard at k >= 3.9 for
    the transistor ladder. The OTA tail becomes infinite at k >= 4. */
inline double ringSeconds (const Cell& c, double cutoffHz, double res, double sat, double sampleRate) noexcept
{
    switch (c.model)
    {
        case linear:        return LinearCascade::ringSeconds (cutoffHz, res, sampleRate);
        case otaCascade:    return OtaCascade::ringSeconds (cutoffHz, res, sat, sampleRate);
        case diodeLadder:   return DiodeLadder::ringSeconds (cutoffHz, res, sat, sampleRate);
        case lowPassGate:   return LowPassGate::ringSeconds (cutoffHz, res, sampleRate);
        case allpass:
        case phaser:        return PhaseChain::ringSeconds (c.model == phaser ? PhaseChain::phaserMode : PhaseChain::allpassMode,
                                                            c.slope, cutoffHz, res, sampleRate);
        case stateVariable: return StateVariable::ringSeconds (cutoffHz, res, sat, sampleRate);
        default:
        {
            const double k = cellFeedback (ladder, res, sat);
            if (k >= 4.0)
                return std::numeric_limits<double>::infinity();
            const double g = LadderFilter::coefficient (cutoffHz, sampleRate);
            const double a = std::sqrt (std::sqrt (k)) * 0.70710678118654752440;
            const std::complex<double> p (-1.0 + a, a);
            const double r = std::abs ((1.0 + g * p) / (1.0 - g * p));
            if (! (r < 1.0))
                return std::numeric_limits<double>::infinity();
            return -std::log (1000.0) / (sampleRate * std::log (r));
        }
    }
}
}
