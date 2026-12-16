#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include "BachFugues.h"
#include "MidiFugue.h"
#include "LadderFilter.h"
#include "Oscillator.h"
#include "DroneSources.h"
#include "DroneEnsemble.h"

/** Parameter des Drone-Generators, einmal pro Block gesetzt. */
struct DroneParams
{
    bool  on = false;
    int   rootMidi = 38;                // Grundton als MIDI-Note
    int   mood = 1;                     // Index in DroneEngine::moods
    int   wave = 0;                     // Oscillator::Wave
    float move = 0.5f;                  // Bewegung 0..1: Tempo und Tiefe aller Wanderer
    float tempo = 1.0f;                 // Tempo der Wanderer als Faktor (1 = wie von Bewegung vorgegeben)
    float driftCents = 8.0f;            // Tonhoehendrift
    float beat = 1.0f;                  // Schwebung: Faktor auf die Verstimmung der beiden Oszillatoren einer Schicht
    float filterMoveOct = 1.0f;         // wie weit der Cutoff wandert
    float width = 0.7f;                 // Stereobreite 0..1
    float noise = 0.15f;                // Rauschschicht
    float noiseColorHz = 800.0f;
    float levelGain = 0.35f;
    std::array<float, 5> layer { 0.8f, 0.7f, 0.5f, 0.35f, 0.2f };
    std::array<int, 5> source { 0, 0, 0, 0, 0 };    // Tongenerator je Schicht, drone::Source

    // Bach-Fuge: Thema und Akkorde ersetzen die Stimmung
    int   fugue = 0;                    // 0 = aus, 1..bach::numFugues, bach::userChoice = die eigene MIDI-Datei
    int   fugueMode = bach::both;       // bach::Mode: Akkorde, Melodie oder beides
    float fugueCycle = 60.0f;           // Sekunden fuer einen Durchlauf des Themas

    // Binaurale Schwebung: reines Sinuspaar, linkes und rechtes Ohr um binauralHz auseinander
    float binauralHz = 0.0f;            // Differenz der beiden Ohren in Hz, unter 0,5 = aus
    float binauralGain = 0.063f;        // Amplitude je Ohr (ca. -24 dB)

    // vom Filter A uebernommen
    float cutoffHz = 1200.0f, resonance = 0.3f, driveGain = 1.0f, bassComp = 0.5f;
    int   slope = 3, iterations = 2;
    float saturation = 1.0f;            // Saettigung des Ladders 0..1 (1 = wie bisher, 0 = linear, siehe LadderFilter.h)

    // leichter und luftiger (alle drei bei 0: wie bisher)
    int   lift = 0;                     // Lage: Mitte, Hoch und Luft um so viele Oktaven hoeher (0 bis 2)
    float smooth = 0.0f;                // Glaette 0..1: tiefe Schichten verlieren ihre hohen Teiltoene (siehe drone::smoothCutoff)
    float air = 0.0f;                   // Luft 0..1: Pegel der Luft-Schicht (AirLayer.h, sie laeuft hinter Fett-Stufe und Heruntertakten)

    // Klangerzeuger entkoppelt (Grundstellung: wie bisher)
    float thin = 0.0f;                  // Entflechten 0..1: Teiltoene, die sich mit Linien anderer Schichten reiben, werden abgesenkt
    float detune = 1.0f;                // Verstimmung 0..1: feste Verstimmung der Teiltoene und eigene Drift der Schwarmstimmen
    float fading = -1.0f;               // Schwinden 0..3: Tempo der zufaelligen Huellkurven der Teiltonbank, negativ = folgt der Schwebung
    float airLines = -1.0f;             // Glanz 0..1: eigener Pegel der hohen Linien der Luft-Schicht, negativ = folgt der Luft

    // Effekt: fremdes Audio laeuft durch ein eigenes Ladder-Paar mit demselben wandernden Cutoff (siehe process)
    float inputGain = 0.0f;             // Pegel des Eingangs als Faktor, 0 = kein Eingang
    float inputLfoHz = 2.0f;            // LFO auf dem Cutoff, nur fuer den Eingang
    float inputLfoOct = 0.0f;
    drone::EnsembleParams ensemble;
};

/**
    Drone-Generator: fuenf lang gehaltene Schichten plus Rauschen, alles durch das Transistor-Ladder.
    Jede Schicht hat ihren eigenen Tongenerator (DroneSources.h): zwei leicht verstimmte Oszillatoren,
    ein Schwarm aus sieben, oder eine Teiltonbank (Obertoene, Atem, Chor, Klangschale). Die Bewegung kommt von "Wanderern": weichen
    Zufallskurven mit Laufzeiten von einer halben bis zu mehreren Minuten. Weil keine zwei
    Wanderer gleich schnell laufen, wiederholt sich das Ergebnis praktisch nie.

    Statt der festen Stimmung kann das Thema einer Bach-Fuge laufen (BachFugues.h): die Schichten
    wechseln dann im Takt des Themas ihre Toene, als Akkorde, als Melodie oder beides.

    Dazu auf Wunsch eine binaurale Schwebung nach Lehrbuch: zwei reine Sinustoene, links
    Traeger - d/2, rechts Traeger + d/2, streng getrennt und gleich laut. Die Schwebung mit der
    Frequenz d entsteht erst im Kopf, deshalb nur ueber Kopfhoerer. Das Paar laeuft am Filter
    vorbei, damit es rein bleibt.

    Laeuft ohne gedrueckte Taste. Reines C++ ohne JUCE (siehe tests/drone_test.cpp).
*/
class DroneEngine
{
public:
    static constexpr int numLayers = 5;
    static constexpr int numMoods = 12;

    /** Intervalle der fuenf Schichten in Halbtoenen ueber dem Grundton. */
    static const std::array<int, numLayers>& mood (int index) noexcept
    {
        static const std::array<std::array<int, numLayers>, numMoods> table {{
            {{ -12, 0, 0, 12, 24 }},     // Grundton
            {{ -12, 0, 7, 12, 19 }},     // Quinte
            {{ -12, 0, 7, 15, 19 }},     // Moll
            {{ -12, 0, 7, 16, 19 }},     // Dur
            {{ -12, 0, 7, 14, 19 }},     // Sus2
            {{ -12, 0, 7, 17, 24 }},     // Sus4
            {{ -12, 0, 1, 7, 13 }},      // Dunkel (kleine Sekunde als Reibung)
            {{ -12, 0, 7, 10, 15 }},     // Moll 7
            {{ -12, 0, 7, 11, 16 }},     // Dur maj7
            {{ -12, 0, 7, 10, 16 }},     // Dominant 7
            {{ -12, 0, 6, 9, 15 }},      // Vermindert
            {{ -12, 0, 7, 14, 16 }},     // Dur add9
        }};
        return table[(size_t) (index < 0 ? 0 : (index >= numMoods ? numMoods - 1 : index))];
    }

    /**
        Traegerton des binauralen Paars: der Grundton, in die Oktave von 190 bis 380 Hz gelegt.
        Unter etwa 1000 Hz hoert man die Schwebung, am deutlichsten bei einigen hundert Hertz.
    */
    static double binauralCarrierHz (int rootMidi) noexcept
    {
        double f = 440.0 * std::pow (2.0, (double) (rootMidi - 69) / 12.0);
        while (f < 190.0)   f *= 2.0;
        while (f >= 380.0)  f *= 0.5;
        return f;
    }

    /** Name des Bands, in dem die Differenz liegt (Einteilung wie beim EEG). */
    static const char* binauralBand (float hz) noexcept
    {
        return hz < 0.5f ? "" : (hz < 4.0f ? "Delta" : (hz < 8.0f ? "Theta" : (hz < 13.0f ? "Alpha" : (hz < 30.0f ? "Beta" : "Gamma"))));
    }

    void prepare (double sampleRate, uint32_t seed = 0x9E3779B9u) noexcept
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        rng = seed ? seed : 1u;
        ensemble.prepare (rng ^ 0xB743D5E9u);
        textureSeed = rng ^ 0x6CB94E13u;
        if (textureSeed == 0) textureSeed = 1u;
        swell.start (5.7f, textureSeed);
        gust.start (1.3f, textureSeed);

        const float periods[numWanderers] = {
            37.0f, 41.0f, 47.0f, 59.0f, 67.0f,          // Pegel je Schicht
            53.0f, 61.0f, 71.0f, 79.0f, 97.0f,          // Tonhoehe je Schicht
            73.0f, 83.0f, 101.0f, 107.0f, 127.0f,       // Panorama je Schicht
            89.0f, 113.0f, 43.0f, 131.0f                // Cutoff, Resonanz, Rauschfarbe, Rauschpegel
        };
        for (int i = 0; i < numWanderers; ++i)
            wander[i].start (periods[i], rng);

        for (auto& l : layers)
        {
            l.a.setPhase (uniform());
            l.b.setPhase (uniform());
            l.gain = l.panL = l.panR = 0.0f;
            l.lpL = l.lpR = {};
            l.lpOn = false;
            l.thin = l.thinTarget = 1.0f;
            l.plainGain = 0.0f;
        }
        thinCoeff = (float) (1.0 - std::exp (-(double) controlInterval / (0.3 * sr)));
        thinEvery = (int) (0.010 * sr / (double) controlInterval + 0.5);
        if (thinEvery < 1) thinEvery = 1;
        thinCounter = 0;
        thinActive = thinDirty = false;
        thinDepthNow.store (0.0f, std::memory_order_relaxed);

        // die neuen Quellen ziehen ihren Zufall aus eigenen Generatoren, die klassische Quelle bleibt davon unberuehrt
        // Startwerte je Schicht aus einer Streufunktion, damit die Folgen nicht nur gegeneinander versetzt sind
        auto scramble = [] (uint32_t x) { x ^= x >> 16; x *= 0x85ebca6bu; x ^= x >> 13; x *= 0xc2b2ae35u; x ^= x >> 16; return x ? x : 1u; };
        uint32_t index = 0;
        for (auto& l : layers)
        {
            l.bank.prepare (scramble (rng + 0x9E3779B9u * ++index));
            l.swarm.prepare (scramble (rng + 0x9E3779B9u * ++index));
            l.source = -1;
        }
        noiseGain = 0.0f;
        target = Targets();
        for (auto& f : filter) f.reset();
        for (auto& s : svf) s = {};
        dc[0] = dc[1] = 0.0;
        dcCoeff  = 1.0 - std::exp (-6.283185307179586 * 12.0 / sr);
        smooth   = (float) (1.0 - std::exp (-1.0 / (0.050 * sr)));
        glide    = 1.0 - std::exp (-(double) controlInterval / (1.5 * sr));      // Grundtonwechsel ueber ca. 1,5 s
        legato   = 1.0 - std::exp (-(double) controlInterval / (0.025 * sr));    // Tonwechsel einer Schicht: gebunden, ohne Knacken
        fuguePos = 0.0;
        fugueChoice = 0;
        binPhase[0] = binPhase[1] = 0.0;
        binCarrier = -1.0;
        binDelta = 0.0;
        binGain = 0.0f;
        binGlide = 1.0 - std::exp (-(double) controlInterval / (0.2 * sr));
        fade = 0.0f;
        root = -1.0;
        cutoffOct[0] = cutoffOct[1] = -1.0;
        kNow = inNow = outNow = inOutNow = -1.0;
        satNow = 1.0;
        for (auto& f : filterIn) f.reset();
        dcIn[0] = dcIn[1] = 0.0;
        inputNow = inputGate = 0.0f;
        fresh = true;
        inputSat.fill (0.0f);
        lfoPhase = 0.0;
        airSum = 0.0;
        airFollow = 0.0f;
        airUp   = (float) (1.0 - std::exp (-(double) controlInterval / (0.5 * sr)));
        airDown = (float) (1.0 - std::exp (-(double) controlInterval / (2.5 * sr)));
        airFast = (float) (1.0 - std::exp (-(double) controlInterval / (0.3 * sr)));
        counter = 0;
    }

    bool isSilent() const noexcept      { return fade <= 0.0f; }

    ~DroneEngine()
    {
        delete userCurrent;
        delete userIncoming.exchange (nullptr);
        delete userRetired.exchange (nullptr);
    }

    /** Eigene Fuge aus einer MIDI-Datei, vom Lader aufgerufen (nie vom Audio-Thread, immer nur ein Lader zur Zeit).
        Die Fuge gehoert danach dem Drone. Eine leere Fuge entfernt die bisherige. Uebergeben wird ohne Sperre:
        der Audio-Thread holt die neue ab und legt die alte zurueck, geloescht wird nur hier und im Destruktor. */
    void offerUserFugue (bach::UserFugue* next) noexcept
    {
        delete userIncoming.exchange (next, std::memory_order_acq_rel);     // eine noch nicht abgeholte wird ersetzt
        delete userRetired.exchange (nullptr, std::memory_order_acq_rel);
    }

    /** Addiert den Drone auf die beiden Kanaele.

        Mit inL und inR (und p.inputGain > 0) arbeitet der Drone zusaetzlich als Effekt: der Eingang laeuft durch ein
        zweites Ladder-Paar, das Cutoff (samt Filterbewegung und Breite), Resonanz, Drive, Abgriff und Bass-Kompensation
        mit dem Drone teilt, und kommt hinter dem Filter dazu. Das geht auch bei ausgeschaltetem Drone: dann schweigen
        die Schichten, die Bewegung des Filters laeuft weiter. Kleines Signal, Resonanz 0, Drive 0 dB, Filter offen:
        Verstaerkung 1. Die Eingaenge duerfen nicht dieselben Puffer sein wie left und right. */
    void process (float* left, float* right, int numSamples, const DroneParams& p,
                  const float* inL = nullptr, const float* inR = nullptr) noexcept
    {
        // neue eigene Fuge abholen, sobald der Platz fuer die alte frei ist
        if (userRetired.load (std::memory_order_acquire) == nullptr)
            if (auto* next = userIncoming.exchange (nullptr, std::memory_order_acq_rel))
            {
                userRetired.store (userCurrent, std::memory_order_release);
                userCurrent = next;
                userView = next->view();
                if (fugueChoice == bach::userChoice)
                    fuguePos = 0.0;
            }

        const bool hasInput = inL != nullptr && inR != nullptr;
        const float inputTarget = hasInput ? clamp (p.inputGain, 0.0f, 16.0f) : 0.0f;
        if (fresh)
        {
            // erster Block nach der Vorbereitung: Eingang ohne Anlauf, sonst fehlt einer Aufnahme der erste Anschlag
            inputNow = inputTarget;
            inputGate = inputTarget > 0.0f ? 1.0f : 0.0f;
            fresh = false;
        }
        const bool inputRuns = hasInput && (inputTarget > 0.0f || inputGate > 1.0e-5f);
        if (! inputRuns && (inputNow != 0.0f || inputGate != 0.0f))
        {
            inputNow = inputGate = 0.0f;    // Eingang ist ausgeblendet oder weg: beim naechsten Mal sauber beginnen
            inputSat.fill (0.0f);
            for (auto& f : filterIn) f.reset();
            dcIn[0] = dcIn[1] = 0.0;
        }

        if (! p.on && fade <= 0.0f && ! inputRuns)
        {
            for (auto& m : layerNow) m.store (0.0f, std::memory_order_relaxed);
            fugueNoteNow.store (0, std::memory_order_relaxed);
            cutoffNow.store (0.0f, std::memory_order_relaxed);
            thinRest();                     // nichts klingt: keine Absenkung bleibt fuer den naechsten Start stehen
            fuguePos = 0.0;                 // beim naechsten Einschalten beginnt das Thema von vorn
            airFollow *= (float) std::exp (-(double) numSamples / (0.3 * sr));
            if (airFollow < 1.0e-7f) airFollow = 0.0f;
            airSum = 0.0;
            return;
        }

        const float fadeStep = (float) (1.0 / (4.0 * sr));          // 4 s ein- und ausblenden

        // Resonanz, Drive und Pegel laufen geglaettet auf ihre Zielwerte (Preset-Wechsel ohne Sprung)
        // die groesste Rueckkopplung haengt an der Saettigung: linear bleibt sie weit unter der Selbstoszillation
        const double satTarget = (double) clamp (p.saturation, 0.0f, 1.0f);
        const double kTarget = LadderFilter::maxFeedback (satTarget) * (double) clamp (p.resonance * (1.0f + 0.25f * p.move * target.res), 0.0f, 1.0f);
        const double resFraction = kTarget / LadderFilter::maxFeedback (satTarget);      // Resonanz samt Bewegung, 0..1
        const double inTarget = 0.50 * (double) p.driveGain * (1.0 + (double) p.bassComp * kTarget);
        const double outTarget = 3.0 * (double) p.levelGain / std::sqrt ((double) (p.driveGain > 1.0f ? p.driveGain : 1.0f));
        const double inOutTarget = 2.0 / std::sqrt ((double) (p.driveGain > 1.0f ? p.driveGain : 1.0f));     // Eingang: 0,5 hinein, 2 heraus
        if (kNow < 0.0)
        {
            kNow = kTarget;  inNow = inTarget;  outNow = outTarget;  inOutNow = inOutTarget;
            satNow = satTarget;
            satCoupled = false;
            bassNow = (double) p.bassComp;
            for (auto& f : filter)   f.setSaturation (satNow);
            for (auto& f : filterIn) f.setSaturation (satNow);
            slopeNow = slopeOld = p.slope;  slopeMix = 1.0f;
        }
        if (p.slope != slopeNow && slopeMix >= 1.0f)
        {
            slopeOld = slopeNow;  slopeNow = p.slope;  slopeMix = 0.0f;         // Abgriff wechseln: ueberblenden
        }
        const float slopeStep = (float) (1.0 / (0.06 * sr));

        for (auto& f : filter)
            f.setIterations (p.iterations);
        for (auto& f : filterIn)
            f.setIterations (p.iterations);

        // ohne laufenden Drone (nur Eingang) schweigen die Schichten, das Filter des Drones ruht
        const bool voices = p.on || fade > 0.0f;
        sounding = voices;
        const double lfoDepth = (double) clamp (p.inputLfoOct, 0.0f, 6.0f);
        const double lfoInc = (double) clamp (p.inputLfoHz, 0.0f, 100.0f) / sr;

        for (int i = 0; i < numSamples; ++i)
        {
            if (counter <= 0)
            {
                // Pegel der Schichten hinter dem Filter, fuer die Luft-Schicht: steigt in 0,5 s, faellt in 2,5 s
                const float now = (float) std::sqrt (airSum / (2.0 * (double) controlInterval));
                airSum = 0.0;
                // Ist der Drone aus (nur der Eingang laeuft noch), faellt er schnell: die Luft haengt allein am Drone
                airFollow += (now > airFollow ? airUp : (voices ? airDown : airFast)) * (now - airFollow);
                if (! voices && airFollow < 1.0e-7f)
                    airFollow = 0.0f;

                control (p);
                counter = controlInterval;
            }
            --counter;

            fade = clamp (fade + (p.on ? fadeStep : -fadeStep), 0.0f, 1.0f);

            // Schichten
            float l = 0.0f, r = 0.0f;
            if (voices)
            for (auto& layer : layers)
            {
                layer.gain += smooth * (layer.gainTarget - layer.gain);
                layer.panL += smooth * (layer.panLTarget - layer.panL);
                layer.panR += smooth * (layer.panRTarget - layer.panR);

                if (layer.source == drone::classic)
                {
                    const float a = layer.a.next (layer.wave) * layer.gain;
                    const float b = layer.b.next (layer.wave) * layer.gain;
                    if (layer.lpOn)
                    {
                        l += layer.lpL.lowpass (layer.panL * (a + layer.cross * b), layer.lpG, 0.7071f);
                        r += layer.lpR.lowpass (layer.panR * (b + layer.cross * a), layer.lpG, 0.7071f);
                    }
                    else
                    {
                        l += layer.panL * (a + layer.cross * b);
                        r += layer.panR * (b + layer.cross * a);
                    }
                }
                else
                {
                    // Schwarm und Teiltonbank verteilen ihre Stimmen selbst im Panorama
                    float voiceL = 0.0f, voiceR = 0.0f;
                    if (layer.source == drone::swarm)
                        layer.swarm.render (voiceL, voiceR, layer.wave);
                    else
                        layer.bank.render (voiceL, voiceR);
                    if (layer.lpOn && layer.source == drone::swarm)
                    {
                        voiceL = layer.lpL.lowpass (voiceL, layer.lpG, 0.7071f);
                        voiceR = layer.lpR.lowpass (voiceR, layer.lpG, 0.7071f);
                    }
                    l += layer.gain * voiceL;
                    r += layer.gain * voiceR;
                }
            }

            // Rauschschicht durch einen Bandpass
            if (voices)
            {
                noiseGain += smooth * (target.noiseGain - noiseGain);
                l += noiseGain * svf[0].bandpass (white(), svfG, 0.7f);
                r += noiseGain * svf[1].bandpass (white(), svfG, 0.7f);
            }

            if (satNow != satTarget)
            {
                if (! satCoupled)
                {
                    // Die Saettigung bewegt sich zum ersten Mal: von jetzt an haengt die Rueckkopplung an der laufenden
                    // Saettigung und an einem eigens geglaetteten Anteil der Resonanz (siehe unten). Der Anteil beginnt
                    // so, dass die Rueckkopplung ohne Sprung weiterlaeuft.
                    satCoupled = true;
                    resNow = kNow / LadderFilter::maxFeedback (satNow);
                    bassNow = (double) p.bassComp;      // im ersten Moment ist der Ausgleich unten 1, gleich mit welchem Wert
                }
                // Saettigung und Rueckkopplung laufen gemeinsam auf ihr Ziel (dieselbe Glaettung), am Ende genau auf den Wert
                // Einrasten erst ganz am Ziel. Nahe null ist die Kennlinie tanh(sqrt(s) v) / sqrt(s) bei grossem Pegel noch
                // krumm (bei s = 1e-5 und Pegel 400 steht die Steigung bei 0,64): ein Sprung von dort auf linear war ein
                // lauter Impuls, eine halbe Sekunde nach dem Zudrehen (Befund P0 von Codex am 14.12.2026).
                // Aufwaerts laeuft sie aus der Naehe von null flach an (LadderFilter::saturationStep).
                satNow = LadderFilter::saturationStep (satNow, satTarget, (double) smooth);
                for (auto& f : filter)   f.setSaturation (satNow);
                for (auto& f : filterIn) f.setSaturation (satNow);
            }
            kNow   += (double) smooth * (kTarget - kNow);
            inNow  += (double) smooth * (inTarget - inNow);
            outNow += (double) smooth * (outTarget - outNow);
            inOutNow += (double) smooth * (inOutTarget - inOutNow);
            slopeMix = slopeMix + slopeStep < 1.0f ? slopeMix + slopeStep : 1.0f;
            double k = kNow, inGain = inNow;
            if (satCoupled)
            {
                // Sobald die Saettigung einmal bewegt wurde, gilt dauerhaft: Rueckkopplung = groesste Rueckkopplung bei
                // der laufenden Saettigung mal geglaetteter Anteil der Resonanz. So laeuft die Rueckkopplung der
                // Saettigung nie voraus (beim flachen Anlauf waere das Filter sonst kurz fast linear mit k ueber 4), und
                // weder ein Sprung der Resonanz noch ein Richtungswechsel der Saettigung kommt als Sprung am Filter an
                // (Befunde von Codex am 14.12.2026: Spitzen bis 2,0 bei eingeschwungenen 0,007). Die Bass-Kompensation
                // im Eingangspegel folgt derselben Rueckkopplung. Wer die Saettigung nie anfasst, bleibt auf dem alten
                // Rechenweg (bitgenau wie vor dem Umbau).
                // Auch die Bass-Kompensation laeuft hier geglaettet: solange live und kNow auseinanderliegen, kaeme ein
                // Sprung des Reglers sonst als Sprung des Eingangspegels an (dritte Nachpruefung: Spitze bis 0,66).
                resNow += (double) smooth * (resFraction - resNow);
                bassNow += (double) smooth * ((double) p.bassComp - bassNow);
                const double live = LadderFilter::maxFeedback (satNow) * resNow;
                inGain *= (1.0 + bassNow * live) / (1.0 + bassNow * k);
                k = live;
            }
            const float outGain = (float) outNow;

            // Eingang: Pegel geglaettet (auch das Ein- und Ausschalten), dazu der LFO auf seinem Cutoff
            double lfo = 0.0;
            if (inputRuns)
            {
                inputNow += smooth * (inputTarget - inputNow);
                // Ausgang des Eingangsfilters: blendet beim Ausschalten mit aus (auch eine Selbstoszillation), dann erst wird geleert
                inputGate += smooth * ((inputTarget > 0.0f ? 1.0f : 0.0f) - inputGate);
                if (lfoDepth > 0.0)
                {
                    lfo = lfoDepth * std::sin (6.283185307179586 * lfoPhase);
                    lfoPhase += lfoInc;
                    if (lfoPhase >= 1.0) lfoPhase -= 1.0;
                }
            }

            // Ladder, links und rechts mit leicht versetztem Cutoff
            float out[2] = { l, r };
            for (int c = 0; c < 2; ++c)
            {
                cutoffOct[c] = cutoffOct[c] < 0.0 ? target.cutoffOct[c]
                                                  : cutoffOct[c] + (double) smooth * (target.cutoffOct[c] - cutoffOct[c]);
                const double g = LadderFilter::coefficient (std::exp2 (cutoffOct[c]), sr);
                if (voices)
                {
                    filter[c].process (inGain * (double) out[c], g, k);

                    const double raw = slopeMix >= 1.0f ? filter[c].stage (slopeNow)
                                                        : (double) slopeMix * filter[c].stage (slopeNow) + (double) (1.0f - slopeMix) * filter[c].stage (slopeOld);
                    dc[c] += dcCoeff * (raw - dc[c]);
                    out[c] = (float) (raw - dc[c]) * outGain * fade * fade;
                    airSum += (double) out[c] * (double) out[c];
                }

                if (inputRuns)
                {
                    const float x = (c == 0 ? inL[i] : inR[i]) * inputNow;
                    const double gIn = lfoDepth > 0.0 ? LadderFilter::coefficient (std::exp2 (cutoffOct[c] + lfo), sr) : g;
                    filterIn[c].process (inGain * (double) x, gIn, k);

                    const double raw = slopeMix >= 1.0f ? filterIn[c].stage (slopeNow)
                                                        : (double) slopeMix * filterIn[c].stage (slopeNow) + (double) (1.0f - slopeMix) * filterIn[c].stage (slopeOld);
                    dcIn[c] += dcCoeff * (raw - dcIn[c]);
                    out[c] += (float) ((raw - dcIn[c]) * inOutNow) * inputGate;

                    // Aussteuerung der Stufen fuer die Anzeige, im Steuertakt (faellt wie bei den Stimmen)
                    if (c == 0 && counter == controlInterval - 1)
                        for (size_t s = 0; s < 4; ++s)
                        {
                            const float now = (float) filterIn[0].saturation ((int) s);
                            inputSat[s] = now > inputSat[s] * 0.968f ? now : inputSat[s] * 0.968f;
                        }
                }
            }

            // binaurales Sinuspaar: links der tiefere, rechts der hoehere Ton, nichts davon im anderen Kanal
            binGain += smooth * (target.binGain - binGain);
            if (voices && binGain > 1.0e-6f)
                for (int c = 0; c < 2; ++c)
                {
                    binPhase[c] += binInc[c];
                    if (binPhase[c] >= 1.0) binPhase[c] -= 1.0;
                    out[c] += binGain * fade * fade * (float) std::sin (6.283185307179586 * binPhase[c]);
                }

            left[i]  += out[0];
            right[i] += out[1];
        }

        cutoffNow.store ((float) std::exp2 (0.5 * (cutoffOct[0] + cutoffOct[1])), std::memory_order_relaxed);
        if (! voices)
        {
            // nur der Eingang laeuft: keine Schicht klingt, das Thema beginnt beim Einschalten von vorn
            for (auto& m : layerNow) m.store (0.0f, std::memory_order_relaxed);
            fugueNoteNow.store (0, std::memory_order_relaxed);
            fuguePos = 0.0;
        }
    }

    /** Leert das Filter des Effekt-Eingangs (fremdes Audio, auch eine Selbstoszillation) und uebernimmt den Pegel beim
        naechsten Block ohne Anlauf. Nur im Audio-Thread. Der Drone selbst laeuft unberuehrt weiter. */
    void flushInput() noexcept
    {
        for (auto& f : filterIn) f.reset();
        dcIn[0] = dcIn[1] = 0.0;
        inputSat.fill (0.0f);
        fresh = true;
    }

    // --- fuer die Luft-Schicht (nur im Audio-Thread lesen) ---
    float airDrive() const noexcept     { return airFollow; }                                                   // Pegel der Schichten (RMS, geglaettet)
    double airBaseHz() const noexcept   { return root < 0.0 ? 0.0 : 440.0 * std::pow (2.0, (root - 69.0) / 12.0); }  // Grundton (Schicht Grund)

    // --- Anzeige ---
    std::array<std::atomic<float>, numLayers> layerNow {};     // aktueller Pegel je Schicht, 0..1
    std::atomic<float> cutoffNow { 0.0f };                     // aktueller Cutoff in Hz (0 = Drone aus)
    std::array<std::atomic<int>, numLayers> intervalNow {};    // aktueller Ton je Schicht in Halbtoenen ueber dem Grundton
    std::atomic<int> fugueNoteNow { 0 };                       // laufender Ton des Fugenthemas ab 1 (0 = keine Fuge)
    std::array<float, 4> inputSat { 0.0f, 0.0f, 0.0f, 0.0f };  // Effekt: Aussteuerung der Stufen im Filter des Eingangs (nur Audio-Thread)
    /** Fuer Tests: Absenkung der ganzen Schicht durch das Entflechten als Faktor (1 = keine). Nur im Audio-Thread. */
    float layerThin (int i) const noexcept      { return layers[(size_t) i].thin; }
    std::atomic<float> thinDepthNow { 0.0f };                  // Entflechten: groesste Absenkung, die gerade angestrebt wird, in dB (0 = keine)

private:
    static constexpr int numWanderers = 19;
    static constexpr int controlInterval = 64;

    static float clamp (float v, float lo, float hi) noexcept   { return v < lo ? lo : (v > hi ? hi : v); }

    static uint32_t step (uint32_t& s) noexcept     { return drone::xorshift (s); }
    float uniform() noexcept     { return (float) (step (rng) >> 8) * (1.0f / 16777216.0f); }
    float white() noexcept       { return uniform() * 2.0f - 1.0f; }

    using Wanderer = drone::Wanderer;

    /** Einfacher zustandsvariabler Filter (TPT), hier nur als Bandpass genutzt. */
    struct Svf
    {
        float bandpass (float x, float g, float damping) noexcept
        {
            const float hp = (x - (2.0f * damping + g) * s1 - s2) / (1.0f + 2.0f * damping * g + g * g);
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            const float lp = g * bp + s2;
            s2 = g * bp + lp;
            return bp;
        }
        float lowpass (float x, float g, float damping) noexcept
        {
            const float hp = (x - (2.0f * damping + g) * s1 - s2) / (1.0f + 2.0f * damping * g + g * g);
            const float bp = g * hp + s1;
            s1 = g * hp + bp;
            const float lp = g * bp + s2;
            s2 = g * bp + lp;
            return lp;
        }
        float s1 = 0.0f, s2 = 0.0f;
    };

    struct Layer
    {
        Oscillator a, b;
        drone::Swarm swarm;
        drone::PartialBank bank;
        int source = -1;                        // drone::Source, -1 = noch nicht gesetzt
        int wave = 0;                           // Welle fuer Klassisch und Schwarm
        float gain = 0.0f, gainTarget = 0.0f, cross = 0.3f;
        float panL = 0.0f, panR = 0.0f, panLTarget = 0.7f, panRTarget = 0.7f;
        Svf lpL, lpR;                           // Glaette: Tiefpass der Schicht, an ihre Tonhoehe gebunden (Klassisch und Schwarm)
        float lpG = 1.0f;
        bool lpOn = false;
        // Entflechten: Pegel ohne Absenkung, Mittenfrequenz, Ecke der Glaette, Absenkung der ganzen Schicht (Klassisch, Schwarm)
        float plainGain = 0.0f, hz = 0.0f, lpHz = 0.0f, thin = 1.0f, thinTarget = 1.0f;
    };

    /** Eine Linie fuer die Paarsuche des Entflechtens. */
    struct ThinLine
    {
        float hz = 0.0f, amp = 0.0f;    // Pegel hinter dem Filter (Kleinsignal), bei einem Schalenpaar der gemeinsame
        float maxDb = 0.0f;             // groesste Absenkung bei Entflechten 100 %, 0 = geschuetzt oder nur Hindernis
        float order = 1.0f;             // Ordnung des Teiltons in seiner Schicht
        int layer = -1, partial = -1;   // partial -1: Harmonische von Klassisch oder Schwarm, layer -1: binaurales Paar
        bool counts = true;             // zaehlt als Hindernis (die zweite Linie eines Schalenpaars nicht noch einmal)
        bool first = false;             // Grundton seiner Schicht
    };
    static constexpr int maxThinLines = numLayers * 16 + 2;

    /** Groesste Absenkung des Grundtons einer oberen Schicht (Mitte, Hoch, Spitze) in dB. Codex riet zu 4 dB. */
   #ifndef FILTERLABOR_THIN_FUNDAMENTAL_DB
    #define FILTERLABOR_THIN_FUNDAMENTAL_DB 4.0f
   #endif
    static constexpr float thinFundamentalDb = FILTERLABOR_THIN_FUNDAMENTAL_DB;

    /** Kleinsignal-Verstaerkung des Ladders am Abgriff pole (0..3) bei der Frequenz hz. */
    static float ladderGain (double hz, double cutoffHz, double k, int pole) noexcept
    {
        // nahe der Selbstoszillation (k = 4 bei hz = cutoffHz) ginge der Nenner gegen null: eine einzige Linie wuerde dann
        // alle anderen unter die Pegelschwelle der Suche druecken. Dieselbe Grenze wie in der Anzeige des Frequenzgangs.
        if (k > 3.9) k = 3.9;
        const double x = hz / cutoffHz, x2 = x * x;
        const double re = 1.0 - 6.0 * x2 + x2 * x2 + k, im = 4.0 * x - 4.0 * x * x2;
        const double den = std::sqrt (re * re + im * im);
        return (float) (std::pow (1.0 + x2, 0.5 * (double) (3 - pole)) / (den > 1.0e-3 ? den : 1.0e-3));
    }

    /**
        Entflechten: sucht Linien verschiedener Schichten, die im selben Band des Gehoers liegen und mit 20 bis 300 Hz
        gegeneinander schweben, und stellt fuer die schwaechere eine Absenkung. Laeuft etwa alle 10 ms im Steuertakt.

        Linien: die Teiltoene der Teiltonbank (absenkbar), von Klassisch und Schwarm die ersten 16 Harmonischen der
        Welle (nur der Grundton ist absenkbar, und zwar als Pegel der ganzen Schicht um hoechstens 4 dB), dazu das
        binaurale Paar als Hindernis. Alle Pegel gelten hinter dem Filter (Kleinsignal mit Cutoff, Abgriff und
        Rueckkopplung von jetzt). Linien, die mehr als 45 dB unter der staerksten liegen, zaehlen nicht.

        Je Paar aus Linie a und Linie b einer anderen Schicht mit Abstand d:
          g  Glocke ueber dem Abstand: Gipfel bei 70 Hz, Breite 0,9 Oktaven, null unter 20 und ueber 300 Hz
          h  Gehoerband: voll bis 0,75 ERB, weich auf null bei 2 ERB
          q  wen es trifft: sind beide absenkbar, gibt bei gleichem Pegel der hoehere Teilton ganz nach (bei gleicher
             Ordnung die hoehere Frequenz), der andere bleibt. Ist der nachgebende lauter, verschiebt sich die Last
             ueber 16 dB zum anderen. Beide je zur Haelfte abzusenken (der erste Entwurf) liess die Schwebung so tief
             wie vorher: gemessen am Zweiklang E und Fis stieg die Rauheit von 26 auf 28 %, bei 2 dB weniger Pegel.
             Ist b nur Hindernis, zaehlt b voll, wenn es mindestens so laut ist wie a, und gar nicht unter 40 % von a
        Konflikt C = Summe g h q, bei 1 gekappt. Absenkung = Entflechten * groesste Absenkung * C in dB.
        Groesste Absenkung: Grundton von Sub und Grund 0 dB, Grundton der oberen Schichten 4 dB, Grundton der Schicht
        mit dem Fugenthema 0 dB, deren Obertoene 6 dB, alle uebrigen Teiltoene 12 dB.
        (Formen und Zahlen nach dem Rat von Codex, docs/codex-umbauten-2026-12-14.md.)
    */
    void thinSearch (float amount, int themeLayer) noexcept
    {
        std::array<ThinLine, maxThinLines> lines;
        int n = 0;

        // Cutoff und Rueckkopplung, wie sie gerade laufen (beide geglaettet), nicht ihre Ziele
        const double fc = cutoffOct[0] < 0.0 ? std::exp2 (0.5 * (target.cutoffOct[0] + target.cutoffOct[1]))
                                             : std::exp2 (0.5 * (cutoffOct[0] + cutoffOct[1]));
        // (nach einer Bewegung der Saettigung die Werte, die das Filter wirklich bekommt, siehe process)
        const double kSmooth = kNow > 0.0 ? kNow : 0.0;
        const double k = satCoupled ? LadderFilter::maxFeedback (satNow) * resNow : kSmooth;
        const float chain = (float) (inNow * outNow * (1.0 + bassNow * k) / (1.0 + bassNow * kSmooth));

        for (int i = 0; i < numLayers; ++i)
        {
            auto& layer = layers[(size_t) i];
            layer.thinTarget = 1.0f;
            if (layer.source >= drone::overtones)
                layer.bank.releaseThin();
            if (layer.source < 0 || layer.plainGain < 1.0e-5f)
                continue;

            const bool low = i < 2, theme = i == themeLayer;
            if (layer.source >= drone::overtones)
            {
                const int count = layer.bank.lineCount();
                int pairFirst = -1;
                for (int j = 0; j < count && n < maxThinLines; ++j)
                {
                    const double hz = layer.bank.lineHz (j);
                    const float level = layer.bank.lineLevel (j) * layer.plainGain;
                    const bool second = layer.source == drone::bowl && (j & 1);
                    if (! second)
                        pairFirst = -1;
                    if (level <= 0.0f || hz < 20.0)
                        continue;

                    auto& t = lines[(size_t) n];
                    t = ThinLine();
                    t.hz = (float) hz;
                    t.amp = level * chain * ladderGain (hz, fc, k, slopeNow);
                    t.layer = i;
                    t.partial = j;
                    t.order = layer.bank.lineOrder (j);
                    t.first = t.order == 1.0f;
                    t.maxDb = t.first ? ((low || theme) ? 0.0f : thinFundamentalDb) : (theme ? 6.0f : 12.0f);
                    if (second && pairFirst >= 0)
                    {
                        // die beiden Linien einer Mode zaehlen gemeinsam, als Hindernis nur einmal
                        auto& partner = lines[(size_t) pairFirst];
                        const float both = std::sqrt (partner.amp * partner.amp + t.amp * t.amp);
                        partner.amp = t.amp = both;
                        t.counts = false;
                    }
                    else if (! second)
                    {
                        pairFirst = n;
                    }
                    ++n;
                }
            }
            else
            {
                // Klassisch: zwei Oszillatoren, ueber Kreuz gemischt. Schwarm: sieben Stimmen. Je Harmonische eine Linie.
                const float voices = layer.source == drone::swarm ? drone::Swarm::sumLevel : std::sqrt (1.0f + layer.cross * layer.cross);
                for (int h = 1; h <= 16 && n < maxThinLines; ++h)
                {
                    float wave = 0.0f;
                    switch (layer.wave)
                    {
                        case Oscillator::saw:       wave = 0.63662f / (float) h; break;
                        case Oscillator::square:    wave = (h & 1) ? 1.27324f / (float) h : 0.0f; break;
                        case Oscillator::triangle:  wave = (h & 1) ? 0.810569f / (float) (h * h) : 0.0f; break;
                        default:                    wave = h == 1 ? 1.0f : 0.0f; break;
                    }
                    const double hz = (double) layer.hz * (double) h;
                    if (hz > 16000.0)
                        break;
                    if (wave <= 0.0f || hz < 20.0)
                        continue;
                    float level = wave * voices * layer.plainGain;
                    if (layer.lpOn && layer.lpHz > 0.0f)
                    {
                        const float q = (float) hz / layer.lpHz;
                        level /= std::sqrt (1.0f + q * q * q * q);
                    }

                    auto& t = lines[(size_t) n++];
                    t = ThinLine();
                    t.hz = (float) hz;
                    t.amp = level * chain * ladderGain (hz, fc, k, slopeNow);
                    t.layer = i;
                    t.order = (float) h;
                    t.first = h == 1;
                    t.maxDb = (h == 1 && ! low && ! theme) ? thinFundamentalDb : 0.0f;
                }
            }
        }

        // binaurales Paar: laeuft am Filter vorbei, je Ohr eine Linie. Die Linien der Schichten sind ueber beide Kanaele
        // summiert, deshalb der Faktor Wurzel 2.
        if (target.binGain > 1.0e-6f)
            for (int c = 0; c < 2 && n < maxThinLines; ++c)
            {
                auto& t = lines[(size_t) n++];
                t = ThinLine();
                t.hz = (float) (binInc[c] * sr);
                t.amp = 1.41421356f * target.binGain;
            }

        float strongest = 0.0f;
        bool any = false;
        for (int a = 0; a < n; ++a)
        {
            strongest = lines[(size_t) a].amp > strongest ? lines[(size_t) a].amp : strongest;
            any = any || lines[(size_t) a].maxDb > 0.0f;
        }
        float deepest = 0.0f;
        if (any && strongest > 0.0f)
        {
            const float floorLevel = 0.00562f * strongest;         // 45 dB unter der staerksten Linie
            for (int a = 0; a < n; ++a)
            {
                const auto& la = lines[(size_t) a];
                if (la.maxDb <= 0.0f || la.amp < floorLevel)
                    continue;

                float conflict = 0.0f;
                for (int b = 0; b < n && conflict < 1.0f; ++b)
                {
                    const auto& lb = lines[(size_t) b];
                    if (lb.layer == la.layer || ! lb.counts || lb.amp < floorLevel)
                        continue;
                    const float d = std::fabs (la.hz - lb.hz);
                    if (d < 20.0f || d > 300.0f)
                        continue;
                    const float erb = 24.7f * (0.00437f * 0.5f * (la.hz + lb.hz) + 1.0f);
                    const float e = d / erb;
                    if (e >= 2.0f)
                        continue;
                    const float s = (2.0f - e) * 0.8f;
                    const float h = e <= 0.75f ? 1.0f : s * s * (3.0f - 2.0f * s);
                    const float oct = std::log2 (d * (1.0f / 70.0f)) * (1.0f / 0.9f);
                    const float g = std::exp (-0.5f * oct * oct);

                    float q;
                    if (lb.maxDb > 0.0f)
                    {
                        // eine von beiden gibt nach, nicht beide halb: der hoehere Teilton, bei gleicher Ordnung die hoehere Stimme
                        const bool yields = la.order != lb.order ? la.order > lb.order : la.hz > lb.hz;
                        q = clamp ((yields ? 1.0f : 0.0f) + 1.25f * std::log10 (lb.amp / la.amp), 0.0f, 1.0f);      // 20 log10 / 16
                    }
                    else
                    {
                        const float ratio = lb.amp / la.amp;
                        q = ratio >= 1.0f ? 1.0f : (ratio <= 0.4f ? 0.0f : (ratio - 0.4f) * (1.0f / 0.6f));
                    }
                    // das binaurale Paar: jedes Ohr hoert nur eine der beiden Linien, jede zaehlt deshalb zur Haelfte
                    conflict += lb.layer < 0 ? 0.5f * g * h * q : g * h * q;
                }
                if (conflict <= 0.0f)
                    continue;

                const float db = amount * la.maxDb * (conflict < 1.0f ? conflict : 1.0f);
                const float gain = std::pow (10.0f, -0.05f * db);
                deepest = db > deepest ? db : deepest;
                if (la.partial >= 0)
                    layers[(size_t) la.layer].bank.setThin (la.partial, gain);
                else
                    layers[(size_t) la.layer].thinTarget = gain;
            }
        }
        thinDepthNow.store (deepest, std::memory_order_relaxed);
    }

    // Steuerrate: Wanderer weiterdrehen und Zielwerte berechnen
    void control (const DroneParams& p) noexcept
    {
        const float m = clamp (p.move, 0.0f, 1.0f);
        const float seconds = (float) ((double) controlInterval / sr) * (0.15f + 2.6f * m * m) * clamp (p.tempo, 0.05f, 8.0f);
        float w[numWanderers];
        for (int i = 0; i < numWanderers; ++i)
            w[i] = wander[i].advance (seconds, rng);

        // Grundton gleitet beim Wechsel
        const double rootTarget = (double) p.rootMidi;
        const bool first = root < 0.0;
        root = first ? rootTarget : root + glide * (rootTarget - root);

        // Toene der Schichten: aus der Stimmung oder aus der gewaehlten Fuge
        auto intervals = mood (p.mood);
        int fugueNote = 0;
        if (p.fugue != fugueChoice)
        {
            fugueChoice = p.fugue;
            fuguePos = 0.0;
        }
        const bach::Fugue* f = bach::fugue (p.fugue);
        if (p.fugue == bach::userChoice && userCurrent != nullptr && ! userCurrent->empty())
            f = &userView;
        if (f != nullptr)
        {
            intervals = bach::voicing (*f, fuguePos, p.fugueMode, intervals);
            fugueNote = 1 + bach::noteAt (*f, fuguePos);

            // Echtzeit: das Thema haengt nicht an Bewegung und Tempo der Wanderer
            fuguePos += (double) controlInterval / sr * (double) f->total / (double) clamp (p.fugueCycle, 2.0f, 3600.0f);
            while (fuguePos >= (double) f->total)
                fuguePos -= (double) f->total;
        }
        fugueNoteNow.store (fugueNote, std::memory_order_relaxed);

        const float depth = 0.15f + 0.75f * m;
        // mehr Bewegung senkt die Schichten im Mittel staerker ab: ausgleichen, damit der Regler nicht nebenbei leiser macht
        // (gemessen ohne Ausgleich: 4 dB weniger von 0 auf 100 %). Bezug ist die Mitte des Reglers.
        const float levelComp = (1.0f - 0.5f * 0.525f) / (1.0f - 0.5f * depth);
        const float beat = clamp (p.beat, 0.0f, 4.0f);
        const float detune[numLayers] = { 3.0f, 5.0f, 6.0f, 7.0f, 9.0f };       // Cent zwischen den beiden Oszillatoren bei Schwebung 1
        // der Bass bleibt in der Mitte und in beiden Kanaelen gleich, die Breite gilt fuer die oberen Schichten
        const float widthShare[numLayers] = { 0.0f, 0.3f, 0.85f, 1.0f, 1.0f };

        drone::SourceControl sc;
        sc.sampleRate = sr;
        sc.realSeconds = (float) ((double) controlInterval / sr);
        const bool noBed = p.layer[0] + p.layer[1] + p.layer[2] < 0.001f;
        ensemble.advance (p.ensemble, sounding ? (double) controlInterval / sr : 0.0,
                          p.mood, f != nullptr || noBed, intervals);
        sc.wanderSeconds = seconds;
        sc.depth = m;
        sc.beat = beat;
        sc.interval = controlInterval;
        sc.smooth = clamp (p.smooth, 0.0f, 1.0f);
        sc.detune = clamp (p.detune, 0.0f, 1.0f);
        sc.fading = p.fading < 0.0f ? -1.0f : clamp (p.fading, 0.0f, 3.0f);
        sc.thinCoeff = thinCoeff;
        // nur solange der Drone klingt (samt Ausblenden): laeuft allein der Effekt-Eingang, schweigen die Schichten
        const float thinAmount = sounding ? clamp (p.thin, 0.0f, 1.0f) : 0.0f;
        const int lift = p.lift < 0 ? 0 : (p.lift > 2 ? 2 : p.lift);

        for (int i = 0; i < numLayers; ++i)
        {
            auto& layer = layers[(size_t) i];

            const float level = clamp (p.layer[(size_t) i], 0.0f, 1.0f) * (1.0f - depth * (0.5f + 0.5f * w[i]))
                              * ensemble.level[(size_t) i];
            layer.gainTarget = level * 0.5f * levelComp;
            layerNow[(size_t) i].store (level, std::memory_order_relaxed);

            // Entflechten: Klassisch und Schwarm geben als ganze Schicht nach (hoechstens 4 dB), geglaettet
            layer.plainGain = layer.gainTarget;
            if (layer.thin != layer.thinTarget)
                layer.thin = drone::approach (layer.thin, layer.thinTarget, thinCoeff);
            if (layer.thin != 1.0f)
                layer.gainTarget *= layer.thin;

            // Wechsel des Tongenerators: Schicht erst ausblenden, dann umschalten (kein Knacken)
            const int wanted = p.source[(size_t) i] < 0 ? 0 : (p.source[(size_t) i] >= drone::numSources ? drone::numSources - 1 : p.source[(size_t) i]);
            const bool waveChanged = p.wave != layer.wave && wanted <= drone::swarm;
            if (wanted != layer.source || waveChanged)
            {
                layer.gainTarget = 0.0f;
                if (layer.source < 0 || layer.gain < 1.0e-3f)
                {
                    if (wanted != layer.source && wanted >= drone::overtones)
                        layer.bank.setSource (wanted);
                    layer.source = wanted;
                    layer.wave = p.wave;
                    // die Absenkung galt dem alten Klang: der neue beginnt ohne sie (die Schicht ist gerade ausgeblendet),
                    // und die Suche laeuft gleich neu (Befund von Codex am 14.12.2026)
                    layer.thin = layer.thinTarget = 1.0f;
                    layer.bank.resetThin();
                    thinCounter = 0;
                }
            }

            // Lage: die oberen drei Schichten ruecken um ganze Oktaven nach oben, Sub und Grund bleiben
            const int lifted = intervals[(size_t) i] + (i >= 2 ? 12 * lift : 0);
            const double interval = (double) lifted;
            pitch[i] = first ? interval : pitch[i] + legato * (interval - pitch[i]);
            intervalNow[(size_t) i].store (lifted, std::memory_order_relaxed);

            const double cents = (double) (p.driftCents * w[5 + i]);
            const double half = 0.5 * (double) (detune[i] * beat);
            const double note = root + pitch[i];
            const double fa = 440.0 * std::pow (2.0, (note - 69.0 + (cents - half) / 100.0) / 12.0);
            const double fb = 440.0 * std::pow (2.0, (note - 69.0 + (cents + half) / 100.0) / 12.0);
            layer.a.setIncrement (fa / sr);
            layer.b.setIncrement (fb / sr);

            // Glaette fuer Klassisch und Schwarm: Tiefpass zweiter Ordnung, die Teiltonbank gewichtet ihre Teiltoene selbst
            layer.lpOn = sc.smooth > 0.001f && layer.source <= drone::swarm;
            if (layer.lpOn)
            {
                const double centre = 440.0 * std::pow (2.0, (note - 69.0 + cents / 100.0) / 12.0);
                const double fc = std::fmin (drone::smoothCutoff (centre, sc.smooth), 0.45 * sr);
                layer.lpG = (float) std::tan (3.14159265358979323846 * fc / sr);
                layer.lpHz = (float) fc;
            }
            else
            {
                layer.lpL = layer.lpR = {};
            }

            const float width = clamp (p.width, 0.0f, 1.0f) * widthShare[i] * (i >= 2 ? ensemble.width : 1.0f);
            const float pan = 0.6f * width * w[10 + i];
            layer.cross = 1.0f - width;
            layer.panLTarget = std::sqrt (0.5f * (1.0f - pan));
            layer.panRTarget = std::sqrt (0.5f * (1.0f + pan));

            if (thinAmount > 0.0f)
                layer.hz = (float) (440.0 * std::pow (2.0, (note - 69.0 + cents / 100.0) / 12.0));

            if (layer.source > drone::classic)
            {
                sc.f0 = 440.0 * std::pow (2.0, (note - 69.0 + cents / 100.0) / 12.0);
                sc.width = width;
                sc.pan = pan;
                if (layer.source == drone::swarm)
                    layer.swarm.control (sc, 2.5f * detune[i]);
                else
                    layer.bank.control (sc);
            }
        }

        // binaurales Paar: der Traeger gleitet mit dem Grundton, die Differenz bleibt in Hz fest
        const double carrierTarget = binauralCarrierHz (p.rootMidi);
        binCarrier = binCarrier <= 0.0 ? carrierTarget : binCarrier * std::pow (carrierTarget / binCarrier, glide);
        const bool binaural = p.binauralHz >= 0.5f;
        if (binaural)
            binDelta = binDelta <= 0.0 ? (double) p.binauralHz : binDelta + binGlide * ((double) p.binauralHz - binDelta);
        binInc[0] = (binCarrier - 0.5 * binDelta) / sr;
        binInc[1] = (binCarrier + 0.5 * binDelta) / sr;
        target.binGain = binaural ? clamp (p.binauralGain, 0.0f, 1.0f) : 0.0f;

        target.res = w[16];
        const double base = std::log2 ((double) p.cutoffHz) + (double) (p.filterMoveOct * w[15]);
        const double spread = 0.06 * (double) p.width * (double) w[18];
        target.cutoffOct[0] = base + spread;
        target.cutoffOct[1] = base - spread;

        // Zwei voneinander unabhängige Verläufe für die Textur. Der schnellere
        // öffnet das Rauschband nur leicht, die langsame Welle trägt den Pegel.
        float noiseOctaves = 0.9f * w[17];
        float noiseMotion = 1.0f;
        if (p.ensemble.enabled && sounding)
        {
            const float broad = swell.advance (seconds, textureSeed);
            const float fine = gust.advance (seconds, textureSeed);
            noiseOctaves += m * (0.44f * broad + 0.23f * fine);
            noiseMotion = 1.0f + m * (0.74f * broad + 0.22f * fine);
        }
        const float noiseHz = clamp (p.noiseColorHz * std::exp2 (noiseOctaves), 40.0f, 12000.0f);
        svfG = (float) std::tan (3.14159265358979323846 * (double) noiseHz / sr);
        // Pegel des Rauschens: unabhaengig von der Farbe (die Leistung hinter dem Bandpass waechst sonst mit der Mittenfrequenz),
        // und nach oben steiler: bei 15 % wie bisher, bei 100 % rund 13 dB mehr, so laut wie die Schichten.
        // Vorher lag das Rauschen selbst bei 100 % 13 dB unter den Schichten und war am Regler kaum zu hoeren.
        const float n = clamp (p.noise, 0.0f, 1.0f);
        const float colourComp = std::sqrt (800.0f / noiseHz);
        const float noiseComp = (1.0f - 0.3f * 0.525f) / (1.0f - 0.3f * depth);
        target.noiseGain = n * (1.0f + 3.5f * n * n) * 0.9f * colourComp * noiseComp * (1.0f - 0.6f * depth * (0.5f + 0.5f * w[18]));
        target.noiseGain *= noiseMotion;

        // Entflechten: Paarsuche etwa alle 10 ms. Bei 0 kostet es nichts, und die Absenkungen laufen auf 1 zurueck.
        if (thinAmount > 0.0f)
        {
            thinActive = thinDirty = true;
            if (--thinCounter <= 0)
            {
                // Schutz des Themas nur, wenn die Melodie wirklich laeuft (sie liegt in der Schicht Hoch)
                thinSearch (thinAmount, (f != nullptr && p.fugueMode != bach::chordsOnly) ? 3 : -1);
                thinCounter = thinEvery;
            }
        }
        else if (thinActive)
        {
            for (auto& layer : layers)
            {
                layer.thinTarget = 1.0f;
                layer.bank.releaseThin();
            }
            thinActive = false;
            thinCounter = 0;
            thinDepthNow.store (0.0f, std::memory_order_relaxed);
        }
    }

    struct Targets
    {
        double cutoffOct[2] = { 10.0, 10.0 };
        float res = 0.0f, noiseGain = 0.0f, binGain = 0.0f;
    };

    double sr = 192000.0, root = -1.0, dcCoeff = 0.0, glide = 0.01, legato = 0.1, fuguePos = 0.0;
    double pitch[numLayers] = { 0.0, 0.0, 0.0, 0.0, 0.0 };
    double binPhase[2] = { 0.0, 0.0 }, binInc[2] = { 0.0, 0.0 }, binCarrier = -1.0, binDelta = 0.0, binGlide = 0.01;
    float binGain = 0.0f;
    double kNow = -1.0, inNow = 0.0, outNow = 0.0;      // geglaettete Rueckkopplung, Eingangs- und Ausgangsverstaerkung
    double satNow = 1.0;                                // geglaettete Saettigung des Ladders
    bool satCoupled = false;                            // die Saettigung wurde bewegt: Rueckkopplung aus satNow und resNow
    double resNow = 0.0, bassNow = 0.5;                 // geglaetteter Anteil der Resonanz (0..1) und geglaettete Bass-Kompensation
    int slopeNow = 3, slopeOld = 3;
    float slopeMix = 1.0f;
    double cutoffOct[2] = { -1.0, -1.0 }, dc[2] = { 0.0, 0.0 };
    double dcIn[2] = { 0.0, 0.0 }, inOutNow = -1.0, lfoPhase = 0.0;    // Effekt-Eingang
    float inputNow = 0.0f, inputGate = 0.0f;
    bool fresh = true;                                         // erster Block nach prepare oder flushInput
    double airSum = 0.0;                                       // Luft: Summe der Quadrate seit dem letzten Steuertakt
    float airFollow = 0.0f, airUp = 0.01f, airDown = 0.001f, airFast = 0.01f;
    float smooth = 0.001f, fade = 0.0f, noiseGain = 0.0f, svfG = 0.01f;
    int counter = 0, fugueChoice = 0;
    float thinCoeff = 0.0f;                                    // Entflechten: Glaettung je Steuertakt, Abstand der Paarsuche in Steuertakten
    int thinEvery = 30, thinCounter = 0;
    bool thinActive = false, thinDirty = false, sounding = false;

    /** Entflechten in den Ruhezustand: keine Absenkung, keine Anzeige. Nur wenn nichts klingt (springt ohne Glaettung). */
    void thinRest() noexcept
    {
        thinDepthNow.store (0.0f, std::memory_order_relaxed);
        if (! thinDirty)
            return;
        for (auto& layer : layers)
        {
            layer.thin = layer.thinTarget = 1.0f;
            layer.bank.resetThin();
        }
        thinActive = thinDirty = false;
        thinCounter = 0;
    }

    bach::UserFugue* userCurrent = nullptr;                     // gehoert dem Audio-Thread
    std::atomic<bach::UserFugue*> userIncoming { nullptr };     // vom Lader abgelegt
    std::atomic<bach::UserFugue*> userRetired { nullptr };      // abgeloest, wartet auf den Lader
    bach::Fugue userView {};
    uint32_t rng = 1u;

    std::array<Wanderer, numWanderers> wander;
    std::array<Layer, numLayers> layers;
    std::array<LadderFilter, 2> filter;
    std::array<LadderFilter, 2> filterIn;                      // eigenes Paar fuer den Effekt-Eingang
    std::array<Svf, 2> svf;
    Targets target;
    drone::Ensemble ensemble;
    uint32_t textureSeed = 1u;
    Wanderer swell, gust;
};
