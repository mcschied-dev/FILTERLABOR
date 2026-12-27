#pragma once
#include "PluginProcessor.h"
#include "UiLanguage.h"

namespace ui
{
    class TranslatedTooltip : public juce::SettableTooltipClient
    {
    public:
        juce::String getTooltip() override { return ui::translate (SettableTooltipClient::getTooltip()); }
    };
}

namespace ui
{
    /** Everything that differs between the light and the dark theme. */
    struct Theme
    {
        juce::Colour ground, panel, line, text, muted, tealText, orangeText;
        juce::Colour onAccent;                      // label on a lit button
        juce::Colour screenLight, screenEdge;       // glow and rim of the displays
        // Soft relief: raised and embedded shapes, meters, dial grooves, the feedback chip.
        juce::Colour metalTop, metalBottom;         // satin aluminium of slider thumbs and dial hubs
        juce::Colour raisedTop, raisedBottom, edgeTop, edgeBottom, glow, shade;
        float glowGain, shadeGain;                  // strength of the metal reflection and of the contact shadow
        juce::Colour insetFill, insetLight, insetShade, meterTop, meterBottom, groove, grooveEdge, chip, chipText;
        juce::Colour knobAccent;                    // value arc of the rotary knobs
    };

    /** Static layers of the rotary knobs (scale, groove, shadow, body, cap), shared by all dials. Keyed by diameter,
        physical pixels and the theme's panel colour, at most eight entries. Design by Codex
        (docs/codex-drehknoepfe-2026-12-20.md). */
    struct KnobCache
    {
        struct Entry
        {
            float diameter = 0.0f;
            int pixels = 0;
            juce::Image image;
        };

        juce::Colour panelKey;
        std::array<Entry, 8> entries {};
        std::size_t next = 0;
    };

    Theme makeTheme (bool dark);

    // The current theme. applyTheme() writes it, painting reads it, both on the message thread.
    inline Theme theme = makeTheme (false);
    inline juce::Colour &ground = theme.ground, &panel = theme.panel, &line = theme.line, &text = theme.text,
                        &muted = theme.muted, &tealText = theme.tealText, &orangeText = theme.orangeText;

    /** Switches the palette. Everything visible has to be repainted afterwards. */
    inline void applyTheme (bool dark)                   { theme = makeTheme (dark); }

    // Accents and the palette of the dark displays are the same in both themes: a component may keep one of them.
    const juce::Colour ink { 0xff291809 }, amber { 0xffff7639 }, cyan { 0xff08bfae };
    const juce::Colour screen { 0xff14201c }, grid { 0x1affffff }, legend { 0xffe2f5ee },
                       orange { 0xffff9055 }, mint { 0xff70deca };

    inline juce::String U (const char* utf8)             { return juce::String::fromUTF8 (utf8); }
    juce::Font font (float height, bool bold = false);
    /** Pills, tabs, dropdowns and buttons are drawn this much lower at top and bottom, inside their unchanged click
        areas. Small ones keep almost all of their height. */
    inline float slimFor (float height)     { return height >= 30.0f ? 2.5f : (height >= 24.0f ? 1.5f : 0.5f); }
    juce::Font mono (float height);
    juce::String format (float value, const juce::String& unit);
}

//==============================================================================
/** Double-click resets, shift refines the movement. */
class ParamBar final : public juce::Component, public ui::TranslatedTooltip
{
public:
    ParamBar (juce::RangedAudioParameter& p, juce::String labelText, juce::String unitText, int labelW = 108);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Optional: Name and value indicator depend on the value (e.g. "Off" at 0). */
    std::function<juce::String (float)> labelFor, textFor;

    /** Width of the value indicator to the right (narrower for regulators that are third in a line). */
    int valueWidth = 70;
    float currentValue() const noexcept { return value; }

    void useDial()
    {
        rotary = true;
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    void mouseEnter (const juce::MouseEvent&) override  { if (rotary) repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { if (rotary) repaint(); }
    std::function<void()> onValueChange;

    /** Broadness of name and value display together: what remains of it is the railway. */
    int fixedWidth() const { return labelWidth + valueWidth; }

private:
    juce::Rectangle<float> track() const;
    void setFromX (float x);
    void paintDial (juce::Graphics&);
    juce::SharedResourcePointer<ui::KnobCache> knobCache;
    bool rotary = false;
    float lastPosition = 0.0f, dragPosition = 0.0f;

    juce::RangedAudioParameter& param;
    juce::String label, unit;
    int labelWidth;
    float value = 0.0f;
    bool dragging = false;
    juce::ParameterAttachment attach;
};

//==============================================================================
/** Selection as a set of buttons for Choice parameters. */
class ChoicePills final : public juce::Component, public ui::TranslatedTooltip
{
public:
    bool showWaveform = false;
    ChoicePills (juce::RangedAudioParameter& p, juce::StringArray names, float textHeight = 12.0f);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> cell (int i) const;

    juce::StringArray items;
    float fontSize;
    int index = 0;
    juce::ParameterAttachment attach;
};

//==============================================================================
/** Selection as a drop-down for Choice parameters with many insets. Mouse wheel blares. */
class ChoiceDrop final : public juce::Component
{
public:
    ChoiceDrop (juce::RangedAudioParameter& p, juce::StringArray names, juce::Colour accentColour = ui::amber);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void extend (juce::RangedAudioParameter&, std::function<void()> onExtended);
    void setItem (int i, const juce::String& text);            // Change text of an entry (name of the MIDI file)
    void setOrder (std::vector<int> valuesInMenuOrder);        // Menu and wheel show the values in this order

private:
    juce::StringArray items;
    std::vector<int> order;                                     // values of the parameter in the order of the menu
    juce::Colour colour;
    void choose (int);
    int current() const { return extra > 0 ? baseCount + extra - 1 : index; }
    int index = 0, extra = 0, baseCount = 0;
    std::function<void()> onExtension;
    std::unique_ptr<juce::ParameterAttachment> extension;
    juce::LookAndFeel_V4 menuLook;
    juce::ParameterAttachment attach;
};

//==============================================================================
/** Dropdown without parameters: the menu is built when unfolded, the text set from the outside. */
class ActionDrop final : public juce::Component, public ui::TranslatedTooltip
{
public:
    explicit ActionDrop (juce::Colour accentColour = ui::amber);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool localiseLabel = true;
    void show (const juce::String& newText, bool isMarked);

    std::function<void (juce::PopupMenu&)> onBuildMenu;        // input with IDs from 1
    std::function<void (int)> onChoose;                         // ID of the selected entry

private:
    juce::Colour colour;
    juce::String text;
    bool marked = false;
    juce::LookAndFeel_V4 menuLook;
};

//==============================================================================
/** Simple button in the style of the interface. */
class TextKnob final : public juce::Component, public ui::TranslatedTooltip
{
public:
    explicit TextKnob (juce::String labelText);
    void setLabel (const juce::String& newLabel) { if (label != newLabel) { label = newLabel; repaint(); } }
    void setLit (bool on) { if (lit != on) { lit = on; repaint(); } }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    /** Draws a small sun or moon in place of the label (button for the colour theme). */
    enum class Icon { none, sun, moon };
    void setIcon (Icon i) { if (icon != i) { icon = i; repaint(); } }

    std::function<void()> onClick;

private:
    juce::String label;
    bool down = false, lit = false;
    Icon icon = Icon::none;
};

//==============================================================================
/** Switches without parameters, e.g. for the views. */
class TabPills final : public juce::Component
{
public:
    explicit TabPills (juce::StringArray names);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void select (int i)                     { selected = i; repaint(); }
    int current() const noexcept            { return selected; }
    float fontSize = 13.5f;

    std::function<void (int)> onChange;

private:
    juce::StringArray items;
    int selected = 0;
};

//==============================================================================
/** Switches without parameters that each toggle by themselves: a bit mask, one bit per pill, in one or more rows. */
class TogglePills final : public juce::Component
{
public:
    TogglePills (juce::StringArray names, int numRows);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void setMask (unsigned m)               { if (mask != m) { mask = m; repaint(); } }
    unsigned getMask() const noexcept       { return mask; }
    juce::Rectangle<float> cell (int i) const;

    std::function<void (unsigned)> onChange;

private:
    juce::StringArray items;
    int rows = 1;
    unsigned mask = 0;
};

//==============================================================================
/**
    A reader of the stereo ring buffer for both displays. The curve is present in normalized coordinates, X
    logarithmic from 20 Hz to 20 kHz.
*/
class OutputSpectrum
{
public:
    OutputSpectrum();
    void update (FilterlaborProcessor&);
    void draw (juce::Graphics&, juce::Rectangle<float>) const;
    static float yForDb (float db) { return juce::jlimit (0.0f, 1.0f, (6.0f - db) / 96.0f); }

private:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::vector<float> fftData, fftRight, spectrumDb;
    std::vector<float> recentRight, incomingRight;  // Same for the right channel
    std::vector<float> recent, incoming;        // the last fftSize output samples and the pick-up buffer
    int recentPos = 0;
    int idleTicks = 0;
    juce::Path trace;
};

/** Frequency response with pullable resonance peak, behind the spectrum of the output. */
class ResponseView final : public juce::Component
{
public:
    ResponseView (FilterlaborProcessor&, const OutputSpectrum&);
    bool showSpectrum = true;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:

    juce::Rectangle<float> plot() const;
    float freqToX (double hz) const;
    double xToFreq (float x) const;
    float dbToY (double db) const;
    double responseDb (double hz) const;
    void setFromMouse (const juce::MouseEvent&);
    juce::Point<float> grabPoint;               // Mouse point and values when gripping: is drawn relative to
    float grabCutoff = 1200.0f, grabResonance = 0.3f;

    const OutputSpectrum& spectrum;
    FilterlaborProcessor& proc;
    juce::RangedAudioParameter& cutoffParam;
    juce::RangedAudioParameter& resParam;
    juce::RangedAudioParameter& satParam;
    float cutoff = 1200.0f, resonance = 0.3f, saturation = 1.0f;
    bool dragging = false;
    juce::ParameterAttachment cutoffAttach, resAttach, satAttach;
};

//==============================================================================
/**
    Each section of the envelope has a grip. A, D and R move horizontally and the holding level S
    perpendicularly.
*/
class EnvelopeView final : public juce::Component, public ui::TranslatedTooltip
{
public:
    EnvelopeView (FilterlaborProcessor&, const char* prefix, juce::Colour);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Point<float> node (int stage) const;
    int nearest (float x) const;
    std::array<juce::RangedAudioParameter*, 4> params;
    juce::Colour colour;
    int grabbed = -1;
    float startValue = 0;
};

//==============================================================================
/** Circuit as a signal flow. levels glow after saturation, click selects the tap. */
class CircuitView final : public juce::Component, public ui::TranslatedTooltip
{
public:
    explicit CircuitView (FilterlaborProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    /** Draw lights and numbers. Give us if you want to redraw. */
    bool updateMeters();

private:
    struct Layout
    {
        juce::Rectangle<float> in, drive, out;
        std::array<juce::Rectangle<float>, 4> stage;
    };
    Layout layout() const;

    FilterlaborProcessor& proc;
    fmodel::Cell shownCell;
    std::array<float, 4> glow { 0.0f, 0.0f, 0.0f, 0.0f };
    float shownRes = -1.0f, shownDrive = -1000.0f;      // Recently drawn values
    float inShown = 0.0f;                               // Effect version: tip at the input
    int inShownDb = -100;
    juce::ParameterAttachment slopeAttach;
};

//==============================================================================
/** The five layers of the drone generator: level control and the course of its movement. */
class DroneLanes final : public juce::Component
{
public:
    explicit DroneLanes (FilterlaborProcessor&);
    ~DroneLanes() override;
    void editLayer (int);
    void refreshLanguage();
    bool expanded() const { return editor != nullptr; }
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void()> onLayout;

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

private:
    static constexpr int historySize = 450; // 60 s at 30 Hz, one point per four ticks
    juce::Rectangle<int> lane (int i) const;

    FilterlaborProcessor& proc;
    juce::OwnedArray<ParamBar> levels, master;
    juce::OwnedArray<TextKnob> edit;
    std::unique_ptr<class LayerEditor> editor;
    int editing = -1;
    juce::OwnedArray<ChoiceDrop> sources;                      // generator per layer
    std::array<std::array<float, historySize>, 5> history {};
    std::array<int, 5> shown { -12, 0, 7, 12, 19 };            // Tone per layer in semitones, how it sounds straight
    int head = 0, filled = 0, divider = 0;
};

//==============================================================================
/**
    The reverb as a curve: reverberation time over the frequency as it results from the controls, plus the
    level of the reverb.
*/
class ReverbView final : public juce::Component
{
public:
    explicit ReverbView (FilterlaborProcessor&);

    void paint (juce::Graphics&) override;
    void tick();

private:
    FilterlaborProcessor& proc;
    ReverbParams shown;
    float level = 0.0f;
    bool first = true;
};

//==============================================================================
/** Live spectrum, sensitivity handles and resonance reduction. */
class SmoothView final : public juce::Component
{
public:
    SmoothView (FilterlaborProcessor&, const OutputSpectrum&);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::Point<float> node (int i) const;
private:
    FilterlaborProcessor& proc;
    const OutputSpectrum& spectrum;
    std::array<juce::RangedAudioParameter*, 5> focus {};
    int grabbed = -1;
    float start = 0;
    float xFor (float hz) const;
    int hit (juce::Point<float>) const;
};

/**
    The equalizer as a curve: sum of the four bands, plus each band separately. The numbered points are the
    controls. Drag horizontally for frequency and vertically for gain where available. The mouse wheel
    sets the Q, double click sets the gain to 0.
*/
class EqView final : public juce::Component
{
public:
    EqView (FilterlaborProcessor&, const OutputSpectrum&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void tick();

private:
    static constexpr double rangeDb = 24.0;
    juce::Rectangle<float> plot() const;
    float xOf (double hz) const;
    double hzOf (float x) const;
    float yOf (double db) const;
    double dbOf (float y) const;
    juce::Point<float> node (int band) const;
    int bandAt (juce::Point<float> at, float radius) const;

    const OutputSpectrum& spectrum;
    FilterlaborProcessor& proc;
    std::array<juce::RangedAudioParameter*, 4> freqParam {}, gainParam {}, qParam {};
    EqParams shown;
    int grabbed = -1, hover = -1;
    bool grabHasGain = false;
    juce::Point<float> grabPoint;               // Mouse point and values when gripping: is drawn relative to
    float grabFreq = 1000.0f, grabGain = 0.0f;
};

//==============================================================================
/**
    The tones of the sound surface: one vertical line per chord tone and accepted harmonic over a logarithmic axis
    from 30 Hz to 16 kHz. A sketch of the pitches, not a measurement: chord tones tall and amber, harmonics lower
    with rising number. Tonal sets how far the lines stand out of a faint noise band, the width of each line follows
    the width control in cents. A marker at the bottom edge runs with the position of the loop.
*/
class SurfaceView final : public juce::Component, public ui::TranslatedTooltip
{
public:
    explicit SurfaceView (FilterlaborProcessor&);

    void paint (juce::Graphics&) override;
    /** Reads the surface and repaints only when something changed noticeably. */
    void tick();
    int lineCount() const noexcept          { return (int) lines.size(); }
    static constexpr double lowHz = 30.0, highHz = 16000.0;

private:
    struct Line
    {
        double hz = 0.0;
        int harmonic = 1;                   // 1 = a chord tone
    };
    float xOf (double hz, juce::Rectangle<float> plot) const;

    FilterlaborProcessor& proc;
    std::vector<double> notes;
    std::vector<Line> lines;
    int state = -1;
    float widthCents = -1.0f, tonal = -1.0f, position = -1.0f;
    bool playing = false;
};

//==============================================================================
/**
    A line with hooks for a category of Found Sounds: on or off, name, sound character, number of files in the
    folder.
*/
class CheckRow final : public juce::Component
{
public:
    CheckRow (juce::RangedAudioParameter& p, juce::String labelText, juce::String detailText);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void setCount (int usable, int total)
    {
        if (count == usable && files == total) return;
        count = usable;
        files = total;
        repaint();
    }
    bool isOn() const noexcept              { return on; }

private:
    juce::String label, detail;
    bool on = false;
    int count = -1, files = -1;
    juce::ParameterAttachment attach;
};

//==============================================================================
/**
    Shows which found sounds are currently running: name, creator, license, progress and envelope per seat.
*/
class FoundNow final : public juce::Component
{
public:
    explicit FoundNow (FilterlaborProcessor&);
    ActionDrop actions[3];
    int hover = -1;
    void resized() override;

    void paint (juce::Graphics&) override;
    void tick();

private:
    FilterlaborProcessor& proc;
    struct Line
    {
        int token = 0, command = 0;
        float progress = 0.0f, envelope = 0.0f;
        FoundLibrary::Info info;
    };
    std::array<Line, found::Mixer::numSlots> lines;
};

//==============================================================================
#include "SampleBrowser.h"
#include "AmbientView.h"

class FilterlaborEditor final : public juce::AudioProcessorEditor,
                                public juce::FileDragAndDropTarget,
                                private juce::Timer
{
public:
    explicit FilterlaborEditor (FilterlaborProcessor&);
    ~FilterlaborEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isDown) override;
    void focusLost (FocusChangeType) override;

    // A MIDI file dragged onto the window becomes its own fugue
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;

    // Design size: the whole layout is set on top of it. The window can be wound up (75 to 200%), the interface is
    // then scaled as a whole, the aspect ratio remains.
    static constexpr int designW = 1100, designH = 828;
    static constexpr int minW = 825, maxW = 2200;         // 825 times 621 to 2200 times 1656
    static int heightFor (int width)    { return (width * designH + designW / 2) / designW; }

private:
    /** Carries the entire interface in the design size and is scaled in the window. */
    struct Canvas final : juce::Component
    {
        explicit Canvas (FilterlaborEditor& e) : owner (e)
        {
            setComponentID ("canvas");
            setOpaque (true);
        }
        void paint (juce::Graphics& g) override    { owner.paintCanvas (g); }
        FilterlaborEditor& owner;
    };
    Canvas canvas { *this };

    // Everything the editor records lands on the scaled interface
    void addAndMakeVisible (juce::Component& c)     { canvas.addAndMakeVisible (c); }
    void addAndMakeVisible (juce::Component* c)     { canvas.addAndMakeVisible (c); }
    void addChildComponent (juce::Component& c)     { canvas.addChildComponent (c); }
    void layout();
    void paintCanvas (juce::Graphics&);

    void timerCallback() override;
    ParamBar& bar (const char* id, const char* label, const char* unit, int labelW = 108);
    ChoicePills& pills (const char* id, juce::StringArray names, float textHeight = 12.0f);
    ChoiceDrop& drop (const char* id, juce::StringArray names, juce::Colour c = ui::amber);
    void updateFugueState();
    void updatePresetState();
    void updateBinauralState();
    void showTab (int newTab);

    struct Panel { juce::Rectangle<int> area; juce::String title; };

    FilterlaborProcessor& proc;
    OutputSpectrum spectrum;
    ResponseView response;
    TextKnob filterButton { "Filter" };
    std::unique_ptr<class FilterMatrixPanel> matrix;
    void refreshFilter();
    CircuitView circuit;
    DroneLanes lanes;
    ReverbView reverbView;
    void refreshLanguage();
    ui::Language displayedLanguage = ui::Language::english;
    TextKnob languageButton { "EN" };
    // Light or dark theme: one preference for all instances, like the language.
    void refreshTheme();
    bool displayedDark = false;
    TextKnob themeButton { "" };
    TextKnob ambientButton { "Ambient" };
   #if JUCE_PLUGINHOST_VST3
    TextKnob masterButton { "Master" };
    std::unique_ptr<juce::DocumentWindow> masterWindow;
   #endif
    std::unique_ptr<AmbientView> ambient;
    bool ambientActive = false;
    void setAmbient (bool);
    void setAmbientScreen (bool);
    FoundNow foundNow;
    std::unique_ptr<juce::FileChooser> sampleChooser;
    juce::ScopedMessageBox trashDialog;
    FoundLibrary::Info menuSound;
    int menuToken = 0;
    int dropSlot (int x, int y);
    int slotCategory (int slot) const;
    void enableSamples();
    void importSound (int slot, const juce::File&);
    void confirmTrash (const juce::File&);
    SampleBrowser browser { proc };
    TabPills soundPages { { "Quellen", "Browser", "Mixer", juce::String::fromUTF8 ("Fl\xc3\xa4" "che") } };
    TabPills dronePages { { "Bewegung", "Klang", "MIDI & FX", "Wandel" } };

    // Drone page "Wandel": evolution (a journey to a target preset) and mutation (a related sound with undo)
    ActionDrop evolveTarget;
    juce::StringArray targetUserPresets;        // own presets, as they are in the open target menu
    TabPills evolveMinutes { { "5", "10", "20", "40", "60" } };
    TextKnob evolveStart { "Start" };
    TogglePills mutateLocks { { "Tonart", "Schichten", "Bewegung", "Filter", "Raum", "Farbe" }, 2 };
    TabPills mutateAmount { { "Sanft", "Mittel", "Stark" } };
    TextKnob mutateRun { "Mutieren" }, mutateUndo { juce::String::fromUTF8 ("R\xc3\xbc" "ckg\xc3\xa4" "ngig") };
    juce::Rectangle<int> evolveMeterArea, evolveTextArea, evolveHelpArea;
    float evolveShown = 0.0f;                   // progress of the journey as drawn
    juce::String evolveText;                    // remaining time or "reached" as drawn
    juce::String evolveTargetKey;               // target and language of the label as shown
    bool evolveWasRunning = false, evolveReached = false;
    static constexpr int evolveMinuteChoices[] { 5, 10, 20, 40, 60 };
    static constexpr float mutateAmounts[] { 0.2f, 0.45f, 0.8f };
    void fillPresetMenu (juce::PopupMenu&, int choice, const juce::String& user, bool withDefault, juce::StringArray& users);
    void updateChangePage (bool recheck = false);   // recheck: whether a finished journey reached its target
    void startOrStopEvolution();

    // Sounds page "Fläche": the sound surface
    SurfaceView surface { proc };
    ChoicePills* morphOn = nullptr;
    ParamBar *morphLevel = nullptr, *morphTonal = nullptr, *morphStretch = nullptr, *morphWidth = nullptr;
    TextKnob surfaceRemove { "Entfernen" };
    juce::Rectangle<int> surfaceHeadArea, surfaceCaptionArea, surfaceNoteArea;
    juce::String surfaceName, surfaceStatus;    // head line as drawn
    int surfaceStateShown = -1;
    void updateSurfaceState();
    void showSurfacePage();
    TextKnob sampleLink { ui::U ("Samples mischen") };
    int soundPage = 0, dronePage = 0;
    bool linkedShown = false;
    std::array<std::array<ParamBar*, 5>, 3> sampleBars {};
    juce::Rectangle<int> soundContent;
    std::array<int, 3> mixerTokens {};
    EqView eqView;
    SmoothView smoothView { proc, spectrum };
    ChoicePills *smoothMode = nullptr, *smoothEnabled = nullptr;
    std::array<ParamBar*, 6> smoothDials {};
    ParamBar* smoothLimit = nullptr;
    TextKnob focusReset { ui::U ("Fokus zurücksetzen") };
    juce::OwnedArray<CheckRow> foundRows;
    TabPills foundLicense { { "Nur CC0", "CC0 und BY", "Alle" } };
    ActionDrop foundTarget;
    TextKnob foundEmpty { "Alle Downloads leeren" }, foundLoad { "Laden" }, foundOpen { "Ordner zeigen" };
    juce::String foundHint, foundStatus;
    juce::Rectangle<int> foundTextArea, foundNowCaption;
    void updateFoundState();
    TabPills tabs { { "Lab", "Drone", "Hall", juce::String::fromUTF8 ("Kl\xc3\xa4nge"), "EQ", "Smooth" } };
    TextKnob playDrone { ui::U ("▶  Drone") }, playNote { ui::U ("♪  Note") }, labReset { ui::U ("Lab zurücksetzen") };
    int noteKey = 0, noteTicks = 0;
    void stopPreview();
    ActionDrop labPresets;
    void updateLabPreset();
    ActionDrop hallPresets;
    std::unique_ptr<class PresetManager> manager;
    juce::ScopedMessageBox presetDialog;
    TextKnob presetUp { ui::U ("↑") }, presetDown { ui::U ("↓") }, presetManage { ui::U ("☰") };
    void loadPreset (int, const juce::String&);
    void stepPreset (int);
    void openPresetManager();
    void updateHallPreset();
    ActionDrop presets;
    TextKnob presetReset { "Reset" }, presetSave { "Speichern" };
    juce::TextEditor presetName;                // appears instead of the selection as long as a name is entered
    juce::StringArray menuUserPresets;          // own presets, as they are in the currently open menu
    bool namingPreset = false;
    int presetTick = 0;
    void beginPresetNaming (bool copy = false);
    void endPresetNaming (bool save);
    int tab = 0;
    std::vector<juce::Component*> labOnly, droneOnly, hallOnly, foundOnly, eqOnly, smoothOnly;
    juce::OwnedArray<juce::Component> controls;
    std::vector<Panel> panels;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;

    ParamBar *cutoffDial, *resDial;
    ParamBar *drive, *saturation, *bassComp, *keyTrack, *envAmount;
    ChoicePills* inputOn = nullptr;             // Only in the effect version
    ParamBar* inputLevel = nullptr;
    ChoicePills *osc1Wave, *osc2Wave, *solver;
    ParamBar *osc2Semi, *osc2Detune, *oscMix, *subLevel, *noiseLevel;
    ParamBar *lfoRate, *lfoDepth, *gain, *fat, *fatColor, *revMix;
    ParamBar *revDecay, *revSize, *revPreDelay, *revDiffusion, *revDamp, *revLowCut, *revMod, *revWidth, *revShimmer;
    ChoicePills *revMode, *revPitch, *revFreeze, *foundOn, *foundLink;
    ParamBar *foundLevel, *foundDensity, *foundTone, *foundReverb, *foundResponse;
    juce::Rectangle<int> responseMeterArea;     // how far the Found Sounds drive the drone right now
    float responseShown = 0.0f;

    // Equalizers
    ParamBar *resSoften = nullptr, *resThreshold = nullptr, *resSmooth = nullptr;
    ChoicePills* eqOn = nullptr;
    std::array<ChoiceDrop*, 4> eqType {};
    std::array<ParamBar*, 4> eqFreq {}, eqGain {}, eqQ {};
    std::array<int, 4> eqTypeShown { -1, -1, -1, -1 };
    juce::Rectangle<int> eqTextArea;
    ActionDrop eqPresets;
    int eqPresetShown = -2;
    void updateEqState();

    // own fugue from a MIDI file
    TextKnob midiLoad { "MIDI ..." };
    std::unique_ptr<juce::FileChooser> midiChooser;
    FilterlaborProcessor::MidiFugueInfo midiInfo;
    juce::String midiMessage;                   // What was detected at the store, or why it did not work
    bool midiMessageBad = false;
    int midiMessageTicks = 0;                   // as long as the message is in place of the current tone
    void loadMidi (const juce::File&);
    void refreshMidiInfo (bool force = false);
    juce::Rectangle<int> fatMeterArea, outMeterArea;
    float fatShown = 0.0f, outShown = 0.0f;
    int guardHold = 0;
    EnvelopeView filterEnvelope, ampEnvelope;
    ParamBar *fA, *fD, *fS, *fR, *aA, *aD, *aS, *aR;

    ChoicePills *droneRoot, *droneOct, *droneWave, *droneFugueMode, *droneLift;
    ChoicePills *droneEnsemble, *droneHold;
    ParamBar *droneDensity, *droneChange;
    bool ensembleShown = false;
    ParamBar *droneSmooth, *droneAir;
    ParamBar *droneAirLines, *droneThin, *droneDetune, *droneFade;      // Sparkle, Unmask, Detune, Fade
    float thinShown = 0.0f;                                             // Unmask: last shown largest decrease in dB
    ChoiceDrop *droneMood, *droneFugue;
    ParamBar *droneMove, *droneTempo, *droneBeat, *droneDrift, *droneFilterMove, *droneWidth, *droneNoise, *droneNoiseColor, *droneLevel;
    ParamBar *droneFugueCycle, *droneBinaural, *droneBinauralLevel;
    juce::Rectangle<int> laneCaptionArea;
    float binauralShown = -1.0f;
    int binauralRootShown = -1;
    juce::Rectangle<int> fugueInfoArea;
    int fugueShown = -1, fugueNoteShown = -1, fugueModeShown = -1;

    juce::TooltipWindow tips { this, 650 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FilterlaborEditor)
};
