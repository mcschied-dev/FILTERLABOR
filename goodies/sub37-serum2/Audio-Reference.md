# Subsequent 37 audio reference for Serum 2

Use Find to locate a number or name from the [original conversion](./S37-Bank.zip) or [Warm B](./S37-Warm-B.zip). Tap a time to hear the hardware demo in [BrendenAV’s 144-patch walkthrough](https://www.youtube.com/watch?v=Uo2cs6EIfSg). The numbers follow the Serum filenames. The video follows a different order.

[Measurements for all 144 slots (CSV)](./Audio-Measurements.csv) · [Analysis script](./analyze_reference.py) · [Method and caveats](#method)

**142 recorded performances, 2 SysEx-only entries.** The on-screen counter jumps from bank 3 slot 1 (FUNK ORGAN) to slot 4 (SYNC). The two missing names have no identifiable segment elsewhere. The table leaves those measurements blank. The Serum order differs from the hardware order.

The video labels put SUPER BASS at approximately 06:28 and Just Add Drums at 30:45. The TH()NK B@SS label appears at 41:32, correcting 31:32 in the description. The closing “Secret Message” is excluded.

### Listening notes

- **001 FAN+C BASS** has a low median spectral centroid (93 Hz) with substantial movement (2.36 octaves). Check the response to the mod wheel and the filter envelope before applying a fixed treble cut.
- **004 DUO WAVE MOD** has a higher median centroid (169 Hz) and less variation (1.12 octaves). Test overlapping notes and pitch modulation first. A moving wavetable alone cannot recreate paraphonic playing.
- **041 Deep Bass 9** places 99% of its measured energy below 150 Hz. **061 Harp C Chord** places 38.53% at 2 kHz and above. Those performances illustrate why an identical change to every patch may be misleading.

The two missing patches can still be assessed from the editor data. **057 HAP-E-LEAD** uses oscillator 1 with high sustain and a nonzero pitch modulation amount. **075 Looperang** has two enabled oscillators, noise and a positive filter modulation amount. These are inferred settings from the CV editor bank, without a corresponding hardware audio measurement.

### Patch index


| Serum | Preset | Video chapter | Play | Bass % | High % | Center Hz | Span oct |
| --- | --- | --- | --- | ---: | ---: | ---: | ---: |
| 001 | `FAN+CB A S S` | `FAN+C BASS` | [27:45](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1665s) | 71.3 | 0.05 | 93 | 2.36 |
| 002 | `Dorian Electra` | `Dorian Electra` | [24:43](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1483s) | 0.3 | 1.60 | 617 | 0.62 |
| 003 | `PERCUSS DUB` | `PERCUSS DUB` | [35:59](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2159s) | 91.3 | 0.07 | 74 | 2.27 |
| 004 | `DUO WAVE MOD` | `DUE WAVE MOD` | [26:14](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1574s) | 62.6 | 0.23 | 169 | 1.12 |
| 005 | `1974th` | `1974th` | [14:23](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=863s) | 1.1 | 13.86 | 1066 | 2.17 |
| 006 | `2D SPACE` | `2D SPACE` | [13:10](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=790s) | 68.7 | 0.45 | 183 | 1.28 |
| 007 | `2ITTLE GRIND` | `2ITTLE GRIND` | [32:03](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1923s) | 16.5 | 8.52 | 752 | 2.67 |
| 008 | `5TH IN LINE` | `5TH IN LINE` | [13:44](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=824s) | 50.4 | 0.16 | 195 | 1.91 |
| 009 | `70s TV PI Theme` | `70S TV Pi Theme` | [14:00](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=840s) | 10.1 | 0.45 | 350 | 1.50 |
| 010 | `A LONG RIDE` | `A LONG RIDE` | [14:44](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=884s) | 49.9 | 0.44 | 206 | 1.03 |
| 011 | `ACROSS THE SKY` | `ACROSS THE SKY` | [15:37](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=937s) | 13.2 | 0.53 | 348 | 2.39 |
| 012 | `ALIASING` | `ALIASING` | [04:54](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=294s) | 17.8 | 1.55 | 446 | 2.31 |
| 013 | `Acid Wiggler` | `Acid Wiggler` | [15:14](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=914s) | 28.5 | 3.93 | 395 | 1.33 |
| 014 | `Aggressor` | `Aggressor` | [16:13](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=973s) | 18.8 | 5.78 | 410 | 3.02 |
| 015 | `Analog Delay` | `Analog Delay` | [00:00](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=0s) | 77.6 | 0.05 | 122 | 1.47 |
| 016 | `Analog Kick` | `Analog Kick` | [16:28](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=988s) | 61.3 | 0.06 | 77 | 2.39 |
| 017 | `AngrySweep` | `Angry Sweep` | [00:10](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=10s) | 51.1 | 5.23 | 391 | 2.17 |
| 018 | `B MOVIE` | `B Movie` | [16:53](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1013s) | 87.6 | 0.01 | 109 | 0.66 |
| 019 | `BASS MELT FACE` | `BASS MELT FACE` | [17:48](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1068s) | 82.9 | 0.25 | 117 | 1.53 |
| 020 | `BOBBLY` | `BOBBLY` | [18:09](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1089s) | 37.8 | 11.64 | 369 | 1.97 |
| 021 | `BOOM BAH` | `BOOM BAH` | [19:08](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1148s) | 70.7 | 1.29 | 226 | 1.68 |
| 022 | `BRASH B_SS` | `Brash Bass` | [00:44](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=44s) | 63.8 | 0.27 | 183 | 1.05 |
| 023 | `BRASS ROOM` | `BRASS ROOM` | [19:24](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1164s) | 0.1 | 2.65 | 677 | 1.74 |
| 024 | `BRIGHT PWM MOTION` | `BRIGHT PWM MOTION` | [19:56](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1196s) | 37.3 | 2.63 | 350 | 1.38 |
| 025 | `BROKE BASS` | `BROKE BASS` | [20:13](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1213s) | 76.6 | 0.28 | 94 | 1.81 |
| 026 | `BUZZINESS ASUNUSUAL` | `BUZZINESS AS UNUSUAL` | [20:34](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1234s) | 5.0 | 7.55 | 608 | 1.50 |
| 027 | `Bass 21` | `Bass 21` | [00:28](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=28s) | 76.8 | 0.00 | 105 | 1.50 |
| 028 | `Bass Lazer` | `Bass Lazer` | [17:28](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1048s) | 84.8 | 0.74 | 82 | 3.38 |
| 029 | `Bomb Bass Tick` | `Bomb Bass Tick` | [18:35](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1115s) | 56.3 | 2.23 | 293 | 1.16 |
| 030 | `CELESTIAL` | `CELESTIAL` | [20:58](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1258s) | 0.1 | 0.57 | 582 | 1.36 |
| 031 | `CRAFT LABOR` | `CRAFT LABOUR` | [21:43](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1303s) | 11.5 | 0.91 | 359 | 1.76 |
| 032 | `CYBRASS` | `CYBRASS` | [22:23](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1343s) | 13.4 | 4.33 | 522 | 2.24 |
| 033 | `Clipping A Lot More` | `Clipping A Lot More` | [21:23](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1283s) | 69.7 | 0.27 | 150 | 1.36 |
| 034 | `DARK MINDS` | `Dark Minds` | [01:02](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=62s) | 41.8 | 1.85 | 295 | 1.21 |
| 035 | `DIRTY DRUM` | `DIRTY DRUM` | [23:37](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1417s) | 78.8 | 0.04 | 78 | 1.70 |
| 036 | `DIRTY FRETT BASS` | `DIRTY FRETT BASS` | [23:50](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1430s) | 70.9 | 0.06 | 110 | 1.57 |
| 037 | `DI_tOR_ED BRA_S` | `DI^tOR~ED BRA/S` | [23:07](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1387s) | 57.5 | 1.56 | 223 | 2.08 |
| 038 | `DRONE` | `DRONE` | [25:31](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1531s) | 59.8 | 0.95 | 198 | 2.22 |
| 039 | `DUO ORG` | `DUO ORG` | [25:45](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1545s) | 58.5 | 1.41 | 238 | 1.01 |
| 040 | `Das Model` | `Das Model` | [01:24](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=84s) | 49.9 | 0.13 | 167 | 2.02 |
| 041 | `Deep Bass 9` | `Deep Bass 9` | [22:45](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1365s) | 99.0 | 0.00 | 70 | 0.82 |
| 042 | `Dirty Organ` | `Dirty Organ` | [24:18](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1458s) | 20.8 | 1.63 | 498 | 0.76 |
| 043 | `Dirty _cid B___` | `Dirty @cid B@$$` | [23:21](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1401s) | 65.4 | 0.49 | 117 | 2.46 |
| 044 | `Dr Bass` | `Dr Bass` | [24:57](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1497s) | 63.5 | 0.00 | 108 | 1.36 |
| 045 | `Dr Lead` | `Dr Lead` | [25:04](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1504s) | 13.9 | 5.53 | 507 | 3.11 |
| 046 | `Dr. Press Growl` | `Dr. Press Growl` | [25:18](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1518s) | 41.8 | 2.68 | 333 | 2.00 |
| 047 | `Duotronic Moogtrons` | `Duotronic Moogtrons` | [26:36](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1596s) | 49.5 | 2.39 | 329 | 1.44 |
| 048 | `EG LOOP` | `EG LOOP` | [27:31](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1651s) | 0.4 | 20.42 | 1157 | 2.18 |
| 049 | `Eastern Alliance` | `Eastern Alliance` | [27:02](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1622s) | 31.5 | 0.01 | 473 | 0.95 |
| 050 | `FLANGE-Sy__` | `FLANGE-Sy**` | [01:44](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=104s) | 6.5 | 20.46 | 995 | 2.97 |
| 051 | `FM Lead` | `FM Lead` | [28:16](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1696s) | 7.4 | 6.66 | 581 | 1.72 |
| 052 | `FUNK ORGAN` | `FUNK ORGAN` | [10:55](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=655s) | 78.4 | 0.00 | 102 | 1.64 |
| 053 | `Fat _ Brassy` | `Fat & Brassy` | [27:56](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1676s) | 5.2 | 2.79 | 488 | 1.51 |
| 054 | `Fat HARPSI` | `Fat HARPSI` | [28:01](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1681s) | 14.8 | 8.06 | 807 | 1.00 |
| 055 | `Gravity_ Reversed` | `Gravity: Reversed` | [28:39](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1719s) | 66.9 | 0.00 | 173 | 1.01 |
| 056 | `G_THNG PLAY HIGH` | `G-THNG PLAY HIGH` | [05:11](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=311s) | 0.0 | 10.62 | 1086 | 1.28 |
| 057 | `HAP-E-LEAD` | — | SysEx only | — | — | — | — |
| 058 | `HARD FUNK BASS` | `HARD FUNK BASS` | [02:02](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=122s) | 46.3 | 0.34 | 241 | 1.12 |
| 059 | `HST Hopper` | `HST Hopper` | [29:56](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1796s) | 8.0 | 5.56 | 702 | 1.17 |
| 060 | `Happy Bass` | `Happy Bass` | [29:30](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1770s) | 32.1 | 2.98 | 350 | 2.19 |
| 061 | `Harp C Chord` | `Harp C Chord` | [29:44](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1784s) | 2.2 | 38.53 | 2293 | 1.45 |
| 062 | `Horn-ish Lead` | `Horn-ish Lead` | [02:16](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=136s) | 1.2 | 11.82 | 923 | 1.50 |
| 063 | `In A Corn Field` | `In A Corn Field` | [30:05](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1805s) | 20.1 | 3.36 | 615 | 1.01 |
| 064 | `Industrial Machine` | `Industrial Machine` | [30:16](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1816s) | 16.6 | 6.63 | 297 | 3.72 |
| 065 | `IntercranialVoyager` | `Intracranial Voyager` | [02:30](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=150s) | 41.6 | 0.49 | 198 | 1.55 |
| 066 | `Just Add Drums` | `Just Add Drums` | [30:45](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1845s) | 54.3 | 1.49 | 277 | 1.41 |
| 067 | `KICK BASS` | `Kick Bass` | [02:55](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=175s) | 84.7 | 0.00 | 110 | 1.76 |
| 068 | `KICK LEAD` | `Kick Lead` | [31:07](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1867s) | 88.2 | 0.04 | 121 | 0.86 |
| 069 | `KLARINETIK` | `KLARINETIK` | [31:37](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1897s) | 0.0 | 0.83 | 328 | 1.00 |
| 070 | `LFO As Osc` | `LFO as OSC` | [03:08](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=188s) | 38.5 | 1.40 | 287 | 1.78 |
| 071 | `LITTLE LYRIC` | `LITTLE LYRIC` | [32:17](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1937s) | 6.9 | 1.16 | 333 | 1.61 |
| 072 | `LOW BASS` | `LOW BASS` | [03:30](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=210s) | 82.7 | 0.00 | 67 | 2.28 |
| 073 | `LiberatnLead 2003` | `LiberatnLead 2003` | [31:54](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1914s) | 13.3 | 6.12 | 425 | 2.11 |
| 074 | `LoSt PLaNet` | `LoSt PLaNet` | [32:28](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1948s) | 16.0 | 0.00 | 283 | 0.98 |
| 075 | `Looperang` | — | SysEx only | — | — | — | — |
| 076 | `Lyrical Theremin` | `Lyrical Theremin` | [32:42](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1962s) | 0.1 | 0.09 | 331 | 1.41 |
| 077 | `MASS 19-` | `MASS 19-` | [32:59](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=1979s) | 29.1 | 1.50 | 318 | 1.07 |
| 078 | `MECHA-BATTLE` | `MECHA-BATTLE` | [05:26](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=326s) | 57.6 | 1.93 | 225 | 2.66 |
| 079 | `Minor Bender` | `Minor Bender` | [33:25](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2005s) | 30.6 | 2.51 | 466 | 0.77 |
| 080 | `Noisy-lin` | `Noisy-lin` | [33:37](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2017s) | 5.0 | 5.32 | 659 | 1.25 |
| 081 | `OCTAVE __ + LEAD` | `OCTAVE[] + LEAD` | [33:52](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2032s) | 41.0 | 3.53 | 350 | 1.85 |
| 082 | `ODD ODE` | `ODD ODE` | [34:31](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2071s) | 41.8 | 0.02 | 192 | 1.80 |
| 083 | `OLD LEAD` | `OLD LEAD` | [34:40](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2080s) | 0.6 | 3.67 | 682 | 1.46 |
| 084 | `ORGAN GRINDER` | `ORGAN GRINDER` | [35:20](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2120s) | 8.8 | 3.81 | 684 | 0.60 |
| 085 | `Octavia` | `Octavia` | [34:21](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2061s) | 21.0 | 0.49 | 311 | 1.50 |
| 086 | `Orbital Momentum X85` | `Orbital Momentum X85` | [34:52](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2092s) | 75.3 | 0.01 | 79 | 1.50 |
| 087 | `Organ 2` | `Organ 2` | [35:06](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2106s) | 43.2 | 0.05 | 334 | 1.83 |
| 088 | `Organ Time` | `Organ Time` | [35:41](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2141s) | 44.2 | 0.22 | 255 | 1.90 |
| 089 | `RIGID BASS` | `RIGID BASS` | [36:56](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2216s) | 71.8 | 0.09 | 107 | 1.60 |
| 090 | `RISING SYNC` | `RISING SYNC` | [37:18](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2238s) | 47.7 | 0.30 | 165 | 2.27 |
| 091 | `RISING` | `RISING` | [37:33](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2253s) | 63.6 | 1.64 | 197 | 1.69 |
| 092 | `ROOM-TOM` | `ROOM TOM` | [05:48](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=348s) | 15.9 | 0.23 | 179 | 1.38 |
| 093 | `RUBBER BANG` | `RUBBER BANG` | [37:45](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2265s) | 53.5 | 1.17 | 303 | 2.16 |
| 094 | `RUN_` | `RUN!` | [38:16](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2296s) | 16.1 | 9.27 | 676 | 2.87 |
| 095 | `RUNNER RUNNING` | `RUNNER RUNNING` | [38:30](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2310s) | 30.9 | 0.14 | 235 | 1.25 |
| 096 | `Raw Bass 2` | `Raw Bass 2` | [36:10](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2170s) | 65.7 | 0.22 | 164 | 1.54 |
| 097 | `Raymond_s Caught` | `Raymond's Caught` | [36:20](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2180s) | 0.2 | 0.59 | 500 | 1.10 |
| 098 | `Rhythmic 5thFiltration` | `Rhythmic 5th Filtration` | [36:35](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2195s) | 12.8 | 0.22 | 373 | 1.39 |
| 099 | `Rubberrr` | `Rubberrr` | [37:58](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2278s) | 46.4 | 1.07 | 210 | 1.85 |
| 100 | `SAW LEAD` | `SAW LEAD` | [38:49](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2329s) | 8.7 | 4.62 | 654 | 1.40 |
| 101 | `SAWTEETH DUODANCER` | `SAWTEETH DUO DANCER` | [38:59](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2339s) | 4.8 | 5.12 | 639 | 2.78 |
| 102 | `SMOOTH LEAD MODWHEELSYNC` | `SMOOTH LEAD MODWHEELSYNC` | [39:11](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2351s) | 76.0 | 0.34 | 94 | 2.76 |
| 103 | `SNUFFY` | `SNUFFY` | [39:25](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2365s) | 23.5 | 0.39 | 300 | 1.83 |
| 104 | `SOFT LEAD WHEEL_BRASS` | `SOFT LEAD WHEEL=BRASS` | [39:41](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2381s) | 5.3 | 0.00 | 374 | 1.19 |
| 105 | `SOFT PRESS 4SPARKLE` | `SOFT PRESS 4 SPARKLE` | [39:55](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2395s) | 2.6 | 0.00 | 306 | 0.95 |
| 106 | `SPARKLESLIDE` | `SPARKLESLIDE` | [40:05](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2405s) | 37.9 | 11.76 | 590 | 1.11 |
| 107 | `STRINGOTRON` | `STRINGOTRON` | [03:48](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=228s) | 13.0 | 8.44 | 692 | 1.60 |
| 108 | `STRYNGTH` | `STRYNGTH` | [04:33](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=273s) | 80.4 | 0.79 | 188 | 1.68 |
| 109 | `SUNNY LEAD` | `sunny lead` | [40:31](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2431s) | 28.9 | 1.04 | 291 | 2.48 |
| 110 | `SUPER BASS` | `SUPER BASS` | [06:28](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=388s) | 98.7 | 0.00 | 59 | 1.32 |
| 111 | `SYNTH GONG` | `SYNTH GONG` | [41:04](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2464s) | 0.9 | 0.40 | 549 | 1.62 |
| 112 | `SYN_` | `SYNC` | [11:18](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=678s) | 21.8 | 0.06 | 229 | 1.25 |
| 113 | `Sawyer Sweep` | `Sawyer-Sweep` | [06:02](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=362s) | 75.3 | 1.06 | 155 | 1.75 |
| 114 | `Stringy Lead` | `Stringy Lead` | [04:14](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=254s) | 0.2 | 12.26 | 902 | 1.90 |
| 115 | `Strobe in the Dar__` | `Strobe in the Dark` | [40:20](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2420s) | 19.0 | 15.95 | 659 | 4.00 |
| 116 | `Sweet Roomy Lead` | `Sweet Roomy Lead` | [06:40](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=400s) | 0.5 | 0.42 | 355 | 1.16 |
| 117 | `Synchy` | `Synchy` | [40:51](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2451s) | 81.0 | 0.34 | 136 | 1.20 |
| 118 | `TAKE THE WHEEL` | `TAKE THE WHEEL` | [11:51](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=711s) | 38.6 | 0.00 | 192 | 1.08 |
| 119 | `TH()NK B_SS` | `TH()NK B@SS` | [41:32](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2492s) | 86.5 | 0.00 | 44 | 2.82 |
| 120 | `THE INTRO TOTHAT ONE` | `THE INTRO TO THAT ONE` | [41:42](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2502s) | 18.5 | 0.17 | 266 | 0.97 |
| 121 | `THE end` | `THE end...` | [07:40](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=460s) | 57.5 | 0.09 | 126 | 2.39 |
| 122 | `TINE_E` | `TINE-E` | [12:20](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=740s) | 3.3 | 1.56 | 599 | 1.58 |
| 123 | `TOY DELAY` | `TOY DELAY` | [08:07](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=487s) | 0.1 | 3.80 | 836 | 1.34 |
| 124 | `TRIPLET 5THS` | `Triplet 5THS` | [43:30](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2610s) | 55.2 | 0.53 | 215 | 1.53 |
| 125 | `TYMPANY HAT` | `TYMPANY HAT` | [12:47](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=767s) | 54.2 | 2.38 | 497 | 2.56 |
| 126 | `Tastes Metallic` | `Tastes Metallic` | [41:15](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2475s) | 15.8 | 3.88 | 552 | 1.64 |
| 127 | `Terror Bass` | `Terror Bass` | [07:00](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=420s) | 71.3 | 0.41 | 167 | 1.74 |
| 128 | `The Zaxxor Chronicles` | `The Zaxxor Chronicles` | [42:04](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2524s) | 36.2 | 1.93 | 358 | 0.68 |
| 129 | `TouchBass` | `Touch Bass` | [42:26](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2546s) | 85.7 | 0.02 | 83 | 1.81 |
| 130 | `Trajectory Achieved` | `Trajectory Acheived` | [42:36](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2556s) | 2.9 | 21.80 | 1119 | 3.73 |
| 131 | `Triangle Lead` | `Triangle Lead` | [42:56](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2576s) | 57.3 | 0.02 | 144 | 2.32 |
| 132 | `Trigger-Bass` | `Trigger-Bass` | [43:07](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2587s) | 94.2 | 0.15 | 96 | 1.92 |
| 133 | `Trill Pickles` | `Trill Pickles` | [43:14](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2594s) | 0.5 | 0.62 | 445 | 1.65 |
| 134 | `UBER_SUB` | `UBER_SUB` | [08:40](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=520s) | 96.7 | 0.00 | 62 | 1.75 |
| 135 | `UNDER STRESS` | `UNDER STRESS` | [09:05](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=545s) | 37.1 | 0.62 | 284 | 1.46 |
| 136 | `Up in the Sky` | `Up in the Sky` | [43:41](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2621s) | 71.4 | 1.18 | 199 | 1.17 |
| 137 | `Vocal Lead` | `Vocal Lead` | [09:30](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=570s) | 1.5 | 0.03 | 417 | 1.13 |
| 138 | `WHISTLE` | `WHISTLE` | [09:41](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=581s) | 0.0 | 2.26 | 958 | 1.02 |
| 139 | `WIND PIPE` | `WIND PIPE` | [44:16](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2656s) | 6.6 | 0.01 | 259 | 1.62 |
| 140 | `Werkers Unite` | `Wekers Unite` | [44:05](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2645s) | 41.3 | 0.53 | 222 | 1.86 |
| 141 | `YE OLDE SYNTHE` | `YYE OLDE SYNTHE` | [10:03](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=603s) | 23.2 | 3.88 | 486 | 1.42 |
| 142 | `Zaxxor_s Revenge` | `Zaxxor's Revenge:` | [44:36](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2676s) | 65.6 | 0.44 | 165 | 1.36 |
| 143 | `ZeL_)_` | `ZeL\|)@` | [10:32](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=632s) | 0.1 | 32.46 | 1610 | 3.05 |
| 144 | `Zoboe` | `Zoboe` | [45:10](https://www.youtube.com/watch?v=Uo2cs6EIfSg&t=2710s) | 45.6 | 0.00 | 192 | 1.04 |

### Method

These measurements describe BrendenAV’s playing, the recording chain and the YouTube encode together. Different notes, articulations, controller positions, gain and processing all affect the result. Compare identical MIDI phrases at matched levels before changing a preset. The measurements cannot establish oscillator settings, filter cutoff, ADSR times or the cause of a spectral change on their own.

- The source was the public YouTube audio stream (Opus, format 251). Label checks used sampled video frames and OCR. Bank and slot fields follow the displayed sequence, allowing for the two skipped positions. Chapter boundaries are approximate to a second. Each window omits 250 ms at each end. This can exclude a first transient.
- FFmpeg averaged the two channels at 24 kHz. A Hann-windowed FFT used 2,048 samples per frame and a 20 ms hop. Active frames are within 30 dB of the chapter’s 95th-percentile RMS with a floor of −75 dBFS.
- **Bass** and **High** give percentages of summed spectral power from 20 Hz through 10 kHz, respectively below 150 Hz and at or above 2 kHz. A rounded 0.00 can mean a small nonzero value.
- **Center** is the median power-weighted spectral centroid over active frames. **Span** is log₂ of the ratio between the 90th and 10th percentile centroids. It describes the range of brightness across a performance. A change of note alone can move the centroid.
- The CSV also gives the difference between the segment sample peak and median active RMS, and the median active RMS relative to the largest measured peak in the recording. Both are in dB. They are descriptive level statistics and should not be used as automatic gain targets.
- Filter slope, switch flags and modulation amounts come from the original converter’s inferred SysEx mapping. Signed modulation deltas are raw values minus 8192. A nonzero value can require a controller or a particular routing to be audible. The 144 entries include 88 with a nonzero filter amount on at least one modulation bus.

### Reproduce

Keep the CSV and Python file together. Supply the complete stereo recording aligned to the original video. Use the same stream for the closest match. Different audio encodes can change the readings.

```sh
python -m pip install numpy imageio-ffmpeg yt-dlp
python -m yt_dlp --no-playlist -f 251 -o "source.%(ext)s" "https://www.youtube.com/watch?v=Uo2cs6EIfSg"
python analyze_reference.py source.webm --output remeasured.csv
```

The script reuses the checked boundaries and the SysEx metadata. It refuses to overwrite an existing output file. No recording is included.
