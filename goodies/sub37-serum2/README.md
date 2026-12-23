# Subsequent 37 CV to Serum 2 · experimental

[Download the 144-patch bank](./S37-Bank.zip) and unzip it. In Serum 2, open the presets folder from Menu, copy the S37-Bank folder into Presets/User and rescan folders. Start at a low monitoring level. The embedded single-cycle waves require no additional wavetable files. Noise patches use the factory Analog/ARP pink.wav sample.

This independent study approximates the 144 files in Moog Music/Factory Presets from the [Subsequent 37 CV editor](https://www.moogmusic.com/downloads/?product=Subsequent%2037). Numbers indicate filename order. These are unofficial conversions. Compatibility and sound still need testing inside Serum 2.

## Warm B

[Download all 144 Warm B variants](./S37-Warm-B.zip). Install alongside the original bank and compare matching numbers at equal perceived loudness. Use a separate output directory when rebuilding.

```sh
python convert.py --warm "/path/to/Factory Presets" "./out-warm"
```

This optional voicing follows the sound settings of the 001 Warm B trial. It smooths active oscillator cycles, adds asymmetric saturation, raises filter drive by 13 points and reduces filter envelope depth to about 83% of its previous value. Amp attacks shorter than 3 ms become 3 ms. With both main oscillators active, the mix favors B and B receives a fine tuning of −2.8 cents when its existing offset is smaller in magnitude. Active sub layers get a 20% boost alongside a main oscillator. The CSV retains the original source values. All patches were checked in software. Listening tests in Serum 2 are pending.

## Run locally

Use Python 3.10+ and a new output directory. The script replaces matching output files. Supply one editor patch or a flat directory of individual 756-byte .syx files. Bulk dumps and firmware messages are unsupported.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python -m unittest
python convert.py "/path/to/Factory Presets" "./out"
```

On Windows use py instead of python3 and activate with .venv\Scripts\activate.

## Mapping and limits

The decoder reads 244 big-endian words packed in groups of 4, 6 and 6 bits from byte 23 and verifies the 16-bit additive checksum. The first 12 words hold the name. Continuous controls follow the stored parameter order from the 1.2.0 parameter table. The word offsets and switch bits are inferred. Check mapping.csv for raw values (0–16383), switches, relative octaves, slope in dB/octave and individual fallback notes.

* Two oscillators use synthesized single cycles at the stored wave settings. The sub uses oscillator C. Beat detuning is referenced to 220 Hz.
* Filter slopes select different Serum low-pass models. Filter envelope depth, feedback as drive, key tracking, glide, mixer levels and envelope times are estimates. Four resonant patches use a sine approximation and one patch uses a fallback sub.
* Sequence, arpeggiator, hard sync, duo mode, LFO routing, performance modulation and envelope delays are omitted. Additional fields in the CSV support later calibration.
* Each output is read back and converted to a VST3 state in software. This checks serialization only. Compare against hardware with the same MIDI notes and velocity before relying on a patch.

## References

* [Moog manual and NRPN chart](https://cdn.inmusicbrands.com/Moog/Subsequent37/Subsequent_37_Manual_0.pdf)
* [Sub37 word encoding and parameter notes](https://github.com/bryantysinger/sub37-fw/blob/main/docs/notes.md) and [wave measurements](https://github.com/bryantysinger/sub37-fw/blob/main/docs/wave-stops.md)
* [Serum 2 preset codec](https://github.com/wiillownet/serum2-preset-loader) and [reference Init state, version 2.0.17](https://github.com/HermannPR/serum2-neurosync)

Moog and Serum are trademarks of their respective owners. Original editor SysEx files are excluded.
