# 09. Receivers and verification

How our signal looks to a receiver: what an analog FM NTSC receiver expects, how the transmitted signal
matches it, which receivers were used on the bench, and what was measured on the air (signal quality,
streaming latency). The signal itself is in [07-ntsc.md](07-ntsc.md) (static card) and
[08-camera.md](08-camera.md) (live color camera, v6); the kit is in [../scripts/README.md](../scripts/README.md).

Marks: `[verified]` — on the module/on air; `[by code]` — code analysis; `[model]` — numeric model;
`[hypothesis]` — not confirmed. Legend is in [README.md](README.md).

## 1. What a receiver expects

### 1.1 FM video and NTSC-M

A 5.8 GHz analog FPV receiver frequency-demodulates a composite video: sync at the bottom of the
frequency scale, white at the top, deviation sync → white 5.04 MHz, sync depth 1.44 MHz (sync : blanking
: white = 40 : 0 : 100 IRE); relative to the carrier: sync −2.52 MHz, blanking −1.08 MHz, white
+2.52 MHz. The picture is interlaced NTSC-M 525i: line 63.5556 µs (15734.2657 Hz),
field 262.5 lines (59.94 Hz), 525 lines per frame; line sync 4.7 µs, equalizing pulse 2.3 µs, broad
pulse 27.1 µs; active picture 52.6 µs from 9.5 µs after the sync edge. No pre-emphasis. Color is a
3.579545 MHz subcarrier (227.5 cycles per line) with a burst of 9 cycles on the back porch.

### 1.2 Compatibility with a full receiver decoder (tinkerglass-mod-analog v0.9.0)

A third-party project, [tinkerglass-mod-analog](https://github.com/tinkerglass-org/tinkerglass-mod-analog/releases/tag/v0.9.0)
(AGPL-3.0; not vendored here, analyzed offline only), receives analog 5.8 GHz FM video on DJI Goggles 3
and Goggles N3 **with the goggles' own O4 radio (Sparrow2)**: a hook in the radio's RAM holds the radio
on the channel and streams samples at 15.36 Msps over USB to the goggles' Linux side, whose decoder
(phase-difference FM demodulation, sync flywheel, burst-locked quadrature color, comb filter) makes
the picture. This is a complete, well-documented analog receiver; its C demodulator was run offline on
our HackRF captures, and its requirements were used as a checklist for our transmitter.

| Quantity | The decoder's expectation | Our signal (v6 color mode; v3+ for grid) | Match |
|---|---|---|---|
| Polarity | sync at the lower frequency (`invert_fm = 0`) | sync −2.52 MHz, white +2.52 MHz | yes |
| Deviation | not fixed; its test signals 3.8–7.3 MHz | 5.04 MHz (sync depth 1.44 MHz) | yes |
| Levels | **black = blanking**: "FPV cameras send no 7.5 IRE setup"; white = 2.5 × sync height | black 0 IRE (level code 0 = blanking), white 100 IRE, ratio 1 : 2.5 | yes since v3; earlier 7.5 IRE black read as 19/255 grey |
| Line sync / equalizing / broad | ≥ 2.0 µs (relock 3.5–6.5) / ≥ 2.0 / ≥ 13.5 µs | 4.69 / 2.28 / 27.08 µs | yes |
| Level windows | sync level measured 0.8–3.9 µs, back porch 5.0–8.8 µs, active 9.6–62.0 µs from the sync edge | sync pulse 0–4.69 µs, back porch 4.69–9.51 µs, picture 9.51–62.1 µs (samples 146–954) | yes |
| Line period | 976.213 samples; slicer clamps the period to ±250 ppm of the standard | 976 samples only: −218.5 ppm (v2, within the clamp with 31 ppm margin); 413 × 976 + 112 × 977 = 512 512 (v3+): about 0 ppm | yes since v3 |
| Fields | 262.5 lines, 59.94 Hz; first visible line = 20th after the field-sync line, 240 lines | 262.5 lines; picture lines 22–261 and 285–524 (0-based, 240 per field) | yes since v3 (top loss 1 and 0 lines; before: lines 21–260 / 284–523, top loss 2 and 1) |
| Color burst | window 5.45–7.65 µs, nominal 20 IRE (detected from 0.2 × nominal), coherence ≥ 0.8 over 3 lines to enable color, phase at −U (`−cos θ`) | samples 82–120 = 5.34–7.88 µs, −20 IRE, on lines 9–262 and 272–524 | yes (v6) |
| Color axes | composite `Y + U·cos θ − V·sin θ`; `U = 0.492(B−Y)`, `V = 0.877(R−Y)`; `R = Y + 1.140 V`, `G = Y − 0.395 U − 0.581 V`, `B = Y + 2.032 U` | same | yes (v6) |
| Pre-emphasis | none | none | yes |
| Channel filter | complex low-pass, −6 dB at about 6 MHz | 99 % of composite power within ~5.7 MHz, 99.99 % within ~11.2 MHz | passes |
| Carrier offset | no loss up to ±2 MHz (radio 10 MHz mode), ±3 MHz (20 MHz mode) | transmitted at 0 offset on R5 (5806.5 MHz) | yes |
| Step size | a step above 3.84 MHz (3 samples in 64) counts as a click | composite limited to −33…+120 IRE; frequency range in the model −2.52…+3.37 MHz from the carrier (click threshold ±3.84 MHz; 0.47 MHz margin at +0.5 MHz offset) | within |
| Field 2 | half a line lower (interlacing) | field 2 repeats the same 240 rows as field 1 | differs: the decoder shows a 2.25-row vertical jump 30 times/s; not corrected |

What was changed in the transmitter after this analysis:

- **v3** (live stream core; the static card keeps its palette and 976 grid): black from 7.5 to 0 IRE
  (blanking); 976/977 line grid (line period about 0 ppm); picture one line down; slot phase tied to
  the RTOS tick (`TICK_PHASE`; without it the `tight` counter grew under the 976/977 grid).
- **v5**: per-row streaming instead of whole-frame buffering (section 3 below).
- **v6**: color, burst on the back porch, 3.579545 MHz subcarrier; the composite is limited to
  −33…+120 IRE so that the deviation peak stays inside ±3.84 MHz at a ±0.5 MHz carrier offset.

The decoder's "weak picture" mode (bandwidth reduction controlled by the noise on the sync tip; it
switches on from 3 codes) stays on almost all the time on our captures (4.2 codes, on in 100 % of
fields) because of the low-frequency FM noise (section 2.1); it does not affect sync.

## 2. Receivers on the bench

| Receiver | What it is | Status |
|---|---|---|
| Analog TV set | RF input on R5 (5806.5 MHz); shows the static test card and the live color camera | `[verified]` |
| **kepyur** | [Analog FPV video receiver in the browser](https://gilankpam.github.io/kepyur/) — a TP-Link Archer T4U v3, T3U or T3U Plus over WebUSB (RTL88x2BU-class USB Wi-Fi adapter plugged into the PC). Ready-made software receiver, no installation. On our bench the live color camera picture from the module is observed in it | `[verified]` |
| HackRF One + decoder | Lab receive used for the numbers here: 20 Msps capture centred 2 MHz above the carrier (5808.5 MHz), offline decoding of fields, lines, levels and color. Not required for the bench | `[verified]` |

Notes:

- kepyur was opened in a browser on the bench PC with an RTL88x2BU-class adapter (`lsusb`
  `0bda:b812`); the live color picture from the module (v6, R5, 5806.5 MHz) is visible. Its own
  decoding quality (frame rate, color error) was not measured with instruments; the static card was
  not tried in it.
- The lab captures were decoded by our own decoder and by the third-party
  `tinkerglass-mod-analog` v0.9.0 demodulator's C code (color bars and camera frames with its default
  settings).

### 2.1 Signal quality seen in the lab captures

- **Low-frequency FM noise (the main picture artifact on the air):** in the captures 84 % of the picture
  noise power lies below 200 kHz, with spectral peaks at 57, 94, 208 and 302 kHz; a 125 µs periodicity
  accounts for about 29 % of that low-frequency noise (control periods give 0–2 %). The 125 µs period is
  not locked to the HackRF clock (−7.8 ppm) nor to the transmitter clock (≈ 1 ppm). The source (module
  or the capture receiver) has not been identified. Visible as horizontal streaks on a single field; it
  swings the black level by 2.5–3 IRE rms and makes the decoder's weak-picture mode stay on.
- **Clicks:** about 5 900–6 400 per 10 s in captures of the color stream (typical of low-CNR/impulse
  receive noise). Field and line sync are not affected: 0 torn lines in 9 360–9 600 lines per capture.
- **Color in captures (third-party demod, default settings):**
  75 % color bars — 47 fields, 0 torn lines, burst 0.87 × nominal, color in 39/39 fields, hue error
  up to 5.9° (tolerance 6°), saturation 0.90–0.97; RGB error 8.0 avg / 26 max of 255 on air vs
  1.4 / 6 in the numeric model (the transmitted bits are the same; the difference accumulates in the RF
  path and reception).
- **Camera frames in captures (same decoder, `SAT=1.0` / `SAT=1.1`):** 48 / 47 fields, 0 torn lines,
  burst 0.92 / 0.88 × nominal, color in 40/40 and 39/39 fields, luma correlation 0.973 / 0.995
  (single field / 8-field average) in both, Cb / Cr correlation 0.847 / 0.872 and 0.878 / 0.890.
- **Sync and timing:** field rate 59.94 Hz, line period 976.214 samples, burst in every field; the
  weak-picture mode was on in most fields (38/40 and 34/39); the 4.4 s camera stall of one 10-minute
  run (08-camera.md §6) left the hook counters at zero.

## 3. Streaming latency

The live stream is sent row by row: the pusher sends a group of rows as soon as the camera has written
them, and the hook starts a field with the new frame when enough groups have arrived
(08-camera.md §2–3). The age of a row was measured directly: the pusher stamps the camera time of the
row into the left strip of the picture, and the moment the stamped row appears in a HackRF capture is
compared with that time.

| Measurement | Whole-frame latch (v2) | Per-row stream (v5, O4S1) |
|---|---|---|
| Row age, camera write → on air: average | 70.5 ms | **10.7 ms** |
| Row age, maximum | 77.0 ms | **17.2 ms** |
| Rows 0 / 120 / 239 of the frame | 77.0 / 70.5 / 63.9 ms | 17.2 / 10.6 / 4.1 ms |
| With the repeat in the second field: average / max | 78.6 / 93.8 ms | 19.0 / 33.9 ms |
| Camera writes the bottom of the frame relative to the field start on air | 48.8 ms before | **11.1 ms after** |

- Measurement accuracy ±2.6 ms (half the smallest clock round-trip between module and host).
- What the per-row stream achieves: the bottom of the camera frame reaches the air while the camera
  is still writing it; the top rows wait for the field start only.
- v6 (O4S2) keeps the per-row scheme with 4-row groups and a 14.5 ms field-phase target; it was not
  timed separately.

## 4. References

- tinkerglass-mod-analog v0.9.0 — GitHub release
  [v0.9.0](https://github.com/tinkerglass-org/tinkerglass-mod-analog/releases/tag/v0.9.0), license
  AGPL-3.0. No code from it is included in this repository; only offline analysis and measurements.
- kepyur — [Analog FPV video receiver in the browser](https://gilankpam.github.io/kepyur/), TP-Link
  Archer T4U v3 / T3U / T3U Plus over WebUSB.
