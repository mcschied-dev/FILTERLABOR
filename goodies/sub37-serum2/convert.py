"""Offline Subsequent 37 CV single-patch SysEx to Serum 2 converter."""

import argparse
import csv
import math
import re
import struct
from functools import lru_cache
from pathlib import Path

import serum2_preset_loader as serum

ROOT = Path(__file__).resolve().parent
# Word indices in the 244-word preset payload, including the 12 name words.
FIELDS = {
    "amp_attack": 158,
    "amp_decay": 160,
    "amp_delay": 162,
    "amp_hold": 163,
    "amp_release": 165,
    "amp_sustain": 167,
    "filter_attack": 171,
    "filter_decay": 173,
    "filter_delay": 175,
    "filter_hold": 176,
    "filter_release": 178,
    "filter_sustain": 180,
    "feedback": 182,
    "cutoff": 183,
    "drive": 184,
    "env_amount": 185,
    "keytrack": 186,
    "resonance": 187,
    "glide": 188,
    "lfo1_rate": 194,
    "lfo2_rate": 201,
    "mod1_filter": 208,
    "mod1_pitch": 210,
    "mod2_filter": 215,
    "mod2_pitch": 217,
    "noise": 220,
    "osc1": 221,
    "wave1": 222,
    "beat": 223,
    "frequency": 224,
    "osc2": 225,
    "wave2": 226,
    "sub": 229,
}
# Inferred from switch ordering and observed defaults, still subject to calibration.
BITS = {
    "arp": (12, 7),
    "feedback_on": (13, 3),
    "glide_on": (13, 6),
    "noise_on": (13, 11),
    "osc1_on": (13, 13),
    "duo": (13, 14),
    "sync": (13, 15),
    "osc2_on": (14, 0),
    "sub_on": (14, 3),
}


def decode(data):
    if (
        len(data) != 756
        or data[:4] != bytes.fromhex("f0 04 0c 04")
        or data[4] not in (7, 8)
        or data[-1] != 247
        or any(v > 127 for v in data[1:-1])
    ):
        raise ValueError("Expected one 756-byte Subsequent 37 editor patch")
    words = []
    for a, b, c in struct.iter_unpack("BBB", data[23:-1]):
        if not (64 <= a < 80 and b < 64 and c < 64):
            raise ValueError("Invalid 4+6+6 word")
        words.append(((a & 15) << 12) | (b << 6) | c)
    if sum(words) % 65536:
        raise ValueError("Preset checksum mismatch")
    name = struct.pack(">12H", *words[:12]).decode("ascii", "replace")
    p = {k: words[j] for k, j in FIELDS.items()}
    if max(p.values()) > 16383:
        raise ValueError("Invalid continuous parameter")
    p.update({k: (words[j] >> bit) & 1 for k, (j, bit) in BITS.items()})
    p.update(
        oct1=((words[16] >> 4) & 3) - 1,
        oct2=((words[16] >> 6) & 3) - 1,
        slope=6 * (1 + ((words[15] >> 2) & 3)),
    )
    return " ".join(name.replace(chr(0), " ").split()), p


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


@lru_cache(maxsize=400)
def wave(value, osc):
    """Synthesize one DC-free cycle using measured wave landmarks."""
    saw, square = (6240, 11368) if osc == 0 else (6112, 11248)
    width = max(0.035, 0.5 - (value - square) / (10900 if osc == 0 else 10850))
    samples = []
    for i in range(2048):
        x = i / 2048
        sine = -math.cos(math.tau * x)
        tri = 1 - 4 * abs(x - 0.5)
        ramp = 2 * x - 1
        if value < 0:
            y = sine
        elif value < 384:
            y = tri + (sine - tri) * 0.75 * (1 - value / 384)
        elif value < saw:
            y = tri + (ramp - tri) * (value - 384) / (saw - 384)
        elif value < square:
            y = ramp + ((1 if x >= 0.5 else -1) - ramp) * (value - saw) / (square - saw)
        else:
            y = float(x >= 1 - width) - width
        samples.append(y)
    mean = sum(samples) / 2048
    scale = 0.94 / max(abs(y - mean) for y in samples)
    return [f32((y - mean) * scale) for y in samples]


def seconds(raw):
    return 0.001 * 10 ** (4 * raw / 16383)


def apply_warm(tree):
    """Apply the Warm B voicing to a newly built S37 preset."""
    import numpy as np

    oscillators = [tree[f"Oscillator{i}"] for i in range(3)]
    both = all(o["plainParams"]["kParamEnable"] for o in oscillators[:2])
    for i, osc in enumerate(oscillators):
        params = osc["plainParams"]
        if not params["kParamEnable"]:
            continue
        wt = osc[f"WTOsc{i}"]
        x = np.asarray(wt["embeddedWTData"])
        k = np.arange(len(x) // 2 + 1)
        # Smooth the periodic cycle, then add mild asymmetric saturation.
        y = np.fft.irfft(np.fft.rfft(x) / np.sqrt(1 + (k / (8, 13, 7)[i]) ** 4))
        y = np.tanh(y * 0.95 + 0.07)
        y -= y.mean()
        wt["embeddedWTData"] = (y * 0.94 / max(abs(y))).astype("f").tolist()
        if both:
            params["kParamVolume"] *= (0.76, 1.02, 1.2)[i]
        elif i == 2 and any(o["plainParams"]["kParamEnable"] for o in oscillators[:2]):
            params["kParamVolume"] *= 1.2
        # Keep intentional intervals and existing detuning intact.
        if both and i == 1 and abs(params["kParamFine"]) < 2.8:
            params["kParamFine"] = -2.8
    filt = tree["VoiceFilter0"]["plainParams"]
    filt["kParamDrive"] = min(100.0, filt["kParamDrive"] + 13.0)
    # Scale both positive and negative sweeps by the reference patch ratio.
    tree["ModSlot0"]["plainParams"]["kParamAmount"] *= 40 / 48.41796875
    env = tree["Env0"]["plainParams"]
    env["kParamAttack"] = max(0.003, env["kParamAttack"])


def build(name, p, *, warm=False):
    h, t = serum.decode_preset_file(ROOT / "init.SerumPreset")

    def n(key):
        return p[key] / 16383

    def bipolar(key):
        return (p[key] - 8192) / 8192

    def level(key):
        return n(key) * p[key + "_on"]

    def params(module, **values):
        obj = t[module]
        if obj["plainParams"] == "default":
            obj["plainParams"] = {}
        obj["plainParams"].update(
            {
                "kParam" + k: float(v) if not isinstance(v, str) else v
                for k, v in values.items()
            }
        )

    levels = [level(k) for k in ("osc1", "osc2", "sub", "noise")]
    notes = []
    drum = sum(levels) < 0.09 and p["resonance"] > 11500
    if drum:
        levels[0] = 0.55
        notes.append("Sine approximation for resonant filter")
    elif not sum(levels):
        levels[2] = max(0.3, n("sub"))
        notes.append("Fallback sub voice")
    if p["sync"]:
        notes.append("Sync omitted")
    if p["duo"]:
        notes.append("Duo reduced to mono")
    if p["arp"]:
        notes.append("Play manually")
    gain = 0.68 / max(1, sum(levels) ** 0.65)
    tuning = 7 * bipolar("frequency") + 12 * math.log2(1 + 3.5 * bipolar("beat") / 220)
    for i, (octave, shape) in enumerate(
        [(p["oct1"], p["wave1"]), (p["oct2"], p["wave2"]), (p["oct1"] - 1, 11368)]
    ):
        if i == 0 and drum:
            shape, octave = -1, (0 if name.upper() == "WHISTLE" else -1)
        module = f"Oscillator{i}"
        pitch = tuning if i == 1 else 0
        params(
            module,
            Enable=levels[i] > 0,
            Volume=levels[i] * gain,
            Octave=octave,
            Pitch=round(pitch),
            Fine=100 * (pitch - round(pitch)),
        )
        if levels[i]:
            t[module][f"WTOsc{i}"] = {
                "embeddedWTData": wave(shape, i if i < 2 else 0),
                "flex": {},
                "interpolateAfterLoad": 0,
                "plainParams": "default",
                "tableDisplayName": "S37 " + ("Sine" if shape < 0 else str(shape)),
            }
    if levels[3]:
        params("Oscillator3", Enable=1, Volume=0.55 * gain * levels[3])
        t["Oscillator3"]["NoiseOsc3"].update(
            relativePathToNoiseSample="Analog/ARP pink.wav", numFrames=135341
        )
    params(
        "Global0",
        MonoToggle=1,
        PortamentoTime=seconds(p["glide"]) if p["glide_on"] and p["glide"] else 0,
    )
    for i, src in enumerate(["amp", "filter"]):
        params(
            f"Env{i}",
            Attack=seconds(p[src + "_attack"]),
            Decay=seconds(p[src + "_decay"]),
            Sustain=math.sqrt(n(src + "_sustain")),
            Release=seconds(p[src + "_release"]),
            Hold=seconds(p[src + "_hold"]) if p[src + "_hold"] else 0,
        )
    hz = 20 * 1000 ** n("cutoff")
    cutoff = math.log(hz / 8.18, 2697)
    params(
        "VoiceFilter0",
        Enable=1,
        Type={6: "MgL6", 12: "L12", 18: "MgL18", 24: "LadderMg"}[p["slope"]],
        Freq=max(0.35, cutoff) if drum else cutoff,
        Reso=(30 if drum else 84) * n("resonance"),
        Drive=52 * n("drive") + 14 * level("feedback"),
        KeyTrack=n("keytrack") > 0.5,
    )

    def mod(slot, module, param, number, amount):
        t[f"ModSlot{slot}"] = {
            "destModuleID": 0,
            "destModuleParamID": number,
            "destModuleParamName": "kParam" + param,
            "destModuleTypeString": module,
            "source": [3, 0],
            "plainParams": {"kParamAmount": float(amount)},
        }

    mod(0, "VoiceFilter", "Freq", 3, 80 * bipolar("env_amount"))
    if drum:
        mod(1, "Oscillator", "Pitch", 4, max(0, 76 * bipolar("env_amount")))
    if warm:
        apply_warm(t)
        notes.append("Warm B")
    serum.set_preset_metadata(
        h,
        t,
        presetName=name,
        presetAuthor="S37 Study",
        presetDescription="Subsequent 37 CV approximation. " + ". ".join(notes),
        tags=["Wavetable", "Mono"],
    )
    return serum.encode_preset(h, t), notes


def convert(source, out, *, warm=False):
    paths = [source] if source.is_file() else sorted(source.glob("*.[sS][yY][xX]"))
    if not paths:
        raise ValueError("No single-patch .syx files found")
    out.mkdir(parents=True, exist_ok=True)
    rows = []
    for i, path in enumerate(paths, 1):
        try:
            name, p = decode(path.read_bytes())
            name = re.sub(r"[^A-Za-z0-9 ._()+#-]", "_", name).strip(" .") or "Patch"
            if warm:
                name += " - Warm B"
            raw, notes = build(name, p, warm=warm)
            h, _t = serum.decode_preset_bytes(raw)
            if h["presetName"] != name or not serum.convert_preset_bytes(raw):
                raise ValueError("Serum state validation failed")
        except Exception as e:
            raise ValueError(f"{path.name}: {e}") from e
        filename = f"{i:03d} {name}.SerumPreset"
        (out / filename).write_bytes(raw)
        rows.append(dict(file=filename, source=path.name, notes=" / ".join(notes), **p))
    with (out / "mapping.csv").open("w", encoding="utf-8-sig", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=rows[0])
        writer.writeheader()
        writer.writerows(rows)
    print(f"Converted and decoded {len(rows)} presets in {out}")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path)
    cli.add_argument("--warm", action="store_true", help="Apply the Warm B voicing")
    args = cli.parse_args()
    convert(args.source, args.output, warm=args.warm)
