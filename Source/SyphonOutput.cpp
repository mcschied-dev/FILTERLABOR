#include "SyphonOutput.h"
#include "OrbitImage.h"

using namespace juce;

Result SyphonOutput::start (const Broadcast::Settings& v, const char* name)
{
    const ScopedLock lock (lifecycle);
    if (running() || ! v.valid()) return Result::fail ("Check Syphon output settings.");
    if (! SyphonPort::supported()) return Result::fail ("Syphon unavailable in this build.");
    stop();
    failed = false;
    sent = 0;
    if (! v.particles && ! Broadcast::artwork (v, photo)) return Result::fail ("Picture unavailable.");
    port = SyphonPort::create (v.height * 16 / 9, v.height, name);
    if (! port) return Result::fail ("Cannot start Syphon server.");
    options = v;
    if (startThread()) return Result::ok();
    stop();
    return Result::fail ("Cannot start Syphon output.");
}

void SyphonOutput::stop()
{
    const ScopedLock lock (lifecycle);
    signalThreadShouldExit();
    notify();
    waitForThreadToExit (-1);
    port.reset();
    photo.clear();
    listen = clients = false;
}

void SyphonOutput::push (const AudioBuffer<float>& b, double sr) noexcept
{
    if (! listen.load (std::memory_order_relaxed) || b.getNumChannels() < 2) return;
    rate.store (roundToInt (sr), std::memory_order_relaxed);
    auto write = fifo.write (b.getNumSamples());
    for (int c = 0; c < 2; ++c)
    {
        auto* src = b.getReadPointer (c);
        std::copy_n (src, write.blockSize1, samples[c] + write.startIndex1);
        std::copy_n (src + write.blockSize1, write.blockSize2, samples[c] + write.startIndex2);
    }
}

void SyphonOutput::run()
{
    // Discard any audio queued before the previous stop, using the consumer
    // side of the SPSC queue so a late producer can finish safely.
    { [[maybe_unused]] auto discard = fifo.read (capacity); }
    try { render(); } catch (...) { failed = true; }
    listen = clients = false;
    if (failed) port.reset();
}

void SyphonOutput::render()
{
    OrbitImage image (options.height);
    image.photo.swap (photo);
    std::unique_ptr<particle::Field> field;
    if (options.particles)
    {
        field = std::make_unique<particle::Field> (320000, 1, true);
        if (! field->ready()) { failed = true; return; }
    }
    particle::Listener listener;
    int previousRate = 0;
    const auto now = [] { return Time::getMillisecondCounterHiRes() * .001; };
    const double origin = now(), interval = 1. / 30;
    double next = origin, previous = origin - interval;
    while (! threadShouldExit())
    {
        const double time = now();
        if (time < next) { wait (jmax (1, roundToInt ((next - time) * 1000))); continue; }
        next += interval;
        if (next <= time) next = time + interval;
        const double dt = jlimit (.001, .1, time - previous);
        previous = time;
        clients = port->hasClients();
        const bool draw = clients || ! sent.load();
        listen = draw && (options.particles || options.animate);
        const int sr = rate.load();
        if (sr != previousRate) { listener.prepare (sr); previousRate = sr; }
        double power[2] {};
        int count = 0;
        {
            auto read = fifo.read (capacity);
            const auto collect = [&] (int start, int size)
            {
                if (! size || ! draw) return;
                if (field) listener.push (samples[0] + start, samples[1] + start, size);
                else for (int c = 0; c < 2; ++c)
                {
                    for (int i = start; i < start + size; ++i)
                        power[c] += (double) samples[c][i] * samples[c][i];
                }
                count += size;
            };
            collect (read.startIndex1, read.blockSize1);
            collect (read.startIndex2, read.blockSize2);
        }
        if (! draw) continue;
        const auto* pixels = image.photo.data();
        if (field)
        {
            auto f = ambient.particleFrame (options.particleColour);
            f.width = image.w;
            f.height = image.h;
            f.nativeVideo = true;
            f.dt = (float) dt;
            auto drive = listener.analyse (dt);
            drive.event = f.drive.event;
            drive.heat = f.drive.heat;
            f.drive = drive;
            int w = 0, h = 0;
            if (! field->renderNow (f, sent ? 0 : 45) || ! field->take (image.pixels, w, h)
                || w != image.w || h != image.h) { failed = true; return; }
            pixels = image.pixels.data();
        }
        else if (options.animate)
        {
            image.left += .17 * (std::sqrt (power[0] / jmax (1, count)) - image.left);
            image.right += .17 * (std::sqrt (power[1] / jmax (1, count)) - image.right);
            image.draw (time - origin);
            pixels = image.pixels.data();
        }
        if (! port->publish (pixels)) { failed = true; return; }
        ++sent;
    }
}
