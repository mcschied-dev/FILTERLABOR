#pragma once
#include "AmbientMotion.h"
#include "ParticleField.h"

// Own, pixel-accurate layout for the editor window and the entire screen.
// All image files are read outside the audio and GUI thread.
class AmbientView final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit AmbientView (FilterlaborProcessor&);
    ~AmbientView() override;
    std::function<void()> leave, toggleScreen, toggleDrone, savePreset;
    std::function<void (juce::PopupMenu&)> makeMenu;
    std::function<void (int)> choosePreset, stepPreset;
    void enter();
    void pause();
    void setFull (bool);
    void userTriedToCloseWindow() override { if (full) toggleScreen(); }
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;
    // Preview hook: draw a fixed weather at a fixed moment instead of following the Found Sounds and the clock.
    void holdWeather (ambientMotion::Sky held, double seconds) { heldSky = held; heldSeconds = seconds; repaint(); }
    // Preview hook: the particle picture of one form for a fixed sound at a fixed moment, rendered at once.
    bool holdParticles (int form, const particle::Drive&, double seconds);

private:
    struct Key final : juce::Button
    {
        explicit Key (const juce::String& label) : Button (label) { setButtonText (label); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void paintButton (juce::Graphics&, bool, bool) override;
    };
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void timerCallback() override;
    void followWeather();
    void followSound();
    void setParticles (bool);
    void chooseParticles (bool);        // setParticles and the note in the state of the plugin
    bool motionKeyShows() const;
    void setForm (int);
    void setColour (int);
    int offeredForm (int) const;        // the form itself if the view offers it, otherwise the first one it offers
    bool severalForms() const;
    void fadeKeys (float); bool pointerMoved (const juce::MouseEvent&); void nameColour();
    void stir (const juce::MouseEvent&, float pull);
    void adopt (const std::vector<uint8_t>& pixels, int width, int height);
    float pictureScale() const;
    ambientMotion::Sky shownSky() const;
    void controls (bool);
    void showGallery (bool);
    void follow();
    void select (int, bool manual);
    void pageTo (int);
    void request (int, bool small);
    void readResults();
    void drawScene (juce::Graphics&, juce::Rectangle<int>);
    void drawPicture (juce::Graphics&, juce::Rectangle<int>);
    juce::Rectangle<int> tile (int) const;
    static juce::File folder();
    struct Scene { juce::String name, id; juce::Image thumb; };
    struct Result { int index; bool small; juce::Image image; juce::File imported; };
    FilterlaborProcessor& proc;
   #if JUCE_PLUGINHOST_VST3
    Key liveStudio { "Live Studio" };
   #endif
    Key studio { ui::U ("‹  Studio") }, screen { "Vollbild" }, gallery { "Galerie" },
        motion { "Bewegung" }, lock { "Bild halten" }, slideshow { "Diashow" }, play { "Start" }, sound { "Preset" },
        soundUp { ui::U ("↑") }, soundDown { ui::U ("↓") }, save { "Speichern" },
        add { "Importieren" }, prev { ui::U ("‹") }, next { ui::U ("›") },
        particles { "Partikel" }, form { "Glut" }, colour { "Farbe" };
    juce::Slider volume;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<Scene> scenes;
    juce::Image current, previous;
    juce::String message, lastPreset;
    double fadeStart = 0, lastMove = 0, selectedAt = 0, messageUntil = 0;
    float blend = 1;
    int presetTick = 0;
    int selected = -1, shown = -1, page = 0, outgoing = -1;
    bool full = false, visibleControls = true, grid = false, drag = false, loaded = false;
    juce::CriticalSection resultLock;
    std::vector<Result> results;
    ambientMotion::Sky sky, heldSky;                  // the weather the Found Sounds bring, smoothed
    ambientMotion::Weather fadingFrom = ambientMotion::Weather::none;     // previous weather while a change blends
    float change = 1.0f;                              // progress of that blend, 0 .. 1 over one second
    std::array<int, found::Mixer::numSlots> slotToken {}, slotCategory {};      // pot per playing sound, looked up once
    double lastWeather = 0, heldSeconds = -1;
    juce::ThreadPool loader { 1 };
    // The particle picture: an alternative to the gallery picture that listens to the output of the plugin.
    std::unique_ptr<particle::Field> field;
    particle::Listener listener;
    particle::Drive heard;
    juce::Image particleImage;
    std::vector<uint8_t> particlePixels;
    std::vector<float> scopeLeft, scopeRight;
    double listenerRate = 0, lastParticle = 0, lastHeard = 0, lastSubmitted = 0, particleStart = 0, heldParticleSeconds = -1;
    float particleMix = 0, pointerX = 0, pointerY = 0, pointerPull = 0, submittedDt = 0;
    int particleForm = 0, particleColour = 0, picturesTaken = 0;
    float particleFigure = -1.0f;       // a figure of the veil to hold (previews and tests), negative: it wanders
    float particleOpening = -1.0f, particleStrands = -1.0f;     // an opening and threads to hold (previews), negative: as the net decides
    // A live capture that succeeded lets the veil stand still once. It is mostly taken in the studio while this
    // view is not seen: it is shown on the way back if it is no older than captureFreshMs, and never twice
    // (what has been shown is noted in the processor, a new editor knows it too).
    double captureFreshMs = 20000.0;        // a member and not a constant so that a test need not wait that long
    /** A capture that succeeded and has neither been shown nor become too old. */
    bool capturePending() const noexcept;
    // The forms the view offers. The embers and the ferro liquid stay in the renderer and in the tests, but for
    // now the view shows the veil alone: a state that names another form gets the veil, and with a single form
    // there is no form key. Tests switch all three on to keep the key and the other forms covered.
    std::array<bool, particle::numForms> offered { false, true, false };
    // In full screen the keys fade out after the pointer has rested. JUCE repeats the last position of the
    // pointer whenever something under it appears or goes, so a movement only counts if the position changed.
    juce::Point<int> pointerAt { -100000, -100000 };
    float keysAlpha = 1.0f;
    bool particlesOn = false, renderHidden = false;       // renderHidden: tests render without a window
};
