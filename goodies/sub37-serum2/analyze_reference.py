"""Re-measure the BrendenAV Subsequent 37 performance from a local audio file.

Run python analyze_reference.py source.webm --output new.csv
Dependencies: numpy, imageio-ffmpeg. Keep Audio-Measurements.csv next to this file.
"""

import argparse
import csv
import subprocess
import tempfile
from pathlib import Path

import imageio_ffmpeg

import numpy as np

RATE = 24000
WINDOW = 2048
HOP = 480
FREQ = np.fft.rfftfreq(WINDOW, 1/RATE)
BAND = (FREQ >= 20) & (FREQ <= 10000)
F = FREQ[BAND]
HANN = np.hanning(WINDOW).astype("float32")


def db(x):
    return 10*np.log10(np.maximum(x, 1e-14))


def analyze(samples):
    frames = np.lib.stride_tricks.sliding_window_view(samples, WINDOW)[::HOP]
    levels = db((frames**2).mean(axis=1))
    # A relative gate suppresses rests and quiet tails.
    active = levels >= max(-75, np.percentile(levels, 95)-30)
    if active.sum() < 5:
        raise ValueError("Too few active frames")
    power = np.abs(np.fft.rfft(frames[active]*HANN, axis=1)[:,BAND])**2
    energy = power.sum(axis=0)
    bass = 100*energy[F < 150].sum()/energy.sum()
    highs = 100*energy[F >= 2000].sum()/energy.sum()
    centroid = (power * F).sum(axis=1)/power.sum(axis=1)
    lo, median, hi = np.percentile(centroid, [10, 50, 90])
    movement = np.log2(hi/lo)
    return [db(np.max(np.abs(samples))**2), np.median(levels[active]), bass, highs, median, movement]


def measure(audio, chapters):
    rows = []
    for (number, start), (_, stop) in zip(chapters, chapters[1:]):
        if not (0 <= start < stop - 1 and stop - .25 <= len(audio) / RATE):
            raise ValueError(f"Bad window for {number}")
        left, right = round((start + .25)*RATE), round((stop - .25)*RATE)
        values = analyze(audio[left:right])
        rows.append([number, start, stop, *[round(float(x),j) for x, j in zip(values, [1, 1, 1, 2, 0, 2])]])
    if len(set(r[0] for r in rows)) != len(rows):
        raise ValueError("Duplicate preset ID")
    return rows


def run(source, index, output):
    with index.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        data = list(reader)
        fields = reader.fieldnames
    windows = sorted(
        (int(row["start_s"]), int(row["end_s"]), row["serum_id"])
        for row in data if row["evidence"] == "audio_and_sysex"
    )
    if not windows or any(a[1] != b[0] for a, b in zip(windows, windows[1:])):
        raise ValueError("Check chapter boundaries")
    chapters = [(number, start) for start, _, number in windows]
    chapters.append(("end", windows[-1][1]))
    with tempfile.TemporaryDirectory() as work:
        pcm = Path(work) / "reference.f32"
        subprocess.run(
            [imageio_ffmpeg.get_ffmpeg_exe(), "-nostdin", "-loglevel", "error",
             "-i", str(source), "-map", "0:a:0", "-af",
             "pan=mono|c0=0.5*c0+0.5*c1", "-ar", str(RATE), "-f", "f32le", str(pcm)],
            check=True,
        )
        audio = np.memmap(pcm, dtype="<f4", mode="r")
        try:
            rows = measure(audio, chapters)
        finally:
            del audio
    by_id = {row[0]: row for row in rows}
    peak = max(row[3] for row in rows)
    for row in data:
        if row["evidence"] != "audio_and_sysex":
            continue
        _, _, _, maximum, level, bass, high, center, span = by_id[row["serum_id"]]
        row.update(
            bass_pct=f"{bass:.1f}", high_pct=f"{high:.2f}", centroid_hz=int(center),
            centroid_span_oct=f"{span:.2f}", peak_minus_active_rms_db=f"{maximum-level:.1f}",
            median_rms_db_rel_bank_peak=f"{level-peak:.1f}",
        )
    with output.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields, lineterminator="\n")
        writer.writeheader()
        writer.writerows(data)
    print(f"Measured {len(rows)} chapters. Wrote {len(data)} entries to {output}.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Full stereo recording aligned to the video start")
    parser.add_argument("--index", type=Path,
                        default=Path(__file__).with_name("Audio-Measurements.csv"))
    parser.add_argument("--output", type=Path, default=Path("remeasured.csv"))
    args = parser.parse_args()
    run(args.source, args.index, args.output)
