#include "LayerMaterials.h"
#include "Fft.h"
#include <sys/stat.h>

LayerMaterials::LayerMaterials() : juce::Thread ("Filterlabor layer materials") {}

LayerMaterials::~LayerMaterials()
{
    signalThreadShouldExit();
    notify();
    waitForThreadToExit (-1);
    for (auto& s : slots)
    {
        delete s.playing;
        delete s.pending.exchange (nullptr);
        delete s.retired.exchange (nullptr);
    }
}

void LayerMaterials::prepare (double sampleRate)
{
    const std::lock_guard lock (history);
    rate = std::clamp (sampleRate, 8000.0, 384000.0);
    capacity = (size_t) std::ceil (rate * 12);
    ring = std::make_unique<std::atomic<uint64_t>[]> (capacity);
    end = 0;
    clearRequested = false;
}

void LayerMaterials::record (const float* l, const float* r, int frames) noexcept
{
    static_assert (std::atomic<uint64_t>::is_always_lock_free);
    if (! capacity) return;
    if (clearRequested.exchange (false)) end = 0;
    auto pos = end.load (std::memory_order_relaxed);
    // A synth may sit idle for minutes before the first note. Do not prefill a short first
    // capture with silence, or its default playhead could lie entirely before the attack.
    while (pos == 0 && frames > 0 && *l == 0 && *r == 0) { ++l; ++r; --frames; }
    size_t j = pos % capacity;
    for (int i = 0; i < frames; ++i)
    {
        const drone::Stereo pair { l[i], r[i] };
        ring[j].store (std::bit_cast<uint64_t> (pair), std::memory_order_relaxed);
        if (++j == capacity) j = 0;
        // Bound unpublished writes even for very long offline bounces.
        if ((++pos & 1023u) == 0) end.store (pos, std::memory_order_release);
    }
    end.store (pos, std::memory_order_release);
}

bool LayerMaterials::freeze (size_t layer, double reference, int seconds)
{
    Request job;
    juce::MemoryOutputStream audio;
    {
        const std::lock_guard lock (history);
        const auto stop = end.load (std::memory_order_acquire);
        if (clearRequested || ! capacity || stop < rate * 0.05) return false;
        const auto start = stop - std::min (stop, (uint64_t) (rate * std::clamp (seconds, 1, 10)));
        job.rate = rate;
        job.reference = reference;
        float peak = 0;
        audio.preallocate ((size_t) (stop - start) * 4);
        for (auto n = start; n < stop; ++n)
        {
            const auto v = std::bit_cast<drone::Stereo> (ring[n % capacity].load (std::memory_order_relaxed));
            peak = std::max (peak, std::max (std::abs (v.l), std::abs (v.r)));
            audio.writeShort ((short) std::lround (v.l * 32767));
            audio.writeShort ((short) std::lround (v.r * 32767));
        }
        const auto now = end.load (std::memory_order_acquire);
        if (peak < 1.0f / 32767 || now < stop || now + 1024 > start + capacity || clearRequested) return false;
    }
    job.audio = juce::Base64::toBase64 (audio.getData(), audio.getDataSize());
    job.live = true;
    submit (layer, std::move (job), true);
    return true;
}

void LayerMaterials::load (size_t layer, const juce::File& file)
{
    Request job;
    job.path = file.getFullPathName();
    submit (layer, std::move (job), true);
}

LayerMaterials::Info LayerMaterials::info (size_t layer) const
{
    const std::lock_guard lock (requests);
    return slots.at (layer).display;
}

void LayerMaterials::save (juce::XmlElement& xml) const
{
    const std::lock_guard lock (requests);
    for (size_t i = 0; i < slots.size(); ++i)
    {
        const auto& job = slots[i].request;
        if (job.audio.isEmpty() && job.path.isEmpty()) continue;
        auto* child = xml.createNewChildElement ("LayerMaterial");
        child->setAttribute ("layer", (int) i);
        child->setAttribute ("file", job.path);
        child->setAttribute ("rate", job.rate);
        child->setAttribute ("reference", job.reference);
        child->setAttribute ("pcm16", job.audio);
    }
}

void LayerMaterials::restore (const juce::XmlElement* xml)
{
    std::array<Request, 15> jobs;
    if (xml)
        for (auto* child : xml->getChildWithTagNameIterator ("LayerMaterial"))
        {
            const int i = child->getIntAttribute ("layer", -1);
            if (i < 0 || i >= (int) jobs.size()) continue;
            auto& job = jobs[(size_t) i];
            job.path = child->getStringAttribute ("file");
            job.audio = child->getStringAttribute ("pcm16");
            job.rate = child->getDoubleAttribute ("rate");
            job.reference = child->getDoubleAttribute ("reference", 110);
        }
    if (xml && xml->getIntAttribute ("genSchema") < 2)
        for (size_t i = 0; i < 5; ++i) jobs[i + 10] = jobs[i];
    for (size_t i = 0; i < jobs.size(); ++i) submit (i, std::move (jobs[i]), false);
    changed = false;
}

void LayerMaterials::submit (size_t layer, Request job, bool edit)
{
    const std::lock_guard lock (requests);
    auto& s = slots.at (layer);
    if (! edit && job.path.isEmpty() && job.audio.isEmpty() && s.display.state == State::internal) return;
    s.request = std::move (job);
    ++s.generation;
    s.display = { State::loading, {}, 0 };
    s.queued = true;
    if (edit) changed = true;
    if (! isThreadRunning() && ! startThread())
    {
        s.display.state = State::failed;
        return;
    }
    notify();
}

void LayerMaterials::beginBlock (std::array<drone::GeneratorParams, 5>& targets) noexcept
{
    for (size_t i = 0; i < slots.size(); ++i)
    {
        auto& s = slots[i];
        if (! s.retired.load() && s.pending.load())
            if (auto* clip = s.pending.exchange (nullptr))
            {
                s.retired.store (s.playing);
                s.playing = clip;
                ++s.revision;
            }
        auto& target = targets[i % 5];
        auto* audio = s.playing && ! s.playing->samples.empty() ? s.playing : nullptr;
        if (i < 5) { target.clip = audio; target.revision = s.revision; }
        else if (i < 10)
        {
            target.imported = s.playing && ! s.playing->cycles.empty() ? s.playing : nullptr;
            target.tableRevision = s.revision;
        }
        else target.spectrum = audio;
    }
}

// Progressively low-pass and decimate by two. Each grain selects its level once at birth,
// including sample-rate conversion. The symmetric 47-tap half-band FIR runs only on the worker.
static void buildOctaves (drone::Material& clip)
{
    constexpr int radius = 23;
    std::array<float, radius + 1> taps {};
    for (int i = 1; i <= radius; i += 2)
    {
        const double a = juce::MathConstants<double>::pi * i;
        taps[i] = (float) (std::sin (0.5 * a) / a * (0.42 + 0.5 * std::cos (a / 24) + 0.08 * std::cos (a / 12)));
    }
    for (size_t level = 0; level < clip.octaves.size(); ++level)
    {
        const auto& from = clip.audio ((int) level);
        if (from.size() < 64) break;
        auto& to = clip.octaves[level];
        to.resize (from.size() / 2);
        for (size_t j = 0; j < to.size(); ++j)
        {
            const size_t x = 2 * j;
            drone::Stereo pair { 0.5f * from[x].l, 0.5f * from[x].r };
            for (size_t k = 1; k <= radius; k += 2)
            {
                const auto& a = from[x < k ? 0 : x - k];
                const auto& b = from[std::min (x + k, from.size() - 1)];
                pair.l += taps[k] * (a.l + b.l);
                pair.r += taps[k] * (a.r + b.r);
            }
            to[j] = pair;
        }
    }
}

static void analyse (drone::Material& clip)
{
    constexpr int n = 4096;
    spectral::Fft fft (12);
    std::vector<std::complex<double>> bins (n);
    std::vector<double> power (n / 2);
    double sum = 0, peak = 0;
    for (auto& v : clip.samples)
    {
        auto clean = [] (float x) { return std::isfinite (x) ? std::clamp (x, -1.0f, 1.0f) : 0.0f; };
        v = { clean (v.l), clean (v.r) };
        sum += v.l * v.l + v.r * v.r;
        peak = std::max (peak, (double) std::max (std::abs (v.l), std::abs (v.r)));
    }
    buildOctaves (clip);
    clip.gain = (float) std::min ({ 16.0, 1.6 / (peak + 1e-8), 0.44 / (std::sqrt (sum / (2 * clip.samples.size())) + 1e-8) });
    const auto length = std::min ((size_t) n, clip.samples.size());
    for (size_t frame = 0; frame < clip.spectra.size(); ++frame)
    {
        const auto start = frame * (clip.samples.size() - length) / (clip.spectra.size() - 1);
        std::fill (power.begin(), power.end(), 0);
        for (int channel = 0; channel < 2; ++channel)
        {
            std::fill (bins.begin(), bins.end(), 0);
            for (size_t i = 0; i < length; ++i)
            {
                const auto x = clip.samples[start + i];
                bins[i] = (channel ? x.r : x.l) * (0.5 - 0.5 * std::cos (drone::waves::tau * i / length));
            }
            fft.forward (bins.data());
            for (size_t i = 0; i < power.size(); ++i) power[i] += std::norm (bins[i]);
        }
        auto& spectrum = clip.spectra[frame];
        for (size_t i = 1; i + 1 < power.size(); ++i)
        {
            if (power[i] <= power[i - 1] || power[i] <= power[i + 1]) continue;
            const double a = std::log (power[i - 1] + 1e-30), b = std::log (power[i] + 1e-30), c = std::log (power[i + 1] + 1e-30);
            const double offset = (a - c) / (2 * (a + c - 2 * b) - 1e-20);
            drone::Material::Partial p { (float) ((i + offset) * clip.rate / n), (float) (std::sqrt (power[i]) / length) };
            for (auto& q : spectrum) if (p.level > q.level) std::swap (p, q);
        }
        double energy = 0;
        for (auto q : spectrum) energy += q.level * q.level;
        for (auto& q : spectrum) q.level *= (float) std::min (48.0, 0.95 / std::sqrt (energy + 1e-12));
    }
}

// One short period, or a stack of 2048-sample frames. Remove DC and normalise
// once for the whole stack so that relative level changes survive morphing.
static bool buildCycles (drone::Material& clip)
{
    const size_t total = clip.samples.size(), width = std::min<size_t> (total, 2048);
    if (total % width != 0 || total / width > 256) return false;
    clip.cycles.resize (total / width);
    float peak = 0;
    for (size_t i = 0; i < clip.cycles.size(); ++i)
    {
        auto& cycle = clip.cycles[i];
        auto mono = [&] (size_t j)
        {
            const auto v = clip.samples[i * width + j % width];
            const float m = (v.l + v.r) * .5f;
            return std::isfinite (m) ? std::clamp (m, -1.0f, 1.0f) : 0.0f;
        };
        double dc = 0;
        for (int j = 0; j < 2048; ++j)
        {
            const double x = j * width / 2048.0;
            const size_t k = (size_t) x;
            cycle[j] = mono (k) + (float) (x - k) * (mono (k + 1) - mono (k));
            dc += cycle[j];
        }
        cycle[2048] = cycle[0];
        for (auto& v : cycle) { v -= (float) (dc / 2048); peak = std::max (peak, std::abs (v)); }
    }
    if (peak < .000001f) return false;
    for (auto& cycle : clip.cycles) for (auto& v : cycle) v /= peak;
    return true;
}

bool LayerMaterials::decode (const Request& job, drone::Material& clip, juce::AudioFormatManager& formats, bool table)
{
    if (job.audio.isNotEmpty())
    {
        if (! (job.rate >= 8000 && job.rate <= 384000 && job.reference >= 1 && job.reference <= 20000)
            || job.audio.length() > 20480000) return false;
        juce::MemoryOutputStream data;
        if (! juce::Base64::convertFromBase64 (data, job.audio) || data.getDataSize() % 4
            || data.getDataSize() > job.rate * 40) return false;
        juce::MemoryInputStream in (data.getData(), data.getDataSize(), false);
        clip.rate = job.rate;
        clip.reference = job.reference;
        clip.samples.resize (data.getDataSize() / 4);
        for (auto& v : clip.samples) v = { in.readShort() / 32767.0f, in.readShort() / 32767.0f };
    }
    else if (job.path.isNotEmpty())
    {
        struct stat st {};
        if (! juce::File::isAbsolutePath (job.path) || job.path.startsWith ("//")
            || ! juce::File (job.path).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")
            || stat (job.path.toRawUTF8(), &st) || ! S_ISREG (st.st_mode)) return false;
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (juce::File (job.path)));
        if (! reader || ! (reader->sampleRate >= 8000 && reader->sampleRate <= 384000)
            || reader->lengthInSamples < 32 || reader->numChannels < 1 || reader->numChannels > 8) return false;
        if (table && reader->lengthInSamples > 256 * 2048) return false;
        clip.rate = reader->sampleRate;
        const int frames = (int) std::min<juce::int64> (reader->lengthInSamples, std::min (2880000, (int) (30 * clip.rate)));
        juce::AudioBuffer<float> chunk (2, 16384);
        clip.samples.resize ((size_t) frames);
        for (int start = 0; start < frames; start += chunk.getNumSamples())
        {
            const int count = std::min (chunk.getNumSamples(), frames - start);
            if (! reader->read (&chunk, 0, count, start, true, true)) return false;
            for (int i = 0; i < count; ++i)
                clip.samples[(size_t) (start + i)] = { chunk.getSample (0, i), chunk.getSample (reader->numChannels > 1 ? 1 : 0, i) };
        }
    }
    else return true;
    if (clip.samples.size() < 32) return false;
    if (table) return buildCycles (clip);
    analyse (clip);
    return true;
}

void LayerMaterials::run()
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    while (! threadShouldExit())
    {
        for (auto& s : slots)
        {
            delete s.retired.exchange (nullptr);
            Request job;
            uint64_t generation;
            {
                const std::lock_guard lock (requests);
                if (! s.queued) continue;
                job = s.request;
                generation = s.generation;
                s.queued = false;
            }
            auto material = std::make_unique<drone::Material>();
            const auto index = &s - slots.data();
            const bool ok = decode (job, *material, formats, index >= 5 && index < 10);
            if (! ok) { material->samples.clear(); material->cycles.clear(); }
            std::shared_ptr<Preview> preview;
            if (! material->samples.empty())
            {
                preview = std::make_shared<Preview>();
                preview->data.cycles = material->cycles;
                preview->data.spectra = material->spectra;
                const auto n = material->samples.size();
                if (index < 5)
                    for (size_t i = 0; i < n; ++i)
                    {
                        const auto v = material->samples[i];
                        auto& peak = preview->peak[i * preview->peak.size() / n];
                        peak = std::max ({ peak, std::abs (v.l), std::abs (v.r) });
                    }
            }
            const std::lock_guard lock (requests);
            if (s.generation != generation) continue;
            const auto state = ! ok ? State::failed : job.audio.isNotEmpty() ? State::frozen :
                               job.path.isNotEmpty() ? State::file : State::internal;
            s.display = { state, job.path.fromLastOccurrenceOf ("/", false, false), material->samples.size() / material->rate, std::move (preview) };
            delete s.pending.exchange (material.release());
            // A live capture that has really become the material of this slot: said once, for the picture.
            if (job.live && state == State::frozen)
            {
                const uint64_t count = (captureStamp.load (std::memory_order_relaxed) >> stampTimeBits) + 1;
                captureStamp.store ((count << stampTimeBits) | stampNow(), std::memory_order_release);
            }
        }
        wait (50);
    }
}
