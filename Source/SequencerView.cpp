#include "PluginEditor.h"
#include "LiveStudio.h"

using namespace juce;

namespace
{
String label (const char* en, const char* de) { return ui::U (ui::language() == ui::Language::english ? en : de); }

class PianoRoll final : public Component, private Timer
{
    using Score = MidiSequencer::Score;
    using Note = MidiSequencer::Note;
    static constexpr int x0 = 72, y0 = 139, cell = 46, row = 11, rows = 24;
    InstrumentMixer& mixer;
    MidiSequencer& seq;
    ComboBox laneBox, bars;
    Slider tempo, length, velocity;
    TextKnob play { "Play" }, stop { "Stop" }, loop { "Loop" }, lower { ui::U ("−") }, higher { "+" };
    TextKnob erase { "" }, undo { "" }, clear { "" }, demo { "Leinen  60 s" }, follow { "" };
    int lane = 0, bar = 0, low = 48, selected = -1;
    bool follows = true, dragging = false, remembered = false;
    unsigned stamp = 0, routes = ~0u;
    Score previous;
    Note origin;
    bool resizeNote = false, firstDrag = false, sliderGesture = false;
    String hint;
    double expires = 0;
    const auto& clip() const { return seq.score().clips[(size_t) lane]; }
    bool loaded() const { return mixer.at (lane) != nullptr; }
    bool hasSelection() const { return isPositiveAndBelow (selected, clip().count); }

public:
    explicit PianoRoll (InstrumentMixer& m) : mixer (m), seq (m.sequencer)
    {
        auto put = [this] (Component& c, int x, int y, int w, int h = 38)
        {
            addAndMakeVisible (c);
            c.setBounds (x, y, w, h);
        };
        put (laneBox, 21, 10, 201, 31);
        put (play, 230, 6, 79);
        put (stop, 313, 6, 77);
        put (loop, 394, 6, 76);
        put (tempo, 513, 7, 157);
        put (bars, 745, 10, 74, 31);
        put (lower, 22, 415, 44);
        put (higher, 120, 415, 44);
        put (length, 232, 415, 150);
        put (velocity, 463, 415, 149);
        put (erase, 625, 415, 91);
        put (undo, 720, 415, 99);
        put (follow, 21, 461, 111);
        put (demo, 135, 461, 132);
        put (clear, 272, 461, 126);
        play.setComponentID ("seqPlay");
        stop.setComponentID ("seqStop");
        demo.setComponentID ("seqLeinen");
        setComponentID ("pianoRoll");
        undo.setComponentID ("seqUndo");
        for (auto* control : { &tempo, &length, &velocity })
        {
            control->onDragStart = [this] { sliderGesture = true; firstDrag = true; };
            control->onDragEnd = [this] { sliderGesture = false; };
        }
        laneBox.setTextWhenNothingSelected (label ("Load an instrument", "Instrument laden"));
        for (int i = 1; i <= 16; ++i) bars.addItem (String (i), i);
        const auto slider = [] (Slider& s, int min, int max, int value)
        {
            s.setRange (min, max, 1);
            s.setSliderStyle (Slider::LinearHorizontal);
            s.setTextBoxStyle (Slider::TextBoxRight, false, 47, 25);
            s.setColour (Slider::thumbColourId, ui::cyan);
            s.setColour (Slider::trackColourId, ui::cyan);
            s.setColour (Slider::backgroundColourId, ui::line);
            s.setColour (Slider::textBoxTextColourId, ui::text);
            s.setColour (Slider::textBoxOutlineColourId, ui::line);
            s.setValue (value, dontSendNotification);
        };
        slider (tempo, 30, 180, 60);
        slider (length, 1, 256, 4);
        length.setSkewFactorFromMidPoint (12);
        slider (velocity, 1, 127, 54);
        erase.setLabel (label ("Delete", "Löschen"));
        undo.setLabel (label ("Undo", "Rückgängig"));
        clear.setLabel (label ("Clear track", "Spur leeren"));
        follow.setLabel (label ("Follow", "Folgen"));
        play.setTooltip (label ("Start all tracks at bar one", "Alle Spuren ab Takt eins starten"));
        length.setTooltip (label ("Duration in sixteenth notes", "Länge in Sechzehntelnoten"));
        demo.setTooltip (label ("Insert the 60-second Cmaj7 melody into an empty sequence",
                               "Die 60-Sekunden-Melodie in Cmaj7 in eine leere Sequenz einsetzen"));
        laneBox.onChange = [this]
        {
            int i = laneBox.getSelectedId() - 1;
            if (mixer.at (i)) { lane = i; selected = -1; focusPitch(); sync(); }
        };
        play.onClick = [this] { auto r = seq.start(); if (r.failed()) warn (r.getErrorMessage()); sync(); };
        stop.onClick = [this] { seq.stop(); sync(); };
        loop.onClick = [this] { auto s = seq.score(); s.loop = ! s.loop; commit (s); };
        bars.onChange = [this] { auto s = seq.score(); s.bars = bars.getSelectedId(); commit (s); };
        tempo.onValueChange = [this] { auto s = seq.score(); s.bpm = (int) tempo.getValue(); commit (s); };
        length.onValueChange = velocity.onValueChange = [this]
        {
            if (! hasSelection()) return;
            auto s = seq.score();
            auto& note = s.clips[(size_t) lane].notes[(size_t) selected];
            note.length = (int) length.getValue();
            note.velocity = (int) velocity.getValue();
            commit (s);
        };
        lower.onClick = [this] { low = low == 104 ? 96 : jmax (0, low - 12); sync(); };
        higher.onClick = [this] { low = jmin (104, low + 12); sync(); };
        erase.onClick = [this] { removeSelected(); };
        follow.onClick = [this] { follows = ! follows; sync(); };
        undo.onClick = [this]
        {
            if (! remembered || routes != mixer.revision || stamp != seq.revision()) return;
            selected = -1;
            seq.set (previous);
            remembered = false;
            stamp = seq.revision();
            sync();
        };
        clear.onClick = [this]
        {
            auto s = seq.score();
            s.clips[(size_t) lane].count = 0;
            selected = -1;
            commit (s);
        };
        demo.onClick = [this] { example(); };
        sync();
        startTimerHz (24);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (ui::ground);
        auto text = [&] (String s, int x, int y, int w, int h, float size, Colour colour, bool bold = false)
        {
            g.setColour (colour);
            g.setFont (ui::font (size, bold));
            g.drawText (s, x, y, w, h, Justification::centred);
        };
        const auto& s = seq.score();
        const auto position = seq.position();
        text ("BPM", 473, 8, 41, 34, 13, ui::tealText, true);
        text (label ("Bars", "Takte"), 676, 8, 64, 34, 13, ui::tealText, true);
        const int start = bar * 16;
        // The entire song stays visible above the current bar.
        for (int b = 0; b < s.bars; ++b)
        {
            int x = 20 + 800 * b / s.bars, w = 800 * (b + 1) / s.bars - 800 * b / s.bars - 3;
            g.setColour (b == bar ? ui::tealText : ui::panel);
            g.fillRoundedRectangle ((float) x, 54, (float) w, 44, 6);
            const auto ink = b == bar ? ui::ground : ui::text;
            text (String (b + 1), x, 56, w, 20, 13, ink, true);
            for (auto& n : clip())
            {
                const int a = jmax (0, n.step - b * 16), z = jmin (16, n.step + n.length - b * 16);
                if (a >= z) continue;
                g.setColour (ink.withAlpha (.73f));
                g.fillRect (x + 5 + a * (w - 10) / 16, 92 - jlimit (0, 14, (n.pitch - 40) / 2),
                            jmax (1, (z - a) * (w - 10) / 16), 2);
            }
            if (seq.playing() && (int) position / 16 == b)
            {
                g.setColour (ui::amber);
                g.fillRect (x + 2, 95, w - 4, 3);
            }
        }
        g.setColour (ui::screen);
        g.fillRoundedRectangle (20, 108, 800, 303, 11);
        text ("1/16", 22, 110, 47, 27, 12, ui::mint, true);
        for (int i = 0; i < 16; ++i)
        {
            const int x = x0 + cell * i;
            text (String (i + 1), x, 110, cell, 27, 13, i % 4 ? ui::legend.withAlpha (.68f) : ui::mint, true);
            g.setColour (i % 4 ? ui::grid : ui::mint.withAlpha (.35f));
            g.drawVerticalLine (x, y0, y0 + row * rows);
        }
        for (int i = 0; i < rows; ++i)
        {
            int pitch = low + rows - 1 - i, y = y0 + row * i;
            const bool black = MidiMessage::isMidiNoteBlack (pitch);
            g.setColour (black ? Colours::black.withAlpha (.28f) : ui::legend.withAlpha (.035f));
            g.fillRect (x0, y, cell * 16, row);
            g.setColour (black ? ui::grid : ui::legend.withAlpha (.13f));
            g.fillRect (25, y, black ? 28 : 43, row - 1);
            if (! black) text (MidiMessage::getMidiNoteName (pitch, true, true, 4), 25, y, 42, row, 11,
                               pitch % 12 ? ui::legend : ui::mint, pitch % 12 == 0);
            g.setColour (pitch % 12 ? ui::grid.withAlpha (.04f) : ui::mint.withAlpha (.22f));
            g.drawHorizontalLine (y + row - 1, x0, x0 + cell * 16);
        }
        int index = -1;
        for (auto& n : clip())
        {
            ++index;
            int a = jmax (start, n.step), z = jmin (start + 16, n.step + n.length);
            if (a >= z || ! isPositiveAndBelow (n.pitch - low, rows)) continue;
            const int y = y0 + (low + rows - 1 - n.pitch) * row;
            const int x = x0 + (a - start) * cell + 1, w = (z - a) * cell - 2;
            auto colour = index == selected ? ui::orange : ui::cyan.interpolatedWith (ui::mint, n.velocity / 127.f);
            g.setColour (colour);
            g.fillRoundedRectangle ((float) x, (float) y, (float) w, row - 1.f, 3);
            text (MidiMessage::getMidiNoteName (n.pitch, true, true, 4), x, y, jmin (w - 7, 42), row, 11, ui::screen, true);
            if (z == n.step + n.length)
            {
                g.setColour (ui::screen.withAlpha (.48f));
                g.fillRect (x + w - 6, y + 2, 2, row - 5);
            }
        }
        if (seq.playing() && position >= start && position < start + 16)
        {
            g.setColour (ui::orange);
            g.fillRect (x0 + (float) (position - start) * cell, 114.f, 2.f, 290.f);
        }
        text (label ("Oct", "Okt"), 68, 415, 50, 38, 13, ui::muted, true);
        text (label ("Length", "Länge"), 164, 415, 69, 38, 13, ui::text, true);
        text (label ("Velocity", "Anschlag"), 385, 415, 80, 38, 13, ui::text, true);
        String detail = String (clip().count) + label (" notes", " Noten");
        if (hasSelection())
        {
            auto& n = clip().notes[(size_t) selected];
            detail = MidiMessage::getMidiNoteName (n.pitch, true, true, 4) + "   /   "
                   + label ("Step ", "Schritt ") + String (n.step + 1);
        }
        detail += ui::U ("     ·     ") + String (s.bars * 240. / s.bpm, 1) + ui::U (" s     ·     4/4");
        text (detail, 405, 461, 413, 38, 15, ui::tealText, true);
        bool warning = Time::getMillisecondCounterHiRes() < expires;
        text (warning ? hint : ! loaded() ? label ("Load a VST3 under Instruments first.", "Zuerst unter Instrumente ein VST3 laden.")
            : label ("Click to add. Drag notes to move or pull their right edge to resize. Right-click to delete. Save with the bank.",
                     "Klick setzt Noten. Ziehen verschiebt sie, der rechte Rand ändert die Länge. Rechtsklick löscht. Mit Bank sichern."),
            16, 501, 808, 27, 14, warning ? ui::orangeText : ui::muted);
    }

    void mouseDown (const MouseEvent& e) override
    {
        sync();
        if (e.y >= 54 && e.y < 98 && isPositiveAndBelow (e.x - 20, 800))
        {
            bar = (e.x - 20) * seq.score().bars / 800;
            if (seq.playing()) follows = false;
            selected = -1;
            sync();
            return;
        }
        if (! loaded() || ! isPositiveAndBelow (e.x - x0, 16 * cell) || ! isPositiveAndBelow (e.y - y0, rows * row)) return;
        const int pitch = low + rows - 1 - (e.y - y0) / row;
        const int step = bar * 16 + (e.x - x0) / cell;
        selected = -1;
        for (int i = 0; i < clip().count; ++i)
        {
            auto& n = clip().notes[(size_t) i];
            if (n.pitch == pitch && n.step <= step && step < n.step + n.length) { selected = i; break; }
        }
        if (e.mods.isPopupMenu()) { removeSelected(); return; }
        resizeNote = selected < 0;
        firstDrag = ! resizeNote;
        if (selected < 0)
        {
            auto s = seq.score();
            auto& c = s.clips[(size_t) lane];
            int len = jmin (s.steps() - step, (int) length.getValue());
            for (auto& n : c) if (n.pitch == pitch && n.step > step) len = jmin (len, n.step - step);
            if (! c.add ({ step, pitch, len, (int) velocity.getValue() })) return warn (label ("Track full", "Spur voll"));
            selected = c.count - 1;
            commit (s);
        }
        else
        {
            auto& n = clip().notes[(size_t) selected];
            resizeNote = e.mods.isShiftDown() || e.x >= x0 + (n.step + n.length - bar * 16) * cell - 11;
            sync();
        }
        if (! hasSelection()) return;
        origin = clip().notes[(size_t) selected];
        dragging = true;
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (! dragging || ! hasSelection() || ! e.mouseWasDraggedSinceMouseDown() || stamp != seq.revision()) return;
        auto s = seq.score();
        auto& n = s.clips[(size_t) lane].notes[(size_t) selected];
        if (resizeNote)
        {
            const int end = bar * 16 + jlimit (0, 15, (e.x - x0) / cell) + 1;
            const int newLength = jmax (1, end - n.step);
            if (n.length == newLength) return;
            n.length = newLength;
        }
        else
        {
            const int dx = roundToInt ((double) e.getDistanceFromDragStartX() / cell);
            const int dy = roundToInt ((double) e.getDistanceFromDragStartY() / row);
            const int step = jlimit (0, s.steps() - origin.length, origin.step + dx);
            const int pitch = jlimit (low, low + rows - 1, origin.pitch - dy);
            if (n.step == step && n.pitch == pitch) return;
            n.step = step;
            n.pitch = pitch;
        }
        commit (s);
    }
    void mouseUp (const MouseEvent&) override { dragging = false; }

private:
    void warn (String s) { hint = s; expires = Time::getMillisecondCounterHiRes() + 3500; repaint(); }
    void removeSelected()
    {
        if (! hasSelection()) return;
        auto s = seq.score();
        s.clips[(size_t) lane].remove (selected);
        selected = -1;
        commit (s);
    }
    void focusPitch()
    {
        if (! clip().count) return;
        int pitch = clip().notes[0].pitch;
        low = jlimit (0, 104, 12 * (pitch / 12) - (pitch % 12 < 6 ? 12 : 0));
    }
    void commit (const Score& s)
    {
        if (stamp != seq.revision() || routes != mixer.revision) { sync(); return; }
        auto before = seq.score();
        auto result = seq.set (s);
        if (result.wasOk())
        {
            if ((! dragging && ! sliderGesture) || firstDrag) { previous = before; remembered = true; }
            firstDrag = false;
            expires = 0;
            stamp = seq.revision();
        }
        else warn (result.getErrorMessage());
        sync();
    }
    void example()
    {
        if (! loaded() || ! seq.score().empty()) return;
        Score s;
        s.bars = 15;
        s.loop = false;
        // The original live phrase for Licht durch Leinen, quantised to 16ths.
        for (auto n : std::initializer_list<Note> {
            {0,64,14,44}, {17,67,10,49}, {29,62,6,43}, {39,60,17,51},
            {65,59,11,45}, {79,62,7,48}, {88,67,19,49}, {115,69,8,46},
            {125,71,13,44}, {142,67,10,43}, {159,64,14,49}, {177,62,7,46},
            {186,64,8,43}, {198,60,18,40} }) s.clips[(size_t) lane].add (n);
        bar = 0;
        low = 48;
        selected = -1;
        commit (s);
    }
    void sync()
    {
        if (stamp != seq.revision() || routes != mixer.revision)
        {
            selected = -1;
            remembered = dragging = false;
            if (routes != mixer.revision)
            {
                laneBox.clear (dontSendNotification);
                int first = -1;
                for (int i = 0; i < mixer.capacity; ++i) if (auto* t = mixer.at (i))
                {
                    if (first < 0) first = i;
                    laneBox.addItem (String (i + 1) + "  /  " + t->description.name, i + 1);
                }
                if (! loaded()) lane = jmax (0, first);
                laneBox.setSelectedId (loaded() ? lane + 1 : 0, dontSendNotification);
                routes = mixer.revision;
            }
            if (! stamp || stamp != seq.revision()) focusPitch();
            stamp = seq.revision();
        }
        auto& s = seq.score();
        if (follows && seq.playing() && ! dragging && ! sliderGesture) bar = (int) seq.position() / 16;
        bar = jlimit (0, s.bars - 1, bar);
        bars.setSelectedId (s.bars, dontSendNotification);
        tempo.setValue (s.bpm, dontSendNotification);
        if (hasSelection())
        {
            auto& n = clip().notes[(size_t) selected];
            length.setValue (n.length, dontSendNotification);
            velocity.setValue (n.velocity, dontSendNotification);
        }
        if (! hasSelection() && length.getValue() > s.steps())
            length.setValue (s.steps(), dontSendNotification);
        lower.setEnabled (low > 0);
        higher.setEnabled (low < 104);
        erase.setEnabled (hasSelection());
        clear.setEnabled (clip().count > 0);
        undo.setEnabled (remembered);
        demo.setEnabled (loaded() && s.empty());
        play.setEnabled (! s.empty());
        play.setLit (seq.playing());
        stop.setEnabled (seq.playing());
        loop.setLit (s.loop);
        follow.setLit (follows);
        repaint();
    }
    void timerCallback() override { if (isShowing()) sync(); }
};
}

std::unique_ptr<Component> makeSequencerView (InstrumentMixer& mixer)
{
    return std::make_unique<PianoRoll> (mixer);
}
