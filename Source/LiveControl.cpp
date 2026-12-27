#include "LiveControl.h"
#include "PluginProcessor.h"
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <cmath>

using namespace juce;

namespace
{
var object (std::initializer_list<std::pair<Identifier, var>> entries)
{
    auto* result = new DynamicObject();
    for (auto& [key, value] : entries) result->setProperty (key, value);
    return var (result);
}

struct Invalid { String message; };
void require (bool condition, const String& message)
{
    if (! condition) throw Invalid { message };
}

double number (const var& v, double lo, double hi)
{
    const double n = (double) v;
    require ((v.isDouble() || v.isInt() || v.isInt64()) && std::isfinite (n) && n >= lo && n <= hi,
             "Number outside range " + String (lo) + " to " + String (hi));
    return n;
}

int integer (const var& v, int lo, int hi)
{
    require (v.isInt() || v.isInt64(), "Expected an integer");
    return (int) number (v, lo, hi);
}

bool boolean (const var& v)
{
    require (v.isBool(), "Expected a boolean");
    return (bool) v;
}

bool configure (int fd)
{
    const int one = 1;
    return fd >= 0 && fcntl (fd, F_SETFD, FD_CLOEXEC) == 0
        && fcntl (fd, F_SETFL, O_NONBLOCK) == 0
        && setsockopt (fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof (one)) == 0;
}

void edit (AudioProcessorParameter& p, float value)
{
    p.beginChangeGesture();
    p.setValueNotifyingHost (value);
    p.endChangeGesture();
}

bool hidden (const String& name)
{
    return name == "Internal" || name == "MIDI CC" || name == "Channel Pressure" || name == "Pitch Bend";
}

var describe (AudioProcessorParameter& p, const String& id, bool isSynth)
{
    const float v = p.getValue();
    auto result = object ({{"id", id}, {"name", p.getName (100)}, {"normalized", v},
                           {"display", p.getText (v, 80)}, {"unit", p.getLabel()},
                           {"writable", p.isAutomatable()}, {"discrete", p.isDiscrete()}});
    if (isSynth)
    {
        auto& param = dynamic_cast<RangedAudioParameter&> (p);
        auto& range = param.getNormalisableRange();
        auto* out = result.getDynamicObject();
        out->setProperty ("value", param.convertFrom0to1 (v));
        out->setProperty ("min", range.start);
        out->setProperty ("max", range.end);
        out->setProperty ("step", range.interval);
    }
    const int steps = p.getNumSteps();
    if (steps > 1 && steps <= 16)
    {
        Array<var> choices;
        for (int i = 0; i < steps; ++i) choices.add (p.getText ((float) i / (steps - 1), 64));
        result.getDynamicObject()->setProperty ("choices", choices);
    }
    return result;
}
}

LiveControl::LiveControl (FilterlaborProcessor& owner) : app (owner) {}
LiveControl::~LiveControl() { stop(); }

Result LiveControl::start (File dir)
{
    if (active()) return Result::ok();
    if (dir == File()) dir = FilterlaborProcessor::userDronePresetFolder().getSiblingFile ("MCP");
    const auto path = dir.getChildFile ("live.sock");
    sockaddr_un addr {};
    addr.sun_family = AF_UNIX;
    addr.sun_len = sizeof (addr);
    if (path.getFullPathName().getNumBytesAsUTF8() >= sizeof (addr.sun_path))
        return Result::fail ("MCP socket path is too long");
    path.getFullPathName().copyToUTF8 (addr.sun_path, sizeof (addr.sun_path));
    struct stat info {};
    const auto folder = dir.getFullPathName();
    if (dir.createDirectory().failed() || lstat (folder.toRawUTF8(), &info) || ! S_ISDIR (info.st_mode)
        || info.st_uid != geteuid() || chmod (folder.toRawUTF8(), 0700))
        return Result::fail ("MCP needs a private control directory");

    // Only the lock holder may clean up a socket left by a previous crash.
    lockFile = ::open (dir.getChildFile ("live.lock").getFullPathName().toRawUTF8(),
                       O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lockFile < 0 || flock (lockFile, LOCK_EX | LOCK_NB) != 0)
    {
        stop();
        return Result::fail ("MCP unavailable. Check for another running instance.");
    }
    if (lstat (addr.sun_path, &info) == 0
        && (! S_ISSOCK (info.st_mode) || info.st_uid != geteuid() || unlink (addr.sun_path)))
    {
        stop();
        return Result::fail ("MCP socket path is occupied");
    }
    listener = socket (AF_UNIX, SOCK_STREAM, 0);
    if (! configure (listener) || ::bind (listener, (sockaddr*) &addr, sizeof (addr)) != 0)
    {
        stop();
        return Result::fail ("Cannot bind the local MCP socket");
    }
    socketFile = path;
    if (chmod (addr.sun_path, 0600) || listen (listener, 8))
    {
        stop();
        return Result::fail ("Cannot enable the local MCP socket");
    }
    lastAction.clear();
    measuring = true;
    startTimerHz (50);
    return Result::ok();
}

void LiveControl::closePeer()
{
    if (peer >= 0) ::close (peer);
    peer = -1;
    input.clear();
    output.clear();
}

void LiveControl::stop()
{
    stopTimer();
    measuring = false;
    ramps.clear();
    closePeer();
    if (listener >= 0) ::close (listener);
    if (socketFile != File()) unlink (socketFile.getFullPathName().toRawUTF8());
    if (lockFile >= 0) ::close (lockFile);
    socketFile = File();
    listener = lockFile = -1;
    lastMeterTime = 0;
    lastAction.clear();
}

// Single producer, separate from the UI's spectrum and peak queues. No JUCE
// messages, allocation, locks, plug-in introspection or IPC on the audio thread.
void LiveControl::measure (const AudioBuffer<float>& b, bool guarded, double rate) noexcept
{
    if (! measuring.load (std::memory_order_relaxed)) { accumulating = {}; return; }
    auto& m = accumulating;
    auto* left = b.getReadPointer (0);
    auto* right = b.getReadPointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float l = left[i], r = right[i];
        m.peakL = jmax (m.peakL, std::abs (l));
        m.peakR = jmax (m.peakR, std::abs (r));
        m.left += l * l;
        m.right += r * r;
        m.cross += l * r;
    }
    m.guarded |= guarded;
    m.n += b.getNumSamples();
    if (m.n >= rate * .4)
    {
        auto write = fifo.write (1);
        if (write.blockSize1) history[(size_t) write.startIndex1] = m;
        m = {};
    }
}

void LiveControl::timerCallback()
{
    const double now = Time::getMillisecondCounterHiRes();
    {
        auto pending = fifo.read (fifo.getNumReady());
        pending.forEach ([&] (int i) { recent = history[(size_t) i]; lastMeterTime = now; });
    }
    advance (now);
    serve (now);
}

void LiveControl::serve (double now)
{
    // One bounded, nonblocking request per tick, including partial reads/writes.
    if (peer < 0)
    {
        peer = accept (listener, nullptr, nullptr);
        if (peer < 0) return;
        uid_t uid {};
        gid_t gid {};
        if (! configure (peer) || getpeereid (peer, &uid, &gid) || uid != geteuid()) return closePeer();
        deadline = now + 2500;
    }
    if (now > deadline) return closePeer();
    if (output.empty())
    {
        char buf[4096];
        auto n = recv (peer, buf, sizeof (buf), 0);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n <= 0 || input.size() + (size_t) n > 8192) return closePeer();
        input.append (buf, (size_t) n);
        if (input.find ('\n') == std::string::npos) return;
        var response;
        try
        {
            require (input.find ('\n') == input.size() - 1 && input.find ('\0') == std::string::npos
                     && CharPointer_UTF8::isValidString (input.data(), (int) input.size()),
                     "Invalid frame");
            auto request = JSON::parse (String::fromUTF8 (input.c_str()));
            require (request.isObject() && request["tool"].isString() && request["args"].isObject(), "Invalid request");
            auto method = request["tool"].toString();
            response = dispatch (method, request["args"]);
            lastAction = method;
        }
        catch (const Invalid& e) { response = object ({{"error", e.message}}); }
        catch (...) { response = object ({{"error", "Control request failed"}}); }
        output = JSON::toString (response, true).toStdString() + "\n";
    }
    auto sent = send (peer, output.data(), output.size(), 0);
    if (sent < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (sent <= 0 || (size_t) sent == output.size()) return closePeer();
    output.erase (0, (size_t) sent);
}

static std::pair<MasterRack*, int> findSlot (FilterlaborProcessor& app, const String& token)
{
    const auto index = [&] (MasterRack& rack)
    {
        for (int i = 0; i < rack.size(); ++i)
            if (rack.token (i) == token) return i;
        return -1;
    };
    if (int i = index (*app.masterRack); i >= 0) return { app.masterRack.get(), i };
    for (int n = 0; n < InstrumentMixer::capacity; ++n)
        if (auto* t = app.studio->instruments.at (n))
            if (int i = index (t->effects); i >= 0) return { &t->effects, i };
    return { nullptr, -1 };
}

static Array<var> describeSlots (MasterRack& rack)
{
    Array<var> slots;
    for (int i = 0; i < rack.size(); ++i)
        slots.add (object ({{"slot", i + 1}, {"target", rack.token (i)}, {"name", rack.name (i)},
                            {"bypass", rack.bypassed (i)}, {"fault", rack.fault (i)}, {"samples", rack.latency (i)}}));
    return slots;
}

AudioProcessor* LiveControl::processor (const String& target) const
{
    if (target == "synth") return &app;
    if (auto* t = app.studio->instruments.find (target)) return t->processor.get();
    auto [rack, i] = findSlot (app, target);
    return rack ? &rack->processor (i) : nullptr;
}

AudioProcessorParameter* LiveControl::resolve (const String& target, const String& id) const
{
    if (target == "synth") return app.apvts.getParameter (id);
    auto* instance = processor (target);
    if (! instance || id.isEmpty() || id.length() > 8 || ! id.containsOnly ("0123456789")) return nullptr;
    auto& params = instance->getParameters();
    int i = id.getIntValue();
    return isPositiveAndBelow (i, params.size()) ? params[i] : nullptr;
}

void LiveControl::advance (double now)
{
    for (auto it = ramps.begin(); it != ramps.end();)
    {
        auto& r = it->second;
        auto* p = resolve (r.target, r.id);
        // An editor gesture or replacement of a plug-in wins immediately.
        if (p && std::abs (p->getValue() - r.last) < .00001f)
        {
            const float t = (float) jlimit (0., 1., (now - r.start) / r.duration);
            edit (*p, t >= 1 ? r.to : r.from + (r.to - r.from) * (t * t * (3 - 2 * t)));
            r.last = p->getValue();
            if (t < 1) { ++it; continue; }
        }
        it = ramps.erase (it);
    }
}

var LiveControl::dispatch (const String& method, const var& args)
{
    auto& rack = *app.masterRack;
    auto target = args["target"].toString();
    auto id = args["id"].toString();
    auto query = args["query"].toString().trim();
    auto& studio = *app.studio;
    auto& director = studio.conductor;
    auto& mixer = studio.instruments;
    auto& d = studio.profile.direction;
    auto& v = studio.profile.video;
    const auto name = args["name"].toString();
    auto strings = [] (const StringArray& names)
    {
        Array<var> values;
        for (auto& item : names) values.add (item);
        return values;
    };
    auto result = [] (const Result& r) { require (r.wasOk(), r.getErrorMessage()); };
    auto& seq = mixer.sequencer;
    if (method == "get_sequence" || method == "set_sequence" || method == "start_sequence" || method == "stop_sequence")
    {
        if (method == "set_sequence")
        {
            auto next = seq.score();
            if (args.hasProperty ("bpm")) next.bpm = integer (args["bpm"], 30, 180);
            if (args.hasProperty ("bars")) next.bars = integer (args["bars"], 1, 16);
            if (args.hasProperty ("loop")) next.loop = boolean (args["loop"]);
            if (args.hasProperty ("notes") || args.hasProperty ("target"))
            {
                auto* t = mixer.find (target);
                auto* notes = args["notes"].getArray();
                require (t && notes && notes->size() <= MidiSequencer::limit,
                         "Use a current instrument target and up to 96 notes.");
                for (int i = 0; i < mixer.capacity; ++i) if (t == mixer.at (i))
                {
                    auto& clip = next.clips[(size_t) i];
                    clip.count = 0;
                    for (auto& n : *notes)
                    {
                        require (n.isObject(), "Expected a note object.");
                        clip.add ({ integer (n["step"], 1, next.steps()) - 1, integer (n["pitch"], 0, 127),
                                    integer (n["length"], 1, next.steps()), integer (n["velocity"], 1, 127) });
                    }
                }
            }
            result (seq.set (next));
        }
        else if (method == "start_sequence") result (seq.start());
        else if (method == "stop_sequence") seq.stop();
        auto& score = seq.score();
        Array<var> lanes;
        for (int i = 0; i < mixer.capacity; ++i) if (auto* t = mixer.at (i))
        {
            Array<var> notes;
            for (auto& n : score.clips[(size_t) i])
                notes.add (object ({{"step", n.step + 1}, {"pitch", n.pitch}, {"length", n.length}, {"velocity", n.velocity}}));
            lanes.add (object ({{"track", i + 1}, {"target", t->token}, {"name", t->description.name}, {"notes", notes}}));
        }
        return object ({{"playing", seq.playing()}, {"step", seq.playing() ? jmin (score.steps(), 1 + (int) seq.position()) : 0},
                        {"bpm", score.bpm}, {"bars", score.bars}, {"loop", score.loop}, {"tracks", lanes}});
    }
    if (method == "get_live_studio")
        return object ({{"sequencer", seq.playing()}, {"conductor", director.status()}, {"automatic", director.running()}, {"crossfading", director.fading()},
                        {"depth", d.depth}, {"interval", d.interval}, {"dwell", d.dwell}, {"fade", d.fade},
                        {"video_height", v.height}, {"video_kbps", v.kbps}, {"animated", v.particles || v.animate},
                        {"video_source", v.particles ? "particles" : v.animate ? "orbit" : "still"},
                        {"particle_colour", v.particleColour},
                        {"broadcast", studio.broadcast.status()}, {"on_air", studio.broadcast.live()},
                        {"syphon", studio.syphon.running()}, {"syphon_clients", studio.syphon.connected()},
                        {"syphon_frames", studio.syphon.frames()}, {"syphon_error", studio.syphon.error()},
                        {"seconds", studio.broadcast.seconds()}, {"dropped_samples", studio.broadcast.lost()},
                        {"profiles", strings (LiveStudio::profiles())}});
    if (method == "start_conductor")
    {
        auto next = d;
        if (args.hasProperty ("depth")) next.depth = integer (args["depth"], 1, 100);
        if (args.hasProperty ("interval")) next.interval = integer (args["interval"], 10, 600);
        if (args.hasProperty ("dwell")) next.dwell = integer (args["dwell"], 0, 3600);
        if (args.hasProperty ("fade")) next.fade = integer (args["fade"], 10, 240);
        result (director.start (next));
        d = next;
        ++studio.revision;
        return dispatch ("get_live_studio", {});
    }
    if (method == "stop_conductor" || method == "crossfade_preset")
    {
        if (method == "stop_conductor") director.stop();
        else result (director.cue (integer (args["preset"], dronePresets::first, dronePresets::count),
                                   integer (args.getProperty ("seconds", d.fade), 10, 240)));
        return dispatch ("get_live_studio", {});
    }
    if (method == "load_live_profile" || method == "save_live_profile")
    {
        require (! studio.broadcast.running() || method == "save_live_profile", "Stop the encoder first.");
        result (method == "load_live_profile" ? studio.load (name) : studio.save (name));
        return dispatch ("get_live_studio", {});
    }
    if (method == "list_user_presets")
        return object ({{"presets", strings (FilterlaborProcessor::userDronePresetNames())}});
    if (method == "load_user_preset" || method == "save_user_preset")
    {
        require (name.isNotEmpty() && name == FilterlaborProcessor::legalDronePresetName (name) && ! name.startsWithChar ('.')
                 && ! name.containsAnyOf ("/\\:"), "Invalid preset name");
        auto file = FilterlaborProcessor::userDronePresetFolder().getChildFile (name + ".xml");
        require (! file.isSymbolicLink() && ! director.fading(), "Unavailable during a transition or for a linked file");
        if (method == "save_user_preset")
        {
            require (! file.exists() && ! FilterlaborProcessor::dronePresetNames().contains (name, true)
                     && ! FilterlaborProcessor::userDronePresetNames().contains (name, true), "Preset already exists");
            require (! app.evolutionRunning() && ramps.empty() && ! director.running(), "Stop automation before saving");
            require (app.saveUserDronePreset (name), "Cannot save preset");
        }
        else
        {
            require (file.existsAsFile() && file.getSize() <= 128 * 1024 * 1024 && app.applyUserDronePreset (name, false), "Cannot load preset");
            director.stop();
            ramps.clear();
        }
        return dispatch ("get_status", {});
    }
    if (method == "get_instruments")
    {
        Array<var> tracks;
        for (int i = 0; i < InstrumentMixer::capacity; ++i)
            if (auto* t = mixer.at (i))
                tracks.add (object ({{"track", i + 1}, {"target", t->token}, {"name", t->description.name},
                                     {"channel", t->channel.load()}, {"db", t->level.load()}, {"mute", t->muted.load()},
                                     {"solo", t->solo.load()}, {"pan", t->pan.load()}, {"hall", t->hall.load()},
                                     {"effects", describeSlots (t->effects)}, {"fx_bypass", t->effects.bypassAll.load()},
                                     {"held_note", t->heldNote.load()}, {"latency_samples", t->latency.load()}, {"fault", t->failed.load()}}));
        return object ({{"tracks", tracks}});
    }
    if (method == "set_instrument" || method == "panic_instruments")
    {
        if (method == "panic_instruments") mixer.panic();
        else
        {
            auto* t = mixer.find (target);
            require (t, "Unknown instrument. Refresh get_instruments.");
            const auto db = (float) number (args.getProperty ("db", t->level.load()), -60, 0);
            const auto ch = integer (args.getProperty ("channel", t->channel.load()), 1, 16);
            const auto mute = boolean (args.getProperty ("mute", t->muted.load()));
            const auto note = integer (args.getProperty ("note", t->heldNote.load()), -1, 127);
            const auto pan = (float) number (args.getProperty ("pan", t->pan.load()), -1, 1);
            const auto hall = (float) number (args.getProperty ("hall", t->hall.load()), 0, 1);
            const auto solo = boolean (args.getProperty ("solo", t->solo.load()));
            const auto bypass = boolean (args.getProperty ("fx_bypass", t->effects.bypassAll.load()));
            t->level = db;
            t->pan = pan;
            t->hall = hall;
            t->solo = solo;
            if (t->effects.bypassAll.exchange (bypass) != bypass) ++t->effects.revision;
            t->muted = mute;
            t->heldNote = note;
            if (t->channel.exchange (ch) != ch) mixer.updateRouting();
        }
        return dispatch ("get_instruments", {});
    }
    if (method == "set_monitor_mute")
    {
        rack.monitorMuted = boolean (args["muted"]);
        ++rack.revision;
    }
    if (method == "get_status" || method == "set_monitor_mute")
        return object ({{"preset", app.dronePresetName()}, {"preset_id", app.dronePresetChoice()},
                        {"playing", app.apvts.getRawParameterValue ("droneOn")->load() > .5f},
                        {"monitor_muted", rack.monitorMuted.load()},
                        {"sample_rate", app.getSampleRate()}, {"block", app.getBlockSize()},
                        {"evolving", app.evolutionRunning()}, {"evolution_seconds_left", app.evolutionSecondsLeft()},
                        {"ramps", (int) ramps.size()}, {"slots", rack.size()}});
    if (method == "get_audio_analysis")
    {
        const double age = Time::getMillisecondCounterHiRes() - lastMeterTime;
        require (lastMeterTime > 0 && age < 1500 && recent.n > 0, "No recent meter data. Check the audio device.");
        auto db = [] (double x) { return Decibels::gainToDecibels (x, -120.); };
        const double power = std::sqrt (recent.left * recent.right);
        return object ({{"samples", recent.n}, {"age_ms", (int) age},
                        {"peak_left_dbfs", db (recent.peakL)}, {"peak_right_dbfs", db (recent.peakR)},
                        {"rms_left_dbfs", db (std::sqrt (recent.left / recent.n))},
                        {"rms_right_dbfs", db (std::sqrt (recent.right / recent.n))},
                        {"correlation", power > 1.e-12 ? var (recent.cross / power) : var()},
                        {"guarded", recent.guarded}});
    }
    if (method == "set_master_trim")
    {
        rack.trimDb = (float) number (args["db"], -24, 12);
        ++rack.revision;
    }
    if (method == "set_bypass")
    {
        const bool bypass = boolean (args["bypass"]);
        if (target == "master") rack.bypassAll = bypass;
        else
        {
            auto [chain, i] = findSlot (app, target);
            require (chain != nullptr, "Stale target. Refresh get_master_rack or get_instruments.");
            chain->bypass (i, bypass);
            if (chain != &rack)
            {
                ++chain->revision;
                return dispatch ("get_instruments", {});
            }
        }
        ++rack.revision;
    }

    auto folder = FilterlaborProcessor::userDronePresetFolder().getSiblingFile ("Master-Profiles");
    if (method == "list_master_profiles")
    {
        Array<var> names;
        for (auto& f : folder.findChildFiles (File::findFiles, false, "*.flrack"))
            if (! f.isSymbolicLink()) names.add (f.getFileNameWithoutExtension());
        return object ({{"profiles", names}});
    }
    if (method == "load_master_profile" || method == "save_master_profile")
    {
        require (name.isNotEmpty() && name.length() <= 64 && name == File::createLegalFileName (name)
                 && ! name.startsWithChar ('.') && ! name.containsAnyOf ("/\\:"), "Invalid profile name");
        auto f = folder.getChildFile (name + ".flrack");
        require (f.getParentDirectory() == folder && ! f.isSymbolicLink(), "Invalid profile location");
        if (method == "save_master_profile")
        {
            require (folder.createDirectory().wasOk(), "Cannot create profile directory");
            TemporaryFile tmp (f);
            require (app.masterProfile()->writeTo (tmp.getFile()), "Cannot write profile");
            // Publish without replacing a file that appeared while saving.
            require (::link (tmp.getFile().getFullPathName().toRawUTF8(), f.getFullPathName().toRawUTF8()) == 0,
                     "Profile exists or cannot be saved");
            return object ({{"saved", name}, {"global_gain_db", app.globalGainDb()}});
        }
        require (f.existsAsFile() && f.getSize() <= 32 * 1024 * 1024, "Missing or too large profile");
        auto profile = parseXML (f);
        require (profile != nullptr, "Invalid profile");
        auto loaded = app.loadMasterProfile (*profile);
        require (loaded.wasOk(), loaded.getErrorMessage());
        ramps.clear();
    }
    if (method == "resume_master_rack")
    {
        auto loaded = rack.resumePrevious();
        require (loaded.wasOk(), loaded.getErrorMessage());
    }
    if (method == "get_master_rack" || method == "set_master_trim" || method == "set_bypass"
        || method == "load_master_profile" || method == "resume_master_rack")
    {
        return object ({{"slots", describeSlots (rack)}, {"global_gain_db", app.globalGainDb()},
                        {"trim_db", rack.trimDb.load()}, {"bypass", rack.bypassAll.load()},
                        {"can_resume", rack.size() == 0 && rack.previous != nullptr},
                        {"latency_ms", rack.latencyMs()}});
    }
    if (method == "list_presets")
    {
        Array<var> presets;
        const auto names = FilterlaborProcessor::dronePresetNames();
        for (int i = dronePresets::first; i <= dronePresets::count; ++i)
            if (query.isEmpty() || names[i].containsIgnoreCase (query))
                presets.add (object ({{"preset", i}, {"name", names[i]}}));
        return object ({{"presets", presets}});
    }
    if (method == "select_preset" || method == "start_evolution")
    {
        const int choice = integer (args["preset"], dronePresets::first, dronePresets::count);
        require (! director.fading(), "Stop the crossfade first.");
        director.stop();
        if (method == "start_evolution")
            require (app.startEvolution (choice, number (args["minutes"], 1, 60)), "Cannot start Evolution");
        else app.applyDronePreset (choice, false);
        ramps.clear();
    }
    else if (method == "stop_evolution") app.stopEvolution();
    else if (method == "stop_ramps") ramps.clear();
    else if (method == "set_drone")
        edit (*app.apvts.getParameter ("droneOn"), boolean (args["playing"]) ? 1.f : 0.f);
    else if (method == "list_parameters")
    {
        const bool synth = target == "synth";
        auto* instance = processor (target);
        require (instance, "Unknown target. Refresh get_master_rack or get_instruments.");
        auto& params = instance->getParameters();
        const int offset = integer (args.getProperty ("offset", 0), 0, 100000);
        const int limit = integer (args.getProperty ("limit", 20), 1, 50);
        int matched = 0;
        Array<var> results;
        for (int i = 0; i < params.size(); ++i)
        {
            auto* p = params[i];
            auto name = p->getName (100);
            if (! synth && hidden (name)) continue;
            const auto key = synth ? dynamic_cast<RangedAudioParameter&> (*p).getParameterID() : String (i);
            if (query.isNotEmpty() && ! name.containsIgnoreCase (query) && ! key.containsIgnoreCase (query)) continue;
            if (matched++ >= offset && results.size() < limit) results.add (describe (*p, key, synth));
        }
        return object ({{"target", target}, {"count", matched}, {"parameters", results}});
    }
    else if (method == "get_parameter" || method == "set_parameter")
    {
        auto* p = resolve (target, id);
        require (p && ! hidden (p->getName (100)), "Unknown parameter or stale target");
        const bool synth = target == "synth";
        if (method == "get_parameter")
        {
            auto result = describe (*p, id, synth);
            if (args.hasProperty ("preview"))
                result.getDynamicObject()->setProperty ("preview", p->getText ((float) number (args["preview"], 0, 1), 80));
            return result;
        }
        require (p->isAutomatable(), "Read-only parameter");
        require (args.hasProperty ("normalized") != args.hasProperty ("value"), "Specify one target value");
        const float from = p->getValue();
        if (args.hasProperty ("expected"))
            require (std::abs (from - number (args["expected"], 0, 1)) < .00001, "Parameter changed. Read it again.");
        float to;
        if (args.hasProperty ("value"))
        {
            require (synth, "Use normalized for a VST3 parameter");
            auto& param = dynamic_cast<RangedAudioParameter&> (*p);
            auto& range = param.getNormalisableRange();
            to = param.convertTo0to1 ((float) number (args["value"], range.start, range.end));
        }
        else to = (float) number (args["normalized"], 0, 1);
        const int duration = integer (args.getProperty ("ramp_ms", 300), 0, 120000);
        const String key = target + "/" + id;
        const bool smooth = ! p->isDiscrete() && duration > 0 && p->getNumSteps() > 128;
        if (synth) director.manual (id);
        if (smooth)
        {
            require (ramps.size() < 24 || ramps.count (key), "Too many active ramps");
            ramps[key] = { target, id, Time::getMillisecondCounterHiRes(), (double) duration, from, to, from };
        }
        else
        {
            ramps.erase (key);
            edit (*p, to);
        }
        return object ({{"before", from}, {"requested", to}, {"destination", p->getText (to, 80)},
                        {"ramp_ms", smooth ? duration : 0}, {"current", describe (*p, id, synth)}});
    }
    else throw Invalid { "Unknown tool" };
    return dispatch ("get_status", var());
}
