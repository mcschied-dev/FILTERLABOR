#include "LiveStudio.h"
#include "PluginProcessor.h"

using namespace juce;

LiveStudio::LiveStudio (FilterlaborProcessor& app) : owner (app), instruments (app.masterRack->library), conductor (app) {}

File LiveStudio::directory()
{
    return FilterlaborProcessor::userDronePresetFolder().getSiblingFile ("Live-Profiles");
}

StringArray LiveStudio::profiles()
{
    StringArray names;
    for (auto file : directory().findChildFiles (File::findFiles, false, "*.fllive"))
        if (! file.isSymbolicLink()) names.add (file.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

static bool validName (const String& name)
{
    return name.isNotEmpty() && name.length() <= 48 && name == File::createLegalFileName (name.trim())
        && ! name.startsWithChar ('.') && ! name.containsAnyOf ("/\\:");
}

Result LiveStudio::save (const String& name) const
{
    if (! validName (name) || ! profile.direction.valid() || ! profile.video.valid()) return Result::fail ("Check name and settings.");
    auto file = directory().getChildFile (name + ".fllive");
    if (directory().createDirectory().failed() || file.exists() || file.isSymbolicLink()) return Result::fail ("Choose a new profile name.");
    XmlElement xml ("FilterlaborLive");
    auto& d = profile.direction;
    auto& v = profile.video;
    xml.setAttribute ("version", 1);
    xml.setAttribute ("depth", d.depth);
    xml.setAttribute ("interval", d.interval);
    xml.setAttribute ("dwell", d.dwell);
    xml.setAttribute ("fade", d.fade);
    xml.setAttribute ("height", v.height);
    xml.setAttribute ("kbps", v.kbps);
    xml.setAttribute ("animate", v.animate);
    xml.setAttribute ("particles", v.particles);
    xml.setAttribute ("particleColour", v.particleColour);
    xml.setAttribute ("art", v.art);
    xml.setAttribute ("picture", v.picture);
    return xml.writeTo (file) ? Result::ok() : Result::fail ("Cannot write profile.");
}

Result LiveStudio::load (const String& name)
{
    if (broadcast.running() || syphon.running()) return Result::fail ("Stop video outputs first.");
    if (! validName (name)) return Result::fail ("Invalid profile name.");
    auto file = directory().getChildFile (name + ".fllive");
    if (! file.existsAsFile() || file.isSymbolicLink() || file.getSize() > 32768) return Result::fail ("Missing profile.");
    auto x = parseXML (file);
    if (! x || ! x->hasTagName ("FilterlaborLive") || x->getIntAttribute ("version") != 1)
        return Result::fail ("Invalid profile.");
    Profile p;
    p.direction = { x->getIntAttribute ("depth"), x->getIntAttribute ("interval"), x->getIntAttribute ("dwell"), x->getIntAttribute ("fade") };
    p.video = { x->getIntAttribute ("height"), x->getIntAttribute ("kbps"), x->getIntAttribute ("art"),
                x->getBoolAttribute ("animate"), x->getStringAttribute ("picture"),
                x->getBoolAttribute ("particles"), x->getIntAttribute ("particleColour") };
    if (! p.direction.valid() || ! p.video.valid()) return Result::fail ("Invalid settings.");
    profile = p;
    ++revision;
    return Result::ok();
}

Result LiveStudio::saveTracks (const File& f) const
{
    if (! f.hasFileExtension ("fltracks") || f.isSymbolicLink()) return Result::fail ("Invalid bank path.");
    TemporaryFile temp (f);
    if (! instruments.snapshot()->writeTo (temp.getFile()) || temp.getFile().getSize() > 128 * 1024 * 1024
        || ! temp.overwriteTargetFileWithTemporary()) return Result::fail ("Cannot save instrument bank (128 MiB maximum).");
    return Result::ok();
}

Result LiveStudio::loadTracks (const File& f)
{
    if (f.getSize() > 128 * 1024 * 1024 || ! f.hasFileExtension ("fltracks")) return Result::fail ("Invalid bank.");
    auto xml = parseXML (f);
    return xml ? instruments.restore (*xml) : Result::fail ("Cannot read instrument bank.");
}
