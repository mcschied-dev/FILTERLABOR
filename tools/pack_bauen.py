#!/usr/bin/env python3
"""Generator of the preset pack "Wandel" (own drone presets as XML files, installable by double click).

Run from the project folder (needs the CMake target pack_test, which reports ids, ranges and defaults of the plugin):

    cmake --build build --target pack_test
    python3 -I tools/pack_bauen.py          writes presets/wandel-pack/*.xml (same input, same bytes)
    python3 -I tools/pack_bauen.py --zip    additionally build/Filterlabor-Wandel-Pack.zip for handing on

The 16 presets are defined below as plain data: parameter id to real value (Hz, dB, 0..1, choice index), on top of
the defaults of the plugin and a few pack wide settings. Helpers expand a factory reverb or EQ preset, an own reverb
setting, an own EQ curve and the Found Sounds of the Ambient view into their parameters.

Refused before anything is written: a name longer than 48 characters, a factory preset name (read from
Source/DronePresets.h), an en or em dash anywhere, an unknown or foreign parameter id, a value outside the range of its
parameter, a choice that is not a whole number, a partner that does not name its partner back.
"""
import json
import os
import re
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PACK = os.path.join(ROOT, "presets", "wandel-pack")
CHECKER = os.path.join(ROOT, "build", "pack_test_artefacts", "Release", "pack_test")
ZIP = os.path.join(ROOT, "build", "Filterlabor-Wandel-Pack.zip")
ZIP_FOLDER = "Filterlabor Wandel-Pack"
DASHES = ("\u2013", "\u2014")
RESERVED = ("Mein Drone", "M666ein Drone")        # already in the user's own folder

# Readable names for choice indices (the order of the plugin's choice lists, checked against them below)
ROOTS = {n: i for i, n in enumerate(["C", "Cis", "D", "Dis", "E", "F", "Fis", "G", "Gis", "A", "Ais", "H"])}
MOODS = {n: i for i, n in enumerate(["Grund", "Quinte", "Moll", "Dur", "Sus2", "Sus4", "Dunkel", "Moll7", "DurMaj7",
                                     "Dom7", "Vermindert", "DurAdd9"])}
WAVES = {"Saw": 0, "Square": 1, "Tri": 2, "Sine": 3}
SOURCES = {"Kl": 0, "Schw": 1, "Ober": 2, "Atem": 3, "Chor": 4, "Schale": 5}
SLOPES = {"6dB": 0, "12dB": 1, "18dB": 2, "24dB": 3}
FUGUES = {"Air": 9, "Praeludium": 10, "Cello": 11, "Bourree": 12, "Goldberg": 13, "CisMoll": 14}
FUGUE_MODES = {"Akkorde": 0, "Melodie": 1, "Beides": 2}
REV_MODES = {"Raum": 0, "Halle": 1, "Platte": 2, "Weite": 3}
REV_PITCH = {"+12": 0, "+7": 1, "+19": 2, "-12": 3}
EQ_TYPES = {"Aus": 0, "LowCut": 1, "LowShelf": 2, "Bell": 3, "Notch": 4, "BandPass": 5, "HighShelf": 6, "HighCut": 7}
CATEGORIES = ["hydrophone", "geophone", "field", "contact", "factory", "roomTone", "shortwave", "metal", "ice",
              "thunder", "bunker", "underwater"]                                    # found::CategoryIndex


def fail(text):
    sys.exit("pack_bauen: " + text)


def describe():
    """Ids, ranges and defaults as the plugin reports them (pack_test --describe)."""
    if not os.path.exists(CHECKER):
        fail("%s fehlt, zuerst: cmake --build build --target pack_test" % CHECKER)
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "describe.json")
        subprocess.run([CHECKER, "--describe", out], check=True, stdout=subprocess.DEVNULL)
        with open(out, encoding="utf-8") as f:
            return json.load(f)


def factory_names():
    """Names of the factory drone presets, read from the table in Source/DronePresets.h."""
    with open(os.path.join(ROOT, "Source", "DronePresets.h"), encoding="utf-8") as f:
        text = f.read()
    table = text[text.index("inline constexpr DronePreset all[count]"):]
    table = table[:table.index("\n    };")]
    return set(re.findall(r'^\s*\{ "([^"]+)",', table, re.M))


def presets(info):
    """The 16 presets. Returns a list of (name, partner, values)."""
    params = {p["id"]: p for p in info["params"]}
    halls, eqs = info["reverbPresets"], info["eqPresets"]

    def hall(name, mix):
        """A factory reverb preset with its mix."""
        return dict(halls[name], revMix=mix)

    def own_hall(mode, decay, size, pre, diffusion, damp, lowcut, mod, width, mix, shimmer=0.0, pitch="+12"):
        """An own reverb setting (checked by pack_test: matches no factory reverb preset)."""
        return dict(revMode=REV_MODES[mode], revDecay=decay, revSize=size, revPreDelay=pre, revDiffusion=diffusion,
                    revDamp=damp, revLowCut=lowcut, revMod=mod, revWidth=width, revShimmer=shimmer,
                    revPitch=REV_PITCH[pitch], revMix=mix)

    def no_hall():
        """Mix 0 and the default reverb controls, as a factory preset without reverb stores them."""
        return {k: params[k]["default"] for k in halls["Holzraum"]} | {"revMix": 0.0}

    def eq_preset(name):
        return dict(eqs[name], eqOn=1)

    def own_eq(band, kind, freq, gain, q):
        """An own EQ curve: one band does one gentle thing, the other three stay in their default setting."""
        values = {k: params[k]["default"] for k in eqs["Samt"]}
        values.update({"eq%dType" % band: EQ_TYPES[kind], "eq%dFreq" % band: freq, "eq%dGain" % band: gain,
                       "eq%dQ" % band: q, "eqOn": 1})
        return values

    def no_eq():
        return {k: params[k]["default"] for k in eqs["Samt"]} | {"eqOn": 0}

    def strip(category):
        """Track mixer by the same rule as the factory group "Ambient Drones" (factoryPresetValues)."""
        detail = category in ("ice", "metal", "shortwave")
        low = category in ("geophone", "underwater", "thunder")
        return (-5.0 if detail else -1.0, 250.0 if detail else (65.0 if low else 105.0), 1700.0 if low else 6500.0,
                0.95 if detail else 0.62, 0.73 if detail else 0.42)

    def found(categories, level, density, tone, reverb, tracks):
        """Found Sounds coupled to the drone ("Mit Drone"), without track assignments: the plugin picks from the
        local library. tracks: the category whose mixer rule each of the three tracks gets."""
        values = {"foundLink": 1, "foundOn": 1, "foundLevel": level, "foundDensity": density, "foundTone": tone,
                  "foundReverb": reverb}
        for i, c in enumerate(CATEGORIES):
            values["foundCat%d" % (i + 1)] = 1 if c in categories else 0
        for i, c in enumerate(tracks):
            g, hp, lp, send, rnd = strip(c)
            values.update({"sample%dGain" % (i + 1): g, "sample%dHP" % (i + 1): hp, "sample%dLP" % (i + 1): lp,
                           "sample%dSend" % (i + 1): send, "sample%dRandom" % (i + 1): rnd})
        return values

    def tone(root, octave, mood, wave, sources, layers):
        return {"droneRoot": ROOTS[root], "droneOct": octave, "droneMood": MOODS[mood], "droneWave": WAVES[wave],
                **{"droneSrc%d" % (i + 1): SOURCES[s] for i, s in enumerate(sources)},
                **{"droneL%d" % (i + 1): v for i, v in enumerate(layers)}}

    def motion(move, tempo, beat, drift, filter_move, width, noise=0.0, noise_color=800.0):
        return {"droneMove": move, "droneTempo": tempo, "droneBeat": beat, "droneDrift": drift,
                "droneFilterMove": filter_move, "droneWidth": width, "droneNoise": noise,
                "droneNoiseColor": noise_color}

    def filt(cutoff, resonance, drive, slope, bass=0.3, saturation=1.0):
        return {"cutoff": cutoff, "resonance": resonance, "drive": drive, "slope": SLOPES[slope], "bassComp": bass,
                "saturation": saturation}

    def bach(piece, mode, cycle):
        return {"droneFugue": FUGUES[piece], "droneFugueMode": FUGUE_MODES[mode], "droneFugueCycle": cycle}

    def ensemble(density, change, hold=False):
        return {"droneEnsemble": 1, "droneDensity": density, "droneChange": change, "droneHold": 1 if hold else 0}

    return [
        # Journey pair 1: low tide and high tide, root D in both
        ("Ebbe", "Flut", {
            **tone("D", 1, "Quinte", "Sine", ["Kl", "Ober", "Atem", "Ober", "Atem"], [0.55, 0.8, 0.4, 0.55, 0.0]),
            **motion(0.3, 0.45, 0.3, 1.2, 0.25, 0.7),
            **filt(1300, 0.08, -3.0, "18dB", bass=0.35, saturation=0.6),
            **bach("Goldberg", "Akkorde", 480),
            **hall("Stilles Gewölbe", 0.28),
            "droneLevel": -0.05, "droneLift": 1, "droneSmooth": 0.6, "droneAir": 0.12, "droneDetune": 0.3,
        }),
        ("Flut", "Ebbe", {
            **tone("D", 1, "Quinte", "Sine", ["Kl", "Kl", "Atem", "Schale", "Atem"], [0.35, 0.7, 0.75, 0.6, 0.3]),
            **motion(0.6, 0.9, 0.6, 2.5, 0.6, 0.95, noise=0.04, noise_color=1500),
            **filt(2600, 0.1, -2.0, "12dB"),
            **bach("Cello", "Melodie", 300),
            **own_hall("Weite", 12.0, 1.9, 50.0, 0.88, 4000.0, 140.0, 0.25, 0.95, mix=0.32),
            **own_eq(2, "Bell", 260.0, -1.5, 1.0),
            "droneLevel": -0.04, "droneLift": 1, "droneSmooth": 0.8, "droneAir": 0.25, "droneThin": 0.8,
            "droneFade": 0.4,
        }),
        # Journey pair 2: calm and storm, root A in both (Sus2 and minor)
        ("Windstille", "Sturmnacht", {
            **tone("A", 1, "Sus2", "Tri", ["Kl", "Ober", "Kl", "Ober", "Kl"], [0.45, 0.75, 0.55, 0.45, 0.2]),
            **motion(0.15, 0.4, 0.2, 0.8, 0.1, 0.75),
            **filt(1900, 0.06, -3.0, "12dB"),
            **hall("Lichte Halle", 0.25),
            "droneLevel": 0.30, "droneLift": 1, "droneSmooth": 0.7, "droneAir": 0.3, "droneAirLines": 0.1,
            "droneDetune": 0.0,
        }),
        ("Sturmnacht", "Windstille", {
            **tone("A", 1, "Moll", "Saw", ["Ober", "Atem", "Schw", "Chor", "Atem"], [0.6, 0.7, 0.55, 0.6, 0.35]),
            **motion(0.75, 1.4, 0.8, 4.0, 1.2, 0.95, noise=0.2, noise_color=900),
            **filt(850, 0.15, 0.0, "24dB", bass=0.4),
            **ensemble(0.6, 40.0),
            **hall("Große Halle", 0.3),
            **found(["thunder"], -12.0, 0.85, 1400.0, 0.45, ["thunder"] * 3),
            "droneLevel": 4.56, "droneSmooth": 0.6,
        }),
        # Journey pair 3: first frost and thaw, root E in both (Sus4 and fifth)
        ("Erster Frost", "Tauwetter", {
            **tone("E", 1, "Sus4", "Sine", ["Kl", "Ober", "Schale", "Schale", "Kl"], [0.3, 0.65, 0.7, 0.55, 0.3]),
            **motion(0.35, 0.6, 0.5, 1.0, 0.3, 0.9),
            **filt(3400, 0.08, -3.0, "12dB"),
            **own_hall("Halle", 9.5, 1.6, 35.0, 0.85, 7500.0, 200.0, 0.3, 1.0, mix=0.28, shimmer=0.25, pitch="+12"),
            **found(["ice"], -14.0, 0.7, 4500.0, 0.5, ["ice"] * 3),
            "droneLevel": 1.00, "droneLift": 1, "droneSmooth": 0.3, "droneAir": 0.45, "droneAirLines": 0.2,
        }),
        ("Tauwetter", "Erster Frost", {
            **tone("E", 1, "Quinte", "Tri", ["Kl", "Kl", "Atem", "Chor", "Atem"], [0.5, 0.75, 0.6, 0.5, 0.25]),
            **motion(0.55, 0.8, 0.7, 2.0, 0.5, 0.9, noise=0.06, noise_color=1200),
            **filt(1700, 0.1, -2.0, "18dB", bass=0.35),
            **hall("Konzerthalle", 0.3),
            **own_eq(4, "HighShelf", 5000.0, -2.0, 0.71),
            **found(["hydrophone", "underwater"], -13.0, 0.75, 2200.0, 0.4, ["hydrophone", "underwater", "hydrophone"]),
            "droneLevel": 0.32, "droneLift": 2, "droneSmooth": 0.8, "droneAir": 0.15, "droneFade": 0.3,
        }),
        # Journey pair 4: morning and evening choir, roots F and C (a fifth apart)
        ("Morgenchor", "Abendchor", {
            **tone("F", 1, "Dur", "Sine", ["Kl", "Ober", "Chor", "Atem", "Atem"], [0.3, 0.7, 0.6, 0.8, 0.35]),
            **motion(0.4, 0.6, 0.45, 1.5, 0.3, 0.85),
            **filt(2400, 0.08, -2.0, "12dB"),
            **bach("Air", "Beides", 420),
            **hall("Stilles Gewölbe", 0.3),
            **eq_preset("Vokalklarheit"),
            "droneLevel": 0.10, "droneLift": 2, "droneSmooth": 0.75, "droneAir": 0.2, "droneThin": 0.6,
            "droneFade": 0.35,
        }),
        ("Abendchor", "Morgenchor", {
            **tone("C", 1, "Quinte", "Sine", ["Kl", "Ober", "Chor", "Atem", "Schale"], [0.45, 0.7, 0.45, 0.4, 0.25]),
            **motion(0.25, 0.4, 0.3, 1.0, 0.15, 0.8),
            **filt(1500, 0.05, -4.0, "18dB", bass=0.4, saturation=0.0),
            **bach("Praeludium", "Akkorde", 600),
            **own_hall("Platte", 3.2, 1.35, 15.0, 0.75, 4200.0, 170.0, 0.15, 0.95, mix=0.3),
            "droneLevel": 4.53, "droneLift": 2, "droneSmooth": 0.8, "droneAir": 0.08, "droneThin": 0.6, "droneDetune": 0.5,
        }),
        # Radio: shortwave and electromagnetic field
        ("Ferne Sender", None, {
            **tone("G", 1, "Quinte", "Square", ["Ober", "Ober", "Kl", "Schw", "Atem"], [0.45, 0.7, 0.45, 0.4, 0.25]),
            **motion(0.45, 0.7, 0.5, 3.0, 0.5, 0.9, noise=0.08, noise_color=2500),
            **filt(2000, 0.1, -2.0, "18dB"),
            **ensemble(0.45, 75.0),
            **hall("Feine Platte", 0.25),
            **own_eq(3, "Bell", 1600.0, -2.0, 1.0),
            **found(["shortwave", "field"], -16.0, 0.6, 3500.0, 0.35, ["shortwave", "field", "shortwave"]),
            "droneLevel": 4.56, "droneLift": 1, "droneSmooth": 0.8, "droneAir": 0.1,
        }),
        # Headphones: built like the factory ones (Fat 0, no reverb, no EQ, companions far from the ear tones)
        ("Schwebung 6 Hz (Kopfhörer)", None, {
            **tone("C", 1, "Quinte", "Sine", ["Kl", "Kl", "Kl", "Kl", "Kl"], [0.4, 0.65, 0.45, 0.35, 0.0]),
            **motion(0.3, 0.4, 0.18, 0.8, 0.3, 0.66),
            **filt(1100, 0.08, -3.0, "24dB"),
            **no_hall(),
            "droneLevel": -3.97, "droneBinaural": 6.0, "droneBinauralLevel": -20.0,
        }),
        # Calm canvases for the sound surface: few layers, the middle of the spectrum left free, filter open
        ("Leinwand", None, {
            **tone("D", 1, "Quinte", "Sine", ["Kl", "Ober", "Kl", "Kl", "Atem"], [0.5, 0.75, 0.0, 0.0, 0.4]),
            **motion(0.2, 0.4, 0.3, 0.8, 0.15, 0.8),
            **filt(5500, 0.04, -3.0, "12dB"),
            **hall("Lichte Halle", 0.22),
            "droneLevel": 1.21, "droneLift": 2, "droneSmooth": 0.7, "droneAir": 0.35, "droneAirLines": 0.15,
            "droneDetune": 0.2,
        }),
        ("Grundierung", None, {
            **tone("G", 1, "Quinte", "Sine", ["Kl", "Ober", "Kl", "Kl", "Schale"], [0.45, 0.8, 0.0, 0.0, 0.35]),
            **motion(0.25, 0.5, 0.35, 1.0, 0.2, 0.75),
            **filt(4500, 0.05, -3.0, "12dB"),
            **hall("Holzraum", 0.2),
            "droneLevel": 0.47, "droneLift": 2, "droneSmooth": 0.6, "droneAir": 0.2,
        }),
        # Parents for "Mutieren": at least three loud layers, level control away from its limits
        ("Wurzelwerk", None, {
            **tone("C", 1, "Moll", "Sine", ["Kl", "Ober", "Atem", "Chor", "Atem"], [0.4, 0.8, 0.7, 0.7, 0.3]),
            **motion(0.45, 0.6, 0.45, 2.0, 0.4, 0.85, noise=0.02),
            **filt(2000, 0.1, -2.0, "18dB", bass=0.35, saturation=0.75),
            **ensemble(0.7, 30.0, hold=True),
            **hall("Kathedrale", 0.3),
            "droneLevel": 1.93, "droneLift": 1, "droneSmooth": 0.85, "droneAir": 0.15, "droneThin": 0.6,
        }),
        ("Keimblatt", None, {
            **tone("F", 1, "Sus2", "Sine", ["Kl", "Schale", "Ober", "Atem", "Ober"], [0.45, 0.7, 0.75, 0.6, 0.3]),
            **motion(0.5, 0.7, 0.5, 1.5, 0.4, 0.9),
            **filt(2800, 0.08, -2.0, "12dB"),
            **hall("Weite", 0.25),
            **eq_preset("Sanfte Präsenz"),
            "droneLevel": -0.75, "droneLift": 1, "droneSmooth": 0.5, "droneAir": 0.2,
        }),
        # Deliberately rougher, the only two with the Fat stage
        ("Rostige Saite", None, {
            **tone("E", 1, "Quinte", "Saw", ["Ober", "Kl", "Schw", "Kl", "Atem"], [0.5, 0.6, 0.6, 0.35, 0.2]),
            **motion(0.55, 1.0, 0.8, 4.0, 0.7, 0.75, noise=0.03),
            **filt(1100, 0.25, 2.0, "24dB", bass=0.4),
            **hall("Dunkle Platte", 0.25),
            "droneLevel": -2.38, "droneSmooth": 0.3, "fat": 0.14, "fatColor": 0.25,
        }),
        ("Kesselhaus", None, {
            **tone("D", 1, "Dunkel", "Square", ["Ober", "Kl", "Schw", "Atem", "Kl"], [0.55, 0.6, 0.5, 0.3, 0.2]),
            **motion(0.45, 0.6, 0.6, 3.0, 0.5, 0.6, noise=0.05, noise_color=500),
            **filt(700, 0.2, 1.0, "24dB", bass=0.4),
            **hall("Kleiner Raum", 0.2),
            **own_eq(1, "LowShelf", 150.0, -2.5, 0.71),
            "droneLevel": -3.56, "droneSmooth": 0.4, "fat": 0.1, "fatColor": 0.2,
        }),
    ]


# Pack wide settings on top of the plugin defaults: no Fat, no noise, no reverb, EQ off, no binaural beat, Smooth,
# Air, Untangle off, base mode, Found Sounds free (a preset with Found Sounds sets them itself).
PACK_BASE = {
    "droneNoise": 0.0, "droneDrift": 1.0, "fat": 0.0, "fatColor": 0.3, "droneBinaural": 0.0,
    "droneBinauralLevel": -24.0, "droneFugue": 0, "droneFugueMode": 2, "droneFugueCycle": 60.0, "foundLink": 0,
}


def check_choices(info):
    """The readable names above must match the plugin's choice lists."""
    params = {p["id"]: p for p in info["params"]}
    fugues = params["droneFugue"]["choices"]
    expect = {"Air": "Air", "Praeludium": "Präludium", "Cello": "Cello", "Bourree": "Bourrée", "Goldberg": "Goldberg",
              "CisMoll": "cis-Moll"}
    for key, value in FUGUES.items():
        if not fugues[value].startswith(expect[key]):
            fail("Bach-Stück %s steht nicht auf %d (%s)" % (key, value, fugues[value]))
    if params["droneWave"]["choices"] != ["Saw", "Square", "Triangle", "Sine"]:
        fail("Wellen haben eine andere Reihenfolge")
    if params["droneSrc1"]["choices"] != ["Classic", "Swarm", "Overtones", "Breath", "Choir", "Bowl"]:
        fail("Tongeneratoren haben eine andere Reihenfolge")
    if len(params["droneMood"]["choices"]) != len(MOODS) or len(params["droneRoot"]["choices"]) != len(ROOTS):
        fail("Stimmungen oder Grundtöne haben eine andere Zahl")
    if params["eq1Type"]["choices"][EQ_TYPES["HighShelf"]] != "High Shelf" or params["revMode"]["choices"][REV_MODES["Platte"]] != "Plate":
        fail("EQ-Arten oder Hallarten haben eine andere Reihenfolge")


def number(value, param):
    """Text of a value: whole numbers for choices and switches, otherwise up to six significant digits."""
    if param["interval"] >= 1.0:
        return str(int(round(value)))
    text = "%.6g" % value
    return "0" if text == "-0" else text


def xml_escape(text):
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;").replace('"', "&quot;")


def build(info):
    params = info["params"]
    by_id = {p["id"]: p for p in params}
    base_ids = [p["id"] for p in params if not p["found"]]
    all_ids = [p["id"] for p in params]
    factory = factory_names()
    if set(info["factoryNames"][1:]) != factory:
        fail("Namen der Werkspresets aus Source/DronePresets.h und aus dem Plugin weichen ab")
    defaults = {p["id"]: p["default"] for p in params}

    files = {}
    errors = []
    table = presets(info)
    names = [n for n, _, _ in table]
    partners = {n: p for n, p, _ in table}
    for name, partner, values in table:
        where = "%s: " % name
        if len(name) > 48: errors.append(where + "Name länger als 48 Zeichen")
        if name in factory: errors.append(where + "Name eines Werkspresets")
        if name in RESERVED: errors.append(where + "Name ist schon im Ordner des Nutzers")
        if names.count(name) > 1: errors.append(where + "Name doppelt")
        if any(c in name for c in '/\\:*?"<>|') or name != name.strip(): errors.append(where + "Zeichen, die kein Dateiname tragen kann")
        if partner is not None and partners.get(partner) != name: errors.append(where + "Partner %s nennt nicht zurück" % partner)
        unknown = [k for k in values if k not in by_id]
        if unknown: errors.append(where + "unbekannte id " + ", ".join(unknown))
        with_found = values.get("foundOn") is not None
        ids = all_ids if with_found else base_ids
        foreign = [k for k in values if k in by_id and k not in ids]
        if foreign: errors.append(where + "id gehört nicht in ein Preset ohne Fundklänge: " + ", ".join(foreign))
        merged = {k: defaults[k] for k in ids}
        merged.update({k: v for k, v in PACK_BASE.items() if k in merged})
        merged.update(values)
        lines = []
        for k in ids:
            p, v = by_id[k], float(merged[k])
            if v < p["min"] - 1e-6 or v > p["max"] + 1e-6:
                errors.append(where + "%s = %g außerhalb %g .. %g" % (k, v, p["min"], p["max"]))
            if p["interval"] >= 1.0 and abs(v - round(v)) > 1e-9:
                errors.append(where + "%s = %g ist keine ganze Zahl" % (k, v))
            lines.append('  <P id="%s" value="%s"/>' % (k, number(v, p)))
        head = '<DronePreset name="%s" version="1"%s>' % (
            xml_escape(name), ' partner="%s"' % xml_escape(partner) if partner else "")
        files[name + ".xml"] = '<?xml version="1.0" encoding="UTF-8"?>\n\n' + head + "\n" + "\n".join(lines) + "\n</DronePreset>\n"

    for name, text in files.items():
        if any(d in text or d in name for d in DASHES):
            errors.append(name + ": Halbgeviert- oder Geviertstrich")
    if errors:
        fail("abgewiesen, nichts geschrieben:\n  " + "\n  ".join(errors))
    return files


def check_installer(files):
    """The installer carries the list of pack files as a literal Bash array. It has to name exactly the presets
    written here, one quoted entry per line. This checks the agreed format, it is no Bash parser."""
    path = os.path.join(PACK, "Installieren.command")
    if not os.path.isfile(path):
        fail("Installieren.command fehlt im Pack-Ordner")
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    starts = re.findall(r'(?m)^[ \t]*names[ \t]*\+?=', text)
    block = re.search(r'(?ms)^names=\(\n(.*?)^\)$', text)
    if len(starts) != 1 or block is None:
        fail("Installieren.command: genau eine Liste names=( ... ) erwartet")
    listed = []
    for line in block.group(1).split("\n"):
        if not line.strip():
            continue
        match = re.fullmatch(r'[ \t]*"([^"\\$`\r\n]+)"[ \t]*', line)
        if match is None:
            fail("Installieren.command: ungültiger Listeneintrag: " + repr(line))
        listed.append(match.group(1))
    wanted = sorted(name[:-4] for name in files)
    if sorted(listed) != wanted:
        fail("Installieren.command nennt andere Presets als das Pack, nichts geschrieben"
             + "\n  erwartet: " + repr(wanted) + "\n  gefunden: " + repr(sorted(listed)))


def write(files):
    os.makedirs(PACK, exist_ok=True)
    for old in sorted(os.listdir(PACK)):
        if old.endswith(".xml") and old not in files:
            os.remove(os.path.join(PACK, old))
            print("entfernt (nicht mehr im Pack):", old)
    changed = 0
    for name, text in sorted(files.items()):
        path = os.path.join(PACK, name)
        data = text.encode("utf-8")
        if os.path.exists(path) and open(path, "rb").read() == data:
            continue
        with open(path, "wb") as f:
            f.write(data)
        changed += 1
    print("%d Presets in %s, %d geändert" % (len(files), os.path.relpath(PACK, ROOT), changed))


def make_zip():
    """Zip of the pack folder with a fixed time stamp and the executable bit of the installer."""
    os.makedirs(os.path.dirname(ZIP), exist_ok=True)
    with zipfile.ZipFile(ZIP, "w", zipfile.ZIP_DEFLATED) as z:
        for name in sorted(os.listdir(PACK)):
            path = os.path.join(PACK, name)
            if name.startswith(".") or not os.path.isfile(path):
                continue
            entry = zipfile.ZipInfo(ZIP_FOLDER + "/" + name, date_time=(2026, 12, 20, 12, 0, 0))
            entry.create_system = 3                               # Unix, so that the mode below counts
            mode = 0o755 if name.endswith(".command") else 0o644
            entry.external_attr = (0o100000 | mode) << 16
            entry.compress_type = zipfile.ZIP_DEFLATED
            with open(path, "rb") as f:
                z.writestr(entry, f.read())
    print("Zip:", os.path.relpath(ZIP, ROOT))


def main():
    info = describe()
    check_choices(info)
    files = build(info)
    check_installer(files)
    write(files)
    if "--zip" in sys.argv[1:]:
        make_zip()


if __name__ == "__main__":
    main()
