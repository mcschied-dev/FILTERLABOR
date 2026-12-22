#include "PluginEditor.h"
#include "AmbientData.h"
#include "AmbientMotion.h"

using namespace juce;
namespace
{
constexpr int count = 6, firstPreset = dronePresets::ambientFirst;
constexpr const char* extraScenes[] {
    "Regenposten",
    "Salzmeer",
    "Nachtzug",
    "Basalt",
    "Algenlabor",
    "Sternwarte",
    "Moorlicht",
    "Staubarchiv",
    "Schmelzwasser",
    "Signalraum",
    "Wolkenhafen",
    "Tropenstation",
    "Blaue Stunde",
    "Unterstrom",
    "Antennenfeld",
    "Wintergarten",
    "Betonkanal",
    "Ascheregen",
    "Nachtschicht",
    "Morgennebel"
};
constexpr int builtIn = count + (int) std::size (extraScenes);
static_assert (builtIn == AmbientData::namedResourceListSize);
static_assert (firstPreset + builtIn - 1 == dronePresets::ambientLast);
constexpr double fadeMs = 8000, slideMs = 60000;
double nowMs() { return Time::getMillisecondCounterHiRes(); }
bool picture (const File& f) { return f.hasFileExtension ("jpg;jpeg;png"); }
void drawCover (Graphics& g, Image im, Rectangle<int> area)
{
    if (im.isValid()) g.drawImageWithin (im, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                                         RectanglePlacement::centred | RectanglePlacement::fillDestination);
}
}

File AmbientView::folder()
{
    return FoundLibrary::folder().getSiblingFile ("Bilder");
}

void AmbientView::Key::paintButton (Graphics& g, bool hover, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1);
    const bool lit = getToggleState();
    g.setColour (lit ? ui::amber : Colours::black.withAlpha (down ? 0.8f : hover ? 0.72f : 0.44f));
    g.fillRoundedRectangle (r, r.getHeight() / 2);
    g.setColour (Colours::white.withAlpha (hover ? 0.68f : 0.26f));
    g.drawRoundedRectangle (r, r.getHeight() / 2, 1);
    g.setColour (lit ? ui::ink : Colours::white);
    g.setFont (ui::font (getWidth() < 50 ? 23.0f : 15.0f, true));
    g.drawText (ui::translate (getButtonText()), r.reduced (8, 0), Justification::centred, true);
}

AmbientView::AmbientView (FilterlaborProcessor& p) : proc (p)
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
    for (auto* b : { &studio, &screen, &gallery, &motion, &lock, &slideshow, &play, &sound, &soundUp, &soundDown, &add, &prev, &next })
    {
        addAndMakeVisible (b);
        b->setWantsKeyboardFocus (false);
    }
    volume.setSliderStyle (Slider::LinearHorizontal);
    volume.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    volume.setColour (Slider::thumbColourId, Colours::white);
    volume.setColour (Slider::backgroundColourId, Colours::white.withAlpha (0.25f));
    volume.setColour (Slider::trackColourId, ui::amber);
    volume.setDoubleClickReturnValue (true, proc.isEffect() ? 0.0 : -6.0);
    volume.onValueChange = [this] { repaint (volume.getBounds().expanded (75, 4)); };
    addAndMakeVisible (volume);
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "gain", volume);
    studio.onClick = [this] { leave(); };
    screen.onClick = [this] { toggleScreen(); };
    play.onClick = [this]
    {
        // Only offer the first scene on a pristine instrument. A reset, edit or session recall wins.
        const auto& state = proc.apvts.state;
        if (! proc.isEffect() && ! state.hasProperty ("dronePreset") && ! state.hasProperty ("genSchema")
            && proc.dronePresetChoice() == 0 && proc.userDronePreset().isEmpty()
            && proc.apvts.getRawParameterValue ("droneOn")->load() < .5f && ! proc.dronePresetChanged())
        {
            proc.applyDronePreset (dronePresets::first, true);
            follow();
        }
        else toggleDrone();
    };
    gallery.onClick = [this] { showGallery (! grid); };
    addChildComponent (save);
    save.setWantsKeyboardFocus (false);
    save.setToggleState (true, dontSendNotification);
    save.onClick = [this] { if (savePreset) savePreset(); presetTick = 0; };
    soundUp.onClick = [this] { if (stepPreset) stepPreset (-1); follow(); };
    soundDown.onClick = [this] { if (stepPreset) stepPreset (1); follow(); };
    sound.onClick = [this] {
        PopupMenu m;
        makeMenu (m);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&sound).withDeletionCheck (*this),
            [safe = Component::SafePointer<AmbientView> (this)] (int id) {
                if (safe && id > 0) { safe->choosePreset (id); safe->follow(); }
            });
    };
    motion.onClick = [this] {
        const bool enabled = ! motion.getToggleState();
        motion.setToggleState (enabled, dontSendNotification);
        proc.apvts.state.setProperty ("ambientMotion", enabled, nullptr);
        proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
        repaint();
    };
    lock.onClick = [this] {
        const bool pin = ! lock.getToggleState();
        lock.setToggleState (pin, dontSendNotification);
        proc.apvts.state.setProperty ("ambientLock", pin, nullptr);
        proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
        if (pin) slideshow.setToggleState (false, dontSendNotification);
        else { lastPreset.clear(); follow(); }
    };
    slideshow.onClick = [this] {
        const bool run = ! slideshow.getToggleState();
        slideshow.setToggleState (run, dontSendNotification);
        if (run)
        {
            lock.setToggleState (false, dontSendNotification);
            proc.apvts.state.setProperty ("ambientLock", false, nullptr);
            selectedAt = nowMs();
        }
    };
    prev.onClick = [this] { pageTo (page - 1); };
    next.onClick = [this] { pageTo (page + 1); };
    add.onClick = [this] {
        chooser = std::make_unique<FileChooser> (ui::translate ("Bilder importieren"), File(), "*.png;*.jpg;*.jpeg");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles
                              | FileBrowserComponent::canSelectMultipleItems, [this] (const FileChooser& c) {
            StringArray files;
            for (auto f : c.getResults()) files.add (f.getFullPathName());
            filesDropped (files, 0, 0);
        });
    };
}

AmbientView::~AmbientView()
{
    stopTimer();
    loader.removeAllJobs (true, -1);
}

void AmbientView::enter()
{
    if (! loaded)
    {
        loaded = true;
        const auto names = proc.dronePresetNames();
        for (int i = 0; i < count; ++i)
            scenes.push_back ({ names[firstPreset + i], String (firstPreset + i), {} });
        for (int i = count; i < builtIn; ++i)
            scenes.push_back ({ ui::U (extraScenes[i - count]), "gallery/" + String (AmbientData::originalFilenames[i]), {} });
        auto files = folder().findChildFiles (File::findFiles, false);
        files.sort();
        for (auto f : files)
            if (picture (f) && ! f.isHidden()) scenes.push_back ({ f.getFileNameWithoutExtension(), f.getFileName(), {} });
    }
    motion.setToggleState ((bool) proc.apvts.state.getProperty ("ambientMotion", true), dontSendNotification);
    lock.setToggleState ((bool) proc.apvts.state.getProperty ("ambientLock", false), dontSendNotification);
    const auto id = proc.apvts.state.getProperty ("ambientImage").toString();
    if (selected < 0 && id.isNotEmpty())
        for (int i = 0; i < (int) scenes.size(); ++i)
            if (scenes[i].id == id) { select (i, false); break; }
    presetTick = 0;
    lastPreset.clear();
    follow();
    showGallery (false);
    startTimerHz (30);
    timerCallback();
    if (isShowing()) grabKeyboardFocus();
}

void AmbientView::pause()
{
    stopTimer();
    slideshow.setToggleState (false, dontSendNotification);
}

void AmbientView::setFull (bool b)
{
    full = b;
    screen.setButtonText (b ? "Verkleinern" : "Vollbild");
    controls (true);
    if (isShowing()) grabKeyboardFocus();
}

void AmbientView::follow()
{
    // Resolve the large preset catalogue only if there is a change.
    auto& state = proc.apvts.state;
    const auto user = state.getProperty ("dronePresetUser").toString();
    const auto factory = state.getProperty ("dronePresetName").toString();
    const auto key = user.isNotEmpty() ? "user/" + user : factory.isNotEmpty() ? "factory/" + factory
                                                                        : "index/" + state.getProperty ("dronePreset", 0).toString();
    if (lastPreset == key) return;
    lastPreset = key;
    const int preset = proc.dronePresetChoice();
    sound.setButtonText ((user.isEmpty() ? ui::translate (proc.dronePresetName()) : user) + ui::U ("   ▾"));
    if (! lock.getToggleState() && preset >= dronePresets::first && preset <= dronePresets::count)
        select (nocturne::bank[preset - dronePresets::first].picture, false);
    else if (! lock.getToggleState() && preset >= firstPreset && preset < firstPreset + builtIn)
        select (preset - firstPreset, false);
    else if (selected < 0) select (0, false);
}

void AmbientView::select (int index, bool manual)
{
    if (! isPositiveAndBelow (index, (int) scenes.size())) return;
    if (manual)
    {
        showGallery (false);
        if (slideshow.getToggleState()) slideshow.setToggleState (false, dontSendNotification);
    }
    selectedAt = nowMs();
    if (selected == index && shown == index) return;
    selected = index;
    motion.setVisible (visibleControls && ! grid && selected < builtIn);
    if (shown != selected) request (index, false);
    else proc.apvts.state.setProperty ("ambientImage", scenes[index].id, nullptr);
    repaint();
}

void AmbientView::request (int i, bool small)
{
    const auto id = scenes[i].id;
    loader.addJob ([this, i, small, id] {
        Image im;
        if (i < builtIn)
        {
            int bytes = 0;
            const auto* data = AmbientData::getNamedResource (AmbientData::namedResourceList[i], bytes);
            if (data) im = ImageFileFormat::loadFrom (data, (size_t) bytes);
        }
        else im = ImageFileFormat::loadFrom (folder().getChildFile (id));
        if (small && im.isValid())
        {
            const float scale = 400.0f / (float) jmax (im.getWidth(), im.getHeight());
            im = im.rescaled (jmax (1, roundToInt (scale * im.getWidth())), jmax (1, roundToInt (scale * im.getHeight())));
        }
        const ScopedLock l (resultLock);
        results.push_back ({ i, small, im, {} });
    });
}

void AmbientView::readResults()
{
    std::vector<Result> ready;
    { const ScopedLock l (resultLock); ready.swap (results); }
    for (auto& r : ready)
    {
        if (r.image.isNull())
        {
            message = ui::translate ("Bild konnte nicht geladen werden.");
            messageUntil = nowMs() + 4000;
            if (selected == r.index) selected = shown;
            repaint();
            continue;
        }
        if (r.imported != File())
        {
            const auto id = r.imported.getFileName();
            auto it = std::find_if (scenes.begin(), scenes.end(), [id] (const Scene& s) { return s.id == id; });
            r.index = (int) std::distance (scenes.begin(), it);
            if (it == scenes.end()) scenes.push_back ({ r.imported.getFileNameWithoutExtension(), id, {} });
            selected = r.index;
            selectedAt = nowMs();
            showGallery (false);
        }
        if (r.small) { scenes[r.index].thumb = r.image; if (grid) repaint(); continue; }
        if (selected != r.index) continue;
        if (previous.isValid() && blend < 1 && getWidth() > 0 && getHeight() > 0)
        {
            Image mix (Image::RGB, getWidth(), getHeight(), true);
            Graphics g (mix);
            drawScene (g, getLocalBounds());
            previous = mix;
            outgoing = -1;
        }
        else { previous = current; outgoing = shown; }
        current = r.image;
        shown = selected;
        blend = previous.isValid() ? 0.0f : 1.0f;
        fadeStart = nowMs();
        const bool changed = proc.apvts.state.getProperty ("ambientImage").toString() != scenes[shown].id;
        proc.apvts.state.setProperty ("ambientImage", scenes[shown].id, nullptr);
        if (changed && lock.getToggleState()) proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
        repaint();
    }
}

void AmbientView::timerCallback()
{
    readResults();
    followWeather();
    const double t = nowMs();
    if (blend < 1)
    {
        const auto x = jlimit (0.0f, 1.0f, (float) ((t - fadeStart) / fadeMs));
        blend = x * x * (3 - 2 * x);
        if (blend >= 1) previous = {};
        if (! grid) repaint();
    }
    else if (! grid && motion.getToggleState() && isShowing() && isPositiveAndBelow (shown, builtIn)) repaint();
    if (message.isNotEmpty() && t >= messageUntil) { message.clear(); repaint(); }
    follow();
    if (visibleControls && --presetTick <= 0)
    {
        save.setVisible (proc.dronePresetChanged());
        presetTick = 6;
    }
    if (! grid && slideshow.getToggleState() && t - selectedAt >= slideMs)
        select ((selected + 1) % (int) scenes.size(), false);
    const bool running = proc.apvts.getRawParameterValue ("droneOn")->load() > 0.5f;
    if (running != play.getToggleState())
    {
        play.setToggleState (running, dontSendNotification);
        play.setButtonText (running ? "Stopp" : "Start");
    }
    if (full && visibleControls && ! grid && ! ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown() && ! drag && t - lastMove > 3500 && ! Component::getCurrentlyModalComponent())
        controls (false);
}

void AmbientView::followWeather()
{
    // The picture listens to the same follower as "Drone folgt", independent of that control. The weather comes
    // from the pot of the loudest slot right now; while no slot plays, the last weather stays.
    const double now = nowMs();
    const double dt = lastWeather > 0 ? jlimit (0.0, 0.1, (now - lastWeather) * 0.001) : 0.0;
    lastWeather = now;
    float loudest = 0.0f;
    auto wanted = sky.kind;
    for (size_t i = 0; i < (size_t) found::Mixer::numSlots; ++i)
    {
        const int token = proc.foundMixer.tokenNow[i].load (std::memory_order_relaxed);
        const float envelope = proc.foundMixer.envelopeNow[i].load (std::memory_order_relaxed);
        if (token <= 0) continue;
        if (token != slotToken[i])          // the library is asked only when a slot starts a new sound
        {
            slotToken[i] = token;
            slotCategory[i] = proc.foundLibrary.info (token).category;
        }
        if (envelope > loudest && slotCategory[i] >= 0)
        {
            loudest = envelope;
            wanted = ambientMotion::weatherFor (slotCategory[i]);
        }
    }
    const float target = jlimit (0.0f, 1.0f, proc.foundEventNow.load (std::memory_order_relaxed));
    const double tau = target > sky.level ? 0.12 : 1.6;
    sky.level += (target - sky.level) * (float) (1.0 - std::exp (-dt / tau));
    if (target == 0.0f && sky.level < 1.0e-4f) sky.level = 0.0f;       // back to exactly the calm picture
    sky.drift += sky.level * dt;

    // A new weather blends in over one second while the old one fades; a further change waits for the end of it.
    if (change < 1.0f)
        change = jmin (1.0f, change + (float) dt);
    else if (wanted != sky.kind)
    {
        fadingFrom = sky.kind;
        sky.kind = wanted;
        change = sky.level < 0.02f ? 1.0f : 0.0f;
    }
}

ambientMotion::Sky AmbientView::shownSky() const
{
    if (heldSeconds >= 0) return heldSky;
    auto shown = sky;
    if (change < 1.0f)
    {
        const float w = change * change * (3.0f - 2.0f * change);
        shown.level = sky.level * w;
        shown.other = fadingFrom;
        shown.otherLevel = sky.level * (1.0f - w);
    }
    return shown;
}

void AmbientView::controls (bool visible)
{
    visibleControls = visible;
    lastMove = nowMs();
    for (auto* b : { &studio, &screen, &gallery, &motion, &lock, &slideshow, &play, &sound, &soundUp, &soundDown })
        b->setVisible (visible);
    if (! visible) save.setVisible (false);
    presetTick = 0;
    volume.setVisible (visible);
    motion.setVisible (visible && ! grid && isPositiveAndBelow (selected, builtIn));
    add.setVisible (grid);
    prev.setVisible (grid && page > 0);
    next.setVisible (grid && (page + 1) * count < (int) scenes.size());
    repaint();
}

void AmbientView::showGallery (bool show)
{
    grid = show;
    gallery.setToggleState (grid, dontSendNotification);
    gallery.setButtonText (grid ? "Zur Szene" : "Galerie");
    if (grid) pageTo (jmax (0, selected) / count);
    controls (true);
}

void AmbientView::pageTo (int n)
{
    page = jlimit (0, jmax (0, (int) scenes.size() - 1) / count, n);
    for (int i = page * count; i < jmin ((int) scenes.size(), (page + 1) * count); ++i)
        if (scenes[i].thumb.isNull()) request (i, true);
    controls (true);
}

void AmbientView::resized()
{
    const int w = getWidth(), h = getHeight(), pad = jlimit (22, 56, w / 30);
    studio.setBounds (pad, pad, 100, 38);
    screen.setBounds (w - pad - 120, pad, 120, 38);
    gallery.setBounds (screen.getX() - 112, pad, 104, 38);
    slideshow.setBounds (gallery.getX() - 112, pad, 104, 38);
    lock.setBounds (slideshow.getX() - 120, pad, 112, 38);
    motion.setBounds (lock.getX() - 112, pad, 104, 38);
    auto bottom = getLocalBounds().reduced (pad, pad).removeFromBottom (44);
    play.setBounds (bottom.removeFromLeft (96));
    bottom.removeFromLeft (12);
    sound.setBounds (bottom.removeFromLeft (jmin (306, w / 3, jmax (90, bottom.getWidth() - w / 5 - 305))));
    bottom.removeFromLeft (6);
    soundUp.setBounds (bottom.removeFromLeft (44));
    bottom.removeFromLeft (6);
    soundDown.setBounds (bottom.removeFromLeft (44));
    bottom.removeFromLeft (6);
    save.setBounds (bottom.removeFromLeft (106));
    bottom.removeFromRight (80);
    volume.setBounds (bottom.removeFromRight (jmin (228, w / 5)));
    const int y = h - pad - 106;
    add.setBounds (pad, y, 132, 36);
    prev.setBounds (w - pad - 104, y, 44, 36);
    next.setBounds (w - pad - 44, y, 44, 36);
}

Rectangle<int> AmbientView::tile (int i) const
{
    const int x = studio.getX(), y = studio.getBottom() + 26;
    const int width = (getWidth() - 2 * x - 32) / 3;
    const int height = (add.getY() - y - 32) / 2;
    return { x + (width + 16) * (i % 3), y + (height + 14) * (i / 3), width, height };
}

void AmbientView::drawScene (Graphics& g, Rectangle<int> area)
{
    Graphics::ScopedSaveState save (g);
    g.setImageResamplingQuality (Graphics::mediumResamplingQuality);
    g.fillAll (Colour (0xff0a1315));
    const bool held = heldSeconds >= 0;
    const double seconds = held ? heldSeconds : nowMs() * 0.001;
    const auto weather = shownSky();
    if (previous.isValid())
    {
        drawCover (g, previous, area);
        if (motion.getToggleState() && isPositiveAndBelow (outgoing, builtIn))
            ambientMotion::draw (g, previous, area, outgoing, seconds, 1.0f, weather);
    }
    g.setOpacity (blend);
    drawCover (g, current, area);
    if (motion.getToggleState() && isPositiveAndBelow (shown, builtIn))
        ambientMotion::draw (g, current, area, shown, seconds, blend, weather);
}

void AmbientView::paint (Graphics& g)
{
    const int w = getWidth(), h = getHeight(), pad = studio.getX();
    const auto all = getLocalBounds();
    if (grid)
    {
        g.fillAll (Colour (0xff10191a));
        for (int i = 0; i < count; ++i)
        {
            const int index = page * count + i;
            if (index >= (int) scenes.size()) break;
            auto cell = tile (i);
            auto caption = cell.removeFromBottom (33);
            const auto r = cell.toFloat();
            {
                Graphics::ScopedSaveState save (g);
                Path mask;
                mask.addRoundedRectangle (r, 12);
                g.reduceClipRegion (mask);
                g.fillAll (Colour (0xff1d2c2d));
                drawCover (g, scenes[index].thumb, cell);
            }
            const bool active = index == selected;
            g.setColour (active ? ui::amber : Colours::white.withAlpha (0.13f));
            g.drawRoundedRectangle (r.reduced (0.75f), 12, active ? 2 : 1);
            g.setColour (active ? ui::orange : Colours::white);
            g.setFont (ui::font (16, true));
            g.drawText (index < builtIn ? ui::translate (scenes[index].name) : scenes[index].name, caption.reduced (3, 0), Justification::centredLeft, true);
        }
        g.setColour (Colours::white.withAlpha (0.72f));
        g.setFont (ui::font (14));
        g.drawText (ui::translate ("JPEG oder PNG hier ablegen"), add.getRight() + 16, add.getY(), w / 3, 36, Justification::centredLeft);
        g.drawText (String (page + 1) + " / " + String (((int) scenes.size() + count - 1) / count),
                    prev.getX() - 98, add.getY(), 82, 36, Justification::centredRight);
        g.setColour (Colours::white.withAlpha (0.12f));
        g.drawHorizontalLine (play.getY() - 14, (float) pad, (float) w - pad);
    }
    else
    {
        drawScene (g, all);
        if (visibleControls)
        {
            ColourGradient shade (Colour (0x85000608), 0, 0, Colour (0xf0091012), 0, (float) h, false);
            shade.addColour (0.22, Colours::transparentBlack);
            shade.addColour (0.61, Colours::transparentBlack);
            g.setGradientFill (shade);
            g.fillAll();
            if (isPositiveAndBelow (selected, (int) scenes.size()))
            {
                const int y = play.getY() - 86;
                g.setFont (ui::font (13.5f, true).withExtraKerningFactor (0.18f));
                g.setColour (ui::orange);
                auto number = String (selected + 1).paddedLeft ('0', 2);
                g.drawText ((selected < builtIn ? "AMBIENT DRONES" : ui::translate ("GALERIE")) + ui::U ("   /   ") + number,
                            pad + 3, y, w - pad * 2, 20, Justification::centredLeft);
                g.setFont (ui::font (43, true).withExtraKerningFactor (-0.028f));
                g.setColour (Colours::white);
                g.drawText (selected < builtIn ? ui::translate (scenes[selected].name) : scenes[selected].name, pad + 1, y + 20, w - pad * 2, 52, Justification::centredLeft, true);
            }
        }
    }
    if (visibleControls)
    {
        g.setColour (Colours::white);
        g.setFont (ui::font (14, true));
        g.drawText (ui::translate ("Pegel"), volume.getX() - 64, volume.getY(), 58, 44, Justification::centredRight);
        g.setFont (ui::mono (13.5f));
        g.drawText (ui::format ((float) volume.getValue(), "dB"), volume.getRight(), volume.getY(), 80, 44, Justification::centredRight);
    }
    if (drag || message.isNotEmpty())
    {
        auto box = all.withSizeKeepingCentre (420, 58);
        g.setColour (Colour (0xe6111919));
        g.fillRoundedRectangle (box.toFloat(), 22);
        g.setColour (Colours::white);
        g.setFont (ui::font (16, true));
        g.drawText (drag ? ui::translate ("Bild zur Galerie hinzufügen") : message, box, Justification::centred);
    }
}

void AmbientView::mouseMove (const MouseEvent&)
{
    lastMove = nowMs();
    if (! visibleControls) controls (true);
}

void AmbientView::mouseUp (const MouseEvent& e)
{
    if (e.eventComponent != this || ! e.mouseWasClicked()) return;
    if (! visibleControls) { controls (true); return; }
    if (grid)
    {
        for (int i = 0; i < count; ++i)
            if (tile (i).contains (e.getPosition())) { select (page * count + i, true); return; }
    }
    else if (e.getNumberOfClicks() == 2) toggleScreen();
}

bool AmbientView::keyPressed (const KeyPress& k)
{
    if (k == KeyPress::escapeKey)
    {
        if (grid) showGallery (false);
        else if (full) toggleScreen();
        else leave();
        return true;
    }
    if (k == KeyPress::upKey || k == KeyPress::downKey)
    {
        controls (true);
        if (stepPreset) stepPreset (k == KeyPress::upKey ? -1 : 1);
        follow();
        return true;
    }
    if (k == KeyPress::leftKey || k == KeyPress::rightKey)
    {
        const int d = k == KeyPress::leftKey ? -1 : 1;
        if (grid) pageTo (page + d);
        else if (! scenes.empty()) select ((selected + d + (int) scenes.size()) % (int) scenes.size(), true);
        return true;
    }
    return false;
}

bool AmbientView::isInterestedInFileDrag (const StringArray& files)
{
    for (const auto& path : files) if (picture (File (path))) return true;
    return false;
}

void AmbientView::fileDragEnter (const StringArray&, int, int) { drag = true; controls (true); }
void AmbientView::fileDragExit (const StringArray&) { drag = false; repaint(); }

void AmbientView::filesDropped (const StringArray& files, int, int)
{
    fileDragExit (files);
    for (const auto& path : files)
    {
        const File file (path);
        if (! picture (file)) continue;
        slideshow.setToggleState (false, dontSendNotification);
        loader.addJob ([this, file] {
            auto dir = folder();
            auto local = file;
            auto im = file.getSize() <= 64 * 1024 * 1024 ? ImageFileFormat::loadFrom (file) : Image();
            if (im.isValid() && file.getParentDirectory() != dir)
            {
                local = dir.getNonexistentChildFile (file.getFileNameWithoutExtension(), file.getFileExtension());
                if (dir.createDirectory().failed() || ! file.copyFileTo (local)) im = {};
            }
            const ScopedLock l (resultLock);
            results.push_back ({ -1, false, im, local });
        });
    }
}
