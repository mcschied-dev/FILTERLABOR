// Test of the conductor of the veil (Source/VeilConductor.h): when the net takes another figure and why, when
// it lets go, when the camera comes near, what a live capture does. Without JUCE and without a graphics card:
// the conductor decides from what is heard, once per picture, and the pictures themselves are looked at in
// the particle test.
//   cmake --build build --target veil_test && ./build/veil_test
#include "../Source/VeilConductor.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <vector>

namespace
{
int failures = 0;
void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

// A sound as the listener would report it: a hump in the spectrum, a level and a stereo width.
struct Sound
{
    float level = 0.6f;         // 0 is silence
    float centre = 8.0f;        // the band the hump sits on, 0 .. 23
    float spread = 5.0f;        // how many bands it covers
    float width = 0.1f;
    float tail = 0.0f;
};

particle::Drive heard (const Sound& s, double t)
{
    particle::Drive d;
    if (s.level <= 0.0f) return d;
    // a standing sound is never quite still: a slow swell of a few per cent and a little flutter in its onsets
    const float swell = 1.0f + 0.04f * (float) std::sin (t * 0.9) + 0.03f * (float) std::sin (t * 0.37 + 1.0);
    for (int i = 0; i < particle::numBands; ++i)
    {
        const float x = ((float) i - s.centre) / s.spread;
        d.bands[(size_t) i] = std::min (1.0f, s.level * swell * std::exp (-x * x));
    }
    auto mean = [&] (int from, int to) { float sum = 0.0f; for (int i = from; i < to; ++i) sum += d.bands[(size_t) i]; return sum / (float) (to - from); };
    d.bass = mean (0, 6);
    d.mid = mean (6, 16);
    d.high = mean (16, 24);
    d.level = std::min (1.0f, s.level * swell);
    d.flux = 0.10f + 0.05f * (float) std::sin (t * 7.0);
    d.motion = 0.2f;
    d.width = s.width;
    d.tail = s.tail;
    return d;
}

struct Moment
{
    double at = 0.0;
    int from = 0, to = 0;
    float mix = 0.0f, apart = 0.0f, swarm = 0.0f, nearness = 0.0f, crystalAge = -1.0f, flow = 0.0f, tension = 0.0f, spread = 0.0f, slack = 0.0f, lead = 0.0f;
    bool underWay = false;
    uint32_t changes = 0, lights = 0;
    float opening = 0.0f;       // how far the opening between two folds is open
    float out = 0.0f;           // how far the thread that is furthest out is out
    float far = 0.0f;           // how far its highest point lies from its place in the sheet
    float rim = 0.0f;           // where the tip that is nearest to the rim of the picture lies (1 is the rim)
    float beyond = 0.0f;        // how much further out than its own root (or than 0.86 of the picture) a tip lies
    int threads = 0;            // how many threads are out
    bool oneSide = true;        // all of them on the same side
    float still = 0.0f;         // 1 while the crystal holds the net
    float tipX[3] {}, tipY[3] {};   // where the tip of each thread lies in the picture, in half heights of it
    bool tipOut[3] {};
};

struct Run
{
    explicit Run (uint32_t seed = 1, int picturesASecond = 30) : fps (picturesASecond) { conductor.reset (seed); }

    using Script = std::function<Sound (double)>;
    /** Plays a script for some seconds. captureAt: a live capture that succeeded at that time. pad: where the pad stands. */
    void play (const Script& script, double seconds, double captureAt = -1.0, const std::function<void (double, float&, float&)>& pad = {})
    {
        const long pictures = (long) std::lround (seconds * fps);
        for (long i = 0; i < pictures; ++i)
        {
            t += 1.0 / fps;
            const float dt = 1.0f / (float) fps;
            const particle::Drive d = heard (script (t), t);
            ear.hear (d, dt);
            veil::Input in;
            in.dt = dt;
            in.seconds = t;
            in.raw = d;
            in.eased = ear.moving;
            in.onset = ear.onset;
            in.happening = ear.happening;
            in.aspect = aspect;
            // as the view does it: the capture is told until the conductor has taken note of it
            in.captured = captureAt >= 0.0 && ! captured && t >= captureAt;
            const uint32_t heardBefore = conductor.capturesHeard();
            if (pad) { in.padKnown = true; pad (t, in.padX, in.padY); }
            const veil::Score& s = conductor.advance (in);
            if (in.captured) { ++told; captured = conductor.capturesHeard() != heardBefore; }
            Moment m;
            m.at = t; m.from = s.from; m.to = s.to; m.mix = s.mix; m.apart = s.apart; m.swarm = s.swarm; m.nearness = s.nearness;
            m.crystalAge = s.crystalAge; m.flow = s.flow; m.tension = s.tension; m.spread = s.spread; m.slack = s.slack; m.lead = s.lead;
            m.underWay = conductor.underWay(); m.changes = conductor.changesEver(); m.lights = conductor.pulsesEver();
            {
                // the opening and the threads that span out, and where their tips lie in the picture
                m.opening = std::max (s.openings[0].open, s.openings[1].open);
                m.still = s.crystalAge >= 0.0f ? 1.0f - s.crystalRelease : 0.0f;
                const veil::Vec ahead = veil::normalised (s.eye - s.centre);
                const veil::Vec right = veil::normalised (veil::Vec { ahead.z, 0.0f, -ahead.x });
                const veil::Vec above { ahead.y * right.z, ahead.z * right.x - ahead.x * right.z, -ahead.y * right.x };
                float sideSeen = 0.0f;
                for (size_t k = 0; k < s.strands.size(); ++k)
                {
                    const auto& strand = s.strands[k];
                    finite = finite && std::isfinite (strand.out) && std::isfinite (strand.reach.x) && std::isfinite (strand.reach.y) && std::isfinite (strand.reach.z)
                                    && std::isfinite (strand.u) && std::isfinite (strand.row) && strand.out >= 0.0f && strand.out <= 1.0f;
                    if (strand.out <= 0.02f) continue;
                    ++m.threads;
                    m.out = std::max (m.out, strand.out);
                    m.far = std::max (m.far, strand.out * std::sqrt (veil::dot (strand.reach, strand.reach)));
                    const float across = veil::dot (strand.reach, right);
                    if (sideSeen * across < 0.0f) m.oneSide = false;
                    if (sideSeen == 0.0f) sideSeen = across;
                    const auto inPicture = [&] (veil::Vec p)
                    {
                        const float away = veil::dot (s.eye - p, ahead);
                        const veil::Vec off = p - s.centre;
                        return std::max (std::abs (veil::dot (off, right)) / (veil::sheet::viewTangent * aspect * away), std::abs (veil::dot (off, above)) / (veil::sheet::viewTangent * away));
                    };
                    const veil::Vec root = veil::sheet::placeAt (conductor.layout(), strand.u + strand.skew * strand.half, strand.row, conductor.folded());
                    const float tipAt = inPicture (root + strand.reach * strand.out);
                    if (k < 3)
                    {
                        const veil::Vec tip = root + strand.reach * strand.out, off = tip - s.centre;
                        const float away = veil::dot (s.eye - tip, ahead);
                        m.tipX[k] = veil::dot (off, right) / (veil::sheet::viewTangent * away);
                        m.tipY[k] = veil::dot (off, above) / (veil::sheet::viewTangent * away);
                        m.tipOut[k] = true;
                    }
                    m.rim = std::max (m.rim, tipAt);
                    m.beyond = std::max (m.beyond, tipAt - std::max (0.86f, inPicture (root)));
                }
                for (const auto& o : s.openings) finite = finite && std::isfinite (o.open) && std::isfinite (o.u) && o.open >= 0.0f && o.open <= 1.0f;
            }
            course.push_back (m);
            finite = finite && std::isfinite (s.mix) && std::isfinite (s.apart) && std::isfinite (s.reach) && std::isfinite (s.flow) && std::isfinite (s.fit.x)
                            && std::isfinite (s.fit.y) && std::isfinite (s.fit.z) && std::isfinite (s.eye.x) && std::isfinite (s.eye.y) && std::isfinite (s.eye.z)
                            && std::isfinite (s.centre.x) && std::isfinite (s.focus) && std::isfinite (s.middle.x) && std::isfinite (s.wind.x)
                            && s.mix >= 0.0f && s.mix <= 1.0f && s.apart >= 0.0f && s.apart <= 1.0f && s.swarm >= 0.0f && s.swarm <= 1.0f
                            && s.nearness >= 0.0f && s.nearness <= 1.0f && s.fit.x > 0.4f && s.fit.x <= 1.0f && s.fit.z > 0.4f && s.fit.z <= 1.0f
                            && s.from >= 0 && s.from < veil::numFigures && s.to >= 0 && s.to < veil::numFigures;
        }
    }

    /** The times at which the camera left the wide shot. */
    std::vector<double> closeUps() const
    {
        std::vector<double> starts;
        bool near = false;
        for (const auto& m : course)
        {
            if (! near && m.nearness > 0.02f) { near = true; starts.push_back (m.at); }
            if (near && m.nearness < 0.005f) near = false;
        }
        return starts;
    }

    int fps;
    float aspect = 16.0f / 9.0f;
    double t = 0.0;
    bool captured = false, finite = true;
    int told = 0;               // how many times a capture was told
    veil::Ear ear;
    veil::Conductor conductor;
    std::vector<Moment> course;
};

const Sound low { 0.65f, 3.0f, 4.0f, 0.08f }, middle { 0.6f, 10.0f, 4.0f, 0.10f }, bright { 0.55f, 18.0f, 4.0f, 0.12f }, silent { 0.0f };
}

int main()
{
    std::printf ("\n1. The ways between the figures\n");
    {
        bool symmetric = true, noLoop = true;
        int ways = 0, furthest = 0;
        for (int a = 0; a < veil::numFigures; ++a)
        {
            noLoop = noLoop && ! veil::allowed[a][a];
            for (int b = 0; b < veil::numFigures; ++b)
            {
                symmetric = symmetric && veil::allowed[a][b] == veil::allowed[b][a];
                if (a < b && veil::allowed[a][b]) ++ways;
            }
        }
        // every figure is reached from every other one in at most two steps
        for (int a = 0; a < veil::numFigures; ++a)
            for (int b = 0; b < veil::numFigures; ++b)
            {
                int steps = a == b ? 0 : veil::allowed[a][b] ? 1 : 99;
                if (steps == 99)
                    for (int over = 0; over < veil::numFigures; ++over)
                        if (veil::allowed[a][over] && veil::allowed[over][b]) steps = 2;
                furthest = std::max (furthest, steps);
            }
        std::printf ("     %d ways, the furthest figure is %d steps away\n", ways, furthest);
        check (symmetric && noLoop, "every way can be gone both ways, and no figure leads to itself");
        check (! veil::allowed[veil::ring][veil::calyx], "the ring and the calyx do not go into each other directly (the sheet knots half way)");
        check (furthest == 2, "every figure is reached from every other one in at most two steps");

        // along every allowed way the sheet stays where the picture is, and the size that fits stays in its range
        bool inside = true;
        float least = 1.0f, widest = 0.0f, seenAcross = 0.0f, seenUp = 0.0f, nearestEye = 1.0e9f;
        for (int a = 0; a < veil::numFigures; ++a)
            for (int b = 0; b < veil::numFigures; ++b)
            {
                if (! veil::allowed[a][b]) continue;
                for (int step = 0; step <= 8; ++step)
                {
                    veil::Conductor c;
                    c.reset (1);
                    veil::Ear ear;
                    veil::Score s;
                    for (int i = 0; i < 240; ++i)
                    {
                        const particle::Drive d = heard (Sound { 1.0f, 6.0f, 30.0f, 0.5f }, i / 30.0);       // everything loud: the flow reaches furthest
                        ear.hear (d, 1.0f / 30.0f);
                        veil::Input in;
                        in.dt = 1.0f / 30.0f; in.seconds = 20.0 + i / 30.0; in.raw = d; in.eased = ear.moving;
                        in.pairFrom = a; in.pairTo = b; in.pairMix = (float) step / 8.0f;
                        s = c.advance (in);
                    }
                    veil::sheet::Layout l;
                    l.from = s.from; l.to = s.to; l.mix = s.mix; l.turn = s.turn; l.reach = s.reach; l.flow = s.flow;
                    l.spread = s.spread; l.tension = s.tension; l.fit = s.fit; l.middle = s.middle;
                    least = std::min ({ least, s.fit.x, s.fit.y, s.fit.z });
                    {
                        // the same places with the large folds, seen through the camera of the wide shot
                        const veil::Vec ahead = veil::normalised (s.eye - s.centre);
                        const veil::Vec right = veil::normalised (veil::Vec { ahead.z, 0.0f, -ahead.x });
                        const veil::Vec above { ahead.y * right.z, ahead.z * right.x - ahead.x * right.z, -ahead.y * right.x };
                        for (int i = 0; i <= 24; ++i)
                            for (int j = 0; j <= 12; ++j)
                            {
                                const veil::Vec p = veil::sheet::placeAt (c.layout(), -1.0f + (float) i / 12.0f, -1.0f + (float) j / 6.0f, c.folded());
                                const float away = veil::dot (s.eye - p, ahead);
                                const veil::Vec off = p - s.centre;
                                seenAcross = std::max (seenAcross, std::abs (veil::dot (off, right)) / (veil::sheet::viewTangent * (16.0f / 9.0f) * away));
                                seenUp = std::max (seenUp, std::abs (veil::dot (off, above)) / (veil::sheet::viewTangent * away));
                                nearestEye = std::min (nearestEye, away);
                            }
                    }
                    for (int i = 0; i <= 12; ++i)
                        for (int j = 0; j <= 8; ++j)
                        {
                            const veil::Vec p = veil::sheet::placeAt (l, -1.0f + (float) i / 6.0f, -1.0f + (float) j / 4.0f, 0.0f);
                            inside = inside && std::isfinite (p.x) && std::isfinite (p.y) && std::isfinite (p.z)
                                            && std::abs (p.x) <= l.wide + 1.0e-3f && std::abs (p.y) <= veil::sheet::boundHigh + 1.0e-3f && std::abs (p.z) <= veil::sheet::boundDeep + 1.0e-3f;
                            widest = std::max (widest, std::abs (p.x) / l.wide);
                        }
                }
            }
        std::printf ("     loudest sound, nine places on each way: the figure is made smaller to %.2f at least, it reaches %.2f of the width it may take\n", least, widest);
        check (inside, "on every way the sheet stays inside the room it is given, also with the loudest sound");
        std::printf ("     seen through the wide camera at 16:9, large folds included: the sheet reaches %.2f of the picture across and %.2f up and down (1 is the rim), it comes no nearer to the eye than %.2f\n",
                     seenAcross, seenUp, nearestEye);
        check (seenAcross < 1.0f && seenUp < 1.0f && nearestEye > 2.0f,
               "and what the camera of the wide shot sees of it lies inside the picture (places of the sheet with its large folds: the fine ripples and a fold the pad leads are not in this count)");
        check (least >= 0.5f - 1.0e-4f && widest > 0.5f, "the figure is never made smaller than half, and it is not shrunk to a speck");
    }

    std::printf ("\n2. Silence and a sound that does not change\n");
    {
        Run quiet;
        quiet.play ([] (double) { return silent; }, 240.0);
        const float flowed = quiet.course.back().flow - quiet.course[quiet.course.size() - 1 - 60 * 30].flow;
        std::printf ("     four minutes of silence: %u changes, %zu close-ups, the flow moves on by %.3f in the last minute\n",
                     quiet.conductor.changesEver(), quiet.closeUps().size(), flowed);
        check (quiet.conductor.changesEver() == 0 && quiet.closeUps().empty(), "in silence the net takes no other figure and the camera stays where it is");
        check (flowed > 0.0f && flowed < 1.5f, "what is left in silence is a slow breathing, not a standstill and not a flow");

        Run steady;
        steady.play ([] (double) { return middle; }, 600.0);
        const auto near = steady.closeUps();
        std::printf ("     ten minutes of one standing sound: %u changes, %zu close-ups, the first after %.0f s\n",
                     steady.conductor.changesEver(), near.size(), near.empty() ? 0.0 : near.front());
        check (steady.conductor.changesEver() == 0, "a sound that does not change keeps its figure for ten minutes");
        bool spaced = ! near.empty() && near.front() > 40.0;
        for (size_t i = 1; i < near.size(); ++i) spaced = spaced && near[i] - near[i - 1] > 55.0;
        check (near.size() >= 2 && near.size() <= 6 && spaced, "the camera comes near a few times, not in the first forty seconds and never twice within a minute");
        check (steady.course.back().nearness < 1.0f && steady.finite, "all values stay inside their ranges");
    }

    std::printf ("\n3. A change of the sound that stays, and one that passes\n");
    {
        // the hump of the spectrum moves up by two bands and a half (most of an octave): a change that lasts, but
        // not a very large one
        const Sound higher { 0.6f, 12.5f, 4.0f, 0.10f };
        Run run;
        run.play ([&] (double t) { return t < 60.0 ? middle : higher; }, 360.0);
        const auto& c = run.conductor;
        const double began = c.changeCount() > 0 ? c.change (0).at : 0.0;
        std::printf ("     the timbre moves up at 60 s: %u change(s), the first begins at %.1f s (%s to %s, %s, size %.2f)\n", c.changesEver(), began,
                     c.changeCount() > 0 ? veil::figureName (c.change (0).from) : "-", c.changeCount() > 0 ? veil::figureName (c.change (0).to) : "-",
                     c.changeCount() > 0 ? veil::name (c.change (0).cause) : "-", c.changeCount() > 0 ? c.change (0).size : 0.0f);
        check (c.changesEver() == 1, "one lasting change of the timbre gives one other figure, and then the net rests for five minutes");
        check (began > 63.0 && began < 72.0, "the net follows after the change has lasted four seconds, not at once and not half a minute later");
        check (c.changeCount() > 0 && ! c.change (0).swarm, "a change of this size gives another figure, the net does not let go for it");
        check (c.changeCount() > 0 && c.change (0).cause == veil::Cause::brighter && veil::allowed[c.change (0).from][c.change (0).to],
               "the cause is told (the sound became brighter) and the way taken is an allowed one");
        // the way itself: it takes between 11 and 15 seconds and the mix never steps
        double ended = 0.0;
        float largestStep = 0.0f;
        for (size_t i = 1; i < run.course.size(); ++i)
        {
            if (run.course[i - 1].underWay && ! run.course[i].underWay) ended = run.course[i].at;
            if (run.course[i].underWay && run.course[i - 1].underWay) largestStep = std::max (largestStep, std::abs (run.course[i].mix - run.course[i - 1].mix));
        }
        std::printf ("     the way takes %.1f s, the largest step of the mix from one picture to the next is %.4f\n", ended - began, largestStep);
        check (ended - began > 10.5 && ended - began < 15.5 && largestStep < 0.012f, "the way takes 11 to 15 seconds and has no step in it");

        Run blip;
        blip.play ([] (double t) { return t > 60.0 && t < 61.5 ? bright : low; }, 240.0);
        check (blip.conductor.changesEver() == 0, "a second and a half of another timbre is no reason for another figure");
    }

    std::printf ("\n4. A sound that swings between two timbres\n");
    {
        Run run;
        run.play ([] (double t) { return std::fmod (t, 16.0) < 8.0 ? low : bright; }, 600.0);
        const auto& c = run.conductor;
        bool allowed = true, noSwing = true;
        double closest = 1.0e9;
        for (int i = 0; i < c.changeCount(); ++i)
        {
            allowed = allowed && veil::allowed[c.change (i).from][c.change (i).to];
            if (i > 0)
            {
                closest = std::min (closest, c.change (i).at - c.change (i - 1).at);
                noSwing = noSwing && c.change (i).to != c.change (i - 1).from;
            }
        }
        std::printf ("     ten minutes, another timbre every eight seconds: %u changes, the closest two %.0f s apart\n", c.changesEver(), c.changesEver() > 1 ? closest : 0.0);
        check (c.changesEver() <= 12, "the net does not follow every swing: at most a dozen figures in ten minutes");
        check (allowed && noSwing, "it never goes straight back to the figure it has just come from (within two minutes)");
        check (c.changesEver() < 2 || closest > 26.0, "between two changes the net rests: their beginnings are never less than 26 seconds apart");
    }

    std::printf ("\n5. Silence in the middle, and the return of the sound\n");
    {
        Run run;
        run.play ([] (double t) { return t > 70.0 && t < 110.0 ? silent : middle; }, 200.0);
        const auto& c = run.conductor;
        bool inSilence = false;
        for (int i = 0; i < c.changeCount(); ++i) inSilence = inSilence || (c.change (i).at > 71.0 && c.change (i).at < 110.0);
        const bool answered = c.changeCount() >= 1 && c.change (0).cause == veil::Cause::returned && c.change (0).at > 113.0 && c.change (0).at < 120.0;
        std::printf ("     silence from 70 to 110 s: %u change(s)%s\n", c.changesEver(), c.changeCount() > 0 ? (std::string (", the first at ") + std::to_string (c.change (0).at).substr (0, 5) + " s").c_str() : "");
        check (! inSilence, "no change begins in the silence");
        check (answered && c.changesEver() == 1, "the sound that comes back is answered once with another figure, a few seconds after it is there again");
    }

    std::printf ("\n6. A very large change: the whole net lets go\n");
    {
        const Sound small { 0.35f, 3.0f, 3.0f, 0.05f }, large { 0.95f, 16.0f, 9.0f, 0.6f };
        Run run;
        run.play ([&] (double t) { return t < 60.0 ? small : t < 120.0 ? large : t < 180.0 ? small : large; }, 260.0);
        const auto& c = run.conductor;
        int swarms = 0;
        for (int i = 0; i < c.changeCount(); ++i) swarms += c.change (i).swarm ? 1 : 0;
        double loose = 0.0, began = 0.0, ended = 0.0;
        float most = 0.0f, largestStep = 0.0f;
        for (size_t i = 1; i < run.course.size(); ++i)
        {
            const auto& m = run.course[i];
            if (m.swarm > 0.5f) loose += 1.0 / run.fps;
            if (m.swarm > 0.01f && began == 0.0) began = m.at;
            if (m.swarm > 0.01f) ended = m.at;
            most = std::max (most, m.swarm);
            largestStep = std::max (largestStep, std::abs (m.swarm - run.course[i - 1].swarm));
        }
        std::printf ("     three very large changes within four minutes: %u changes, %d of them as a cloud; the cloud lasts %.1f s (more than half loose for %.1f s), largest step %.4f\n",
                     c.changesEver(), swarms, ended - began, loose, largestStep);
        check (c.changeCount() >= 1 && c.change (0).swarm && most > 0.95f, "the first very large change lets nearly the whole net go");
        check (ended - began > 10.0 && ended - began < 20.0, "from letting go to the new figure it takes between 10 and 20 seconds");
        check (largestStep < 0.02f, "the net lets go and gathers without a step");
        check (swarms == 1 && c.changesEver() >= 2, "the next large changes give another figure but no cloud: it does not come on a schedule");
        // a figure that has merely stood for long does not dissolve for a small change
        Run patient;
        patient.play ([] (double t) { Sound s = middle; s.centre = 10.0f + (t > 300.0 ? 1.6f : 0.0f); return s; }, 420.0);
        bool cloud = false;
        for (int i = 0; i < patient.conductor.changeCount(); ++i) cloud = cloud || patient.conductor.change (i).swarm;
        std::printf ("     a small shift of the timbre after five minutes of rest: %u change(s), plain size %.2f\n", patient.conductor.changesEver(),
                     patient.conductor.changeCount() > 0 ? patient.conductor.change (0).plain : 0.0f);
        check (! cloud, "a small change after a long rest never lets the whole net go");
    }

    std::printf ("\n7. A live capture: the net stands still once\n");
    {
        Run run;
        run.play ([] (double) { return middle; }, 90.0, 50.0);
        double began = -1.0, ended = -1.0;
        float stoodStill = 0.0f, movedBefore = 0.0f;
        for (size_t i = 30; i < run.course.size(); ++i)
        {
            const auto& m = run.course[i];
            if (m.crystalAge >= 0.0f && began < 0.0) began = m.at;
            if (m.crystalAge >= 0.0f) ended = m.at;
            // (the wave runs out for two and a half seconds, then the net stands for three and a half)
            if (m.crystalAge > 2.6f && m.crystalAge < 5.9f) stoodStill = std::max (stoodStill, std::abs (m.flow - run.course[i - 1].flow) * (float) run.fps);
            if (m.at > 40.0 && m.at < 49.0) movedBefore = std::max (movedBefore, std::abs (m.flow - run.course[i - 30].flow));
        }
        std::printf ("     capture at 50 s: %u crystal(s), from %.1f to %.1f s; the flow moves %.4f a second before and %.6f while it stands\n",
                     run.conductor.crystalsEver(), began, ended, movedBefore, stoodStill);
        check (run.conductor.crystalsEver() == 1 && began >= 50.0 && began < 50.2, "one capture gives one crystal, at once");
        check (ended - began > 9.0 && ended - began < 13.0, "the wave, the standing and the letting go take about eleven seconds together");
        check (movedBefore > 0.01f && stoodStill < 1.0e-5f, "while it stands the clock of the flow stands, in every picture of it (the grains themselves are looked at in the picture test)");
        check (run.conductor.changesEver() == 0, "the capture alone gives no other figure");

        Run none;
        none.play ([] (double) { return middle; }, 90.0);
        check (none.conductor.crystalsEver() == 0, "without a capture there is no crystal");

        // two captures shortly after each other: the second one does not start a second crystal on top of the first
        Run twice;
        twice.play ([] (double) { return middle; }, 52.0, 50.0);
        twice.captured = false;
        twice.play ([] (double) { return middle; }, 60.0, 53.0);
        std::printf ("     captures at 50 and 53 s: %u crystal(s)\n", twice.conductor.crystalsEver());
        check (twice.conductor.crystalsEver() == 1, "a second capture while the net stands belongs to the same crystal: one standing still, not two");

        // a second capture after the first crystal has let go: a crystal of its own, at once
        Run later;
        later.play ([] (double) { return middle; }, 64.0, 50.0);
        later.captured = false;
        later.play ([] (double) { return middle; }, 30.0, 66.0);
        double second = -1.0;
        for (const auto& m : later.course) if (m.at > 62.0 && m.crystalAge >= 0.0f && second < 0.0) second = m.at;
        std::printf ("     captures at 50 and 66 s: %u crystal(s), the second one from %.1f s\n", later.conductor.crystalsEver(), second);
        check (later.conductor.crystalsEver() == 2 && second >= 66.0 && second < 66.2, "a capture after the net has let go gives a crystal of its own, at once");

        // a capture told in the very picture in which the crystal ends: it is taken note of once and starts
        // no further crystal, with thirty pictures a second and with two (several steps in one picture)
        for (const int rate : { 30, 2 })
        {
            Run find (1, rate);
            find.play ([] (double) { return middle; }, 70.0, 50.0);
            double last = -1.0;
            for (const auto& m : find.course) if (m.crystalAge >= 0.0f) last = m.at;
            Run edge (1, rate);
            edge.play ([] (double) { return middle; }, last, 50.0);        // up to the last picture in which it still stands
            edge.captured = false;
            edge.told = 0;
            edge.play ([] (double) { return middle; }, 30.0, last + 0.5 / rate);
            std::printf ("     %d pictures a second, a capture in the picture in which the crystal ends (%.2f s): told %d time(s), %u crystal(s)\n",
                         rate, last + 1.0 / rate, edge.told, edge.conductor.crystalsEver());
            check (last > 58.0 && edge.told == 1 && edge.conductor.crystalsEver() == 1, "a capture in the last picture of a crystal is taken note of once and starts no second one");
        }

        // a capture while the net is a cloud waits for the net: the crystal comes when the cloud has gathered
        const Sound small { 0.35f, 3.0f, 3.0f, 0.05f }, large { 0.95f, 16.0f, 9.0f, 0.6f };
        const auto leap = [&] (double t) { return t < 60.0 ? small : large; };
        Run probe;
        probe.play (leap, 110.0);
        double cloudAt = -1.0;
        for (const auto& m : probe.course) if (m.swarm > 0.6f && cloudAt < 0.0) cloudAt = m.at;
        Run inCloud;
        inCloud.play (leap, 110.0, cloudAt);
        double crystalAt = -1.0;
        float cloudThen = 1.0f;
        for (const auto& m : inCloud.course) if (m.crystalAge >= 0.0f && crystalAt < 0.0) { crystalAt = m.at; cloudThen = m.swarm; }
        std::printf ("     a capture while the net is a cloud (at %.1f s): %u crystal(s), from %.1f s, the cloud at %.2f then\n", cloudAt, inCloud.conductor.crystalsEver(), crystalAt, cloudThen);
        check (cloudAt > 0.0 && inCloud.conductor.crystalsEver() == 1 && crystalAt > cloudAt + 1.0 && crystalAt < cloudAt + veil::Conductor::captureWait && cloudThen < 0.3f,
               "a capture while the net is a cloud is not lost: the crystal comes once the cloud has gathered");
    }

    std::printf ("\n8. The gestures: one leads\n");
    {
        Run bass;
        bass.play ([] (double) { return Sound { 1.0f, 1.5f, 5.0f, 0.05f }; }, 40.0);
        Run mids;
        mids.play ([] (double) { return Sound { 0.8f, 11.0f, 3.5f, 0.05f }; }, 40.0);
        Run mono, wide;
        mono.play ([] (double) { return Sound { 0.6f, 14.0f, 4.0f, 0.02f }; }, 40.0);
        wide.play ([] (double) { return Sound { 0.6f, 14.0f, 4.0f, 0.75f }; }, 40.0);
        Run dying;
        dying.play ([] (double t) { Sound s { 0.6f, 14.0f, 4.0f, 0.05f }; if (t > 20.0) { s.tail = 1.0f; s.level = 0.6f * (float) std::exp (-(t - 20.0) / 6.0); } return s; }, 28.0);
        std::printf ("     lasting bass: tension %.2f (leads: %d). Mids: tension %.2f (leads: %d). Mono: spread %.2f, wide: spread %.2f. Dying away: slack %.2f\n",
                     bass.course.back().tension, bass.conductor.leading(), mids.course.back().tension, mids.conductor.leading(),
                     mono.course.back().spread, wide.course.back().spread, dying.course.back().slack);
        check (bass.conductor.leading() == 0 && bass.course.back().tension > 0.6f, "a lasting bass leads and spans the sheet");
        // one gesture leads: what the others ask for is taken back to three tenths
        check (bass.course.back().spread < 0.05f && wide.course.back().tension < 0.05f, "while one gesture leads the others stay small");
        check (mids.conductor.leading() == 1 && mids.course.back().tension < 0.15f, "with the mids the folds lead and the sheet is not spanned");
        check (wide.conductor.leading() == 2 && wide.course.back().spread > 0.6f && mono.course.back().spread < 0.02f,
               "an open stereo picture at the same level gives the sides depth, a mono one does not");
        check (dying.conductor.leading() == 3 && dying.course.back().slack > 0.5f, "a sound that dies away like a reverb lets the net go slack");
        // a mere drop of the level: the listener reports less than half a tail, and the net goes slack less
        Run drop;
        drop.play ([] (double t) { Sound s { 0.6f, 14.0f, 4.0f, 0.05f }; if (t > 20.0) { s.tail = 0.35f; s.level = 0.3f; } return s; }, 28.0);
        std::printf ("     a mere drop of the level (tail 0.35): slack %.2f\n", drop.course.back().slack);
        check (drop.course.back().slack < 0.5f * dying.course.back().slack, "a level that merely drops moves the net less than half as much");
    }

    std::printf ("\n9. A light along threads for a single bright overtone\n");
    {
        Run run;
        // every twelve seconds one high band stands out for a second
        run.play ([] (double t) { Sound s = low; return s; }, 30.0);
        const uint32_t before = run.conductor.pulsesEver();
        for (int k = 0; k < 5; ++k)
        {
            for (int i = 0; i < 12 * 30; ++i)
            {
                run.t += 1.0 / 30.0;
                particle::Drive d = heard (low, run.t);
                if (i < 30) d.bands[19] = 0.8f;
                run.ear.hear (d, 1.0f / 30.0f);
                veil::Input in;
                in.dt = 1.0f / 30.0f; in.seconds = run.t; in.raw = d; in.eased = run.ear.moving; in.onset = run.ear.onset;
                run.conductor.advance (in);
            }
        }
        const uint32_t lights = run.conductor.pulsesEver() - before;
        std::printf ("     five single overtones, twelve seconds apart: %u lights (none before: %u)\n", lights, before);
        check (before == 0, "a standing sound sends no lights along the threads");
        check (lights == 5, "each single overtone sends one light, not several");
    }

    std::printf ("\n10. The pad leads a fold\n");
    {
        Run still, pulled;
        still.play ([] (double) { return middle; }, 30.0, -1.0, [] (double, float& x, float& y) { x = 0.3f; y = 0.6f; });
        pulled.play ([] (double) { return middle; }, 30.0, -1.0, [] (double t, float& x, float& y) { x = 0.2f + 0.02f * (float) t; y = 0.5f; });
        Run let;
        let.play ([] (double) { return middle; }, 20.0, -1.0, [] (double t, float& x, float& y) { x = 0.2f + 0.03f * (float) std::min (t, 10.0); y = 0.5f; });
        std::printf ("     pad at rest: %.2f, pulled slowly for half a minute: %.2f, ten seconds after the pull: %.2f\n", still.course.back().lead, pulled.course.back().lead, let.course.back().lead);
        check (still.course.back().lead == 0.0f && pulled.course.back().lead > 0.8f, "a pad that rests leads nothing, a slow pull leads a fold");
        check (let.course.back().lead < 0.15f, "when the pull ends the fold goes again");
        // a pull just above the threshold and one just below it, with thirty, five and two pictures a second:
        // what counts is the way of the pad over the time, not how the time is cut into pictures
        {
            float above[3] {}, below[3] {};
            const int rates[3] { 30, 5, 2 };
            for (int k = 0; k < 3; ++k)
            {
                Run fast (1, rates[k]), slow (1, rates[k]);
                fast.play ([] (double) { return middle; }, 30.0, -1.0, [] (double t, float& x, float& y) { x = 0.2f + 0.017f * (float) t; y = 0.5f; });
                slow.play ([] (double) { return middle; }, 30.0, -1.0, [] (double t, float& x, float& y) { x = 0.2f + 0.013f * (float) t; y = 0.5f; });
                above[k] = fast.course.back().lead;
                below[k] = slow.course.back().lead;
            }
            std::printf ("     a pull of 0.017 a second leads %.2f, %.2f, %.2f with 30, 5 and 2 pictures a second, one of 0.013 a second %.2f, %.2f, %.2f\n",
                         above[0], above[1], above[2], below[0], below[1], below[2]);
            check (above[0] > 0.8f && above[1] > 0.8f && above[2] > 0.8f && below[0] == 0.0f && below[1] == 0.0f && below[2] == 0.0f,
                   "the threshold of the pull is the same with few pictures a second (the way of the pad is spread over the steps)");
        }

        // while the crystal holds the net, the fold the pad leads stands where it is
        Run held;
        held.play ([] (double) { return middle; }, 40.0, 30.0, [] (double t, float& x, float& y) { x = 0.2f + 0.015f * (float) t; y = 0.5f; });
        float ledMoved = 0.0f, ledBefore = 0.0f;
        for (size_t i = 1; i < held.course.size(); ++i)
        {
            const auto& m = held.course[i];
            if (m.crystalAge > 1.5f && m.crystalAge < 5.5f) ledMoved = std::max (ledMoved, std::abs (m.lead - held.course[i - 1].lead));
            if (m.at > 3.0 && m.at < 12.0) ledBefore = std::max (ledBefore, std::abs (m.lead - held.course[i - 1].lead));
        }
        std::printf ("     the pad is pulled on while a crystal holds the net: the fold changes by %.5f a picture before, by %.7f while it stands\n", ledBefore, ledMoved);
        check (ledBefore > 1.0e-4f && ledMoved < 1.0e-6f, "a pull on the pad does not move the net while the crystal holds it");
    }

    std::printf ("\n11. The camera and a change of the sound\n");
    {
        // the timbre changes while the camera is near: it goes back first, then the net changes
        Run probe;
        probe.play ([] (double) { return middle; }, 300.0);
        const auto near = probe.closeUps();
        if (near.empty()) check (false, "the camera comes near at least once in five minutes of a standing sound");
        else
        {
            const double at = near.front() + 16.0;          // it has arrived by then
            Run run;
            run.play ([&] (double t) { return t < at ? middle : bright; }, at + 60.0);
            float nearWhenChanged = -1.0f, nearest = 0.0f;
            double changed = 0.0;
            for (const auto& m : run.course)
            {
                if (m.at < at) nearest = std::max (nearest, m.nearness);
                if (m.underWay && nearWhenChanged < 0.0f) { nearWhenChanged = m.nearness; changed = m.at; }
            }
            std::printf ("     the camera is at %.2f when the timbre changes at %.0f s; the net changes at %.1f s with the camera at %.2f\n", nearest, at, changed, nearWhenChanged);
            check (nearest > 0.9f, "the camera had come near");
            check (nearWhenChanged >= 0.0f && nearWhenChanged < 0.12f && changed - at < 14.0, "the camera goes back to the wide shot first, and the net follows the sound within a quarter of a minute");
        }
    }

    std::printf ("\n11b. A close-up that has arrived is given time\n");
    {
        Run probe;
        probe.play ([] (double) { return middle; }, 300.0);
        const auto near = probe.closeUps();
        if (near.empty() || probe.conductor.closeUpCount() == 0) check (false, "the camera comes near at least once in five minutes of a standing sound");
        else
        {
            const veil::CloseUp plain = probe.conductor.closeUp (0);
            const double arrived = near.front() + 16.0;
            std::printf ("     undisturbed: near from %.1f s, at least half way there for %.1f s, back because: %s\n", plain.began, plain.nearFor, veil::name (plain.why));
            check (plain.why == veil::Back::stayed && plain.nearFor > 14.0f && plain.nearFor < 26.0f, "undisturbed it stays as long as it had planned (8 to 12 seconds at the fold) and goes back by itself");

            // a short irritation of the sound, two seconds of another timbre: the camera stays
            Run blip;
            blip.play ([&] (double t) { return t >= arrived && t < arrived + 2.0 ? bright : middle; }, arrived + 40.0);
            const veil::CloseUp kept = blip.conductor.closeUp (0);
            float least = 1.0f;
            for (const auto& m : blip.course) if (m.at >= arrived && m.at < arrived + 5.0) least = std::min (least, m.nearness);
            std::printf ("     two seconds of another timbre at %.0f s: the camera stays at %.2f or nearer, half way there for %.1f s, back because: %s\n",
                         arrived, least, kept.nearFor, veil::name (kept.why));
            check (least > 0.9f && blip.conductor.changesEver() == 0, "a short irritation of the sound does not send a close-up that has arrived back");
            check (std::abs (kept.nearFor - plain.nearFor) < 1.0f && kept.why == veil::Back::stayed, "it then stays as long as without the irritation");

            // a change of the sound that lasts: back to the wide shot, and the net follows
            Run lasting;
            lasting.play ([&] (double t) { return t < arrived ? middle : bright; }, arrived + 60.0);
            const veil::CloseUp left = lasting.conductor.closeUp (0);
            double wideAgain = -1.0, changed = -1.0;
            for (const auto& m : lasting.course)
            {
                if (m.at > arrived && wideAgain < 0.0 && m.nearness < 0.12f) wideAgain = m.at;
                if (m.at > arrived && changed < 0.0 && m.underWay) changed = m.at;
            }
            std::printf ("     a lasting change at %.0f s: the camera is back in the wide shot %.1f s later (%s), the net changes %.1f s later\n",
                         arrived, wideAgain - arrived, veil::name (left.why), changed - arrived);
            check (left.why == veil::Back::stirred && wideAgain > 0.0 && wideAgain - arrived < 12.0, "a change of the sound that lasts sends it back within twelve seconds");
            check (changed > 0.0 && changed >= wideAgain && changed - arrived < 14.0, "the net waits for the wide shot and still follows within a quarter of a minute");

            // the same change while the camera has only just set out: it turns back at once
            const double early = near.front() + 3.0;
            Run flat;
            flat.play ([&] (double t) { return t < early ? middle : bright; }, early + 40.0);
            const veil::CloseUp broken = flat.conductor.closeUp (0);
            std::printf ("     the same change %.0f s after it set out: it came to %.2f, was half way there for %.1f s and went back because: %s\n",
                         early - near.front(), broken.nearest, broken.nearFor, veil::name (broken.why));
            check (broken.nearest < 0.7f && broken.nearFor < 4.0f && broken.why == veil::Back::stirred, "an approach that has only just begun is still broken off as soon as the change shows: it never arrives");

            // silence and a live capture are answered at once
            Run hush;
            hush.play ([&] (double t) { return t < arrived ? middle : silent; }, arrived + 20.0);
            double hushed = -1.0;
            for (const auto& m : hush.course) if (m.at > arrived && hushed < 0.0 && m.nearness < 0.12f) hushed = m.at;
            Run frozen;
            frozen.play ([] (double) { return middle; }, arrived + 20.0, arrived);
            double stood = -1.0;
            for (const auto& m : frozen.course) if (m.at > arrived && stood < 0.0 && m.nearness < 0.12f) stood = m.at;
            std::printf ("     silence: wide again after %.1f s (%s); a live capture: after %.1f s (%s)\n", hushed - arrived, veil::name (hush.conductor.closeUp (0).why),
                         stood - arrived, veil::name (frozen.conductor.closeUp (0).why));
            check (hushed > 0.0 && hushed - arrived < 9.0 && hush.conductor.closeUp (0).why == veil::Back::silent, "silence sends it back within nine seconds");
            check (stood > 0.0 && stood - arrived < 9.0 && frozen.conductor.closeUp (0).why == veil::Back::captured, "a live capture sends it back within nine seconds");

            // the same at 60 pictures a second
            Run fast (1, 60);
            fast.play ([&] (double t) { return t >= arrived && t < arrived + 2.0 ? bright : middle; }, arrived + 40.0);
            const veil::CloseUp quick = fast.conductor.closeUp (0);
            std::printf ("     at 60 pictures a second: near from %.1f s, half way there for %.1f s (%s)\n", quick.began, quick.nearFor, veil::name (quick.why));
            check (std::abs (quick.began - kept.began) < 1.0 && std::abs (quick.nearFor - kept.nearFor) < 1.0f && quick.why == kept.why, "at 60 pictures a second the close-up runs the same course");
        }
    }

    std::printf ("\n11c. An opening between two folds\n");
    {
        // a flat cloth has no folds that could part
        Run plain;
        plain.play ([] (double) { return middle; }, 300.0);
        check (plain.conductor.openingsEver() == 0, "a cloth does not open: only the dense figures do");

        // a seed with which the first change of the sound leads to a shell or a calyx
        uint32_t seed = 0;
        double settled = 0.0;
        for (uint32_t tried = 1; tried <= 16 && seed == 0; ++tried)
        {
            Run find (tried);
            find.play ([] (double t) { return t < 30.0 ? low : bright; }, 60.0);
            if (find.conductor.changesEver() == 1 && (find.conductor.change (0).to == veil::shell || find.conductor.change (0).to == veil::calyx)) { seed = tried; settled = find.conductor.change (0).at; }
        }
        if (seed == 0) check (false, "one of sixteen seeds leads to a shell or a calyx");
        else
        {
            const auto script = [] (double t) { return t < 30.0 ? low : bright; };
            Run run (seed);
            run.play (script, 330.0);
            double began = -1.0, full = -1.0, closed = -1.0;
            float widest = 0.0f, step = 0.0f;
            int times = 0;
            bool whileChanging = false;
            for (size_t i = 1; i < run.course.size(); ++i)
            {
                const auto& m = run.course[i];
                const auto& b = run.course[i - 1];
                step = std::max (step, std::abs (m.opening - b.opening));
                widest = std::max (widest, m.opening);
                if (m.opening > 0.0f && b.opening <= 0.0f) { ++times; if (began < 0.0) began = m.at; }
                if (began >= 0.0 && full < 0.0 && m.opening > 0.98f) full = m.at;
                if (full >= 0.0 && closed < 0.0 && m.opening <= 0.0f) closed = m.at;
                if (m.opening > b.opening && m.underWay) whileChanging = true;
            }
            std::printf ("     seed %u, a %s from %.0f s: %d opening(s) in five minutes, the first from %.1f s, wide open at %.1f s, closed again at %.1f s; largest step %.4f\n",
                         seed, veil::figureName (run.conductor.standing()), settled, times, began, full, closed, step);
            check (times >= 2 && times <= 8 && run.conductor.changesEver() == 1, "a dense figure that rests opens now and then, a few times in five minutes");
            check (began - settled > 15.0, "not while the figure is still on its way or has only just arrived");
            check (widest > 0.98f && full - began > 4.0 && closed - full > 8.0 && closed - began < 24.0, "it opens over some seconds, stays open for some seconds and closes again by itself");
            check (step < 0.02f && ! whileChanging, "its strength rises and falls without a step (never by more than a fiftieth in one picture; the grains follow it, they are looked at in the films), and never while the net takes another figure");

            // a change of the sound that lasts while it is open: it closes, and the net follows as usual
            Run turn (seed);
            turn.play ([&] (double t) { return t < 30.0 ? low : t < full ? bright : low; }, full + 40.0);
            double shut = -1.0, changed = -1.0;
            float openWhenChanged = -1.0f, stepToo = 0.0f, openWhenHalfWay = -1.0f;
            for (size_t i = 1; i < turn.course.size(); ++i)
            {
                const auto& m = turn.course[i];
                if (m.at <= full) continue;
                stepToo = std::max (stepToo, std::abs (m.opening - turn.course[i - 1].opening));
                if (changed < 0.0 && m.underWay && m.changes == 2) { changed = m.at; openWhenChanged = m.opening; }
                if (changed >= 0.0 && openWhenHalfWay < 0.0f && m.mix > 0.5f) openWhenHalfWay = m.opening;
                if (shut < 0.0 && m.opening <= 0.0f) shut = m.at;
            }
            std::printf ("     the sound changes at %.1f s while it is open: the net changes at %.1f s (opening %.2f), half way there it is %.2f, shut at %.1f s; largest step %.4f\n",
                         full, changed, openWhenChanged, openWhenHalfWay, shut, stepToo);
            check (changed > 0.0 && changed - full < 14.0, "an opening does not hold the net back when the sound changes");
            check (openWhenHalfWay >= 0.0f && openWhenHalfWay < 0.05f && shut > 0.0 && stepToo < 0.02f, "it has closed before the net is half way to the other figure, without a step");

            // silence while it is open: it closes and none begins
            Run hush (seed);
            hush.play ([&] (double t) { return t < 30.0 ? low : t < full ? bright : silent; }, full + 60.0);
            const uint32_t before = [&] { uint32_t n = 0; for (const auto& m : hush.course) if (m.at <= full) n = m.changes; return n; }();
            float last = 1.0f;
            int begunInSilence = 0;
            for (size_t i = 1; i < hush.course.size(); ++i)
                if (hush.course[i].at > full + 12.0) { last = hush.course[i].opening; if (hush.course[i].opening > hush.course[i - 1].opening) ++begunInSilence; }
            check (last <= 0.0f && begunInSilence == 0 && before == 1, "in silence it closes and no other one begins");

            // the crystal holds it where it is
            Run held (seed);
            held.play (script, full + 20.0, full + 1.0);
            float moved = 0.0f, openThen = 0.0f;
            for (size_t i = 1; i < held.course.size(); ++i)
                if (held.course[i].crystalAge > 3.0f && held.course[i].crystalAge < 5.5f) { moved = std::max (moved, std::abs (held.course[i].opening - held.course[i - 1].opening)); openThen = held.course[i].opening; }
            std::printf ("     a live capture a second after it is wide open: while the net stands the opening is %.2f and moves by %.6f a picture\n", openThen, moved);
            check (held.conductor.crystalsEver() == 1 && openThen > 0.5f && moved < 1.0e-6f, "while the crystal holds the net the opening stands as it is");
        }
    }

    std::printf ("\n11d. Threads that span out of the outline\n");
    {
        for (const float shape : { 16.0f / 9.0f, 825.0f / 621.0f, 2.35f })
        {
            Run run;
            run.aspect = shape;
            run.play ([] (double) { return middle; }, 420.0);
            int times = 0, most = 0;
            float furthest = 0.0f, rim = 0.0f, beyond = 0.0f, step = 0.0f, travel = 0.0f, outWhenNear = 0.0f;
            bool oneSide = true;
            double first = -1.0, longest = 0.0, since = -1.0;
            for (size_t i = 1; i < run.course.size(); ++i)
            {
                const auto& m = run.course[i];
                const auto& b = run.course[i - 1];
                if (m.threads > 0 && b.threads == 0) { ++times; since = m.at; if (first < 0.0) first = m.at; }
                if (m.threads == 0 && b.threads > 0 && since >= 0.0) longest = std::max (longest, m.at - since);
                most = std::max (most, m.threads);
                furthest = std::max (furthest, m.far);
                rim = std::max (rim, m.rim);
                if (m.nearness < 0.02f) beyond = std::max (beyond, m.beyond);
                step = std::max (step, std::abs (m.far - b.far));
                // how far the tip of each thread travels in the picture from one picture to the next
                for (int k = 0; k < 3; ++k)
                    if (m.tipOut[k] && b.tipOut[k]) travel = std::max (travel, std::hypot (m.tipX[k] - b.tipX[k], m.tipY[k] - b.tipY[k]) * 0.5f);
                oneSide = oneSide && m.oneSide;
                if (m.nearness > 0.6f) outWhenNear = std::max (outWhenNear, m.out);
            }
            std::printf ("     picture %.2f wide: %d time(s) in seven minutes, the first at %.0f s, up to %d thread(s), %.2f far, for at most %.0f s; nearest tip at %.2f of the picture (%.3f beyond its fold); largest step of the reach %.4f, of a tip in the picture %.4f of its height\n",
                         shape, times, first, most, furthest, longest, rim, beyond, step, travel);
            check (times >= 2 && times <= 8 && first > 40.0, "now and then, a few times in seven minutes, and not in the first forty seconds");
            check (most >= 1 && most <= 3 && oneSide, "one to three threads, all of them on the same side");
            check (furthest > 0.4f && furthest < 1.4f && longest > 12.0 && longest < 34.0, "they reach far and take their time: out, held and home within half a minute");
            check (rim < 0.92f && beyond < 0.005f, "in the wide shot their tips stay inside the picture: within 0.86 of it, or no further out than the fold they come from");
                        check (step < 0.02f && run.finite, "their reach grows and shrinks without a step (never by more than a fiftieth in one picture)");
            check (travel < 0.02f, "the tip of each thread, as the camera sees it, never travels more than a fiftieth of the picture's height in one picture");
            check (outWhenNear < 0.15f && run.conductor.changesEver() == 0, "they are a matter of the wide shot: near a fold they have found back");
        }

        // not in silence, and held by the crystal
        Run hush;
        hush.play ([] (double t) { return t < 20.0 ? middle : silent; }, 320.0);
        check (hush.conductor.strandsEver() == 0, "in silence no thread spans out");

        // the sides and the numbers differ from time to time
        int left = 0, right = 0, counts[4] {};
        {
            Run again;
            uint32_t seen = 0;
            int most = 0;
            for (int second = 0; second < 1500; ++second)
            {
                again.play ([] (double) { return middle; }, 1.0);
                for (size_t i = again.course.size() - 30; i < again.course.size(); ++i) most = std::max (most, again.course[i].threads);
                if (again.conductor.strandsEver() != seen)
                {
                    if (seen > 0) ++counts[std::min (most, 3)];
                    seen = again.conductor.strandsEver();
                    most = 0;
                    (again.conductor.strandSide() < 0.0f ? left : right)++;
                }
                again.course.clear();
            }
        }
        std::printf ("     in 25 minutes of a standing sound: %d time(s) on the left, %d on the right; with one, two, three threads: %d, %d, %d\n", left, right, counts[1], counts[2], counts[3]);
        check (left >= 2 && right >= 2, "sometimes on the left and sometimes on the right");
        check ((counts[1] > 0) + (counts[2] > 0) + (counts[3] > 0) >= 2, "not always the same number of threads");
    }

    std::printf ("\n12. The same again, another picture rate, values that are no numbers\n");
    {
        const auto script = [] (double t) { return t < 60.0 ? low : t < 150.0 ? bright : middle; };
        Run a (7), b (7), other (8), fast (7, 60);
        a.play (script, 240.0);
        b.play (script, 240.0);
        other.play (script, 240.0);
        fast.play (script, 240.0);
        bool same = a.course.size() == b.course.size();
        for (size_t i = 0; same && i < a.course.size(); ++i)
            same = a.course[i].from == b.course[i].from && a.course[i].to == b.course[i].to && a.course[i].mix == b.course[i].mix
                && a.course[i].apart == b.course[i].apart && a.course[i].nearness == b.course[i].nearness && a.course[i].flow == b.course[i].flow
                && a.course[i].opening == b.course[i].opening && a.course[i].far == b.course[i].far && a.course[i].rim == b.course[i].rim;
        check (same, "the same seed and the same sound give the same course, value for value");
        bool sameFigures = a.conductor.changesEver() == fast.conductor.changesEver();
        double apart = 0.0;
        for (int i = 0; sameFigures && i < a.conductor.changeCount(); ++i)
        {
            sameFigures = a.conductor.change (i).to == fast.conductor.change (i).to;
            apart = std::max (apart, std::abs (a.conductor.change (i).at - fast.conductor.change (i).at));
        }
        std::printf ("     30 and 60 pictures a second: %u and %u changes, their beginnings at most %.2f s apart\n", a.conductor.changesEver(), fast.conductor.changesEver(), apart);
        check (sameFigures && apart < 1.0, "at 60 pictures a second the net takes the same figures at the same times (one sound, an even rate)");
        // few pictures a second, and an uneven rate: the decisions follow the time that has really passed
        Run slow (7, 5), crawl (7, 2);
        slow.play (script, 240.0);
        crawl.play (script, 240.0);
        bool sameSlow = a.conductor.changesEver() == slow.conductor.changesEver() && a.conductor.changesEver() == crawl.conductor.changesEver();
        double apartSlow = 0.0, apartCrawl = 0.0;
        for (int i = 0; sameSlow && i < a.conductor.changeCount(); ++i)
        {
            sameSlow = a.conductor.change (i).to == slow.conductor.change (i).to && a.conductor.change (i).to == crawl.conductor.change (i).to;
            apartSlow = std::max (apartSlow, std::abs (a.conductor.change (i).at - slow.conductor.change (i).at));
            apartCrawl = std::max (apartCrawl, std::abs (a.conductor.change (i).at - crawl.conductor.change (i).at));
        }
        std::printf ("     5 and 2 pictures a second: %u and %u changes, their beginnings at most %.2f and %.2f s from those at 30\n",
                     slow.conductor.changesEver(), crawl.conductor.changesEver(), apartSlow, apartCrawl);
        check (sameSlow && apartSlow < 2.0 && apartCrawl < 3.0, "with 5 and with 2 pictures a second the net takes the same figures at the same times: nothing runs slower");
        {
            // pictures that come unevenly: a third of a second, then a few quick ones, then two thirds
            veil::Conductor uneven;
            uneven.reset (7);
            veil::Ear ear;
            const float gaps[] = { 0.033f, 0.3f, 0.033f, 0.05f, 0.66f, 0.033f, 0.12f, 0.033f };
            double t = 0.0;
            for (int i = 0; t < 240.0; ++i)
            {
                const float dt = gaps[i % 8];
                t += dt;
                const particle::Drive d = heard (script (t), t);
                ear.hear (d, dt);
                veil::Input in;
                in.dt = dt; in.seconds = t; in.raw = d; in.eased = ear.moving; in.onset = ear.onset; in.happening = ear.happening;
                uneven.advance (in);
            }
            bool sameUneven = uneven.changesEver() == a.conductor.changesEver();
            double apartUneven = 0.0;
            for (int i = 0; sameUneven && i < a.conductor.changeCount(); ++i)
            {
                sameUneven = a.conductor.change (i).to == uneven.change (i).to;
                apartUneven = std::max (apartUneven, std::abs (a.conductor.change (i).at - uneven.change (i).at));
            }
            std::printf ("     pictures at uneven times (0.03 to 0.66 s apart): %u changes, at most %.2f s from those at 30 a second\n", uneven.changesEver(), apartUneven);
            check (sameUneven && apartUneven < 2.0, "and the same with pictures that come unevenly");
        }
        check (a.conductor.changesEver() == other.conductor.changesEver(), "another seed changes the choices, not how often the net follows");

        veil::Conductor c;
        c.reset (1);
        bool finite = true;
        const float bad[] { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), 1.0e30f, -5.0f };
        for (int i = 0; i < 600; ++i)
        {
            veil::Input in;
            const float v = bad[i % 5];
            in.dt = i % 7 == 0 ? v : 1.0f / 30.0f;
            in.seconds = i % 11 == 0 ? (double) v : i / 30.0;
            in.raw.level = in.raw.bass = in.raw.mid = in.raw.high = in.raw.width = in.raw.tail = in.raw.flux = v;
            for (auto& band : in.raw.bands) band = v;
            in.eased = in.raw;
            in.onset = in.happening = in.aspect = in.padX = in.padY = v;
            in.padKnown = true;
            in.captured = i == 100;
            const veil::Score& s = c.advance (in);
            finite = finite && std::isfinite (s.mix) && std::isfinite (s.apart) && std::isfinite (s.reach) && std::isfinite (s.flow) && std::isfinite (s.fit.x) && std::isfinite (s.fit.y)
                            && std::isfinite (s.fit.z) && std::isfinite (s.eye.x) && std::isfinite (s.eye.y) && std::isfinite (s.eye.z) && std::isfinite (s.centre.x)
                            && std::isfinite (s.focus) && std::isfinite (s.middle.x) && std::isfinite (s.middle.y) && std::isfinite (s.wind.x) && std::isfinite (s.tension)
                            && std::isfinite (s.spread) && std::isfinite (s.slack) && std::isfinite (s.lead) && std::isfinite (s.turn) && std::isfinite (s.ripple)
                            && std::isfinite (s.crystalAge) && std::isfinite (s.heldFlow) && std::isfinite (s.heldFold);
            for (const auto& o : s.openings) finite = finite && std::isfinite (o.open) && std::isfinite (o.u) && std::isfinite (o.v) && std::isfinite (o.half);
            for (const auto& strand : s.strands) finite = finite && std::isfinite (strand.out) && std::isfinite (strand.u) && std::isfinite (strand.row) && std::isfinite (strand.reach.x)
                                                                   && std::isfinite (strand.reach.y) && std::isfinite (strand.reach.z);
        }
        check (finite, "values that are no numbers in everything that is heard leave every decision a number");
    }

    std::printf ("\n12b. The clocks are wound on unseen, the real listener\n");
    {
        // the clocks are wound on: the sheet does not jump
        veil::Conductor c;
        c.reset (1);
        c.setClocks (veil::sheet::clockRound - 3.0, veil::sheet::clockRound - 2.0);
        veil::Ear ear;
        float lastFlow = 0.0f, stepThen = 0.0f, stepElse = 0.0f;
        std::vector<veil::Vec> last;
        int wound = 0;
        for (int i = 0; i < 60 * 30; ++i)
        {
            const double t = i / 30.0;
            const particle::Drive d = heard (middle, t);
            ear.hear (d, 1.0f / 30.0f);
            veil::Input in;
            in.dt = 1.0f / 30.0f; in.seconds = t; in.raw = d; in.eased = ear.moving; in.onset = ear.onset; in.happening = ear.happening;
            const veil::Score& s = c.advance (in);
            std::vector<veil::Vec> now;
            for (int a = 0; a < 5; ++a)
                for (int b = 0; b < 3; ++b)
                    now.push_back (veil::sheet::placeAt (c.layout(), -0.8f + 0.4f * (float) a, -0.7f + 0.7f * (float) b, c.folded()));
            float step = 0.0f;
            for (size_t k = 0; k < last.size(); ++k) step = std::max (step, veil::length (now[k] - last[k]));
            const bool here = i > 0 && s.flow < lastFlow - 1.0f;
            if (here) { ++wound; stepThen = std::max (stepThen, step); }
            else if (i > 90) stepElse = std::max (stepElse, step);
            lastFlow = s.flow;
            last = now;
        }
        std::printf ("     the clock of the flow is wound on %d time(s) in a minute that starts shortly before: the sheet moves %.5f in that picture, %.5f at most in any other\n", wound, stepThen, stepElse);
        check (wound == 1 && stepThen < 1.5f * stepElse + 1.0e-4f,
               "when the clock of the flow is wound on the sheet does not jump (15 places with the large folds: the fine ripples read their clock by the same count, with whole multiples of a tenth)");

        // The real listener in front of the conductor: a narrow sound, one short loud event, and the same
        // sound again. The listener needs many seconds to forget the loud moment and shows everything lower
        // meanwhile. That is no change of the sound: the net keeps its figure.
        const auto chain = [] (bool eventAt90, bool otherSoundAt150)
        {
            particle::Listener listener;
            listener.prepare (48000.0);
            veil::Conductor net;
            net.reset (1);
            veil::Ear hears;
            std::vector<float> l (1600), r (1600);
            uint32_t noise = 12345u;
            double phase[6] = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
            for (int i = 0; i < 240 * 30; ++i)
            {
                const double t = i / 30.0;
                const bool other = otherSoundAt150 && t >= 150.0;
                const double tones[6] = { 110.0, 220.0, 330.3, 880.0, 1760.0, 2642.0 };
                for (int n = 0; n < 1600; ++n)
                {
                    const double now = t + n / 48000.0;
                    double v = 0.0;
                    for (int k = 0; k < 3; ++k)
                    {
                        const int which = other ? k + 3 : k;
                        phase[which] += 6.283185307179586 * tones[which] / 48000.0;
                        v += 0.02 * (1.0 + 0.1 * std::sin (now * (0.5 + 0.2 * k))) * std::sin (phase[which]);
                    }
                    float left = (float) v, right = (float) v;
                    if (eventAt90 && t >= 90.0 && t < 90.4)
                    {
                        noise = noise * 1664525u + 1013904223u;
                        const float burst = 0.5f * ((float) (noise >> 8) / 8388608.0f - 1.0f);
                        left += burst; right += burst;
                    }
                    l[(size_t) n] = left; r[(size_t) n] = right;
                }
                listener.push (l.data(), r.data(), 1600);
                const particle::Drive d = listener.analyse (1.0 / 30.0);
                hears.hear (d, 1.0f / 30.0f);
                veil::Input in;
                in.dt = 1.0f / 30.0f; in.seconds = t; in.raw = d; in.eased = hears.moving; in.onset = hears.onset; in.happening = hears.happening;
                net.advance (in);
            }
            return net.changesEver();
        };
        const uint32_t plain = chain (false, false), withEvent = chain (true, false), withOther = chain (false, true);
        std::printf ("     three tones through the real listener for four minutes: %u change(s). With half a second of loud noise at 90 s and the same tones after it: %u. With other tones from 150 s: %u\n",
                     plain, withEvent, withOther);
        check (plain == 0 && withEvent == 0, "one short loud event and then the same sound again is no other sound: the net keeps its figure while the listener finds back to its level");
        check (withOther >= 1, "and a sound that really becomes another one is still followed through the real listener");
    }

    std::printf ("\n13. What it costs\n");
    {
        Run run;
        const auto start = std::chrono::steady_clock::now();
        run.play ([] (double t) { return std::fmod (t, 40.0) < 20.0 ? low : bright; }, 300.0);
        const double micro = std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - start).count() / (300.0 * 30.0);
        std::printf ("     one picture costs %.1f microseconds on the processor (the ear and the conductor together)\n", micro);
        check (micro < 500.0, "the decisions of one picture stay far below a picture's time");
    }

    std::printf (failures == 0 ? "\nAll tests passed.\n" : "\n%d TESTS FAILED.\n", failures);
    return failures == 0 ? 0 : 1;
}
