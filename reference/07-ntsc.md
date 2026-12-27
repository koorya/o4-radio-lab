# 07. The NTSC signal and the generator

What exactly the bench transmits: FM NTSC-M 525i video on 5806.5 MHz and how the I/Q samples are obtained
from the test card. The descriptor and the DMA ring are in
[04-descriptors-txdfe.md](04-descriptors-txdfe.md), the registers are in [03-registers.md](03-registers.md),
AMT carrier control is in [05-interfaces.md](05-interfaces.md).

Marks: `[verified]` — on the module/on air; `[by code]` — code analysis; `[model]` — QEMU or numeric
model; `[hypothesis]` — not confirmed. Legend is in [README.md](README.md).

**In brief:**

| Parameter | Value |
|---|---|
| Modulation | FM, sync at the bottom in frequency, white at the top, deviation 5.04 MHz |
| Scanning | interlaced 525i, b/w, line 976 samples, frame 512 400 samples |
| Stream | 15.36 Msps, slots of 15 360 samples (1 ms), amplitude 850 |
| Channel | R5, 5806.5 MHz |
| Confirmation | analog television: picture is present `[verified]` |

---

## 1. FM video 5.8 GHz

Analog FPV video is a composite signal that frequency-modulates the carrier. The numbers are taken from the
`fpv-fm-emulator` repository (`docs/vtx-calibration.md`, `vtx.py`): these are recordings of **one** real
transmitter with an NTSC camera, not a standard.

| Parameter | Value | Basis |
|---|---|---|
| Deviation sync → white | **5.04 MHz** (±2.52) | `fpv-fm-emulator` |
| Sync depth (sync → blanking) | 1.44 MHz | `fpv-fm-emulator` |
| Polarity | sync at the bottom, white at the top | `fpv-fm-emulator` |
| Pre-emphasis | none | `fpv-fm-emulator`, RTC6705 datasheet |
| Audio subcarrier 6.0/6.5 MHz | not transmitted, not needed for picture | `fpv-fm-emulator` |
| Video bandwidth | 4.2 MHz | NTSC-M standard |
| Carson bandwidth | 2·(2.52 + 4.2) = **13.4 MHz** | calculation |
| Bandwidth holding 99 % of the card's power | 5.66 MHz | `[model]` |
| Receiver bandwidth | on the order of 17–27 MHz | `[hypothesis]`, no source |

**What may be changed for the receiver** (these variants are not verified on air, only `[model]`):

| Parameter | Range | `gen_fm.py` / `mk_hook.sh` key |
|---|---|---|
| Polarity | reverse | `--polarity -1` |
| Deviation | 6–7 MHz (emulator default values: 6 in CLI, 7 in GUI) | `--dev-pp 6.5` |
| Midpoint shift | −0.5 MHz: 5806.5 → 5806.0 | `--offset -0.5` |

**Pre-emphasis.** If the receiver does de-emphasis while the transmitter adds no pre-emphasis, the picture
smears: correlation 0.835. `[model]`

**Phase sign** `[verified]`:

```
φ[n] = φ[n−1] + 2π·f[n]/fs      I = A·cos φ      Q = A·sin φ
```

A positive `f` raises the frequency on air, so white (`f = +2.52 MHz`) sits above the carrier.

---

## 2. NTSC-M 525i

Line 63.5556 µs, field 262.5 lines, 59.94 fields/s. The standard frame is an integer number of samples: **512 512**
at 15.36 Msps and **256 256** at 7.68 Msps.

### 2.1. Intervals

| Interval | µs | Samples, 15.36 | Samples, 7.68 |
|---|---|---|---|
| Line | 63.556 | 976.213 (413×976 + 112×977) | 488.107 (469×488 + 56×489) |
| Half-line | 31.778 | 488.107 | 244.053 |
| Line sync | 4.7 | 72 | 36 |
| Equalizing pulse | 2.3 | 35 | 18 |
| Broad pulse / serration | 27.1 / 4.7 | 416 / 72 | 208 / 36 |
| Picture start from sync edge | 9.5 | 146 | 73 |
| Picture | 52.6 | 808 | 404 |
| Front porch | 1.45 | 22 | 11 |

The start of half-line `h` (0…1049) from the start of the frame in the standard grid:

- 15.36 Msps: `round(h·36608/75)`;
- 7.68 Msps: `round(h·18304/75)`.

**The extension module's grid is simpler:** the line is exactly 976 samples, the half-line 488, the frame 525·976 = **512 400**.
The edges do not jitter by 1 sample (65 ns), and the frequencies are above nominal by 0.022 %: lines 15 737.70 Hz,
fields 59.953 Hz. A television accepts such a deviation (picture is present) `[verified]`. Only the static-card
mode keeps this simpler grid; the live camera mode (v6) uses the standard 976/977 grid —
[08-camera.md](08-camera.md) §5.3.

### 2.2. Half-line layout

Half-lines are numbered from 0, field 2 starts at the 525th. `[by code]`

| Field 1 | Field 2 | Content |
|---|---|---|
| 0–5 | 525–530 | 6 equalizing |
| 6–11 | 531–536 | 6 broad |
| 12–17 | 537–542 | 6 equalizing |
| 18–41 | 543–567 | blank lines |
| 42–521 | 568–1047 | 240 picture lines (lines 22–261 and 285–524) |
| 522–524 | 1048–1049 | blank lines |

Line sync starts on even half-lines in both fields. Field 2 is shifted by half a line: this is the
interlacing.

### 2.3. Levels

`card_pal` — card palette units (12.8 per 1 IRE).

| Level | IRE | `card_pal` | Frequency, MHz |
|---|---|---|---|
| Sync | −40 | 2048 | −2.52 |
| Blanking | 0 | 1536 | −1.08 |
| Black (setup) | 7.5 | 1440 | −0.81 |
| White | 100 | 256 | +2.52 |

Conversion: `f = 5.04 MHz·(1152 − card_pal)/1792`.

**Color.** In the static card the 3.58 MHz color burst is not transmitted, the signal is black and
white. In the live camera mode (v6, [08-camera.md](08-camera.md)) the burst and 3.579545 MHz
subcarrier are transmitted, black is at blanking (0 IRE) and the line grid is 976/977; the static
card keeps 7.5 IRE black and the 976-sample grid. Receiver expectations — [09-receivers.md](09-receivers.md).

---

## 3. The test card (`card.h`)

A black-and-white 4:3 card: a checkerboard border, a gray background with a grid, a circle. Inside the circle — “R5”, 8 gray
steps, 0.48/0.96/1.28/1.92 MHz bars, a white field with a black hairline and “5806.5”; across — the
**“HELLO O4 ANALOG”** plate. The “5806.5” caption is part of the picture, it does not change with `--offset`.

| Element `card.h` | Content |
|---|---|
| `card_pal[16]` | levels: 0 — sync, 1 — blanking, 2…15 — 14 gradations from black to white |
| `card_tab[525]` | the offset of each line in `card_rle` |
| `card_rle[19606]` | lines of 489 samples (7.68 Msps grid), RLE-compressed |
| `CARD_LEN`, `CARD_SUM` | 19 606 and 337 768 609 |

- **RLE:** the high 4 bits of the byte are the gradation number, the low 4 are the length 1–15. If the low ones equal 0, the length is
  in the next byte.
- **Checksum:** `Σ (i mod 251 + 1)·card_rle[i]` modulo 2³². The extension module computes it on the
  module and writes `ckOK` or `ckBAD` to the log. `[verified]`
- **Vertically:** lines 22…501 of the card go as identical pairs, i.e. 240 lines ×2. The FM generator
  takes one line from a pair (`card_tab[22 + 2r]`), and **every field shows all 240 lines**. There is no flicker
  between fields, the vertical resolution is 240 lines.
- **Horizontally:** the first 73 samples are skipped from a line, 404 are taken and doubled to 808. At a
  gradation transition the average of the neighboring increments is placed.
- The sync pulses inside `card_rle` are from the progressive AM format (§7). The FM generator builds its own.

---

## 4. The generator `gen_fm.py`

A single script makes the FM reference, the integer model of the extension module, the tables for C and the check with a blind FM decoder.

```
/usr/bin/python3 -I gen_fm.py                                            # reference 15.36 Msps
/usr/bin/python3 -I gen_fm.py --hook --ampl 850 --emit-h fm_tab_850.h    # extension module model and C tables
/usr/bin/python3 -I gen_fm.py --rate 7.68 --dev-pp 3 --video-bw 2 --rx-lpf 2.5 --name fm_768
```

The output is `out/NAME.iq` (int16 I, int16 Q), `_decoded.png`, `_raster.png`, `_metrics.json`. The card is taken
from `refs/card.h` next to the script (or `--card`).

| Key | Default | Meaning |
|---|---|---|
| `--rate` | 15.36 | Msps: 15.36 or 7.68; with `--hook` only 15.36 |
| `--dev-pp` | 5.04 | deviation sync → white, MHz |
| `--polarity` | 1 | `1` — white at the top, `-1` — the opposite |
| `--offset` | 0 | shift of the deviation midpoint, MHz |
| `--ampl` | 900 | I/Q amplitude; **850 in the extension module** |
| `--video-bw` | 4.2 | video bandwidth, MHz (−6 dB); has no effect with `--hook` |
| `--preemph` | off | pre-emphasis F.405, for experiments only; has no effect with `--hook` |
| `--hook` | off | the integer model of the extension module |
| `--emit-h` | — | write `fm_inc`/`fm_lut`; works only together with `--hook` |
| `--rx-lpf`, `--tx-pass`, `--cfo`, `--cnr` | 4.2 / 0.42 / 0.137 / 30 | the model of the path and the receiver at the check |

**Check.** The signal passes through the path model (transmitter LPF ±0.42·fs, carrier drift 137 kHz, noise 30 dB in a
17 MHz band). The decoder finds the levels, fields and line grid itself; the reference is only needed for correlation.

### 4.1. Model results

Everything in the table is `[model]`. “Peak” is the maximum of the I/Q magnitude after ×8 interpolation.

| Variant | A | Frame corr. | Text corr. | Deviation, MHz | 99 % of power, MHz | Peak |
|---|---|---|---|---|---|---|
| 15.36, reference | 900 | **0.997** | 0.998 | 5.02 | 5.66 | 918 |
| 15.36, module model | 900 | 0.998 | 0.999 | 5.02 | 5.66 | 962 |
| **15.36, module model (configuration used on air)** | **850** | **0.998** | 0.999 | 5.02 | 5.66 | **908** |
| 15.36, reference, noise 20 dB | 900 | 0.994 | 0.996 | 5.02 | 5.66 | 918 |
| 15.36, reference, noise 12 dB | 900 | 0.976 | 0.982 | 5.02 | 5.66 | 918 |
| 15.36, reference, deviation 7 MHz | 900 | 0.997 | 0.998 | 6.97 | 7.67 | 967 |
| 15.36, module, deviation 6.5 MHz | 850 | 0.998 | 0.999 | 6.47 | 7.19 | 924 |

### 4.2. Amplitude headroom

TXDFE wraps samples around at ±1024 `[verified]`. Whether this happens before or after the interpolator is not
established, so the peak **after** interpolation is kept below 1024. Hence A = 850.

For 7.68 Msps the interpolation overshoots are larger, and the amplitude has to be lowered `[model]`:

| Video / deviation, MHz | Frame corr. | 99 % of power, MHz | Peak at A = 900 | Safe A |
|---|---|---|---|---|
| 2 / 3 | 0.991 | 3.55 | 964 | 850 |
| 3 / 3 | 0.995 | 3.61 | 1029 | 800 |
| 3 / 4 | 0.995 | 4.69 | 1126 | 750 |
| 3.6 / 5.04 | 0.994 | 5.64 | 1255 | 700 |

7.68 Msps is a fallback, the best combination is 3 / 4 with A = 750. It requires an LPF per line before FM, and in
`fm_core.c` there is no such filter.

---

## 5. The extension module algorithm (`fm_core.c`)

Integers only. The tables `fm_inc` and `fm_lut` are in `fm_tab_850.h`.

| Element | Design |
|---|---|
| `fm_inc[16]` | phase increment per gradation: `f/fs·2³²`, int32. Sync `0xD6000000`, white `0x2A000000`. All even, so the half-sum is exact |
| `line_build(li)` | lays a line 0…524 out into 976 increments |
| `g_ph` | phase accumulator, 32 bits. **Not reset between slots or between frames** |
| `fm_lut[1024]` | ready I/Q words, 4 kB; the index is the high 10 bits of the phase |
| Word | `(uint16)I \| Q<<16`, magnitude constant, A = 850 |
| `fill_slot_fm(b)` | writes 15 360 words into a slot; a line may continue in the next slot |

Per sample: `ph += inc; word = lut[ph >> 22]`. The write goes in 4 words with the `stmia` instruction.

**Picture line:** 72 sync + 74 blanking + 808 picture + 22 blanking = 976. The other lines are two
half-lines of 488 with a pulse of 35, 416, 72 or no pulse.

**Memory:**
- The line buffer `uint32_t[976]` sits on the task stack (`stack_size` 0x2000), address `0x2002F0F0` — this is
  DTCM. `[verified]` It cannot be kept in the extension module's `.bss` (`0x61180000`): that area is non-cacheable.
- The tables are `const` in the extension module image (ITCM). The image is 27 290 B out of 32 768.

**Comparison with the model:** 66 of 66 slots (1 013 760 samples, including the frame seam) matched
`gen_fm.py --hook` bit for bit. `[model]`

### 5.1. Clocks

The budget is 624 thousand clocks per slot (1 ms).

| Quantity | Value | Status |
|---|---|---|
| Instructions per slot, average / maximum | 136 thousand / 173 thousand | `[model]` |
| Clocks per slot, average | **107–108 thousand (17 %)** | `[verified]` |
| Clocks per slot, maximum | **229 thousand (37 %)** | `[verified]` |

The task loop: set the stub flag, append no more than LEAD = 2 slots, `VTASK_DELAY(1)`. Without
`VTASK_DELAY(1)` the radio crashes even if the generator keeps up. `[verified]` On a delay the task
resynchronizes and increments the lag counter `L`.

---

## 6. The 15.36 Msps descriptor and the ring

The differences from 7.68 Msps; the full word breakdown is in [04-descriptors-txdfe.md](04-descriptors-txdfe.md).

| Word | 7.68 | 15.36 | Meaning |
|---|---|---|---|
| w1 | `5403C000` | `6303C000` | 15 × 1024, 3 stages instead of 4 |
| w7 (middle slot) | `00040000` | `00080000` | interpolator delay |
| w9 | `80008305` | `80008185` | DMA, rate2 = 6 |
| w11 [29:24] | `0D` | `07` | rate2 + 1 |
| w12 | `0FEB6FE5` | `0FEB6FE5` | unchanged |
| w16 [21:16] | `0F` | `1F` | stage mask, clear bit 13 |
| w33 [17:0], w34 | address in bank / 8 | same: `0`, `1E00`, `3C00`, `5A00` | slot start |
| w35 [17:0] | `1E00` | `3C00` | samples per slot |

| Element | Value |
|---|---|
| Ring | 4 × `0xF000` B at `0x73100000`, NSLOT 4, LEAD 2 |
| Stub | `0x7313E000`, 228 B; replacement of 10 B at `0x73018028` |
| CTL `0x732F0000` | `mode=2`, `base=0`, `period=61440` |
| Flag | `0x731C0637 = 1` every tick: channel setup clears it |

---

## 7. Other formats and path properties

### 7.1. AM format

The same path also transmits AM-NTSC: the envelope carries the video, only I is used in the I/Q word, `Q = 0`.

| Parameter | AM | FM |
|---|---|---|
| Sample rate | 7.68 Msps | 15.36 Msps |
| Samples per frame | 256 256 | 512 400 |
| Scanning | progressive, 525 lines, 29.97 frames/s | interlaced 525i, 59.953 fields/s |
| Polarity | sync — envelope maximum | sync — lowest frequency |
| Amplitude | sync 900, white 112 | constant, 850 |
| Ring | 8 slots of 1 ms | 4 slots of 1 ms |

The envelope levels relative to sync: blanking 0.75, white 0.125.

- **Why FM.** The AM card on R5 is not displayed by an analog receiver with a television `[verified]`.
  The 5.8 GHz receiver expects FM, and the television expects interlaced 525i with equalizing pulses; the FM variant is
  displayed by the television `[verified]`.
- **±1024 wraparound.** At a peak of 1800 the sync turns from the envelope maximum into a dip: a sample `x > 1024`
  comes out as `2048 − x`. At a peak of 900 there is no wraparound. `[verified]`
- **Repeats every 4.000 ms** (30 720 samples, a full turn of the 4-slot ring) are a sign that the generator
  does not keep up with 1 ms per slot. `[verified]`
- **`ntsc_iq.py`** is a separate generator: an interlaced frame with 8 bars, AM with a partially suppressed
  sideband, formats `cf32`/`iq16`/`iq16x2`. It is not used in the extension module. `[by code]`

### 7.2. Channel frequency and shift

- `NF = f − 3186.5 MHz`, the AMT grid goes every 1 MHz with values of the form `xxxx.5`. `[by code]`
- **R5:** the RaceBand center is 5806 MHz, the radiated frequency is **5806.5 MHz**, NF = 2620 = `0xA3C`. NF `0xA36` is
  5800.5 MHz. The other channels are in [01-platform.md](01-platform.md).
- **The 0.5 MHz shift** (R5: 5806.5 instead of the 5806 center) is accepted by the television — picture is present `[verified]`.

The signal can be shifted by −0.5 MHz in two ways:

| Method | What to do | Status |
|---|---|---|
| In the `fm_inc` table (simpler) | `mk_hook.sh --offset -0.5` | `[model]` |
| Hardware NCO | write **−249856** to `0x71286C20` | `[hypothesis]`, calculation |

The NCO field `0x71286C20` is signed hertz, step 1024 Hz; on the AMT constant this is `[verified]`: ±102 400 shift the
carrier by about ±102 kHz. At 15.36 Msps the step is twice as large, so for −500 kHz half is written:
−249 856 gives −499.7 kHz.

### 7.3. Path bandwidth

- The path is flat (±3 dB) up to **±3.5 MHz** from the carrier; beyond that noise interferes with measurement. `[verified]`
- This is the measurement limit, not a known filter cutoff. By Carson the video occupies ±6.7 MHz, and beyond ±3.5 MHz the path
  behavior is not established. `[hypothesis]`
- The card is fine with this: 99 % of its power on air lies within 5.97 MHz, i.e. about ±3 MHz. `[verified]`

---

## Sources

- The external source of the FM numbers is the `fpv-fm-emulator` repository, commit `19652c3`; the vendored copy is
  [`../third_party/fpv-fm-emulator`](../third_party/fpv-fm-emulator/VENDOR.md).
