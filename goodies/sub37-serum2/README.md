# Subsequent 37 CV for Serum 2 · v0.3

**[Download the 144 presets for Serum 2](./S37-v0.3-Serum-2.zip)** · [Listen to the hardware references](./Audio-Reference.md)

1. Unzip the bank and open the presets folder from Serum 2’s menu.
2. Copy the entire `S37 v0.3` folder into `Presets/User` and rescan folders.
3. Search for a three-digit patch number. Try the mod wheel on 001 and 004.

The ZIP contains only Serum presets. Wavetables are embedded. Noise patches use the factory sample `Analog/ARP pink.wav`.

The bank includes 120 patches with mod wheel control, 88 with additional filter modulation and 75 with moving wavetables. These are unofficial interpretations of the [Subsequent 37 CV factory sounds](https://www.moogmusic.com/downloads/?product=Subsequent%2037). Reference measurements informed 142 patches. Patches 057 and 075 use the editor data alone. Each preset passed a file readback check.

## Standalone SysEx converter

The converter below produces starting patches from your own SysEx files. The v0.3 voicing and modulation edits are included in the downloadable bank only.

Use Python 3.10+ and a new output directory. The script replaces matching output files. Supply one editor patch or a flat directory of individual 756-byte .syx files. Bulk dumps and firmware messages are unsupported.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -r requirements.txt
python -m unittest
python convert.py "/path/to/Factory Presets" "./out"
```

On Windows use py instead of python3 and activate with .venv\Scripts\activate.

### Converter mapping and limits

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
