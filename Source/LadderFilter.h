#pragma once
#include <array>
#include <cmath>

/**
    Transistor-Ladder, nichtlinear, mit verzoegerungsfreier Rueckkopplung.

    Modell: vier einpolige Stufen in Reihe,
        dv_i/dt = wc * ( T(v_{i-1}) - T(v_i) ),   T(v) = tanh(v)
        v_0     = in - k * v_4                    (globale Rueckkopplung = Resonanz)

    Diskretisierung: trapezfoermig (TPT). Die tanh-Kennlinie wird pro Sample durch ihre
    Sekantensteigung a = tanh(v)/v ersetzt. Damit ist das System fuer diesen Moment linear und
    die Rueckkopplungsschleife laesst sich OHNE Ein-Sample-Verzoegerung exakt aufloesen
    (Zero Delay Feedback). Mit mehreren Durchlaeufen (iterations) naehert man sich der
    vollstaendig impliziten Loesung.

    Die Saettigung ist regelbar (setSaturation): bei s < 1 gilt die Kennlinie
        T_s(v) = tanh (sqrt(s) * v) / sqrt(s)
    also Sekantensteigung sec (sqrt(s) * v). Im Kleinen bleibt die Steigung 1 (der Frequenzgang aendert sich nicht),
    der kubische Anteil und damit die Mischtoene fallen linear mit s, und die Kennlinie begrenzt weiter, nur spaeter
    (bei 1 / sqrt(s)). Das Filter mit s ist damit dasselbe wie das volle Filter mit einem um sqrt(s) kleineren Pegel
    am Eingang und dem Ausgleich am Ausgang: es erbt dessen Stabilitaet. (Eine Mischung aus Gerade und tanh, der erste
    Entwurf, haette bei grossen Pegeln die Steigung 1 - s und koennte oberhalb von rund 83 % ohne Halt schwingen,
    Hinweis von Codex.) Bei s = 0 ist das Filter linear: die Schichten eines Akkords erzeugen dann keine Mischtoene
    mehr, dafuer begrenzt nichts mehr die Selbstoszillation. Deshalb haengt die groesste Rueckkopplung an s
    (maxFeedback()). Bei s = 1 laeuft der Weg unveraendert.

    Bewusst als reines C++ ohne JUCE gehalten: so laesst sich der Kern separat testen
    (siehe tests/ladder_test.cpp) und spaeter um Labor-Funktionen erweitern.
*/
class LadderFilter
{
public:
    void reset() noexcept
    {
        z.fill (0.0);
        v.fill (0.0);
        u = 0.0;
    }

    /** Cutoff als vorverzerrter Koeffizient: g = tan(pi * fc / fs). */
    static double coefficient (double cutoffHz, double sampleRate) noexcept
    {
        const double fc = std::fmin (std::fmax (cutoffHz, 5.0), 0.45 * sampleRate);
        return std::tan (3.14159265358979323846 * fc / sampleRate);
    }

    /** Abstand, ab dem eine geglaettete Saettigung auf ihr Ziel einrasten darf. Nahe null muss er winzig sein:
        die Kennlinie haengt an der Wurzel von s, und bei s = 1e-5 ist sie fuer grosse Pegel noch deutlich gekruemmt.
        (Ab 0,01 reicht 1e-9: enger kaeme die Glaettung bei sehr hohen Abtastraten in double nicht mehr an.) */
    static double saturationSnap (double goal) noexcept     { return goal < 0.01 ? 1.0e-12 : 1.0e-9; }

    /** Ein Schritt der geglaetteten Saettigung von now auf goal. coeff ist der Koeffizient der Glaettung je Sample.

        Abwaerts laeuft sie exponentiell: s faellt dann je Sample um einen festen Bruchteil, die Grenze der Kennlinie
        (1 / sqrt(s)) weitet sich gleichmaessig. Aufwaerts waere derselbe Schritt aus der Naehe von null ein Sprung:
        von linear auf s = 1e-4 in einem Sample, die Kennlinie begrenzt dann schlagartig bei 100, waehrend im Filter
        bei grossem Pegel noch Hunderte stehen. Was die Stufen gerade halten, kann nur noch langsam abfliessen und kommt
        als Impuls heraus (Befund P0 von Codex am 14.12.2026: Spitze 2,1 bei eingeschwungenen 0,007). Deshalb waechst s
        aufwaerts hoechstens um einen festen Faktor je Sample (eine Dekade in rund 12 ms bei 50 ms Glaettung), beginnend
        bei 1e-10: die Grenze zieht sich ueber viele Perioden zusammen. */
    static double saturationStep (double now, double goal, double coeff) noexcept
    {
        double next = now + coeff * (goal - now);
        if (goal > now)
        {
            const double grown = (now > 1.0e-10 ? now : 1.0e-10) * (1.0 + 9.6 * coeff);
            if (grown < next)
                next = grown;
        }
        return std::fabs (goal - next) < saturationSnap (goal) ? goal : next;
    }

    /** Groesste Rueckkopplung bei Resonance 100 %: 4,3 mit voller Saettigung (Selbstoszillation ab 4), 2,5 im linearen
        Betrieb (Gipfel ueber dem Bass 11,2 dB am 24-dB-Abgriff, 13,7, 16,2 und 18,8 dB an den flacheren Abgriffen,
        weit weg von der Grenze: ohne Saettigung wuechse eine Schwingung ohne Halt). */
    static double maxFeedback (double saturation) noexcept
    {
        return saturation >= 1.0 ? 4.3 : 2.5 + 1.8 * (saturation < 0.0 ? 0.0 : saturation);
    }

    /** Saettigung 0 bis 1: 1 = Transistor-Kennlinie wie bisher, 0 = linear. Darf je Sample gesetzt werden. */
    void setSaturation (double s) noexcept
    {
        const double c = s < 0.0 ? 0.0 : (s > 1.0 ? 1.0 : s);
        if (c != sat) { sat = c; root = std::sqrt (c); }
    }

    /** Anzahl der Loeserdurchlaeufe pro Sample (1 = schnell, 2 bis 3 = genauer). */
    void setIterations (int n) noexcept          { iterations = n < 1 ? 1 : (n > 4 ? 4 : n); }

    /** Relative Abweichung der Zeitkonstante je Stufe (Bauteiltoleranz), z. B. {1.0, 1.02, 0.98, 1.01}. */
    void setStageScale (const std::array<double, 4>& s) noexcept   { stageScale = s; }

    /**
        Ein Sample verarbeiten.
        @param in   Eingang (Pegel um 1.0 herum treibt die Saettigung bereits spuerbar)
        @param g    Koeffizient aus coefficient()
        @param k    Rueckkopplung, 0 bis ca. 4.3 (Selbstoszillation ab 4)
        @return     Ausgang der vierten Stufe. Die Abgriffe aller Stufen stehen danach in stage(i).
    */
    double process (double in, double g, double k) noexcept
    {
        // linear ist das Gleichungssystem in einem Durchlauf exakt geloest
        const int passes = sat <= 0.0 ? 1 : iterations;
        for (int it = 0; it < passes; ++it)
        {
            // Sekantensteigungen aus der letzten Schaetzung
            const double a0 = slope (u);
            double a[4], G[4], S[4];

            for (int i = 0; i < 4; ++i)
                a[i] = slope (v[(size_t) i]);

            double aPrev = a0;
            for (int i = 0; i < 4; ++i)
            {
                const double gi  = g * stageScale[(size_t) i];
                const double den = 1.0 / (1.0 + gi * a[i]);
                G[i] = gi * aPrev * den;          // Durchgriff der Stufe
                S[i] = z[(size_t) i] * den;       // Anteil aus dem Zustand
                aPrev = a[i];
            }

            // v4 = Gtot * u + Stot,  u = in - k * v4   ->   v4 direkt aufloesen
            const double Gtot = G[0] * G[1] * G[2] * G[3];
            const double Stot = ((S[0] * G[1] + S[1]) * G[2] + S[2]) * G[3] + S[3];
            const double v4   = (Gtot * in + Stot) / (1.0 + k * Gtot);

            u    = in - k * v4;
            v[0] = G[0] * u    + S[0];
            v[1] = G[1] * v[0] + S[1];
            v[2] = G[2] * v[1] + S[2];
            v[3] = G[3] * v[2] + S[3];
        }

        // Zustaende der Integratoren fortschreiben (TPT)
        for (size_t i = 0; i < 4; ++i)
            z[i] = 2.0 * v[i] - z[i];

        return v[3];
    }

    /** Abgriff hinter Stufe i (0..3) nach dem letzten process(): 6, 12, 18, 24 dB/Oktave. */
    double stage (int i) const noexcept          { return v[(size_t) i]; }

    /** Aussteuerung der Saettigung je Stufe (0 = linear, gegen 1 = voll in der Kennlinie). Fuer die Anzeige. */
    double saturation (int i) const noexcept     { return 1.0 - slope (v[(size_t) i]); }

private:
    // tanh(x)/x, numerisch stabil um 0
    static double sec (double x) noexcept
    {
        const double ax = std::fabs (x);
        if (ax < 1.0e-4)
            return 1.0 - x * x * (1.0 / 3.0);
        return std::tanh (ax) / ax;
    }

    // Sekantensteigung der Kennlinie T_s: bei voller Saettigung genau der bisherige Wert
    double slope (double x) const noexcept
    {
        if (sat >= 1.0) return sec (x);
        if (sat <= 0.0) return 1.0;
        return sec (root * x);
    }

    std::array<double, 4> z { 0.0, 0.0, 0.0, 0.0 };   // Integratorzustaende
    std::array<double, 4> v { 0.0, 0.0, 0.0, 0.0 };   // Stufenausgaenge
    std::array<double, 4> stageScale { 1.0, 1.0, 1.0, 1.0 };
    double u = 0.0;                                   // Eingang der ersten Stufe (nach Rueckkopplung)
    double sat = 1.0;                                 // Saettigung 0..1
    double root = 1.0;                                // Wurzel daraus
    int iterations = 2;
};
