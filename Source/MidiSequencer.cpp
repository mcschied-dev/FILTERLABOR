#include "MidiSequencer.h"

using namespace juce;

bool MidiSequencer::Score::empty() const
{
    for (auto& clip : clips) if (clip.count) return false;
    return true;
}

Result MidiSequencer::Score::validate() const
{
    if (bpm < 30 || bpm > 180 || bars < 1 || bars > 16) return Result::fail ("Use 30-180 BPM and 1-16 bars.");
    for (const auto& clip : clips)
    {
        if (clip.count < 0 || clip.count > limit) return Result::fail ("Maximum 96 notes per track.");
        for (auto& n : clip)
        {
            if (! isPositiveAndBelow (n.pitch, 128) || n.velocity < 1 || n.velocity > 127
                || ! isPositiveAndBelow (n.step, steps()) || n.length < 1 || n.length > steps() - n.step)
                return Result::fail ("Check note range, velocity and end of sequence.");
            for (auto* p = clip.begin(); p != &n; ++p)
                if (p->pitch == n.pitch && p->step < n.step + n.length && n.step < p->step + p->length)
                    return Result::fail ("Notes of the same pitch overlap.");
        }
    }
    return Result::ok();
}

std::unique_ptr<XmlElement> MidiSequencer::Score::snapshot() const
{
    auto root = std::make_unique<XmlElement> ("Sequencer");
    root->setAttribute ("bpm", bpm);
    root->setAttribute ("bars", bars);
    root->setAttribute ("loop", loop);
    for (int i = 0; i < lanes; ++i)
        for (auto& n : clips[(size_t) i])
        {
            auto* x = root->createNewChildElement ("Note");
            x->setAttribute ("lane", i);
            x->setAttribute ("step", n.step);
            x->setAttribute ("pitch", n.pitch);
            x->setAttribute ("length", n.length);
            x->setAttribute ("velocity", n.velocity);
        }
    return root;
}

Result MidiSequencer::Score::read (const XmlElement& xml, unsigned allowedLanes)
{
    Score next;
    next.bpm = xml.getIntAttribute ("bpm");
    next.bars = xml.getIntAttribute ("bars");
    next.loop = xml.getBoolAttribute ("loop");
    for (auto* x : xml.getChildIterator())
    {
        int i = x->getIntAttribute ("lane", -1);
        if (! x->hasTagName ("Note") || ! isPositiveAndBelow (i, lanes) || ! (allowedLanes & (1u << i))
            || ! next.clips[(size_t) i].add ({ x->getIntAttribute ("step", -1), x->getIntAttribute ("pitch", -1),
                                              x->getIntAttribute ("length"), x->getIntAttribute ("velocity") }))
            return Result::fail ("Invalid sequencer lane or note count.");
    }
    auto valid = next.validate();
    if (valid.wasOk()) *this = next;
    return valid;
}

Result MidiSequencer::set (const Score& score)
{
    auto result = score.validate();
    if (result.failed()) return result;
    const SpinLock::ScopedLockType lock (publish);
    edited = score;
    ++version;
    if (score.empty()) stop();
    return Result::ok();
}

Result MidiSequencer::start()
{
    if (edited.empty()) return Result::fail ("Add notes to an instrument first.");
    // A generation counter distinguishes a restart from an uninterrupted loop.
    cursor = 0;
    command.store ((command.load() + 2u) | 1u);
    return Result::ok();
}

void MidiSequencer::prepare (double sr, int block)
{
    stop();
    seen = transport = 0;
    rate = sr;
    step = -1;
    sounding = {};
    for (auto& buffer : events)
    {
        buffer.clear();
        // Even at 180 BPM the shortest step lasts 1/12 second.
        if (sr > 0) buffer.ensureSize ((size_t) (4096 * (2 + (int) (block * 12. / sr))));
    }
}

void MidiSequencer::reconcile (int offset, bool boundary)
{
    for (int i = 0; i < lanes; ++i)
    {
        auto& held = sounding[(size_t) i];
        auto& out = events[(size_t) i];
        int velocity[128] {};
        bool attack[128] {};
        if (step >= 0)
            for (auto& n : current.clips[(size_t) i])
                if (n.step <= step && step < n.step + n.length)
                {
                    velocity[n.pitch] = n.velocity;
                    attack[n.pitch] = boundary && n.step == step;
                }
        // Release before retriggering, including at the seam of a loop.
        for (int p = 0; p < 128; ++p)
            if (held[(size_t) p] && (! velocity[p] || attack[p]))
            {
                out.addEvent (MidiMessage::noteOff (1, p), offset);
                held[(size_t) p] = false;
            }
        for (int p = 0; p < 128; ++p)
            if (! held[(size_t) p] && velocity[p])
            {
                out.addEvent (MidiMessage::noteOn (1, p, (uint8) velocity[p]), offset);
                held[(size_t) p] = true;
            }
    }
}

void MidiSequencer::render (int samples)
{
    for (auto& out : events) out.clear();
    if (samples <= 0 || rate <= 0) return;
    auto requested = command.load();
    if (! (requested & 1u) && step < 0) return;
    const bool changed = seen != version.load();
    if (changed)
    {
        // Never block a device callback on an edit. A busy publisher costs at
        // most one block of edit latency, never a skipped note-off or clock tick.
        const SpinLock::ScopedTryLockType lock (publish);
        if (lock.isLocked())
        {
            untilNext *= (double) current.bpm / edited.bpm;
            current = edited;
            seen = version;
            if (step >= 0 && step < current.steps() && requested == transport && untilNext >= .5)
                reconcile (0, false);
        }
        else if (requested & 1u) requested = transport;
    }
    if (requested != transport)
    {
        if (step >= 0) { step = -1; reconcile (0, false); }
        untilNext = 0;
        transport = requested;
    }
    if (! (transport & 1u)) return;
    const double interval = rate * 15. / current.bpm;
    if (step >= current.steps()) untilNext = 0;
    while (roundToInt (untilNext) < samples)
    {
        const int offset = jmax (0, roundToInt (untilNext));
        if (++step >= current.steps())
        {
            if (! current.loop)
            {
                step = -1;
                reconcile (offset, false);
                auto expected = transport;
                transport &= ~1u;
                command.compare_exchange_strong (expected, transport);
                cursor = 0;
                return;
            }
            step = 0;
        }
        reconcile (offset, true);
        untilNext += interval;
    }
    // Keep fractional samples across blocks and loop boundaries.
    untilNext -= samples;
    cursor = jlimit (0., (double) current.steps(), step + 1. - untilNext / interval);
}
