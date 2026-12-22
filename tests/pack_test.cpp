// Checker and renderer for own drone presets (a folder of XML files as the plugin saves them), built on the real
// processor of the plugin, without host and without screen.
//
//   cmake --build build --target pack_test
//   ./build/pack_test_artefacts/Release/pack_test <folder> [wav folder]   full run: 20 s preroll, 30 s measured,
//                                                                          level against the factory reference
//   ./build/pack_test_artefacts/Release/pack_test --quick <folder>        short windows (4 s and 6 s), no level comparison
//   ./build/pack_test_artefacts/Release/pack_test --reference             only the factory reference levels
//   ./build/pack_test_artefacts/Release/pack_test --describe <file.json>  ids, ranges and defaults a preset may hold,
//                                                                          factory reverb and EQ presets (tools/pack_bauen.py)
//
// Every preset file is checked: each <P> id is a parameter a preset holds, each value lies in the range of its
// parameter (the plugin would clamp it silently on load), the plugin loads it, the value read back equals the value
// written within the step of the parameter, and afterwards the selection names the preset without a star. Then it is
// rendered through processBlock at 48 kHz, block 512, drone on, no MIDI. The Found Sound library points to an empty
// throw away folder, so no recording plays and nothing is downloaded. A preset may name its partner of a journey
// (attribute "partner"): the journey from one to the other has to move parameters in at least four of the five
// groups of Source/Evolution.h and arrive.
#include "PluginProcessor.h"
#include "Evolution.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <thread>
#include <vector>
#if JUCE_MAC
 #include <CoreFoundation/CoreFoundation.h>
#endif

namespace
{
int failures = 0;

void check (bool ok, const juce::String& text)
{
    std::printf ("%s  %s\n", ok ? "OK    " : "FEHLER", text.toRawUTF8());
    if (! ok)
        ++failures;
}

constexpr double rate = 48000.0;
constexpr int block = 512;
const int referencePresets[] = { 3, 32, 60, 100, 150, 180 };

float realValue (const juce::RangedAudioParameter& p)    { return p.convertFrom0to1 (p.getValue()); }

/** Ids a preset file holds, in the order the plugin writes them: without and with the Found Sounds. */
struct Allowed
{
    juce::StringArray base, withFound;
};

Allowed allowedIds (const juce::File& scratch)
{
    Allowed ids;
    const auto folder = scratch.getChildFile ("probe");
    folder.createDirectory();
    FilterlaborProcessor::setUserDronePresetFolder (folder);
    for (int link = 0; link < 2; ++link)
    {
        FilterlaborProcessor p;
        auto* param = p.apvts.getParameter ("foundLink");
        param->setValueNotifyingHost (param->convertTo0to1 ((float) link));
        const juce::String name = link ? "probe found" : "probe";
        p.saveUserDronePreset (name);
        if (auto xml = juce::parseXML (folder.getChildFile (name + ".xml")))
            for (auto* e : xml->getChildWithTagNameIterator ("P"))
                (link ? ids.withFound : ids.base).add (e->getStringAttribute ("id"));
    }
    folder.deleteRecursively();
    return ids;
}

/** Tolerance for written against read back: half a step for stepped parameters, otherwise 1e-4 of the range. */
float tolerance (const juce::RangedAudioParameter& p)
{
    const auto& r = p.getNormalisableRange();
    if (r.interval > 0.0f)
        return 0.5f * r.interval;
    return 1.0e-4f * (r.end - r.start);
}

void describe (const juce::File& out, const juce::File& scratch)
{
    const auto ids = allowedIds (scratch);
    FilterlaborProcessor p;
    juce::DynamicObject::Ptr root = new juce::DynamicObject();

    juce::Array<juce::var> params;
    for (const auto& id : ids.withFound)
    {
        auto* param = p.apvts.getParameter (id);
        const auto& r = param->getNormalisableRange();
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        o->setProperty ("id", id);
        o->setProperty ("min", r.start);
        o->setProperty ("max", r.end);
        o->setProperty ("interval", r.interval);
        o->setProperty ("default", param->convertFrom0to1 (param->getDefaultValue()));
        o->setProperty ("found", ! ids.base.contains (id));
        o->setProperty ("group", evolve::groupFor (id.toRawUTF8()));
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            juce::Array<juce::var> choices;
            for (const auto& s : c->choices) choices.add (s);
            o->setProperty ("choices", choices);
        }
        if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
            o->setProperty ("bool", true);
        params.add (juce::var (o.get()));
    }
    root->setProperty ("params", params);

    juce::DynamicObject::Ptr halls = new juce::DynamicObject();
    for (int i = 1; i <= reverbPresets::count; ++i)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        reverbPresets::get (i).forEach ([&] (const char* id, float v) { o->setProperty (id, v); });
        halls->setProperty (juce::String::fromUTF8 (reverbPresets::all[i - 1].name), juce::var (o.get()));
    }
    root->setProperty ("reverbPresets", juce::var (halls.get()));

    juce::DynamicObject::Ptr eqs = new juce::DynamicObject();
    for (int i = 1; i <= eqPresets::count; ++i)
    {
        juce::DynamicObject::Ptr o = new juce::DynamicObject();
        eqPresets::get (i).forEach ([&] (const char* id, float v) { o->setProperty (id, v); });
        eqs->setProperty (juce::String::fromUTF8 (eqPresets::all[i - 1].name), juce::var (o.get()));
    }
    root->setProperty ("eqPresets", juce::var (eqs.get()));

    juce::Array<juce::var> names;
    for (const auto& n : FilterlaborProcessor::dronePresetNames()) names.add (n);
    root->setProperty ("factoryNames", names);

    out.replaceWithText (juce::JSON::toString (juce::var (root.get())) + "\n");
    std::printf ("%d Parameter (%d mit Fundklaengen) nach %s\n", ids.base.size(), ids.withFound.size(), out.getFullPathName().toRawUTF8());
}

/** Writes 32 bit float stereo WAV (format tag 3), readable by tools/rauheit.py. */
void writeWav (const juce::File& file, const std::vector<float>& interleaved)
{
    juce::MemoryOutputStream s;
    const uint32_t bytes = (uint32_t) (interleaved.size() * sizeof (float));
    s.write ("RIFF", 4); s.writeInt ((int) (36 + bytes)); s.write ("WAVE", 4);
    s.write ("fmt ", 4); s.writeInt (16); s.writeShort (3); s.writeShort (2);
    s.writeInt ((int) rate); s.writeInt ((int) rate * 8); s.writeShort (8); s.writeShort (32);
    s.write ("data", 4); s.writeInt ((int) bytes);
    s.write (interleaved.data(), bytes);
    file.replaceWithData (s.getData(), s.getDataSize());
}

struct Measured
{
    double rmsDb = -200.0;
    float peak = 0.0f;
    bool finite = true;
};

/** Renders preroll and window through processBlock (worker thread: no parameter changes meanwhile). */
Measured render (FilterlaborProcessor& p, double preroll, double window, std::vector<float>* keep)
{
    Measured m;
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    const long skip = (long) std::llround (preroll * rate / block);
    const long blocks = skip + (long) std::llround (window * rate / block);
    double sum = 0.0;
    long n = 0;
    if (keep != nullptr)
        keep->reserve ((size_t) ((blocks - skip) * block * 2));
    for (long b = 0; b < blocks; ++b)
    {
        buffer.clear();
        midi.clear();
        p.processBlock (buffer, midi);
        if (b < skip)
            continue;
        for (int i = 0; i < block; ++i)
            for (int ch = 0; ch < 2; ++ch)
            {
                const float x = buffer.getSample (ch, i);
                if (! std::isfinite (x)) m.finite = false;
                m.peak = std::max (m.peak, std::abs (x));
                sum += (double) x * x;
                ++n;
                if (keep != nullptr) keep->push_back (x);
            }
    }
    m.rmsDb = 10.0 * std::log10 (sum / (double) std::max (1L, n) + 1.0e-20);
    return m;
}

/** Runs jobs on as many threads as there are cores. */
void parallel (int count, const std::function<void (int)>& job)
{
    std::atomic<int> next { 0 };
    std::vector<std::thread> workers;
    const int threads = std::max (1, std::min (count, (int) std::thread::hardware_concurrency()));
    for (int t = 0; t < threads; ++t)
        workers.emplace_back ([&] { for (int i; (i = next++) < count;) job (i); });
    for (auto& w : workers) w.join();
}

std::unique_ptr<FilterlaborProcessor> makeProcessor()
{
    auto p = std::make_unique<FilterlaborProcessor>();
    p->setRateAndBufferSizeDetails (rate, block);
    p->prepareToPlay (rate, block);
    return p;
}

/** Median level of the factory reference presets through the same path. */
double referenceLevel (double preroll, double window)
{
    std::vector<std::unique_ptr<FilterlaborProcessor>> procs;
    for (int choice : referencePresets)
    {
        procs.push_back (makeProcessor());
        procs.back()->applyDronePreset (choice, true);
    }
    std::vector<Measured> m (procs.size());
    parallel ((int) procs.size(), [&] (int i) { m[(size_t) i] = render (*procs[(size_t) i], preroll, window, nullptr); });
    std::vector<double> levels;
    for (size_t i = 0; i < procs.size(); ++i)
    {
        std::printf ("Referenz %3d %-32s RMS %7.2f dB  Spitze %.3f\n", referencePresets[i],
                     FilterlaborProcessor::dronePresetNames()[referencePresets[i]].toRawUTF8(), m[i].rmsDb, m[i].peak);
        levels.push_back (m[i].rmsDb);
    }
    std::sort (levels.begin(), levels.end());
    const size_t k = levels.size();
    const double median = k % 2 ? levels[k / 2] : 0.5 * (levels[k / 2 - 1] + levels[k / 2]);
    std::printf ("Referenz: Median %.2f dB (%d Werkspresets, %.0f s nach %.0f s Vorlauf)\n", median, (int) k, window, preroll);
    return median;
}

/** Runs the message loop of the main thread for a while. */
void dispatchMessages (int milliseconds)
{
   #if JUCE_MAC
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.001 * milliseconds, false);
   #else
    juce::Thread::sleep (milliseconds);
   #endif
}

std::vector<float> snapshot (FilterlaborProcessor& p)
{
    std::vector<float> values;
    for (auto* q : p.getParameters())
        values.push_back (q->getValue());
    return values;
}

juce::String idOf (FilterlaborProcessor& p, int i)
{
    return static_cast<juce::RangedAudioParameter*> (p.getParameters()[i])->getParameterID();
}

bool neverTravels (const juce::String& id)    { return id == "droneOn" || id == "droneBinaural" || id == "droneBinauralLevel"; }

const char* groupName (int g)
{
    static const char* names[] = { "Raum", "Schichten", "Harmonie", "Bewegung", "Filter" };
    return g >= 0 && g < 5 ? names[g] : "?";
}

/**
    Journey from one own preset to another over one minute, drone off (the clock runs in processBlock either way, and
    the test stays fast). Records which parameters moved, by group, and whether every parameter the target file holds
    arrived.
*/
void journey (const juce::String& from, const juce::String& to, const juce::StringArray& targetIds)
{
    auto target = makeProcessor();
    target->applyUserDronePreset (to, false);
    const auto goal = snapshot (*target);

    auto p = makeProcessor();
    p->applyUserDronePreset (from, false);
    const auto start = snapshot (*p);
    const bool started = p->startEvolutionToUser (to, 1.0);

    std::vector<bool> moved (start.size(), false);
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    const int tickEvery = (int) (rate / 5.0);
    int sinceTick = 0;
    for (int b = 0; b < (int) (70.0 * rate / block) && p->evolutionRunning(); ++b)
    {
        buffer.clear();
        p->processBlock (buffer, midi);
        sinceTick += block;
        if (sinceTick >= tickEvery)
        {
            sinceTick -= tickEvery;
            p->evolutionTick();
            const auto now = snapshot (*p);
            for (size_t i = 0; i < now.size(); ++i)
                if (now[i] != start[i]) moved[i] = true;
        }
    }

    int perGroup[5] = {};
    juce::StringArray missed;
    const auto end = snapshot (*p);
    for (size_t i = 0; i < start.size(); ++i)
    {
        const auto id = idOf (*p, (int) i);
        if (moved[i])
        {
            const int g = evolve::groupFor (id.toRawUTF8());
            if (g >= 0 && g < 5) ++perGroup[g];
        }
        // A parameter the target file does not hold (the Found Sounds of a preset without them) does not travel
        if (! neverTravels (id) && targetIds.contains (id) && std::abs (end[i] - goal[i]) > 1.0e-6f)
            missed.add (id);
    }
    int groups = 0;
    juce::String text;
    for (int g = 0; g < 5; ++g)
    {
        if (perGroup[g] > 0) ++groups;
        text << groupName (g) << " " << perGroup[g] << (g < 4 ? ", " : "");
    }
    // Coming from coupled Found Sounds to a target without them: the journey unlinks and switches them off
    const bool foundOn = realValue (*p->apvts.getParameter ("foundOn")) > 0.5f;
    const bool foundRight = targetIds.contains ("foundOn") || ! foundOn;
    check (started && groups >= 4 && missed.isEmpty() && foundRight && ! p->evolutionRunning() && p->userDronePreset() == to
               && ! p->dronePresetChanged(),
           "Reise " + from + " -> " + to + ": " + juce::String (groups) + " von 5 Gruppen bewegt (" + text + "), "
               + (missed.isEmpty() ? juce::String ("alles am Ziel") : "nicht am Ziel: " + missed.joinIntoString (", "))
               + ", Fundklaenge am Ende " + (foundOn ? "an" : "aus"));
}

struct PresetFile
{
    juce::File file;
    juce::String name, partner;
    bool found = false;
};

/** Structural checks of one file, then load into a fresh processor and compare. Returns the processor (drone on). */
std::unique_ptr<FilterlaborProcessor> checkFile (PresetFile& pf, const Allowed& allowed)
{
    juce::StringArray problems;
    const auto xml = juce::parseXML (pf.file);
    if (xml == nullptr || ! xml->hasTagName ("DronePreset"))
    {
        check (false, pf.file.getFileName() + ": kein DronePreset");
        return nullptr;
    }
    pf.name = pf.file.getFileNameWithoutExtension();
    pf.partner = xml->getStringAttribute ("partner");
    pf.found = xml->getChildByAttribute ("id", "foundOn") != nullptr;
    if (xml->getStringAttribute ("name") != pf.name) problems.add ("Attribut name weicht vom Dateinamen ab");
    if (FilterlaborProcessor::legalDronePresetName (pf.name) != pf.name) problems.add ("Name ist kein gueltiger Dateiname (hoechstens 48 Zeichen)");
    if (FilterlaborProcessor::dronePresetNames().contains (pf.name)) problems.add ("Name eines Werkspresets");
    if (xml->hasAttribute ("audioSlot0")) problems.add ("enthaelt Spurbelegungen");

    auto proc = makeProcessor();
    const auto& ids = pf.found ? allowed.withFound : allowed.base;
    std::map<juce::String, float> written;
    for (auto* e : xml->getChildWithTagNameIterator ("P"))
    {
        const auto id = e->getStringAttribute ("id");
        const auto text = e->getStringAttribute ("value");
        const double v = text.getDoubleValue();
        auto* param = proc->apvts.getParameter (id);
        if (param == nullptr) { problems.add ("unbekannte id " + id); continue; }
        if (! ids.contains (id)) { problems.add ("id " + id + " gehoert nicht in ein Preset" + (pf.found ? "" : " ohne Fundklaenge")); continue; }
        if (written.count (id)) { problems.add ("id " + id + " doppelt"); continue; }
        const auto& r = param->getNormalisableRange();
        if (! std::isfinite (v) || text.trim().isEmpty() || v < (double) r.start - 1.0e-6 || v > (double) r.end + 1.0e-6)
            problems.add (id + " = " + text + " ausserhalb " + juce::String (r.start) + " .. " + juce::String (r.end));
        else if (r.interval > 0.0f && std::abs (v / r.interval - std::round (v / r.interval)) > 1.0e-6)
            problems.add (id + " = " + text + " liegt nicht auf einer Stufe");
        written[id] = (float) v;
    }
    // The original Wandel files predate the matrix. Load them over an active phase row
    // and require both missing choices to reset to the original ladder low pass.
    if (! xml->hasAttribute ("genSchema") && ! written.count ("filterModel") && ! written.count ("filterType"))
    {
        proc->applyDronePreset (dronePresets::first + 10, true);
        written["filterModel"] = (float) fmodel::ladder;
        written["filterType"] = (float) fmodel::lowPass;
    }
    for (const auto& id : ids)
        if (! written.count (id)) problems.add ("fehlt: " + id);

    const bool loaded = proc->applyUserDronePreset (pf.name, true);
    for (const auto& [id, v] : written)
        if (auto* param = proc->apvts.getParameter (id))
        {
            const float back = realValue (*param);
            if (std::abs (back - v) > tolerance (*param))
                problems.add (id + ": geschrieben " + juce::String (v, 5) + ", gelesen " + juce::String (back, 5));
        }
    const bool clean = loaded && proc->userDronePreset() == pf.name && proc->dronePresetName() == pf.name && ! proc->dronePresetChanged();
    if (! clean) problems.add ("nach dem Laden nicht sauber ausgewaehlt (Stern oder falscher Name)");
    if (realValue (*proc->apvts.getParameter ("droneOn")) < 0.5f) problems.add ("Drone nicht eingeschaltet");
    if (pf.found)
    {
        const bool on = realValue (*proc->apvts.getParameter ("foundOn")) > 0.5f;
        const bool linked = realValue (*proc->apvts.getParameter ("foundLink")) > 0.5f;
        if (! on || ! linked || proc->foundCategoryMask() == 0) problems.add ("Fundklaenge nicht eingeschaltet und gekoppelt");
    }

    // What the Hall and EQ tabs show: a factory preset or "Eigene Einstellung" (no preset matches the controls)
    const int hall = proc->matchingReverbPreset(), eq = proc->matchingEqPreset();
    const auto hallText = realValue (*proc->apvts.getParameter ("revMix")) <= 0.0f ? juce::String ("aus")
                        : hall < 0 ? juce::String ("eigene Einstellung") : FilterlaborProcessor::reverbPresetNames()[hall];
    const auto eqText = realValue (*proc->apvts.getParameter ("eqOn")) < 0.5f ? juce::String ("aus")
                      : eq < 0 ? juce::String ("eigene Kurve") : FilterlaborProcessor::eqPresetNames()[eq];
    check (problems.isEmpty(), pf.name + ": " + juce::String ((int) written.size()) + " Parameter, "
                                   + (pf.found ? "mit Fundklaengen, " : "") + "geladen, gelesen wie geschrieben, ohne Stern (Hall: "
                                   + hallText + ", EQ: " + eqText + ")"
                                   + (problems.isEmpty() ? juce::String() : " | " + problems.joinIntoString ("; ")));
    return proc;
}
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i) args.add (juce::String::fromUTF8 (argv[i]));
    const bool quick = args.contains ("--quick");
    args.removeString ("--quick");
    const bool reference = args.contains ("--reference");
    args.removeString ("--reference");
    const int describeAt = args.indexOf ("--describe");

    // Throw away folders: presets and an empty Found Sound library (nothing plays, nothing is downloaded)
    const auto scratch = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("filterlabor_pack_test")
                             .getNonexistentSibling();
    scratch.createDirectory();
    const auto library = scratch.getChildFile ("Fundklaenge");
    library.createDirectory();
    FoundLibrary::setFolder (library);
    FoundLibrary::setKeyFile (scratch.getChildFile ("kein.key"));

    const double preroll = quick ? 4.0 : 20.0, window = quick ? 6.0 : 30.0;
    int result = 0;
    if (describeAt >= 0)
    {
        if (describeAt + 1 >= args.size()) { std::printf ("--describe braucht eine Datei\n"); return 2; }
        describe (juce::File::getCurrentWorkingDirectory().getChildFile (args[describeAt + 1]), scratch);
    }
    else if (reference)
    {
        referenceLevel (preroll, window);
    }
    else
    {
        if (args.isEmpty()) { std::printf ("Aufruf: pack_test [--quick] <Ordner mit Presets> [Ordner fuer WAV]\n"); return 2; }
        const auto source = juce::File::getCurrentWorkingDirectory().getChildFile (args[0]);
        const auto wavFolder = args.size() > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (args[1]) : juce::File();
        if (wavFolder != juce::File()) wavFolder.createDirectory();

        const auto allowed = allowedIds (scratch);
        const auto presets = scratch.getChildFile ("Drone-Presets");
        presets.createDirectory();
        FilterlaborProcessor::setUserDronePresetFolder (presets);
        std::vector<PresetFile> files;
        for (const auto& f : source.findChildFiles (juce::File::findFiles, false, "*.xml"))
        {
            f.copyFileTo (presets.getChildFile (f.getFileName()));
            files.push_back ({ presets.getChildFile (f.getFileName()) });
        }
        std::sort (files.begin(), files.end(), [] (const PresetFile& a, const PresetFile& b) { return a.file.getFileName() < b.file.getFileName(); });
        std::printf ("%d Presets in %s, %d Parameter je Preset (%d mit Fundklaengen)\n\n", (int) files.size(),
                     source.getFullPathName().toRawUTF8(), allowed.base.size(), allowed.withFound.size());
        check (! files.empty(), "Ordner enthaelt Presets");

        std::vector<std::unique_ptr<FilterlaborProcessor>> procs;
        for (auto& pf : files)
            procs.push_back (checkFile (pf, allowed));

        // Partners: named, mutual, and the journey between them has something to do in at least four groups
        std::printf ("\nReisen (eine Minute, je Paar in beide Richtungen)\n");
        std::set<juce::String> names;
        for (const auto& pf : files) names.insert (pf.name);
        for (const auto& pf : files)
        {
            if (pf.partner.isEmpty() || pf.partner < pf.name)
                continue;
            const auto other = std::find_if (files.begin(), files.end(), [&] (const PresetFile& f) { return f.name == pf.partner; });
            check (other != files.end() && other->partner == pf.name, pf.name + " und " + pf.partner + " nennen sich gegenseitig");
            if (other == files.end())
                continue;
            journey (pf.name, pf.partner, other->found ? allowed.withFound : allowed.base);
            if (! quick)
                journey (pf.partner, pf.name, pf.found ? allowed.withFound : allowed.base);
        }

        std::printf ("\nPegel (48 kHz, Block 512, %.0f s nach %.0f s Vorlauf, ganzer Ausgang mit Hall, EQ und Gain)\n", window, preroll);
        const double target = quick ? 0.0 : referenceLevel (preroll, window);
        std::vector<Measured> measured (files.size());
        std::vector<std::vector<float>> audio (files.size());
        parallel ((int) files.size(), [&] (int i)
        {
            if (procs[(size_t) i] != nullptr)
                measured[(size_t) i] = render (*procs[(size_t) i], preroll, window, wavFolder != juce::File() ? &audio[(size_t) i] : nullptr);
        });
        for (size_t i = 0; i < files.size(); ++i)
        {
            if (procs[i] == nullptr)
                continue;
            const auto& m = measured[i];
            const double delta = m.rmsDb - target;
            const bool levelOk = quick || std::abs (delta) <= 0.7;
            const bool peakOk = m.peak < (quick ? 0.9f : 0.7f);
            juce::String text = files[i].name + ": RMS " + juce::String (m.rmsDb, 2) + " dB";
            if (! quick) text << " (" << (delta >= 0 ? "+" : "") << juce::String (delta, 2) << " dB zur Referenz)";
            text << ", Spitze " << juce::String (m.peak, 3);
            if (files[i].found) text << ", Fundklaenge an, Bibliothek leer (" << procs[i]->foundLibrary.totalCount() << " Dateien)";
            check (m.finite && peakOk && levelOk && (! files[i].found || procs[i]->foundLibrary.totalCount() == 0), text);
            if (wavFolder != juce::File())
                writeWav (wavFolder.getChildFile (files[i].name + ".wav"), audio[i]);
        }
        procs.clear();
        dispatchMessages (50);
        std::printf ("\n%s: %d Presets, %d Fehler (%s)\n", failures == 0 ? "BESTANDEN" : "NICHT BESTANDEN", (int) files.size(), failures,
                     quick ? "kurze Fenster, ohne Pegelvergleich" : "Pegel innerhalb 0,7 dB, Spitze unter 0,7");
        result = failures == 0 ? 0 : 1;
    }

    FilterlaborProcessor::setUserDronePresetFolder ({});
    FoundLibrary::setFolder ({});
    scratch.deleteRecursively();
    return result;
}
