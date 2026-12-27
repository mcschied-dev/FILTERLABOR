#include "LiveStudio.h"
#include "PluginProcessor.h"
#include <cmath>

using namespace juce;

bool Direction::valid() const
{
    return depth >= 1 && depth <= 100 && interval >= 10 && interval <= 600
        && (dwell == 0 || (dwell >= 60 && dwell <= 3600)) && fade >= 10 && fade <= 240;
}

// The temporary deck sounds alone at the hand-off. The master effects and
// external instruments run just once, downstream of both decks.
struct Conductor::Transition
{
    FilterlaborProcessor deck;
    AudioBuffer<float> audio;
    MidiBuffer empty;
    int64 pos = 0, end = 0, middle = 0, warmup = 0;
    float mix = 0;
    std::atomic<bool> reached { false }, switched { false }, cancel { false }, finished { false };
};

Conductor::Conductor (FilterlaborProcessor& owner) : app (owner) {}
Conductor::~Conductor() { stopTimer(); }

void Conductor::prepare (double, int)
{
    ++generation;
}

void Conductor::observe (float peak, bool guarded) noexcept
{
    if (guarded || peak > .72f) loud.store (true, std::memory_order_relaxed);
}

void Conductor::process (AudioBuffer<float>& b)
{
    if (! active || b.getNumSamples() == 0) return;
    const auto rate = app.getSampleRate();
    if (rate <= 0) return;
    clock = clock.load() + b.getNumSamples() / rate;
    const ScopedTryLock guard (lock);
    if (! guard.isLocked() || ! transition || transition->finished || generation != device) return;
    auto& t = *transition;
    for (int offset = 0; offset < b.getNumSamples();)
    {
        const int n = jmin (b.getNumSamples() - offset, t.audio.getNumSamples());
        AudioBuffer<float> part (t.audio.getArrayOfWritePointers(), 2, n);
        t.deck.processBlock (part, t.empty);
        const bool cancelling = t.cancel;
        const bool switched = t.switched;
        for (int i = 0; i < n; ++i)
        {
            if (cancelling) t.mix = jmax (0.f, t.mix - (float) (1.0 / (.35 * rate)));
            else
            {
                if (t.pos < t.middle || switched) ++t.pos;
                else t.reached = true;
                const double x = t.pos <= t.middle ? (double) t.pos / t.middle
                    : jlimit (0., 1., (double) (t.end - t.pos) / (t.end - t.middle - t.warmup));
                t.mix = (float) (x * x * (3 - 2 * x));
            }
            // Complementary gains keep correlated sources from adding up.
            for (int c = 0; c < 2; ++c)
            {
                auto& dry = b.getWritePointer (c)[offset + i];
                dry += (part.getSample (c, i) - dry) * t.mix;
            }
        }
        if (t.pos >= t.end || (cancelling && t.mix == 0)) { t.finished = true; break; }
        offset += n;
    }
}

void Conductor::anchor()
{
    selected = app.dronePresetName();
    lanes.clear();
    for (const char* id : { "cutoff", "revWidth", "revDamp", "droneWidth", "droneFilterMove", "droneDrift", "revMix" })
    {
        auto* p = app.apvts.getParameter (id);
        const float v = p->getValue();
        lanes.push_back ({ p, v, v, v, v });
    }
    const double now = clock.load();
    nextEdit = now + 2;
    nextPreset = now + settings.dwell;
    lastLane = -1;
}

Result Conductor::start (Direction direction)
{
    if (! direction.valid()) return Result::fail ("Invalid conductor settings");
    if (transition || app.evolutionRunning() || app.mutationBusy()) return Result::fail ("A transition is already running.");
    if (app.getSampleRate() <= 0 || app.apvts.getRawParameterValue ("droneOn")->load() < .5f)
        return Result::fail ("Start the drone first.");
    settings = direction;
    action.clear();
    automatic = true;
    anchor();
    device = generation.load();
    loud = false;
    quietUntil = 0;
    active = true;
    startTimerHz (25);
    return Result::ok();
}

Result Conductor::cue (int preset, int seconds)
{
    if (transition || app.evolutionRunning() || app.mutationBusy()) return Result::fail ("A transition is already running.");
    if (app.getSampleRate() <= 0 || app.apvts.getRawParameterValue ("droneOn")->load() < .5f)
        return Result::fail ("Start the drone first.");
    return begin (preset, seconds);
}

Result Conductor::begin (int preset, int seconds)
{
    if (preset < dronePresets::first || preset > dronePresets::count || seconds < 10 || seconds > 240)
        return Result::fail ("Invalid preset or duration.");
    const auto rate = app.getSampleRate();
    const int block = jmax (16, app.getBlockSize());
    device = generation.load();
    auto next = std::make_unique<Transition>();
    next->deck.setRateAndBufferSizeDetails (rate, block);
    next->deck.prepareToPlay (rate, block);
    next->deck.applyDronePreset (preset, true);
    auto* g = next->deck.apvts.getParameter ("gain");
    g->setValueNotifyingHost (g->convertTo0to1 (0.f));
    next->audio.setSize (2, block);
    next->end = (int64) (rate * seconds);
    next->middle = (int64) (.63 * next->end);
    next->warmup = (int64) (rate * jmin (3., seconds * .12));
    selected = app.dronePresetName();
    lastPreset = app.dronePresetChoice();
    destination = preset;
    lanes.clear();
    action = next->deck.dronePresetName();
    { const ScopedLock l (lock); transition = std::move (next); }
    active = true;
    startTimerHz (25);
    return Result::ok();
}

void Conductor::manual (const String& id)
{
    for (auto& lane : lanes) if (lane.p->getParameterID() == id) lane.manual = true;
}

void Conductor::stop()
{
    automatic = false;
    lanes.clear();
    if (transition && ! transition->finished && generation == device)
    {
        transition->cancel = true;
        return;
    }
    active = false;
    destination = 0;
    action.clear();
    stopTimer();
    std::unique_ptr<Transition> old;
    { const ScopedLock l (lock); old.swap (transition); }
}

String Conductor::status() const
{
    if (transition) return (transition->cancel ? String ("Stop") : String ("Crossfade")) + " / " + action;
    if (! automatic) return "Off";
    if (clock.load() < quietUntil) return "Hold";
    return (settings.dwell ? String ("Journey") : String ("Drift")) + (action.isEmpty() ? String() : " / " + action);
}

void Conductor::timerCallback() { update (clock.load()); }

void Conductor::update (double now)
{
    if (generation != device || app.evolutionRunning() || app.mutationBusy()
        || app.apvts.getRawParameterValue ("droneOn")->load() < .5f || selected != app.dronePresetName())
    {
        stop();
        return;
    }
    if (transition)
    {
        auto& t = *transition;
        if (t.finished)
        {
            const bool resume = automatic && ! t.cancel;
            stop();
            if (resume) start (settings);
        }
        else if (t.reached && ! t.switched && ! t.cancel)
        {
            app.applyDronePreset (destination, false);
            selected = app.dronePresetName();
            t.switched = true;
        }
        return;
    }
    if (! automatic) return;
    if (loud.exchange (false))
    {
        quietUntil = now + 6.;
        for (auto& lane : lanes) lane.length = 0;
    }
    if (now < quietUntil) return;
    if (settings.dwell && now >= nextPreset)
    {
        int preset;
        do preset = rng.nextInt (Range<int> (dronePresets::first, dronePresets::count + 1));
        while (preset == app.dronePresetChoice() || preset == lastPreset);
        if (begin (preset, settings.fade).failed()) stop();
        return;
    }
    drift (now);
}

void Conductor::drift (double now)
{
    for (auto& lane : lanes)
    {
        if (std::abs (lane.p->getValue() - lane.last) > .00001f) lane.manual = true;
        if (lane.manual || lane.length <= 0) continue;
        const auto f = jlimit (0.f, 1.f, (float) ((now - lane.start) / lane.length));
        const float target = lane.from + (lane.target - lane.from) * f * f * (3 - 2 * f);
        lane.p->beginChangeGesture();
        lane.p->setValueNotifyingHost (target);
        lane.p->endChangeGesture();
        lane.last = lane.p->getValue();
        if (f >= 1.f) lane.length = 0;
    }
    if (now < nextEdit) return;
    nextEdit = now + settings.interval * (.8 + .4 * rng.nextDouble());
    // Each movement returns to the original neighbourhood. Avoid random walks,
    // filter resonance, tuning changes, the master chain and inactive effects.
    static constexpr float reach[] = { .075f, .14f, .09f, .12f, .08f, .055f, .065f };
    for (int attempt = 0; attempt < 18; ++attempt)
    {
        int i = lastLane < 0 && ! attempt ? 0 : rng.nextInt ((int) lanes.size());
        auto& lane = lanes[(size_t) i];
        if (i == lastLane || lane.manual) continue;
        if ((i == 1 || i == 2 || i == 6) && lanes.back().anchor < .01f) continue;
        const float sign = rng.nextBool() ? 1.f : -1.f;
        const float target = jlimit (0.f, 1.f, lane.anchor + sign * reach[i] * settings.depth * .01f * (.5f + .5f * rng.nextFloat()));
        if (std::abs (target - lane.last) < .0002f) continue;
        lane.from = lane.last;
        lane.target = target;
        lane.start = now;
        lane.length = jmin (45., settings.interval * (.35 + .35 * rng.nextDouble()));
        lastLane = i;
        action = lane.p->getName (32);
        break;
    }
}
