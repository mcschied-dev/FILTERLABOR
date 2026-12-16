"""Misst eine Aufnahme: Pegel, Terzspektrum, staerkste Teiltoene und ihre Breite, Stereo, Bewegung."""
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
            tag, ch, sr, _, _, bits = fmt
            if bits == 32:
                x = np.frombuffer(body[:len(body) // 4 * 4], dtype="<f4")
            else:
                x = np.frombuffer(body[:len(body) // 2 * 2], dtype="<i2") / 32768.0
            return sr, x.reshape(-1, ch).astype(np.float64)
        pos += 8 + size + (size & 1)
    raise SystemExit("keine Daten")


def db(v):
    return 20 * np.log10(np.maximum(v, 1e-12))


NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def note(f):
    m = 69 + 12 * np.log2(f / 440.0)
    n = int(round(m))
    return "%s%d %+3.0f ct" % (NAMES[n % 12], n // 12 - 1, 100 * (m - n))


sr, x = read_wav(sys.argv[1])
label = sys.argv[2] if len(sys.argv) > 2 else sys.argv[1]
n = len(x)
L, R = x[:, 0], x[:, 1]
M, S = 0.5 * (L + R), 0.5 * (L - R)
print("== %s: %.2f s, %d Hz" % (label, n / sr, sr))
print("Pegel: RMS L %.1f dB, R %.1f dB, Spitze %.1f dB, Crest %.1f dB" % (
    db(np.sqrt(np.mean(L ** 2))), db(np.sqrt(np.mean(R ** 2))), db(np.max(np.abs(x))),
    db(np.max(np.abs(x))) - db(np.sqrt(np.mean(x ** 2)))))
print("Stereo: Korrelation L/R %.2f, Seite zu Mitte %.1f dB" % (
    np.corrcoef(L, R)[0, 1], db(np.sqrt(np.mean(S ** 2))) - db(np.sqrt(np.mean(M ** 2)))))

# Terzspektrum (Welch ueber die ganze Aufnahme), dazu Korrelation je Band
N = 1 << 15
hop = N // 4
win = np.hanning(N)
frames = range(0, n - N, hop)
PL = np.zeros(N // 2 + 1)
PR = np.zeros(N // 2 + 1)
PX = np.zeros(N // 2 + 1, dtype=complex)
for s in frames:
    a = np.fft.rfft(L[s:s + N] * win)
    b = np.fft.rfft(R[s:s + N] * win)
    PL += np.abs(a) ** 2
    PR += np.abs(b) ** 2
    PX += a * np.conj(b)
freqs = np.fft.rfftfreq(N, 1 / sr)
P = PL + PR
total = P.sum()
print("Terzbaender (dB relativ zur Summe, Korrelation L/R im Band):")
centres = 1000.0 * 2.0 ** (np.arange(-17, 13) / 3.0)
line = []
for fc in centres:
    lo, hi = fc / 2 ** (1 / 6), fc * 2 ** (1 / 6)
    k = (freqs >= lo) & (freqs < hi)
    if not k.any():
        continue
    p = P[k].sum()
    corr = np.real(PX[k].sum()) / np.sqrt(PL[k].sum() * PR[k].sum() + 1e-30)
    line.append("%6.0f Hz %6.1f dB  %+.2f" % (fc, 10 * np.log10(p / total + 1e-30), corr))
for i in range(0, len(line), 3):
    print("   " + "   |   ".join(line[i:i + 3]))

cent = np.sum(freqs * P) / total
print("Schwerpunkt %.0f Hz, 50 %% der Energie unter %.0f Hz, 90 %% unter %.0f Hz, 99 %% unter %.0f Hz" % (
    cent, freqs[np.searchsorted(np.cumsum(P) / total, 0.5)], freqs[np.searchsorted(np.cumsum(P) / total, 0.9)],
    freqs[np.searchsorted(np.cumsum(P) / total, 0.99)]))

# staerkste Teiltoene: feines Spektrum der Mitte ueber alles, Gipfel und ihre Breite (-6 dB)
big = 1 << int(np.floor(np.log2(n)))
seg = M[(n - big) // 2:(n - big) // 2 + big] + 0.0
spec = np.abs(np.fft.rfft(seg * np.hanning(big)))
f2 = np.fft.rfftfreq(big, 1 / sr)
res = sr / big
mag = db(spec / spec.max())
peaks = []
lim = (f2 > 25) & (f2 < 12000)
idx = np.where(lim)[0]
order = idx[np.argsort(spec[idx])[::-1]]
taken = np.zeros(len(spec), bool)
for k in order:
    if taken[k] or spec[k] < spec[k - 1] or spec[k] < spec[k + 1]:
        continue
    lo = k
    while lo > 1 and spec[lo] > 0.5 * spec[k]:
        lo -= 1
    hi = k
    while hi < len(spec) - 2 and spec[hi] > 0.5 * spec[k]:
        hi += 1
    guard = max(3, int(f2[k] * 0.02 / res))
    taken[max(0, k - guard):k + guard] = True
    peaks.append((f2[k], mag[k], (hi - lo) * res))
    if len(peaks) >= 28:
        break
peaks.sort()
print("Staerkste Teiltoene der Mitte (Aufloesung %.2f Hz): Frequenz, Pegel, Breite bei -6 dB, Ton" % res)
for f, m, w in peaks:
    print("   %8.2f Hz  %6.1f dB  %5.2f Hz  %s" % (f, m, w, note(f)))

# Tonalitaet: wie viel Energie steckt in schmalen Linien, wie viel im Teppich dazwischen
k = (f2 > 60) & (f2 < 8000)
p = spec[k] ** 2
flat = np.exp(np.mean(np.log(p + 1e-30))) / np.mean(p)
srt = np.sort(p)[::-1]
print("Spektrale Flachheit 60 Hz bis 8 kHz: %.4f (0 = reine Linien, 1 = Rauschen), 1 %% der Linien tragen %.0f %% der Energie" % (
    flat, 100 * srt[:max(1, len(srt) // 100)].sum() / srt.sum()))

# Bewegung: Huellkurve je Oktavband (50 ms Fenster), Schwankung und haeufigste Rate
print("Bewegung je Oktavband (Huellkurve in 50 ms Schritten): Pegel, Schwankung in dB (Spanne 5 bis 95 %), staerkste Rate")
w = int(0.05 * sr)
Nf = 4096
for fc in [62.5, 125, 250, 500, 1000, 2000, 4000, 8000]:
    lo, hi = fc / np.sqrt(2), fc * np.sqrt(2)
    spec_all = np.fft.rfft(M)
    fa = np.fft.rfftfreq(n, 1 / sr)
    spec_all[(fa < lo) | (fa >= hi)] = 0
    band = np.fft.irfft(spec_all, n)
    env = np.sqrt(np.convolve(band ** 2, np.ones(w) / w, mode="valid")[::w // 2])
    e = db(env)
    spread = np.percentile(e, 95) - np.percentile(e, 5)
    d = env - env.mean()
    sp = np.abs(np.fft.rfft(d * np.hanning(len(d))))
    fr = np.fft.rfftfreq(len(d), (w // 2) / sr)
    kk = np.argmax(sp[1:]) + 1
    print("   %6.0f Hz  %6.1f dB  Spanne %5.1f dB  Rate %.2f Hz" % (fc, db(np.sqrt(np.mean(band ** 2))), spread, fr[kk]))
