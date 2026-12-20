"""Misst, wie rau und wie luftig eine Aufnahme ist (WAV, wie sie render_drone schreibt).

Aufruf:  python3 -I tools/rauheit.py datei.wav [weitere.wav ...]      (bis zu 60 s je Datei, am besten 30 s und mehr)

Rauheit: Das Signal wird in Baender zerlegt, die so breit sind wie die Filter des Gehoers (ERB nach Glasberg und
Moore, Form eines Gammatone-Filters, Abstand ein halbes ERB, 100 Hz bis 16 kHz). In jedem Band wird die Huellkurve
gebildet und geschaut, wie stark sie zwischen 20 und 300 Hz schwankt. Solche schnellen Schwankungen hoert man nicht
als Bewegung, sondern als Reiben (am staerksten um 70 Hz). Das Ergebnis ist die mittlere Modulationstiefe in
Prozent, gewichtet mit der Energie der Baender. Gemessen wird je Kanal (links und rechts einzeln, dann gemittelt):
eine Schwebung, die erst beim Zusammenlegen der Kanaele entsteht, zaehlt nicht. Die Spalte "mono" zeigt zum
Vergleich die Summe beider Kanaele.

  Rauheit    gewichtet mit der Energie der Baender ab 200 Hz (wie rau ist der Teil, der rau sein kann)
  gesamt     dieselbe Summe, bezogen auf die Energie aller Baender (ein lauter, glatter Bass senkt den Wert)
  Flattern   dasselbe fuer Schwankungen von 4 bis 20 Hz (hoerbar als Flattern oder Tremolo, nicht als Reiben)

Geeicht an Testsignalen (siehe Ende der Datei, Aufruf mit --eichung): Die Zahlen sind Naeherungen nach der Idee
von Zwicker und Daniel/Weber, kein genormtes Mass in asper. Rauschen schwankt in schmalen Baendern von selbst und
wird ueberschaetzt. Zum Vergleichen von Fassungen desselben Klangs, nicht fuer absolute Aussagen.
Die erste Fassung (bis 14.12.2026) rechnete mit Terzbaendern mit harten Kanten und auf der Monosumme: zu breit
ueber 500 Hz, und zwei Toene knapp beiderseits einer Bandgrenze fielen heraus. Ihre Zahlen sind mit diesen nicht
vergleichbar.

Dazu: Anteile der Energie (unter 125 Hz, unter 250 Hz, 1,5 bis 5 kHz, 6 bis 14 kHz), Schwerpunkt des Spektrums,
Scheitel (Spitze durch RMS) und wie verwandt links und rechts sind (unter 150 Hz und ueber 2 kHz).
"""
import struct
import sys

import numpy as np


def read_wav(path):
    with open(path, "rb") as f:
        data = f.read()
    pos = 12
    fmt = None
    while pos < len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", body[:16])
        elif cid == b"data":
            _, ch, sr, _, _, bits = fmt
            if bits == 32:
                x = np.frombuffer(body[:len(body) // 4 * 4], dtype="<f4")
            else:
                x = np.frombuffer(body[:len(body) // 2 * 2], dtype="<i2") / 32768.0
            return sr, x.reshape(-1, ch).astype(np.float64)
        pos += 8 + size + (size & 1)
    raise SystemExit("keine Daten")


def db(v):
    return 20 * np.log10(np.maximum(v, 1e-12))


def erb(fc):
    return 24.7 * (4.37 * fc / 1000.0 + 1.0)


def band_envelope(spec, df, n, fc):
    """Huellkurve eines Gehoerbands: Ausschnitt des Spektrums mit Gammatone-Gewicht, ins Basisband geschoben.
    Liefert die Huellkurve und ihre Abtastrate (klein, weil das Band schmal ist)."""
    b = 1.019 * erb(fc)
    k0 = max(1, int((fc - 4.0 * b) / df))
    k1 = min(len(spec) - 1, int((fc + 4.0 * b) / df))
    if k1 - k0 < 8:
        return None, 0.0
    f = np.arange(k0, k1) * df
    weight = (1.0 + ((f - fc) / b) ** 2) ** -2.0
    m = 1 << int(np.ceil(np.log2(2 * (k1 - k0))))
    buf = np.zeros(m, dtype=np.complex128)
    buf[(np.arange(k0, k1) - int(fc / df)) % m] = 2.0 * spec[k0:k1] * weight
    return np.abs(np.fft.ifft(buf)) * (m / n), m * df


def modulation(env, fe, low, high, bell, limit):
    """Tiefe der Schwankung der Huellkurve zwischen low und high Hz, bezogen auf ihren Mittelwert."""
    cut = int(0.05 * fe)
    env = env[cut:-cut]
    mean = env.mean()
    if mean < 1e-10 or len(env) < 64:
        return 0.0, 0.0
    m = len(env)
    es = np.fft.rfft((env - mean) * np.hanning(m)) / (m * 0.5 * 0.5)     # Amplituden (Hann: Faktor 0,5)
    ef = np.fft.rfftfreq(m, 1.0 / fe)
    w = np.ones_like(ef)
    if bell:
        # Glocke um 70 Hz: darunter ist es Schwebung, darueber verschmilzt es zum Klang
        w = np.exp(-0.5 * (np.log2(np.maximum(ef, 1.0) / 70.0) / 0.9) ** 2)
    w[(ef < low) | (ef > high) | (ef > limit)] = 0.0
    depth = np.sqrt(np.sum((np.abs(es) * w) ** 2) / 1.5) / mean           # 1,5: Rauschbandbreite des Fensters
    return depth, np.mean(env ** 2)


def centres(sr):
    """Mittenfrequenzen im Abstand von einem halben ERB, 100 Hz bis 16 kHz."""
    out, fc = [], 100.0
    while fc < min(16000.0, 0.42 * sr):
        out.append(fc)
        fc += 0.5 * erb(fc)
    return out


def roughness(x, sr):
    """Rauheit, Rauheit bezogen auf alles, Flattern (alle in Prozent) und das raueste Band."""
    n = len(x)
    spec = np.fft.rfft(x)
    df = sr / n
    rough = rough_all = flutter = weight = weight_all = 0.0
    worst = (0.0, 0.0)
    for fc in centres(sr):
        env, fe = band_envelope(spec, df, n, fc)
        if env is None:
            continue
        depth, energy = modulation(env, fe, 20.0, 300.0, True, 2.0 * erb(fc))
        slow, _ = modulation(env, fe, 4.0, 20.0, False, 1e9)
        weight_all += energy
        rough_all += depth * energy
        if fc >= 200.0:
            rough += depth * energy
            flutter += slow * energy
            weight += energy
            if depth * energy > worst[0]:
                worst = (depth * energy, fc)
    return 100.0 * rough / (weight + 1e-30), 100.0 * rough_all / (weight_all + 1e-30), 100.0 * flutter / (weight + 1e-30), worst[1]


def measure_signal(sr, x):
    n = min(len(x), int(60 * sr)) // 2 * 2
    x = x[:n]
    if x.shape[1] == 1:
        x = np.repeat(x, 2, axis=1)
    left, right = x[:, 0], x[:, 1]
    mono = 0.5 * (left + right)
    rms = np.sqrt(0.5 * (np.mean(left ** 2) + np.mean(right ** 2)))
    peak = np.max(np.abs(x))

    window = np.hanning(n)
    sl, sr_ = np.fft.rfft(left * window), np.fft.rfft(right * window)
    freqs = np.fft.rfftfreq(n, 1.0 / sr)
    power = 0.5 * (np.abs(sl) ** 2 + np.abs(sr_) ** 2)
    audible = (freqs >= 20.0) & (freqs <= 20000.0)
    total = power[audible].sum() + 1e-30

    def share(lo, hi):
        return 100.0 * power[(freqs >= lo) & (freqs < hi)].sum() / total

    def related(lo, hi):
        sel = (freqs >= lo) & (freqs < hi)
        a, b = sl[sel], sr_[sel]
        return float(np.real(np.sum(a * np.conj(b))) / (np.sqrt(np.sum(np.abs(a) ** 2) * np.sum(np.abs(b) ** 2)) + 1e-30))

    rl, rr = roughness(left, sr), roughness(right, sr)
    rm = roughness(mono, sr)
    return {
        "rms": db(rms), "scheitel": db(peak / (rms + 1e-12)),
        "rau": 0.5 * (rl[0] + rr[0]), "gesamt": 0.5 * (rl[1] + rr[1]), "flattern": 0.5 * (rl[2] + rr[2]),
        "rau_bei": rl[3], "mono": rm[0],
        "u125": share(20, 125), "u250": share(20, 250), "mitte": share(1500, 5000), "luft": share(6000, 14000),
        "schwerpunkt": (freqs[audible] * power[audible]).sum() / total,
        "bass_lr": related(20, 150), "hoch_lr": related(2000, 20000),
    }


HEAD = (f"{'Datei':34s} {'RMS':>6s} {'Scheitel':>8s} {'Rauheit':>8s} {'gesamt':>7s} {'mono':>6s} {'bei':>8s} {'Flattern':>8s} "
        f"{'<125':>6s} {'<250':>6s} {'1,5-5k':>7s} {'6-14k':>8s} {'Schwerp.':>8s} {'L/R tief':>8s} {'L/R hoch':>8s}")


def row(name, r):
    return (f"{name[:34]:34s} {r['rms']:6.1f} {r['scheitel']:8.1f} {r['rau']:6.1f} % {r['gesamt']:5.1f} % {r['mono']:4.1f} % {r['rau_bei']:5.0f} Hz "
            f"{r['flattern']:6.1f} % {r['u125']:5.1f}% {r['u250']:5.1f}% {r['mitte']:6.2f}% {r['luft']:7.4f}% {r['schwerpunkt']:5.0f} Hz "
            f"{r['bass_lr']:8.2f} {r['hoch_lr']:8.2f}")


def calibrate():
    """Testsignale, an denen sich das Mass pruefen laesst."""
    sr, t = 48000, np.arange(48000 * 12) / 48000.0
    rng = np.random.default_rng(1)

    def saw(f):
        return sum(np.sin(2 * np.pi * f * k * t) / k for k in range(1, int(20000 / f)))

    signals = {
        "Sinus 1 kHz": np.sin(2 * np.pi * 1000 * t),
        "1 kHz, AM 70 Hz voll": (1 + np.cos(2 * np.pi * 70 * t)) * np.sin(2 * np.pi * 1000 * t),
        "1 kHz, AM 4 Hz voll": (1 + np.cos(2 * np.pi * 4 * t)) * np.sin(2 * np.pi * 1000 * t),
        "1 kHz, AM 12 Hz voll": (1 + np.cos(2 * np.pi * 12 * t)) * np.sin(2 * np.pi * 1000 * t),
        "Sinus 1000 und 1070 Hz": np.sin(2 * np.pi * 1000 * t) + np.sin(2 * np.pi * 1070 * t),
        "Sinus 640 und 710 Hz": np.sin(2 * np.pi * 640 * t) + np.sin(2 * np.pi * 710 * t),
        "Sinus 645 und 715 Hz": np.sin(2 * np.pi * 645 * t) + np.sin(2 * np.pi * 715 * t),
        "Sinus 1000 und 1300 Hz": np.sin(2 * np.pi * 1000 * t) + np.sin(2 * np.pi * 1300 * t),
        "Saegezahn 55 Hz": saw(55.0), "Saegezahn 110 Hz": saw(110.0), "Saegezahn 220 Hz": saw(220.0), "Saegezahn 440 Hz": saw(440.0),
        "weisses Rauschen": rng.standard_normal(len(t)),
    }
    print(HEAD)
    for name, x in signals.items():
        x = 0.2 * x / np.max(np.abs(x))
        print(row(name, measure_signal(sr, np.stack([x, x], axis=1))))


def main():
    paths = sys.argv[1:]
    if not paths:
        raise SystemExit(__doc__)
    if paths[0] == "--eichung":
        calibrate()
        return
    print(HEAD)
    for path in paths:
        sr, x = read_wav(path)
        print(row(path.split("/")[-1].replace(".wav", ""), measure_signal(sr, x)))


if __name__ == "__main__":
    main()
