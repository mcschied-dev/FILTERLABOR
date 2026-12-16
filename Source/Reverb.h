#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

/** Parameter des Halls, einmal pro Block gesetzt. */
struct ReverbParams
{
    float mix = 0.0f;               // 0 = aus (Signal laeuft unveraendert durch), 1 = nur Hall
    int   mode = 1;                 // Reverb::Mode
    float decay = 6.0f;             // Nachhallzeit in Sekunden (Abfall um 60 dB bei tiefen und mittleren Frequenzen)
    float size = 1.0f;              // Groesse: Faktor auf alle Laufzeiten
    float preDelayMs = 20.0f;
    float diffusion = 0.7f;         // wie stark der Eingang verwischt wird
    float dampHz = 6000.0f;         // Hoehen oberhalb davon klingen schneller ab
    float lowCutHz = 80.0f;         // Tiefen unterhalb davon klingen schneller ab
    float mod = 0.3f;               // Bewegung der Laufzeiten (nimmt dem Hall das Metallische)
    float width = 1.0f;             // Stereobreite des Halls
    float shimmer = 0.0f;           // Anteil der Rueckkopplung, der in der Tonhoehe versetzt zurueckkommt
    int   pitch = 0;                // Reverb::Pitch
    bool  freeze = false;           // Halten: der Hall bleibt stehen, neuer Eingang kommt nicht mehr hinein
};

/**
    Algorithmischer Hall fuer die Summe. Reines C++ ohne JUCE (siehe tests/reverb_test.cpp).

    Aufbau: Vorverzoegerung, vier Allpaesse je Kanal (Diffusion), dann ein Netz aus acht
    Verzoegerungsleitungen, die ueber eine Hadamard-Matrix ineinander zurueckgefuehrt werden
    (Feedback Delay Network). In jeder Leitung sitzen die Daempfung fuer Hoehen und Tiefen und die
    Verstaerkung, die die Nachhallzeit festlegt. Die Laufzeiten werden langsam moduliert.

    Shimmer: ein Teil der Rueckkopplung laeuft durch einen Tonhoehenversetzer (zwei ueberblendete
    Abgriffe einer Verzoegerung) und kommt eine Oktave, Quinte oder Duodezime hoeher oder eine Oktave
    tiefer zurueck. Mit jedem Umlauf steigt der Klang weiter, bis die Daempfung ihn schluckt.

    Vorbild im Geist sind die bekannten algorithmischen Hallgeraete fuer Ambient. Algorithmus,
    Werte und Namen sind eigene.
*/
class Reverb
{
public:
    enum Mode  { room = 0, hall, plate, wide, numModes };
    enum Pitch { octaveUp = 0, fifthUp, twelfthUp, octaveDown, numPitches };
    static constexpr int numLines = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;

        for (int i = 0; i < numLines; ++i)
        {
            line[i].resize (sizeFor (0.62 * sr));
            loopAp[i].resize (sizeFor (0.14 * sr));
            lfoRe[i] = 1.0;  lfoIm[i] = 0.0;
            const double w = 6.283185307179586 * (0.23 + 0.11 * i) / sr;        // 0,23 bis 1,0 Hz, jede Leitung anders
            lfoCos[i] = std::cos (w);  lfoSin[i] = std::sin (w);
        }
        for (int c = 0; c < 2; ++c)
        {
            pre[c].resize (sizeFor (0.32 * sr));
            for (auto& a : inAp[c]) a.resize (sizeFor (0.06 * sr));
            shifter[c].buffer.resize (sizeFor (0.13 * sr));
        }

        smooth     = (float) (1.0 - std::exp (-1.0 / (0.05 * sr)));
        lenSmooth  = 1.0 - std::exp (-1.0 / (0.25 * sr));
        meterDecay = (float) std::exp (-1.0 / (0.3 * sr));
        reset();
    }

    void reset() noexcept
    {
        for (auto& l : line)   l.clear();
        for (auto& a : loopAp) a.clear();
        for (int c = 0; c < 2; ++c)
        {
            pre[c].clear();
            for (auto& a : inAp[c]) a.clear();
            shifter[c].buffer.clear();
            shifter[c].phase = 0.0;
            shiftLp[c] = 0.0f;
        }
        for (int i = 0; i < numLines; ++i)
        {
            lp[i] = lowState[i] = 0.0f;
            len[i] = -1.0;
        }
        mixNow = 0.0f; extraNow = 0.0f; inputNow = 0.0f; hold = 0.0f; shimmerNow = 0.0f; widthNow = 1.0f; preLen = -1.0;
        meter = 0.0f;
        modNow = -1.0;
        tailSamples = 0;
        fresh = true;
    }

    /** Mittlere Umlaufzeit der Leitungen in Sekunden (ohne Modulation). */
    static double loopSeconds (const ReverbParams& p, int index) noexcept
    {
        const auto& m = modeTable()[(size_t) clampInt (p.mode, 0, numModes - 1)];
        const double s = (double) clampF (p.size, 0.2f, 3.0f) * m.lengthScale;
        return baseMs()[index] * 0.001 * s * (1.0 + m.loopAllpass);
    }

    static constexpr float maxDiffusion = 0.85f;        // groesster Koeffizient der Eingangs-Allpaesse

    /**
        Nachhallzeit bei einer Frequenz, wie sie sich aus Verstaerkung und Daempfung je Umlauf ergibt
        (Mittel ueber die Leitungen). Fuer die Anzeige und den Test.
    */
    static double decayAt (const ReverbParams& p, double hz, double sampleRate) noexcept
    {
        if (p.freeze)
            return 1.0e6;

        const auto& m = modeTable()[(size_t) clampInt (p.mode, 0, numModes - 1)];
        const double t60 = clampF (p.decay, 0.1f, 200.0f);
        const double a = dampCoefficient (p.dampHz * m.bright, sampleRate);
        const double b = 1.0 - std::exp (-6.283185307179586 * (double) clampF (p.lowCutHz, 5.0f, 2000.0f) / sampleRate);
        const double w = 6.283185307179586 * hz / sampleRate;
        auto denominator = [w] (double c) { return std::sqrt (1.0 + (1.0 - c) * (1.0 - c) - 2.0 * (1.0 - c) * std::cos (w)); };
        const double low  = a / denominator (a);                                               // Tiefpass der Hoehendaempfung
        const double high = (1.0 - b) * 2.0 * std::fabs (std::sin (0.5 * w)) / denominator (b);    // Hochpass der Tiefendaempfung

        double sum = 0.0;
        for (int i = 0; i < numLines; ++i)
        {
            const double tau = loopSeconds (p, i);
            const double perPassDb = -60.0 * tau / t60 + 20.0 * std::log10 (std::fmax (1.0e-9, low * high));
            sum += perPassDb < -1.0e-9 ? -60.0 * tau / perPassDb : 1.0e6;
        }
        return sum / numLines;
    }

    /** Wie lange der Hall nach dem letzten Eingang noch hoerbar ist (grob, fuer die Meldung an den Host). */
    static double tailSeconds (const ReverbParams& p) noexcept
    {
        return p.mix <= 0.0f ? 0.0 : (p.freeze ? 1.0e6 : (double) p.decay * 1.5 + 0.5);
    }

    void process (float* left, float* right, int numSamples, const ReverbParams& p) noexcept
    {
        process (left, right, nullptr, nullptr, 0.0f, numSamples, p);
    }

    /** Wie oben, dazu ein zweites Signal mit eigenem Hallanteil (die Fundklaenge): extra wird zu left und right
        gemischt, extraMix ist sein Anteil im Hall (0 = nur trocken, 1 = nur als Hall), unabhaengig von p.mix.
        Beide Signale teilen sich denselben Hall: in ihn laeuft jedes mit seinem Anteil, heraus kommt er mit dem
        groesseren der beiden Anteile. Ohne zweites Signal ist das genau die einfache Ueberblendung.
        extraL und extraR duerfen nullptr sein, wenn das zweite Signal gerade schweigt: extraMix gilt dann weiter
        fuer seinen Nachhall, der so ausklingen kann. Ist er verklungen, ruht der Hall wie bei Mix 0. */
    void process (float* left, float* right, const float* extraL, const float* extraR, float extraMix,
                  int numSamples, const ReverbParams& p, const float* sendL = nullptr, const float* sendR = nullptr) noexcept
    {
        const bool first = fresh;           // erster Block nach prepare oder reset: Anteile ohne Anlauf uebernehmen
        fresh = false;
        const float mixTarget = clampF (p.mix, 0.0f, 1.0f);
        const bool hasExtra = extraL != nullptr && extraR != nullptr;
        const float extraTarget = clampF (extraMix, 0.0f, 1.0f);

        // aus und ausgeklungen: nichts anfassen (das zweite Signal kommt trocken dazu)
        const bool extraIdle = hasExtra ? (extraTarget <= 0.0f && extraNow < 1.0e-5f) : true;
        if (mixTarget <= 0.0f && mixNow < 1.0e-5f && extraIdle && tailSamples <= 0)
        {
            mixNow = 0.0f;
            extraNow = 0.0f;
            meter = 0.0f;
            if (hasExtra)
                for (int n = 0; n < numSamples; ++n)
                {
                    left[n] += extraL[n];
                    right[n] += extraR[n];
                }
            return;
        }

        const auto& m = modeTable()[(size_t) clampInt (p.mode, 0, numModes - 1)];
        const double t60 = clampF (p.decay, 0.1f, 200.0f);
        const double sizeScale = (double) clampF (p.size, 0.2f, 3.0f) * m.lengthScale;
        // Der Koeffizient der Eingangs-Allpaesse bleibt unter 1: bei genau 1 (Platte mit voller Diffusion) reicht der Allpass
        // den Eingang nur noch umgekehrt durch, und sein Speicher waechst ohne Grenze (gefunden von Codex am 14.12.2026).
        const float  diff = std::min (maxDiffusion, clampF (p.diffusion, 0.0f, 1.0f) * m.diffusion);
        const float  dampA = (float) dampCoefficient (p.dampHz * m.bright, sr);
        const float  lowB  = (float) (1.0 - std::exp (-6.283185307179586 * (double) clampF (p.lowCutHz, 5.0f, 2000.0f) / sr));
        const double modDepth = (double) clampF (p.mod, 0.0f, 1.0f) * m.modScale * 0.00035 * sr * (p.freeze ? 0.0 : 1.0);   // bis ca. 0,35 ms
        const float  shimmerTarget = p.freeze ? 0.0f : 0.7f * clampF (p.shimmer, 0.0f, 1.0f);
        const double ratio = pitchRatio (p.pitch);
        const double window = 0.1 * sr;
        const float  shiftA = (float) (1.0 - std::exp (-6.283185307179586 * 7000.0 / sr));
        const double preTarget = (double) clampF (p.preDelayMs, 0.0f, 300.0f) * 0.001 * sr;

        // Verstaerkung je Umlauf fuer die Nachhallzeit, und der Eingangspegel, der den Hall bei jeder
        // Nachhallzeit etwa gleich laut haelt (sonst wuerde ein langer Hall bei stehenden Toenen immer lauter)
        double targetLen[numLines];
        float gain[numLines];
        double meanSq = 0.0;
        for (int i = 0; i < numLines; ++i)
        {
            // ganze Samples: ohne Modulation geht beim Auslesen dann nichts verloren (gebrochene Laufzeiten kosten Hoehen)
            targetLen[i] = std::floor (baseMs()[i] * 0.001 * sr * sizeScale + 0.5);
            const double tau = targetLen[i] * (1.0 + m.loopAllpass) / sr;
            const double g = std::pow (10.0, -3.0 * tau / t60);
            gain[i] = (float) g;
            const double gn = std::pow (10.0, -3.0 * tau / std::fmin (t60, 30.0));
            meanSq += gn * gn / numLines;
        }
        const float inputTarget = p.freeze ? 0.0f : (float) std::sqrt (std::fmax (1.0e-4, 1.0 - meanSq));
        const float holdTarget = p.freeze ? 1.0f : 0.0f;

        // die Zeiger der Modulation nachstellen
        for (int i = 0; i < numLines; ++i)
        {
            const double fix = 1.5 - 0.5 * (lfoRe[i] * lfoRe[i] + lfoIm[i] * lfoIm[i]);
            lfoRe[i] *= fix;  lfoIm[i] *= fix;
        }
        modNow = modNow < 0.0 ? modDepth : modNow;

        if (preLen < 0.0)
        {
            preLen = preTarget;
            for (int i = 0; i < numLines; ++i) len[i] = targetLen[i];
            inputNow = inputTarget;  widthNow = clampF (p.width, 0.0f, 1.0f);
            if (first)
            {
                // sonst kaeme am Anfang einer Aufnahme das trockene Signal durch, bis der Mix angelaufen ist
                mixNow = mixTarget;  extraNow = extraTarget;  hold = holdTarget;  shimmerNow = shimmerTarget;
            }
        }

        static const float inApMs[2][4] = { { 4.31f, 3.17f, 11.83f, 8.03f }, { 4.67f, 3.49f, 12.61f, 8.69f } };
        double peak = 0.0;

        for (int n = 0; n < numSamples; ++n)
        {
            mixNow     += smooth * (mixTarget - mixNow);
            if (mixTarget <= 0.0f && mixNow < 1.0e-5f)
                mixNow = 0.0f;
            extraNow   += smooth * (extraTarget - extraNow);
            if (extraTarget <= 0.0f && extraNow < 1.0e-5f)
                extraNow = 0.0f;
            modNow     += (double) smooth * (modDepth - modNow);
            inputNow   += smooth * (inputTarget - inputNow);
            hold       += smooth * (holdTarget - hold);
            shimmerNow += smooth * (shimmerTarget - shimmerNow);
            widthNow   += smooth * (clampF (p.width, 0.0f, 1.0f) - widthNow);
            preLen     += lenSmooth * (preTarget - preLen);

            const float dry[2] = { left[n], right[n] };
            const float extra[2] = { hasExtra ? extraL[n] : 0.0f, hasExtra ? extraR[n] : 0.0f };
            // Eigene Send-Regler pro Aufnahme: nur der gesendete Anteil wird
            // dem trockenen Signal entnommen und in den gemeinsamen Raum geschickt.
            const float send[2] = { sendL ? sendL[n] : extra[0], sendR ? sendR[n] : extra[1] };

            // Der Hall kommt mit dem groesseren der beiden Anteile heraus, hinein laeuft jedes Signal im Verhaeltnis dazu.
            // Ohne zweites Signal ist wet gleich mixNow und der Eingang das unveraenderte Signal.
            const float wet = mixNow > extraNow ? mixNow : extraNow;
            const float feedMain = wet > 0.0f ? mixNow / wet : 0.0f, feedExtra = wet > 0.0f ? extraNow / wet : 0.0f;

            // Vorverzoegerung und Diffusion des Eingangs
            float in[2];
            for (int c = 0; c < 2; ++c)
            {
                pre[c].write (feedMain * dry[c] + feedExtra * send[c]);
                float x = pre[c].read (preLen);
                for (int a = 0; a < 4; ++a)
                    x = inAp[c][(size_t) a].allpass (x, (double) inApMs[c][a] * 0.001 * sr * (0.5 + 0.5 * m.lengthScale), diff);
                in[c] = x * inputNow;
            }

            // Leitungen auslesen (modulierte Laufzeit), daempfen, auf Nachhallzeit bringen
            float d[numLines], x[numLines];
            for (int i = 0; i < numLines; ++i)
            {
                len[i] += lenSmooth * (targetLen[i] - len[i]);
                const double re = lfoRe[i] * lfoCos[i] - lfoIm[i] * lfoSin[i];
                lfoIm[i] = lfoRe[i] * lfoSin[i] + lfoIm[i] * lfoCos[i];
                lfoRe[i] = re;

                d[i] = line[i].read (len[i] + modNow * (1.0 + lfoRe[i]));

                lp[i] += dampA * (d[i] - lp[i]);                         // Hoehen
                lowState[i] += lowB * (lp[i] - lowState[i]);             // Tiefen
                const float shaped = (lp[i] - lowState[i]) * gain[i];
                x[i] = shaped + hold * (d[i] - shaped);                  // Halten: ungedaempft und ohne Verlust weiter
            }

            // Hadamard-Matrix (verlustfrei): jede Leitung speist alle anderen
            for (int span = 1; span < numLines; span <<= 1)
                for (int i = 0; i < numLines; i += span << 1)
                    for (int j = i; j < i + span; ++j)
                    {
                        const float a = x[j], b = x[j + span];
                        x[j] = a + b;
                        x[j + span] = a - b;
                    }
            for (auto& v : x) v *= 0.35355339f;

            // Shimmer: ein Teil der Rueckkopplung kommt in der Tonhoehe versetzt zurueck, der Rest entsprechend leiser
            if (shimmerNow > 1.0e-4f)
            {
                const float keep = std::sqrt (1.0f - shimmerNow * shimmerNow);
                for (int c = 0; c < 2; ++c)
                {
                    const float sum = 0.5f * (x[c] + x[c + 2] + x[c + 4] + x[c + 6]);
                    shiftLp[c] += shiftA * (shifter[c].process (sum, ratio, window) - shiftLp[c]);
                    const float back = 0.5f * shimmerNow * shiftLp[c];
                    for (int i = c; i < numLines; i += 2)
                        x[i] = keep * x[i] + back;
                }
            }
            else
            {
                // Shimmer aus: sein Speicher laeuft leer, damit beim Einschalten nichts Altes wiederkommt
                for (int c = 0; c < 2; ++c)
                {
                    shifter[c].buffer.write (0.0f);
                    shiftLp[c] = std::fabs (shiftLp[c]) > 1.0e-15f ? shiftLp[c] * (1.0f - shiftA) : 0.0f;
                }
            }

            // zurueck in die Leitungen, dazu der Eingang: gerade Leitungen links, ungerade rechts
            for (int i = 0; i < numLines; ++i)
            {
                float v = x[i] + in[i & 1] * 0.5f;
                if (m.loopAllpass > 0.0)
                    v = loopAp[i].allpass (v, len[i] * m.loopAllpass, 0.55f);
                else
                    loopAp[i].write (0.0f);                                 // ruhende Allpaesse (nur Weite nutzt sie) laufen leer
                v = v > 8.0f ? 8.0f : (v < -8.0f ? -8.0f : v);           // Notbremse, im Betrieb nie erreicht
                line[i].write (v);
            }

            // Ausgang: je Kanal vier Leitungen mit wechselndem Vorzeichen
            // 1,28: gemessener Ausgleich, damit der Hall bei stehendem Eingang so laut ist wie der Eingang selbst
            const float wl = 1.28f * (d[0] - d[2] + d[4] - d[6]);
            const float wr = 1.28f * (d[1] - d[3] + d[5] - d[7]);
            const float mid = 0.5f * (wl + wr), side = 0.5f * (wl - wr) * widthNow;

            left[n]  = dry[0] + (wet * (mid + side) - mixNow * dry[0]) + (sendL ? extra[0] - extraNow * send[0] : (1.0f - extraNow) * extra[0]);
            right[n] = dry[1] + (wet * (mid - side) - mixNow * dry[1]) + (sendR ? extra[1] - extraNow * send[1] : (1.0f - extraNow) * extra[1]);

            const double a = std::fabs ((double) wl) + std::fabs ((double) wr);
            peak = a > peak ? a : peak;
            meter = (float) (a * 0.5) > meter ? (float) (a * 0.5) : meter * meterDecay;
        }

        // merken, ob noch etwas klingt (damit ein ausgeschalteter Hall wieder bitgenau durchreicht)
        if (peak > 1.0e-6 || mixTarget > 0.0f || (hasExtra && extraTarget > 0.0f))
            tailSamples = (long) (0.5 * sr);
        else
            tailSamples -= numSamples;
    }

    /** Pegel des Halls (Spitze, weich abfallend), fuer die Anzeige. */
    float level() const noexcept    { return meter; }

    static double pitchRatio (int pitch) noexcept
    {
        static const double ratios[numPitches] = { 2.0, 1.4983070768766815, 2.9966141537533630, 0.5 };
        return ratios[(size_t) clampInt (pitch, 0, numPitches - 1)];
    }

private:
    struct ModeInfo { double lengthScale, loopAllpass, modScale; float diffusion, bright; };

    static const std::array<ModeInfo, numModes>& modeTable() noexcept
    {
        static const std::array<ModeInfo, numModes> table {{
            { 0.45, 0.0,  0.5, 0.80f, 1.0f },      // Raum: kurze Leitungen, schnell dicht
            { 1.00, 0.0,  1.0, 0.90f, 1.0f },      // Halle
            { 0.30, 0.0,  0.7, 1.00f, 1.6f },      // Platte: sehr dicht, hell
            { 1.60, 0.31, 1.5, 0.95f, 0.8f },      // Weite: lange Leitungen, Allpaesse im Umlauf, baut sich langsam auf
        }};
        return table;
    }

    /** Laufzeiten der acht Leitungen bei Groesse 1 in Millisekunden, ohne gemeinsame Teiler. */
    static const double* baseMs() noexcept
    {
        static const double ms[numLines] = { 31.71, 37.11, 41.27, 47.93, 53.89, 61.13, 67.31, 73.69 };
        return ms;
    }

    /** Tiefpass der Hoehendaempfung. Ab 19 kHz ist sie aus: ein einpoliger Tiefpass nimmt sonst auch dann noch Hoehen weg. */
    static double dampCoefficient (float hz, double sampleRate) noexcept
    {
        return hz >= 19000.0f ? 1.0 : 1.0 - std::exp (-6.283185307179586 * (double) clampF (hz, 200.0f, 19000.0f) / sampleRate);
    }

    static float clampF (float v, float lo, float hi) noexcept   { return v < lo ? lo : (v > hi ? hi : v); }
    static int   clampInt (int v, int lo, int hi) noexcept       { return v < lo ? lo : (v > hi ? hi : v); }
    static size_t sizeFor (double samples)                       { size_t n = 64; while ((double) n < samples + 8.0) n <<= 1; return n; }

    /** Ringpuffer mit gebrochener Verzoegerung (Hermite) und einem Allpass darauf. */
    struct Delay
    {
        void resize (size_t n)      { data.assign (n, 0.0f); mask = n - 1; pos = 0; }
        void clear() noexcept       { std::fill (data.begin(), data.end(), 0.0f); }
        void write (float v) noexcept
        {
            pos = (pos + 1) & mask;
            data[pos] = v;
        }
        /** Wert von vor delay Samples (mindestens 1, gebrochen erlaubt). */
        float read (double delay) const noexcept
        {
            delay = delay < 1.0 ? 1.0 : (delay > (double) mask - 4.0 ? (double) mask - 4.0 : delay);
            const size_t whole = (size_t) delay;
            const float t = (float) (delay - (double) whole);
            const float y0 = data[(pos - whole + 1) & mask], y1 = data[(pos - whole) & mask],
                        y2 = data[(pos - whole - 1) & mask], y3 = data[(pos - whole - 2) & mask];
            const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + y1;
        }
        /** Allpass nach Schroeder mit der Laufzeit delay und dem Koeffizienten g. */
        float allpass (float x, double delay, float g) noexcept
        {
            const float delayed = read (delay < 2.0 ? 1.0 : delay - 1.0);
            const float v = x + g * delayed;
            write (v);
            return delayed - g * v;
        }

        std::vector<float> data;
        size_t mask = 0, pos = 0;
    };

    /** Tonhoehenversetzer: zwei Abgriffe, deren Verzoegerung laeuft, im Wechsel ueberblendet. */
    struct Shifter
    {
        float process (float x, double ratio, double window) noexcept
        {
            buffer.write (x);
            phase += (ratio - 1.0) / window;
            phase -= std::floor (phase);

            float out = 0.0f;
            for (int tap = 0; tap < 2; ++tap)
            {
                double ph = phase + 0.5 * tap;
                ph -= std::floor (ph);
                const double s = std::sin (3.141592653589793 * ph);
                out += (float) (s * s) * buffer.read (1.0 + (1.0 - ph) * window);
            }
            return out;
        }

        Delay buffer;
        double phase = 0.0;
    };

    double sr = 48000.0, lenSmooth = 0.001, preLen = -1.0, modNow = -1.0;
    float smooth = 0.001f, meterDecay = 0.999f;
    float mixNow = 0.0f, extraNow = 0.0f, inputNow = 0.0f, hold = 0.0f, shimmerNow = 0.0f, widthNow = 1.0f, meter = 0.0f;
    long tailSamples = 0;
    bool fresh = true;

    std::array<Delay, numLines> line, loopAp;
    std::array<Delay, 2> pre;
    std::array<std::array<Delay, 4>, 2> inAp;
    std::array<Shifter, 2> shifter;
    float shiftLp[2] = { 0.0f, 0.0f };
    float lp[numLines] = {}, lowState[numLines] = {};
    double len[numLines] = {}, lfoRe[numLines] = {}, lfoIm[numLines] = {}, lfoCos[numLines] = {}, lfoSin[numLines] = {};
};
