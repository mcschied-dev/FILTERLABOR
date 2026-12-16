#pragma once
#include "PluginProcessor.h"

namespace ui
{
    const juce::Colour ground { 0xffe0e6e2 }, panel { 0xffe6ebe7 }, line { 0xff98a69f },
                       text { 0xff151e1a }, muted { 0xff46544e }, ink { 0xff291809 },
                       amber { 0xffff7639 }, cyan { 0xff08bfae }, tealText { 0xff006d64 }, orangeText { 0xffa43e05 };
    // Eigene Palette fuer die dunklen Anzeigen.
    const juce::Colour screen { 0xff14201c }, grid { 0x1affffff }, legend { 0xffe2f5ee },
                       orange { 0xffff9055 }, mint { 0xff70deca };

    inline juce::String U (const char* utf8)             { return juce::String::fromUTF8 (utf8); }
    juce::Font font (float height, bool bold = false);
    juce::Font mono (float height);
    juce::String format (float value, const juce::String& unit);
}

//==============================================================================
/** Schieber oder Drehregler. Doppelklick setzt zurueck, Shift verfeinert die Bewegung. */
class ParamBar final : public juce::Component, public juce::SettableTooltipClient
{
public:
    ParamBar (juce::RangedAudioParameter& p, juce::String labelText, juce::String unitText, int labelW = 108);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Optional: Name und Wertanzeige haengen vom Wert ab (z. B. "Aus" bei 0). */
    std::function<juce::String (float)> labelFor, textFor;

    /** Breite der Wertanzeige rechts (schmaler fuer Regler, die zu dritt in einer Zeile stehen). */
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

    /** Breite von Name und Wertanzeige zusammen: was davon uebrig bleibt, ist die Bahn. */
    int fixedWidth() const { return labelWidth + valueWidth; }

private:
    juce::Rectangle<float> track() const;
    void setFromX (float x);
    void paintDial (juce::Graphics&);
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
/** Auswahl als Reihe von Schaltflaechen fuer Choice-Parameter. */
class ChoicePills final : public juce::Component, public juce::SettableTooltipClient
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
/** Auswahl als Dropdown fuer Choice-Parameter mit vielen Eintraegen. Mausrad blaettert. */
class ChoiceDrop final : public juce::Component
{
public:
    ChoiceDrop (juce::RangedAudioParameter& p, juce::StringArray names, juce::Colour accentColour = ui::amber);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void setItem (int i, const juce::String& text);            // Text eines Eintrags aendern (Name der MIDI-Datei)

private:
    juce::StringArray items;
    juce::Colour colour;
    int index = 0;
    juce::LookAndFeel_V4 menuLook;
    juce::ParameterAttachment attach;
};

//==============================================================================
/** Dropdown ohne Parameter: das Menue wird beim Aufklappen gebaut, der Text von aussen gesetzt. Fuer die Presets. */
class ActionDrop final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit ActionDrop (juce::Colour accentColour = ui::amber);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void show (const juce::String& newText, bool isMarked);

    std::function<void (juce::PopupMenu&)> onBuildMenu;        // Eintraege mit IDs ab 1
    std::function<void (int)> onChoose;                         // ID des gewaehlten Eintrags

private:
    juce::Colour colour;
    juce::String text;
    bool marked = false;
    juce::LookAndFeel_V4 menuLook;
};

//==============================================================================
/** Einfacher Knopf im Stil der Oberflaeche. */
class TextKnob final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit TextKnob (juce::String labelText);
    void setLabel (const juce::String& newLabel) { if (label != newLabel) { label = newLabel; repaint(); } }
    void setLit (bool on) { if (lit != on) { lit = on; repaint(); } }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    std::function<void()> onClick;

private:
    juce::String label;
    bool down = false, lit = false;
};

//==============================================================================
/** Umschalter ohne Parameter, z. B. fuer die Ansichten. */
class TabPills final : public juce::Component
{
public:
    explicit TabPills (juce::StringArray names);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void select (int i)                     { selected = i; repaint(); }

    std::function<void (int)> onChange;

private:
    juce::StringArray items;
    int selected = 0;
};

//==============================================================================
/** Ein Leser des Stereo-Ringpuffers fuer beide Anzeigen. Die Kurve liegt in
    normierten Koordinaten vor, X logarithmisch von 20 Hz bis 20 kHz. */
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
    std::vector<float> recentRight, incomingRight;  // dasselbe fuer den rechten Kanal
    std::vector<float> recent, incoming;        // die letzten fftSize Ausgangssamples und der Abholpuffer
    int recentPos = 0;
    int idleTicks = 0;
    juce::Path trace;
};

/** Frequenzgang mit ziehbarem Resonanzgipfel, dahinter das Spektrum des Ausgangs. */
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
    juce::Point<float> grabPoint;               // Mauspunkt und Werte beim Greifen: gezogen wird relativ dazu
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
/** Jeder Abschnitt der Huellkurve hat einen Griff. A, D und R bewegen sich
    waagerecht, der Haltepegel S senkrecht. */
class EnvelopeView final : public juce::Component, public juce::SettableTooltipClient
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
/** Die Schaltung als Signalfluss. Stufen leuchten nach Saettigung, Klick waehlt den Abgriff. */
class CircuitView final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit CircuitView (FilterlaborProcessor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    /** Zieht Leuchten und Zahlen nach. Liefert, ob neu gezeichnet wird. */
    bool updateMeters();

private:
    struct Layout
    {
        juce::Rectangle<float> in, drive, out;
        std::array<juce::Rectangle<float>, 4> stage;
    };
    Layout layout() const;

    FilterlaborProcessor& proc;
    int slope = 3;
    std::array<float, 4> glow { 0.0f, 0.0f, 0.0f, 0.0f };
    float shownRes = -1.0f, shownDrive = -1000.0f;      // zuletzt gezeichnete Werte
    float inShown = 0.0f;                               // Effekt-Fassung: Spitze am Eingang
    int inShownDb = -100;
    juce::ParameterAttachment slopeAttach;
};

//==============================================================================
/** Die fuenf Schichten des Drone-Generators: Pegelregler und der Verlauf ihrer Bewegung. */
class DroneLanes final : public juce::Component
{
public:
    explicit DroneLanes (FilterlaborProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();

private:
    static constexpr int historySize = 450; // 60 s bei 30 Hz, ein Punkt pro vier Ticks
    juce::Rectangle<int> lane (int i) const;

    FilterlaborProcessor& proc;
    juce::OwnedArray<ParamBar> levels;
    juce::OwnedArray<ChoiceDrop> sources;                      // Tongenerator je Schicht
    std::array<std::array<float, historySize>, 5> history {};
    std::array<int, 5> shown { -12, 0, 7, 12, 19 };            // Ton je Schicht in Halbtoenen, wie er gerade klingt
    int head = 0, filled = 0, divider = 0;
};

//==============================================================================
/** Der Hall als Kurve: Nachhallzeit ueber der Frequenz, wie sie sich aus den Reglern ergibt, dazu der Pegel des Halls. */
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
/** Der Equalizer als Kurve: Summe der vier Baender, dazu jedes Band fuer sich. Die nummerierten Punkte sind die Regler:
    waagerecht die Frequenz, senkrecht der Gain (bei Arten mit Gain), das Mausrad stellt den Q, Doppelklick setzt den Gain auf 0. */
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
    juce::Point<float> grabPoint;               // Mauspunkt und Werte beim Greifen: gezogen wird relativ dazu
    float grabFreq = 1000.0f, grabGain = 0.0f;
};

//==============================================================================
/** Eine Zeile mit Haken fuer einen Topf der Fundklaenge: an oder aus, Name, Klangcharakter, Zahl der Dateien im Ordner. */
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
/** Zeigt, welche Fundklaenge gerade laufen: Name, Urheber, Lizenz, Fortschritt und Huellkurve je Platz. */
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

    // Eine MIDI-Datei, die auf das Fenster gezogen wird, wird zur eigenen Fuge
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;

    // Entwurfsgroesse: darauf ist das ganze Layout gesetzt. Das Fenster laesst sich aufziehen (75 bis 200 %),
    // die Oberflaeche wird dann als Ganzes skaliert, das Seitenverhaeltnis bleibt.
    static constexpr int designW = 1100, designH = 828;
    static constexpr int minW = 825, maxW = 2200;         // 825 mal 621 bis 2200 mal 1656
    static int heightFor (int width)    { return (width * designH + designW / 2) / designW; }

private:
    /** Traegt die ganze Oberflaeche in der Entwurfsgroesse und wird im Fenster skaliert. */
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

    // Alles, was der Editor aufnimmt, landet auf der skalierten Flaeche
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
    CircuitView circuit;
    DroneLanes lanes;
    ReverbView reverbView;
    TextKnob ambientButton { "Ambient" };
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
    TabPills soundPages { { "Quellen", "Browser", "Mixer" } };
    TabPills dronePages { { "Bewegung", "Klang", "MIDI & FX" } };
    TextKnob sampleLink { ui::U ("Samples mischen") };
    int soundPage = 0, dronePage = 0;
    bool linkedShown = false;
    std::array<std::array<ParamBar*, 5>, 3> sampleBars {};
    juce::Rectangle<int> soundContent;
    std::array<int, 3> mixerTokens {};
    EqView eqView;
    juce::OwnedArray<CheckRow> foundRows;
    TabPills foundLicense { { "Nur CC0", "CC0 und BY", "Alle" } };
    ActionDrop foundTarget;
    TextKnob foundLoad { "Laden" }, foundOpen { "Ordner zeigen" };
    juce::String foundHint, foundStatus;
    juce::Rectangle<int> foundTextArea, foundNowCaption;
    void updateFoundState();
    TabPills tabs { { "Lab", "Drone", "Hall", juce::String::fromUTF8 ("Kl\xc3\xa4nge"), "EQ" } };
    TextKnob playDrone { ui::U ("▶  Drone") }, playNote { ui::U ("♪  Note") }, labReset { ui::U ("Lab zurücksetzen") };
    int noteKey = 0, noteTicks = 0;
    void stopPreview();
    ActionDrop labPresets;
    void updateLabPreset();
    ActionDrop hallPresets;
    juce::String menuDeleteName;                // eigenes Preset, das der Eintrag "Loeschen" im offenen Menue meint
    void updateHallPreset();
    ActionDrop presets;
    TextKnob presetReset { "Reset" }, presetSave { "Speichern" };
    juce::TextEditor presetName;                // erscheint anstelle der Auswahl, solange ein Name eingegeben wird
    juce::StringArray menuUserPresets;          // eigene Presets, wie sie im gerade offenen Menue stehen
    bool namingPreset = false;
    int presetTick = 0;
    void beginPresetNaming();
    void endPresetNaming (bool save);
    int tab = 0;
    std::vector<juce::Component*> labOnly, droneOnly, hallOnly, foundOnly, eqOnly;
    juce::OwnedArray<juce::Component> controls;
    std::vector<Panel> panels;
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> captions;

    ParamBar *cutoffDial, *resDial;
    ParamBar *drive, *saturation, *bassComp, *keyTrack, *envAmount;
    ChoicePills* inputOn = nullptr;             // nur in der Effekt-Fassung
    ParamBar* inputLevel = nullptr;
    ChoicePills *osc1Wave, *osc2Wave, *solver;
    ParamBar *osc2Semi, *osc2Detune, *oscMix, *subLevel, *noiseLevel;
    ParamBar *lfoRate, *lfoDepth, *gain, *fat, *fatColor, *revMix;
    ParamBar *revDecay, *revSize, *revPreDelay, *revDiffusion, *revDamp, *revLowCut, *revMod, *revWidth, *revShimmer;
    ChoicePills *revMode, *revPitch, *revFreeze, *foundOn, *foundLink;
    ParamBar *foundLevel, *foundDensity, *foundTone, *foundReverb;

    // Equalizer
    ChoicePills* eqOn = nullptr;
    std::array<ChoiceDrop*, 4> eqType {};
    std::array<ParamBar*, 4> eqFreq {}, eqGain {}, eqQ {};
    std::array<int, 4> eqTypeShown { -1, -1, -1, -1 };
    juce::Rectangle<int> eqTextArea;
    ActionDrop eqPresets;
    int eqPresetShown = -2;
    void updateEqState();

    // eigene Fuge aus einer MIDI-Datei
    TextKnob midiLoad { "MIDI ..." };
    std::unique_ptr<juce::FileChooser> midiChooser;
    FilterlaborProcessor::MidiFugueInfo midiInfo;
    juce::String midiMessage;                   // was beim Laden erkannt wurde, oder warum es nicht ging
    bool midiMessageBad = false;
    int midiMessageTicks = 0;                   // so lange steht die Meldung anstelle des laufenden Tons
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
    ParamBar *droneAirLines, *droneThin, *droneDetune, *droneFade;      // Glanz, Entflechten, Verstimmung, Schwinden
    float thinShown = 0.0f;                                             // Entflechten: zuletzt gezeigte groesste Absenkung in dB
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
