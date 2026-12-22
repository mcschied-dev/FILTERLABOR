#pragma once
#include "AmbientMotion.h"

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
    bool keyPressed (const juce::KeyPress&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void timerCallback() override;
    void followWeather();
    ambientMotion::Sky shownSky() const;
    void controls (bool);
    void showGallery (bool);
    void follow();
    void select (int, bool manual);
    void pageTo (int);
    void request (int, bool small);
    void readResults();
    void drawScene (juce::Graphics&, juce::Rectangle<int>);
    juce::Rectangle<int> tile (int) const;
    static juce::File folder();
    struct Scene { juce::String name, id; juce::Image thumb; };
    struct Result { int index; bool small; juce::Image image; juce::File imported; };
    FilterlaborProcessor& proc;
    Key studio { ui::U ("‹  Studio") }, screen { "Vollbild" }, gallery { "Galerie" },
        motion { "Bewegung" }, lock { "Bild halten" }, slideshow { "Diashow" }, play { "Start" }, sound { "Preset" },
        soundUp { ui::U ("↑") }, soundDown { ui::U ("↓") }, save { "Speichern" },
        add { "Importieren" }, prev { ui::U ("‹") }, next { ui::U ("›") };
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
};
