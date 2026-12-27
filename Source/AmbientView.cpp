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
// Full screen: the keys start to fade after this rest of the pointer and are gone after the fade.
constexpr double hideAfterMs = 5000, hideFadeMs = 600;
constexpr const char* formNames[particle::numForms] { "Glut", "Schleier", "Ferro" };
// A project that says nothing opens the Ambient view with the particles. A project that chose the gallery
// picture keeps it: the choice is written as soon as somebody switches.
constexpr bool particlesByDefault = true;
// the key reads "Farbe" while the colours follow the form
constexpr const char* colourNames[particle::numColours] { "Farbe", "Röhre", "Dämmerung", "Polarlicht", "Silber" };
// The choice of the colour key that paints the same picture as "Farbe" does for a form. While the view offers
// a single form, "Farbe" and this choice are one and the same: the key then shows the name and steps past the double.
constexpr int ownColours[particle::numForms] { 1, 2, 2 };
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
    for (auto* b : { &studio, &screen, &gallery, &motion, &lock, &slideshow, &play, &sound, &soundUp, &soundDown, &add, &prev, &next,
                     &particles, &form, &colour })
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
   #if JUCE_PLUGINHOST_VST3
    if (proc.studio)
    {
        addAndMakeVisible (liveStudio);
        liveStudio.setWantsKeyboardFocus (false);
        liveStudio.onClick = [this]
        {
            if (full) toggleScreen();
            proc.studio->showWindow();
        };
    }
   #endif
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
    particles.onClick = [this] { chooseParticles (! particlesOn); };
    form.onClick = [this] {
        int next = particleForm;
        for (int i = 1; i < particle::numForms && next == particleForm; ++i)
            if (offered[(size_t) ((particleForm + i) % particle::numForms)]) next = (particleForm + i) % particle::numForms;
        setForm (next);
        proc.apvts.state.setProperty ("ambientForm", particleForm, nullptr);
        proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
    };
    colour.onClick = [this] {
        // With one form its own colours stand under their name and "follows the form" is the same step:
        // both count as that one step, so that the key always goes Dusk, Tube, Aurora, Silver.
        const int own = ownColours[particleForm];
        int next = ((! severalForms() && particleColour == own ? 0 : particleColour) + 1) % particle::numColours;
        if (! severalForms() && next == own) next = (next + 1) % particle::numColours;
        setColour (next);
        proc.apvts.state.setProperty ("ambientColour", particleColour, nullptr);
        proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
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
    // A pointer that moves over a key counts as a movement too: the keys report it here.
    for (auto* child : getChildren()) child->addMouseListener (this, false);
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
    setForm (offeredForm ((int) proc.apvts.state.getProperty ("ambientForm", 0)));
    setColour ((int) proc.apvts.state.getProperty ("ambientColour", 0));
    setParticles ((bool) proc.apvts.state.getProperty ("ambientParticles", particlesByDefault));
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
    // The studio view reads the output again from here on, and the graphics card is given back.
    field.reset();
    particleImage = {};
    particleMix = 0;
    lastSubmitted = 0;
    heldParticleSeconds = -1;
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
    if (manual && particlesOn) chooseParticles (false);     // who picks a picture wants to see it, also the one already chosen
    if (selected == index && shown == index) return;
    selected = index;
    motion.setVisible (motionKeyShows());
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
            if (particlesOn) chooseParticles (false);       // an imported picture is a picture somebody wants to see
        }
        if (r.small) { scenes[r.index].thumb = r.image; if (grid) repaint(); continue; }
        if (selected != r.index) continue;
        if (previous.isValid() && blend < 1 && getWidth() > 0 && getHeight() > 0)
        {
            Image mix (Image::RGB, getWidth(), getHeight(), true);
            Graphics g (mix);
            drawPicture (g, getLocalBounds());        // the gallery picture alone, never the particles above it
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
   #if JUCE_PLUGINHOST_VST3
    if (proc.studio)
    {
        const auto& stream = proc.studio->broadcast;
        liveStudio.setButtonText (stream.running() ? stream.indicator() : proc.studio->syphon.running() ? "Syphon" : proc.studio->instruments.sequencer.playing() ? "MIDI" : "Live Studio");
        liveStudio.setToggleState (stream.running() || proc.studio->syphon.running() || proc.studio->instruments.sequencer.playing() || proc.studio->conductor.running(), dontSendNotification);
    }
   #endif
    readResults();
    followWeather();
    followSound();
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
    // In full screen the keys fade out once the pointer has rested, and only a pointer that moves brings them back.
    const bool resting = full && visibleControls && ! grid && ! drag && ! ModifierKeys::getCurrentModifiers().isAnyMouseButtonDown()
                         && ! Component::getCurrentlyModalComponent();
    const double rested = t - lastMove - hideAfterMs;
    if (resting && rested >= hideFadeMs) controls (false);
    else fadeKeys (resting && rested > 0 ? 1.0f - (float) (rested / hideFadeMs) : 1.0f);
}

void AmbientView::fadeKeys (float alpha)
{
    if (approximatelyEqual (alpha, keysAlpha)) return;
    keysAlpha = alpha;
    for (auto* child : getChildren()) child->setAlpha (alpha);
    repaint();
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
    fadeKeys (1.0f);
    // With the keys the pointer goes too, so that nothing lies on the picture in full screen.
    setMouseCursor (visible || ! full ? MouseCursor::NormalCursor : MouseCursor::NoCursor);
    for (auto* b : { &studio, &screen, &gallery, &motion, &lock, &slideshow, &play, &sound, &soundUp, &soundDown, &particles })
        b->setVisible (visible);
   #if JUCE_PLUGINHOST_VST3
    if (proc.studio) liveStudio.setVisible (visible);
   #endif
    // The particles take the place of the picture: the keys that only steer the picture step aside for the form.
    form.setVisible (visible && particlesOn && ! grid && severalForms());
    colour.setVisible (visible && particlesOn && ! grid);
    lock.setVisible (visible && ! particlesOn);
    slideshow.setVisible (visible && ! particlesOn);
    if (! visible) save.setVisible (false);
    presetTick = 0;
    volume.setVisible (visible);
    motion.setVisible (motionKeyShows());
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
    // Top row from the right. In a narrow window the keys shrink a little so that the row ends before Studio.
    int extra = 0;
   #if JUCE_PLUGINHOST_VST3
    if (proc.studio)
    {
        extra = 124;
        liveStudio.setBounds (pad + 108, pad, 116, 38);
    }
   #endif
    const float fit = jlimit (extra ? 0.62f : 0.8f, 1.0f, (float) (w - 2 * pad - 100 - 12 - extra) / 688.0f);
    int right = w - pad;
    auto place = [&] (Key& key, int width) {
        const int scaled = roundToInt ((float) width * fit);
        key.setBounds (right - scaled, pad, scaled, 38);
        right -= scaled + roundToInt (8.0f * fit);
    };
    place (screen, 120);
    place (gallery, 104);
    place (particles, 104);
    const int formRight = right;
    form.setBounds (right - roundToInt (104.0f * fit), pad, roundToInt (104.0f * fit), 38);
    place (slideshow, 104);
    // Without a choice of forms there is no form key, and the colour key moves up into its place.
    colour.setBounds ((severalForms() ? right : formRight) - roundToInt (112.0f * fit), pad, roundToInt (112.0f * fit), 38);
    place (lock, 112);
    place (motion, 104);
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
    const bool usable = particleImage.isValid() && particleMix > 0.0f;
    if (! usable || particleMix < 1.0f) drawPicture (g, area);
    if (usable)
    {
        Graphics::ScopedSaveState save (g);
        g.setImageResamplingQuality (Graphics::mediumResamplingQuality);
        g.setOpacity (particleMix * particleMix * (3.0f - 2.0f * particleMix));
        g.drawImage (particleImage, area.toFloat());
    }
}

void AmbientView::drawPicture (Graphics& g, Rectangle<int> area)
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

// ---- the particle picture ----
float AmbientView::pictureScale() const
{
    if (auto* display = Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
        return jlimit (1.0f, 2.0f, (float) display->scale);
    return 1.0f;
}

int AmbientView::offeredForm (int index) const
{
    index = jlimit (0, particle::numForms - 1, index);
    if (offered[(size_t) index]) return index;
    for (int i = 0; i < particle::numForms; ++i)
        if (offered[(size_t) i]) return i;
    return index;
}

bool AmbientView::severalForms() const
{
    return std::count (offered.begin(), offered.end(), true) > 1;
}

// Sets any form, offered or not: the previews and the tests render all three through holdParticles.
void AmbientView::setForm (int index)
{
    particleForm = jlimit (0, particle::numForms - 1, index);
    form.setButtonText (ui::U (formNames[particleForm]));
    form.repaint();
    nameColour();       // the own colours of the form can be others
}

void AmbientView::setColour (int index)
{
    particleColour = jlimit (0, particle::numColours - 1, index);
    nameColour();
}

void AmbientView::nameColour()
{
    colour.setButtonText (ui::U (colourNames[particleColour == 0 && ! severalForms() ? ownColours[particleForm] : particleColour]));
    colour.repaint();
}

bool AmbientView::motionKeyShows() const
{
    return visibleControls && ! grid && ! particlesOn && isPositiveAndBelow (selected, builtIn);
}

void AmbientView::chooseParticles (bool on)
{
    setParticles (on);
    if ((bool) proc.apvts.state.getProperty ("ambientParticles", particlesByDefault) == on) return;
    proc.apvts.state.setProperty ("ambientParticles", on, nullptr);
    proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
}

void AmbientView::setParticles (bool on)
{
    particlesOn = on;
    particles.setToggleState (on, dontSendNotification);
    if (on)
    {
        // A failed field draws nothing any more: the next try gets a new one.
        if (! field || field->failed()) field = std::make_unique<particle::Field>();
        scopeLeft.resize (4096);
        scopeRight.resize (4096);
        listenerRate = 0;                 // prepared again with the rate of the moment
        lastParticle = lastSubmitted = 0;
        // What waits in the buffer of the output is as old as the last look at the studio view: let it go.
        for (int i = 0; i < 16 && proc.readScope (scopeLeft.data(), scopeRight.data(), (int) scopeLeft.size()) > 0; ++i) {}
        if (particleStart <= 0) particleStart = nowMs();
        // The slide show would go on unseen behind the particles, and its key is away.
        slideshow.setToggleState (false, dontSendNotification);
    }
    controls (visibleControls);
}

bool AmbientView::capturePending() const noexcept
{
    const auto capture = proc.materials.liveCapture();
    return capture.count != proc.materials.liveCapturesShown() && capture.ageMs <= captureFreshMs;
}

void AmbientView::adopt (const std::vector<uint8_t>& pixels, int width, int height)
{
    if (width <= 0 || height <= 0 || pixels.size() < (size_t) width * (size_t) height * 4) return;
    if (particleImage.getWidth() != width || particleImage.getHeight() != height)
        particleImage = Image (Image::ARGB, width, height, false);
    Image::BitmapData bits (particleImage, Image::BitmapData::writeOnly);
    for (int y = 0; y < height; ++y)        // the graphics card delivers blue, green, red, opaque: the layout of JUCE
        std::memcpy (bits.getLinePointer (y), pixels.data() + (size_t) y * (size_t) width * 4, (size_t) width * 4);
    ++picturesTaken;
}

void AmbientView::followSound()
{
    if (heldParticleSeconds >= 0) return;
    // A project loaded while this view is open brings its own choice.
    const auto& state = proc.apvts.state;
    if ((bool) state.getProperty ("ambientParticles", particlesByDefault) != particlesOn) setParticles (! particlesOn);
    if (const int wanted = offeredForm ((int) state.getProperty ("ambientForm", 0)); wanted != particleForm)
        setForm (wanted);
    if (jlimit (0, particle::numColours - 1, (int) state.getProperty ("ambientColour", 0)) != particleColour)
        setColour ((int) state.getProperty ("ambientColour", 0));

    const double now = nowMs();
    const double dt = lastParticle > 0 ? jlimit (0.0, 0.1, (now - lastParticle) * 0.001) : 1.0 / 30.0;
    lastParticle = now;

    // The switch between picture and particles blends over a good second.
    const bool usable = particlesOn && field != nullptr && ! field->failed();
    const float target = usable && particleImage.isValid() ? 1.0f : 0.0f;
    const bool blending = particleMix != target;
    particleMix = target > particleMix ? jmin (target, particleMix + (float) (dt / 1.2)) : jmax (target, particleMix - (float) (dt / 0.8));
    // Every step of the blend is painted, also on the ways out below: after a failure the renderer is gone
    // and no new picture would ask for it.
    if (blending) repaint();

    if (particlesOn && field != nullptr && field->failed())
    {
        // Whatever went wrong, at setup or in the middle: back to the gallery picture, and say why.
        message = field->unavailable() ? ui::translate ("Partikel brauchen eine Grafikkarte mit Metal")
                                       : ui::translate ("Partikelbild ausgefallen") + " (" + String (field->failure()) + ")";
        messageUntil = now + 5000;
        field.reset();
        chooseParticles (false);
        repaint();
        return;
    }
    // While the Ambient view is open it is the one reader of the output buffer (the studio view rests). Without
    // particles the samples are let go, so that the studio view finds nothing old when it comes back.
    if (scopeLeft.size() < 4096) { scopeLeft.resize (4096); scopeRight.resize (4096); }
    if (! particlesOn || field == nullptr)
        for (int i = 0; i < 8 && proc.readScope (scopeLeft.data(), scopeRight.data(), (int) scopeLeft.size()) > 0; ++i) {}
    if (! particlesOn && particleMix <= 0.0f)
    {
        if (blending) { particleImage = {}; repaint(); }
        field.reset();          // faded out: the graphics card is given back, the next switch sets it up again
        return;
    }
    if (field == nullptr) return;

    const double rate = proc.getSampleRate();
    if (rate > 0 && rate != listenerRate) { listenerRate = rate; listener.prepare (rate); }
    if (listenerRate > 0 && particlesOn)
    {
        for (int i = 0; i < 8; ++i)
        {
            const int count = proc.readScope (scopeLeft.data(), scopeRight.data(), (int) scopeLeft.size());
            if (count <= 0) break;
            listener.push (scopeLeft.data(), scopeRight.data(), count);
        }
        // the listener gets the time that has really passed (it takes a quarter of a second at most itself):
        // a slow window does not make the hearing slow
        heard = listener.analyse (lastHeard > 0 ? jlimit (0.0, 0.25, (now - lastHeard) * 0.001) : dt);
        lastHeard = now;
    }
    else lastHeard = 0;
    heard.event = jlimit (0.0f, 1.0f, proc.foundEventNow.load (std::memory_order_relaxed));
    float driven = 0.0f;
    for (auto& stage : proc.stageSat) driven = jmax (driven, stage.load (std::memory_order_relaxed));
    heard.heat = jlimit (0.0f, 1.0f, 0.7f * driven + 0.5f * proc.fatActivity.load (std::memory_order_relaxed));
    pointerPull *= (float) std::exp (-dt / 1.4);

    if (grid || ! (isShowing() || renderHidden) || getWidth() <= 0 || getHeight() <= 0)
    {
        lastSubmitted = 0;          // unseen: the simulation rests and starts again with a normal step
        return;
    }
    int width = 0, height = 0;
    if (field->take (particlePixels, width, height))
    {
        adopt (particlePixels, width, height);
        repaint();
    }
    else if (blending) repaint();
    const float scale = pictureScale();
    particle::Frame frame;
    frame.form = (particle::Form) particleForm;
    frame.colour = particleColour;
    frame.figure = particleFigure;
    frame.opening = particleOpening;
    frame.strands = particleStrands;
    frame.seconds = (now - particleStart) * 0.001;
    // The simulation moves on by the time since the last picture that was really started: a left out
    // picture must not slow the flow down.
    frame.dt = lastSubmitted > 0 ? (float) jlimit (0.0, 0.1, (now - lastSubmitted) * 0.001) : 1.0f / 30.0f;
    // What the veil decides by is the time that has really passed, also with a few pictures a second.
    frame.elapsed = lastSubmitted > 0 ? (float) jlimit (0.0, 1.0, (now - lastSubmitted) * 0.001) : frame.dt;
    frame.drive = heard;
    frame.pointerX = pointerX;
    frame.pointerY = pointerY;
    frame.pointerPull = pointerPull;
    frame.width = roundToInt ((float) getWidth() * scale);
    frame.height = roundToInt ((float) getHeight() * scale);
    // A live capture that succeeded, read here where a picture is really asked for: one taken while this
    // view was not seen waits until it is, and is forgotten when it has become old meanwhile. The veil is
    // told in every picture until it has answered: the capture is noted as shown once the net stands (or
    // waits as a cloud for its turn and then stands), not when a picture merely took the word.
    const auto capture = proc.materials.liveCapture();
    if (capture.count != proc.materials.liveCapturesShown() && capture.ageMs > captureFreshMs)
        proc.materials.liveCapturesShownUpTo (capture.count);
    frame.captured = capture.count != proc.materials.liveCapturesShown() && frame.form == particle::Form::stream;
    // (the conductor belongs to the thread that builds the picture until the field is ready)
    const uint32_t heardBefore = field->ready() ? field->conductor().capturesHeard() : 0;
    // The first pad of the filter: a slow pull on it leads a fold through the veil.
    frame.padKnown = proc.filterPadPosition (frame.padX, frame.padY);
   #if JUCE_PLUGINHOST_VST3
    if (proc.studio) proc.studio->broadcast.ambientFrame (frame);
   #endif
    if (field->submit (frame))      // a picture still on its way: this one is left out, nothing queues up
    {
        lastSubmitted = now;
        submittedDt = frame.dt;
        // the conductor has taken note of it, whatever became of it in this very picture (a crystal that
        // was about to end is no reason to tell it again): shown once
        if (frame.captured && field->conductor().capturesHeard() != heardBefore)
            proc.materials.liveCapturesShownUpTo (capture.count);
    }
}

bool AmbientView::holdParticles (int index, const particle::Drive& drive, double seconds)
{
    if (getWidth() <= 0 || getHeight() <= 0) return false;
    setForm (index);
    field = std::make_unique<particle::Field> (320000, 1u, true);
    particle::Frame frame;
    frame.form = (particle::Form) particleForm;
    frame.colour = particleColour;
    frame.figure = particleFigure;
    frame.opening = particleOpening;
    frame.strands = particleStrands;
    frame.seconds = seconds;
    frame.dt = 1.0f / 30.0f;
    frame.drive = drive;
    frame.width = getWidth() * 2;
    frame.height = getHeight() * 2;
    int width = 0, height = 0;
    if (field->failed() || ! field->renderNow (frame, 240) || ! field->take (particlePixels, width, height))
    {
        field.reset();
        return false;
    }
    adopt (particlePixels, width, height);
    particlesOn = true;
    particles.setToggleState (true, dontSendNotification);
    particleMix = 1.0f;
    heldParticleSeconds = seconds;
    heard = drive;
    controls (visibleControls);
    return true;
}

void AmbientView::stir (const MouseEvent& e, float pull)
{
    if (getWidth() <= 0 || getHeight() <= 0) return;
    pointerX = jlimit (-1.0f, 1.0f, 2.0f * e.position.x / (float) getWidth() - 1.0f);
    pointerY = jlimit (-1.0f, 1.0f, 1.0f - 2.0f * e.position.y / (float) getHeight());
    pointerPull = jmax (pointerPull, pull);
}

void AmbientView::mouseDrag (const MouseEvent& e)
{
    // A drag is a movement too: it brings the keys back, and where it ends is where the pointer rests.
    lastMove = nowMs();
    const bool moved = pointerMoved (e);
    if (e.eventComponent == this) stir (e, 1.0f);
    if (moved && ! visibleControls) controls (true);
}

void AmbientView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wheel)
{
    // The wheel over the level slider moves nothing on the screen and holds no button: it counts as use all the same.
    lastMove = nowMs();
    if (! visibleControls) controls (true);
    if (e.eventComponent == this) Component::mouseWheelMove (e, wheel);
}

// True when the pointer stands somewhere else on the screen than at the last event. JUCE sends the last
// position again whenever something under the pointer appears or goes, the keys that have just faded out
// included. Taken as a movement, that brought the keys back in the moment they went.
bool AmbientView::pointerMoved (const MouseEvent& e)
{
    const auto at = e.getScreenPosition();
    if (at == pointerAt) return false;
    pointerAt = at;
    return true;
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
            if (keysAlpha < 1.0f) g.beginTransparencyLayer (keysAlpha);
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
            if (keysAlpha < 1.0f) g.endTransparencyLayer();
        }
    }
    if (visibleControls)
    {
        g.setColour (Colours::white.withAlpha (keysAlpha));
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

void AmbientView::mouseMove (const MouseEvent& e)
{
    if (! pointerMoved (e)) return;
    lastMove = nowMs();
    if (e.eventComponent == this) stir (e, 0.45f);
    if (! visibleControls) controls (true);
}

void AmbientView::mouseUp (const MouseEvent& e)
{
    // A click or the end of a drag is use, on a key as well, and the pointer rests where the button came up.
    lastMove = nowMs();
    pointerMoved (e);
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
