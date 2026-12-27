#include "MasterRack.h"
#include "UiLanguage.h"
#include <algorithm>
#include <cmath>

using namespace juce;

namespace
{
String trRack (const char* en, const char* de)
{
    return String::fromUTF8 (ui::language() == ui::Language::english ? en : de);
}

class PluginWindow final : public DocumentWindow
{
public:
    PluginWindow (String title, AudioProcessorEditor* editor)
        : DocumentWindow (title, Colours::black, closeButton)
    {
        setUsingNativeTitleBar (true);
        setResizable (editor->isResizable(), false);
        setConstrainer (editor->getConstrainer());
        setContentOwned (editor, true);
        centreWithSize (getWidth(), getHeight());
    }
    ~PluginWindow() override
    {
        setConstrainer (nullptr);
        clearContentComponent();
    }
    void closeButtonPressed() override { setVisible (false); }
};
}

StringArray Vst3Library::bundles()
{
    // Discover file names only. Do not execute every installed plug-in at launch.
    auto paths = format.searchPathsForPlugins (format.getDefaultLocationsToSearch(), true, false);
    for (int i = paths.size(); --i >= 0;)
    {
        auto name = File (paths[i]).getFileNameWithoutExtension();
        if (name.equalsIgnoreCase ("Filterlabor") || name.equalsIgnoreCase ("Filterlabor FX"))
            paths.remove (i);
    }
    paths.removeDuplicates (false);
    return paths;
}

OwnedArray<PluginDescription> Vst3Library::inspect (const String& path)
{
    OwnedArray<PluginDescription> descriptions;
    format.findAllTypesForFile (descriptions, path);
    return descriptions;
}

std::unique_ptr<AudioPluginInstance> Vst3Library::create (const PluginDescription& desc, double rate, int block, String& error)
{
    return format.createInstanceFromDescription (desc, rate, block, error);
}

struct MasterRack::Slot final : private AudioProcessorListener
{
    const String token = Uuid().toString();
    PluginDescription desc;
    std::unique_ptr<AudioPluginInstance> fx;
    std::unique_ptr<DocumentWindow> window;
    std::atomic<int> samples { 0 };
    std::atomic<bool> off { false }, failed { false };
    AudioBuffer<float> delay, dry;
    MidiBuffer midi;
    int cursor = 0;
    SmoothedValue<float> mix;
    bool active = false;

    ~Slot()
    {
        window.reset();
        release();
    }

    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    void audioProcessorChanged (AudioProcessor* processor, const ChangeDetails& details) override
    {
        if (details.latencyChanged) samples.store (processor->getLatencySamples());
    }

    void release()
    {
        if (active)
        {
            fx->removeListener (this);
            fx->releaseResources();
        }
        active = false;
    }

    void prepare (double rate, int block, bool allOff)
    {
        release();
        delay.setSize (2, (int) std::ceil (2 * rate) + 1);
        delay.clear();
        dry.setSize (2, block);
        midi.ensureSize (2048);
        cursor = 0;
        mix.reset (rate, 0.015);
        mix.setCurrentAndTargetValue (off || allOff ? 0.f : 1.f);
        fx->setRateAndBufferSizeDetails (rate, block);
        fx->prepareToPlay (rate, block);
        fx->addListener (this);
        samples = fx->getLatencySamples();
        active = true;
        failed = false;
    }

    int run (AudioBuffer<float>& b, bool allOff)
    {
        const int n = b.getNumSamples(), length = delay.getNumSamples();
        const int latency = samples.load();
        if (latency < 0 || latency >= length)
        {
            failed = true;
            return 0;
        }

        // Keep a dry history even while wet. A plug-in can change latency
        // (e.g. oversampling) while its editor is open.
        for (int ch = 0; ch < 2; ++ch)
        {
            auto* ring = delay.getWritePointer (ch);
            auto* out = dry.getWritePointer (ch);
            const auto* in = b.getReadPointer (ch);
            int w = cursor, r = (w + length - latency) % length;
            for (int s = 0; s < n; ++s)
            {
                ring[w] = in[s];
                out[s] = ring[r];
                if (++w == length) w = 0;
                if (++r == length) r = 0;
            }
        }
        cursor = (cursor + n) % length;

        bool valid = ! failed && ! fx->isSuspended();
        if (valid)
        {
            midi.clear();
            const ScopedTryLock lock (fx->getCallbackLock());
            valid = lock.isLocked();
            if (valid)
            {
                try { fx->processBlock (b, midi); }
                catch (...) { valid = false; }
                for (int ch = 0; ch < 2 && valid; ++ch)
                    for (int s = 0; s < n; ++s)
                        if (const auto sample = b.getSample (ch, s); ! std::isfinite (sample) || std::abs (sample) > 64.f)
                        {
                            valid = false;
                            break;
                        }
                if (! valid) failed = true;
            }
        }
        if (! valid)
        {
            for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, dry, ch, 0, n);
            mix.setCurrentAndTargetValue (0.f);
            return latency;
        }
        // Keep the processor warm during bypass so that tails and envelopes
        // remain current. Both paths have the same delay.
        mix.setTargetValue (off || allOff ? 0.f : 1.f);
        if (! mix.isSmoothing() && mix.getCurrentValue() == 1.f) return latency;
        for (int s = 0; s < n; ++s)
        {
            const float wet = mix.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, s, wet * b.getSample (ch, s) + (1.f - wet) * dry.getSample (ch, s));
        }
        return latency;
    }
};

MasterRack::MasterRack() { slots.reserve (capacity); }
MasterRack::~MasterRack() { live.reset(); cancelPendingUpdate(); }

void MasterRack::prepare (double rate, int block)
{
    if (rate > 0)
    {
        monitorGain.reset (rate, .35);
        monitorGain.setCurrentAndTargetValue (monitorMuted ? 0.f : 1.f);
    }
    {
        const ScopedLock lock (graph);
        ready = false;
        requestedRate = rate;
        requestedSize = block;
    }
    if (MessageManager::existsAndIsCurrentThread())
    {
        cancelPendingUpdate();
        handleAsyncUpdate();
    }
    else triggerAsyncUpdate();
}

void MasterRack::release() { prepare (0, 0); }

void MasterRack::handleAsyncUpdate()
{
    const ScopedLock lock (graph);
    ready = false;
    if (requestedRate <= 0 || requestedSize <= 0)
    {
        for (auto& s : slots) s->release();
        return;
    }
    sampleRate = requestedRate;
    blockSize = requestedSize;
    for (auto& s : slots) s->prepare (sampleRate, blockSize, bypassAll);
    lastGain = Decibels::decibelsToGain (bypassAll ? 0.f : trimDb.load());
    ready = true;
}

int MasterRack::process (AudioBuffer<float>& buffer)
{
    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0) return 0;
    const ScopedTryLock lock (graph);
    if (! lock.isLocked() || ! ready) return 0;
    const bool bypass = bypassAll;
    const float gain = Decibels::decibelsToGain (bypass ? 0.f : trimDb.load());
    if (lastGain != 1.f || gain != 1.f)
        for (int ch = 0; ch < 2; ++ch)
            buffer.applyGainRamp (ch, 0, buffer.getNumSamples(), lastGain, gain);
    lastGain = gain;
    if (slots.empty()) return 0;
    int latency = 0;
    for (int pos = 0; pos < buffer.getNumSamples(); pos += blockSize)
    {
        AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, pos, jmin (blockSize, buffer.getNumSamples() - pos));
        latency = 0;
        for (auto& slot : slots) latency += slot->run (part, bypass);
    }
    return latency;
}

void MasterRack::meterOutput (const AudioBuffer<float>& b, bool guarded) noexcept
{
    for (int ch = 0; ch < 2; ++ch)
    {
        const float peak = b.getMagnitude (ch, 0, b.getNumSamples());
        if (peak > peaks[ch].load()) peaks[ch].store (peak);
    }
    if (guarded) guard = true;
}

void MasterRack::applyMonitor (AudioBuffer<float>& b) noexcept
{
    monitorGain.setTargetValue (monitorMuted ? 0.f : 1.f);
    if (monitorGain.isSmoothing()) monitorGain.applyGain (b, b.getNumSamples());
    else if (monitorGain.getCurrentValue() == 0) b.clear();
}

String MasterRack::token (int i) const { return slots[i]->token; }
AudioPluginInstance& MasterRack::processor (int i) const { return *slots[i]->fx; }
String MasterRack::name (int i) const { return slots[i]->desc.name; }
bool MasterRack::bypassed (int i) const { return slots[i]->off; }
void MasterRack::bypass (int i, bool off) { slots[i]->off = off; }
bool MasterRack::fault (int i) const { return slots[i]->failed; }
int MasterRack::latency (int i) const { return slots[i]->samples.load(); }

double MasterRack::latencyMs() const
{
    double total = 0;
    for (const auto& s : slots) total += s->samples.load();
    return 1000. * total / sampleRate;
}

void showPluginEditor (std::unique_ptr<DocumentWindow>& window, const String& title, AudioPluginInstance& fx)
{
    if (! window)
    {
        auto* editor = fx.hasEditor() ? fx.createEditorAndMakeActive() : nullptr;
        if (editor == nullptr) editor = new GenericAudioProcessorEditor (fx);
        window = std::make_unique<PluginWindow> (title, editor);
    }
    window->setVisible (true);
    window->toFront (true);
}

Result MasterRack::openEditor (int i)
{
    auto& s = *slots[i];
    showPluginEditor (s.window, name (i), *s.fx);
    return Result::ok();
}

void MasterRack::closeEditors()
{
    for (auto& s : slots) s->window.reset();
}

Result MasterRack::stage (Chain& staged, std::unique_ptr<AudioPluginInstance> fx, const PluginDescription& desc,
                          const MemoryBlock& state, bool off)
{
    if (! fx || desc.isInstrument || fx->getBusCount (true) < 1 || fx->getBusCount (false) < 1)
        return Result::fail (trRack ("Stereo effects only", "Nur Stereoeffekte"));
    auto layout = fx->getBusesLayout();
    for (auto* buses : { &layout.inputBuses, &layout.outputBuses })
        for (int i = 0; i < buses->size(); ++i)
            buses->set (i, i == 0 ? AudioChannelSet::stereo() : AudioChannelSet::disabled());
    if (! fx->setBusesLayout (layout))
        return Result::fail (trRack ("No stereo layout", "Kein Stereobetrieb") + String (": ") + desc.name);
    if (state.getSize() > 0) fx->setStateInformation (state.getData(), (int) state.getSize());
    if (fx->getBusesLayout() != layout)
        return Result::fail (trRack ("Unsupported buses", "Busse nicht unterstützt"));
    auto slot = std::make_unique<Slot>();
    slot->desc = desc;
    slot->fx = std::move (fx);
    slot->off = off;
    slot->prepare (sampleRate, blockSize, bypassAll);
    staged.push_back (std::move (slot));
    return Result::ok();
}

Result MasterRack::build (Chain& staged, const PluginDescription& desc, const MemoryBlock& state, bool off)
{
    if (desc.isInstrument) return Result::fail (trRack ("Stereo effects only", "Nur Stereoeffekte"));
    String error;
    auto fx = library.create (desc, sampleRate, blockSize, error);
    if (! fx) return Result::fail (desc.name + ": " + error);
    return stage (staged, std::move (fx), desc, state, off);
}

void MasterRack::append (Chain& staged)
{
    const ScopedLock lock (graph);
    ++revision;
    for (auto& s : staged) slots.push_back (std::move (s));
}

Result MasterRack::insert (std::unique_ptr<AudioPluginInstance> fx, const PluginDescription& desc)
{
    if (size() >= capacity) return Result::fail (trRack ("Rack full", "Rack voll"));
    Chain staged;
    auto result = stage (staged, std::move (fx), desc, {}, false);
    if (result.wasOk()) append (staged);
    return result;
}

Result MasterRack::add (const PluginDescription& desc)
{
    if (size() >= capacity) return Result::fail (trRack ("Rack full", "Rack voll"));
    Chain staged;
    auto result = build (staged, desc, {}, false);
    if (result.wasOk()) append (staged);
    return result;
}

void MasterRack::remove (int i)
{
    if (! isPositiveAndBelow (i, size())) return;
    std::unique_ptr<Slot> removed;
    {
        const ScopedLock lock (graph);
        removed = std::move (slots[i]);
        slots.erase (slots.begin() + i);
        ++revision;
    }
    // Editor and processor destruction always happens outside the audio lock.
}

void MasterRack::move (int from, int to)
{
    if (! isPositiveAndBelow (from, size()) || ! isPositiveAndBelow (to, size())) return;
    const ScopedLock lock (graph);
    ++revision;
    for (int i = from; i != to;)
    {
        const int next = i + (to > from ? 1 : -1);
        std::swap (slots[i], slots[next]);
        i = next;
    }
}

std::unique_ptr<XmlElement> MasterRack::snapshot() const
{
    auto xml = std::make_unique<XmlElement> ("MasterRack");
    xml->setAttribute ("version", 1);
    xml->setAttribute ("trim", trimDb.load());
    xml->setAttribute ("bypass", bypassAll.load());
    for (const auto& s : slots)
    {
        auto* item = xml->createNewChildElement ("Slot");
        item->setAttribute ("bypass", s->off.load());
        item->addChildElement (s->desc.createXml().release());
        MemoryBlock data;
        s->fx->getStateInformation (data);
        item->setAttribute ("data", data.toBase64Encoding());
    }
    return xml;
}

Result MasterRack::restore (const XmlElement& xml)
{
    const auto invalid = Result::fail (trRack ("Invalid rack profile", "Ungültiges Rack-Profil"));
    if (! xml.hasTagName ("MasterRack") || xml.getIntAttribute ("version") != 1
        || xml.getNumChildElements() > capacity) return invalid;
    const auto trim = xml.getDoubleAttribute ("trim");
    if (! std::isfinite (trim) || trim < -24 || trim > 12) return invalid;
    const auto paths = xml.getNumChildElements() > 0 ? library.bundles() : StringArray();
    Chain staged;
    staged.reserve (capacity);
    for (auto* item : xml.getChildIterator())
    {
        auto* plugin = item->getChildByName ("PLUGIN");
        PluginDescription saved;
        MemoryBlock state;
        if (! item->hasTagName ("Slot") || ! plugin || ! saved.loadFromXml (*plugin)
            || saved.pluginFormatName != "VST3" || ! item->hasAttribute ("data")
            || ! state.fromBase64Encoding (item->getStringAttribute ("data"))) return invalid;
        // Never load a path supplied by a project outside the local VST3 catalogue.
        if (! paths.contains (saved.fileOrIdentifier))
            return Result::fail (trRack ("Missing plug-in", "Plug-in fehlt") + String (": ") + saved.name);
        auto types = library.inspect (saved.fileOrIdentifier);
        auto match = std::find_if (types.begin(), types.end(), [&] (const auto* d) { return d->uniqueId == saved.uniqueId; });
        if (match == types.end()) return invalid;
        auto result = build (staged, **match, state, item->getBoolAttribute ("bypass"));
        if (result.failed()) return result;
    }
    // Keep playing the old chain until every slot of the new one is ready.
    const ScopedLock lock (graph);
    for (auto& s : staged)
        s->mix.setCurrentAndTargetValue (s->off || xml.getBoolAttribute ("bypass") ? 0.f : 1.f);
    slots.swap (staged);
    ++revision;
    bypassAll = xml.getBoolAttribute ("bypass");
    trimDb = (float) trim;
    return Result::ok();
}

Result MasterRack::resumePrevious()
{
    if (! previous || size() != 0)
        return Result::fail (trRack ("No session available for this rack", "Keine Sitzung für dieses Rack verfügbar"));
    auto result = restore (*previous);
    if (result.wasOk()) previous.reset();
    return result;
}

Result MasterRack::addBroadcastChain()
{
    if (size() != 0) return Result::fail (trRack ("Start with an empty rack", "Mit leerem Rack starten"));
    auto paths = library.bundles();
    Chain staged;
    for (auto title : { "FabFilter Pro-Q 4", "FabFilter Pro-C 3", "FabFilter Pro-L 2", "Youlean Loudness Meter 2" })
    {
        const auto found = std::find_if (paths.begin(), paths.end(), [title] (auto& p)
        {
            return File (p).getFileNameWithoutExtension().equalsIgnoreCase (title);
        });
        if (found == paths.end()) return Result::fail (trRack ("Missing", "Fehlt") + String (": ") + title);
        auto types = library.inspect (*found);
        if (types.isEmpty()) return Result::fail (trRack ("Cannot open", "Laden fehlgeschlagen") + String (": ") + title);
        auto result = build (staged, *types[0], {}, false);
        if (result.failed()) return result;
    }
    append (staged);
    return Result::ok();
}
