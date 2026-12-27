# 08. Live camera video: color NTSC-M (extension module v6)

The second transmission mode of the bench: **the module's own camera** on air instead of the static
test card — live color NTSC-M 525i on the same channel R5 (5806.5 MHz). The static-card procedure and
its signal are in [../README.md](../README.md) and [07-ntsc.md](07-ntsc.md); this page describes what
v6 adds: where the frames come from, how they get into the radio, the color signal and its numbers.

Marks: `[verified]` — on the module/on air; `[by code]` — code analysis; `[model]` — numeric model;
`[hypothesis]` — not confirmed. Legend is in [README.md](README.md).

**In brief:**

| Item | Value | Status |
|---|---|---|
| Source | module camera `dji_camera3`, NV12 1440×1080, 8-slot ring in RAM | `[verified]` |
| Delivery | module-side pusher `s2bulk_v6` → USB bulk `usb0bulk10` (iface 10, EP `0x0b` OUT) → hook `rx_task` | `[verified]` |
| Stream protocol | O4S2: 60 packets × 1656 B per frame, 1798 packets/s, 2.98 MB/s | `[verified]` |
| Picture | luma 404×240, 6 bit (0…63 = 0…100 IRE); chroma 101×120, U/V int8, 0.5 IRE/code | `[verified]` |
| Signal | color NTSC-M 525i: burst 9 cycles, subcarrier 3.579545 MHz, 227.5 cycles/line, 29.97 fps | `[verified]` |
| Hook | AP extension module v6c2, greeting `fm bulk v6c2 hello b3 p12` | `[verified]` |
| On air | analog TV and the kepyur browser receiver on R5 show the camera in color; counters within limits | `[verified]` |

The kit and run commands are in [../scripts/s2cam/README.md](../scripts/s2cam/README.md).

---

## 1. Data path

```
dji_camera3 (Linux on the module)                      radio AP (Cortex-M7)
  NV12 ring in RAM                                       tx_task (priority 0x1a)
  8 slots × 0x261000                                      FM core (fm_core_live.c)
        │ /dev/mem mmap, dc civac                                 ▲
        ▼                                                         │ FB_A / FB_B
  s2bulk_v6 (Android, nice -20, SCHED_FIFO 30)             rx_task ("o4rx", priority 0x1a)
   NV12 → Y6 + U/V (conv_c6.h)                              O4S2/O4S1 parser (stream_rx.h)
   packs 60 O4S2 packets                                     O4B1 parser (rx_parse.h)
        │ usb0bulk10, EP 0x0b OUT, iface 10                       ▲
        └────────────── USB bulk (2ca3:1020) ─────────────────────┘
```

- The camera on the module writes NV12 frames into an ion buffer of the `dji_camera3` client: 8 slots of
  `0x261000` B in a row (base e.g. `0x1a6c4000`, looked up in `/sys/kernel/debug/ion/stat` by `ion_base.py`).
  A slot: luma 1440×1080 with stride 1536 at offset 0; UV (720×540 pairs) at `0x195000` = 1536·1080.
  Camera timing: slot period 33.3667 ms, 1080 rows written top to bottom in 28.40 ms, then a pause of ~5 ms;
  one row 26.3 µs. `[verified]`
- `s2bulk_v6` runs on the module (su:s0, root-ADB), reads the ring through `/dev/mem` (mmap) and sends
  O4S2 packets over USB bulk directly (usbfs, interface 10, EP `0x0b`). Before reading a row it runs
  `dc civac` — the mmap is cacheable, without it 62 % of live rows are stale. `[verified]`
- The hook's `rx_task` reads `usb0bulk10` via the stock USB device API, checks each packet and copies its
  payload into one of two frame buffers in SHARERAM (`FB_A`, `FB_B`). `tx_task` builds the FM signal row
  by row and takes rows from the buffer that is not being written.
- The FM core, the SHARERAM DMA ring `0x73100000`, the L1C stub and the TXDFE descriptor are the same as
  in the static-card mode — see [04-descriptors-txdfe.md](04-descriptors-txdfe.md) and
  [07-ntsc.md](07-ntsc.md) §5–6. Only the row source changed: a live buffer instead of `card.h`.
  When no live frame has been published (hook just started), the fallback card `card_small.h`
  (202×120) is sent. `[verified]`

---

## 2. Camera ring and the pusher `s2bulk_v6`

### 2.1. Reading the ring

- Frame start is detected by a change of row 0 of the current slot (fingerprint of 6×8 bytes); the
  camera's frame period is `CAM_P = 33.36666 ms`, row `CAM_ROW = 26.30 µs`. `[verified]`
- The pusher sends one group of rows at a time, paced by the camera: group `g` is sent when the camera
  has passed luma row `y+2` (Y rows of the group end at `SRC(4g+3)`, `SRC(y) = y·1080/240`) or the
  predicted raster time has come. The UV rows of the group end at luma row `18g+13`; sending starts at
  `18g+15`. A group is self-contained: luma and chroma of the same 4 picture rows travel in one packet. `[by code]`
- If row 0 does not change for 4 frames the pusher resynchronises on the next changing slot (`WARN
  resynchronizing with the camera`, `resync++`); while the camera stalls the last frame stays on air. `[verified]`
- The pusher keeps a queue of 64 URBs (`--depth 64`) on `SCHED_FIFO` priority 30 (`--rt 30`), nice −20.
  Busy CPU is ~14.8 ms per frame out of 33.4 ms. `[verified]`

### 2.2. NV12 → Y6 + U/V (`conv_c6.h`, model `model/cam.py`)

Per frame (once, from the previous frame's luma histogram): `lo`/`hi` = 1 % and 99 % percentiles of
luma (if `hi − lo < 48`, use the midpoint ±24), smoothed over ~0.5 s. `[verified]`

For each of the 240 picture rows (source row `y·1080/240`):

1. **Luma 404 points.** Box average of 3 or 4 luma pixels per point (boundaries `x·1440/404`).
2. **Luma filter** `[−1 2 6 2 −1]/8` across the 404 points: 0.97 at 2 MHz, 0.04 at 3.58 MHz. Without it
   fine detail produces false color. `[model]`
3. **Tone.** `x = (g − lo)/(hi − lo)` clipped 0…1, `Y = 100·x^0.8` (IRE), `y6 = round(0.63·Y)` (0…63;
   6 bit linear, 0 = 0 IRE, 63 = 100 IRE).
4. **Chroma 101×120.** For chroma row `c` (120 rows) average two UV source rows `⌊9c/2⌋` and `+2`, box
   720→101 columns; subtract 128 → Cb, Cr.
5. **U, V in IRE.** `U = 0.34197·Cb·k`, `V = 0.48233·Cr·k`, where
   `k = sat · 255/(hi − lo) · min(1.5; 0.8·x^−0.2)` and `x` is the cell's mean luma. So chroma grows
   with contrast and follows the gamma slope; `sat` is the `--sat` option (default **1.1** on the bench).
6. **Composite limit.** `|C| ≤ min(120 − Y, Y + 33, 63.5)` IRE, tone kept (`C` scaled). It keeps the
   deviation peak inside ±3.84 MHz around the carrier, away from demodulator clicks; at 120 IRE the
   brightest saturated yellow/cyan become paler. 75 % bars and the camera scenes do not reach the limit. `[model]`
7. **Quantise.** `U, V → round(2·U), round(2·V)` int8 (0.5 IRE per code, `[-127…127]`).

Why 6 bit luma: compared with 8 bit the colour error is the same (6 bit is 0.0–0.1 code worse) and the
whole frame including chroma fits into the existing 98 304 B buffer. `[model]`

### 2.3. Options of the pusher

`s2bulk_v6` modes and options (full text: run `s2bulk` with no arguments):

| Option / variable | Default | Meaning |
|---|---|---|
| `stream --color` | on (`MODE=color`) | color stream O4S2; without `--color` grayscale O4S1 |
| `--base HEX` | from `s2bulk.base` / auto | camera ring base |
| `--sat S` (`SAT`) | 1.1 | saturation multiplier |
| `--target-us T` (`TGT`) | 14 500 | FM field start after the first group, µs |
| `--need G` (`NEED`) | 28 | groups received before the buffer is latched |
| `--depth N` (`DEPTH`) | 64 | URBs in flight |
| `--rt P` (`RT`) | 30 | `SCHED_FIFO` priority (0 = off) |
| `--uvrows 1\|2` | 2 | UV source rows per chroma row (1 is cheaper, less colour) |
| `--gamma G` | 0.8 | tone curve exponent |
| `--save FILE` (`SAVE`) | `/data/local/tmp/s2bulk_last.pack` | last frame dump (`-` = no dump) |
| `bars --level 75\|100` (`MODE=bars`, `LEVEL`) | 75 | color bars without the camera, same pacing and protocol |
| `bench --color -n 200` (`MODE=bench`) | — | no pauses: channel throughput limit |

For the first 45 s (1350 frames) the pusher adds a soft-start margin to the tune word: target +1500 µs
and threshold +4 groups (color) / +2 (gray), while the hook's phase loop converges. `[verified]`

### 2.4. O4S2 packet

1656 B = 32 B header + 1624 B payload. Not a multiple of 512, so the USB transfer ends with a short
packet and does not merge with the next one. `[by code]`

| Word | Content |
|---|---|
| 0 | magic `"O4S2"` (`0x3253344F`) |
| 1 | `seq` — frame sequence (not 0, not `0xFFFFFFFF`); change of `seq` = new frame |
| 2 | group `0…59` |
| 3 | tune: target µs (bits 0…15) \| threshold groups (bits 16…23) \| phase adjustment on (bit 24) |
| 4 | camera time, µs (packing time) |
| 5 | format = 2 |
| 6 | FNV-1a over payload, 406 words |
| 7 | FNV-1a over words 0…6 |

Payload (1624 B), written into the buffer as is at offset `g·1624`:

| Part | Size | Layout |
|---|---|---|
| 4 luma rows | 4 × 304 B | row `r` = 404 points × 6 bit, LSB first: point `i` in bits `6i…6i+5`; byte 303 = 0 |
| 2 chroma rows | 2 × 204 B | row `c` = 101 × `[U int8, V int8]` + 2 zero bytes |

A frame is 60 groups → 97 440 B; `FB_A`/`FB_B` hold 98 304 B each. `[by code]`

Older protocols stay implemented: **O4S1** — grayscale 4 bit, 30 groups of 8 rows, 1648 B (32 + 8×202),
899 packets/s, 1.48 MB/s (`MODE=gray`); **O4B1** — full frame 404×240, 8 bpp or 4 bpp, 32 B header +
96 960 / 48 480 B payload in ≤2000 B chunks (the earlier `cam` mode; O4B1 and O4S1 packets are
recognised by length, magic and FNV, CRC of the assembled frame). `[verified]`

---

## 3. Buffers, control block and phase

SHARERAM `0x73000000…0x733FFFFF` (see [02-memory.md](02-memory.md) §3):

| Address | Use |
|---|---|
| `0x73100000` | FM sample ring (4 × 15 360 words), as in the static mode |
| `0x73240000` | `FB_A` — frame buffer A, 98 304 B |
| `0x73260000` | `FB_B` — frame buffer B, 98 304 B |
| `0x732F0080` | `FB_GEN` — u32, written by the receiver last; `0` = fallback card |
| `0x732F0084` | `FB_IDX` — u32, 0 = A / 1 = B (fresh buffer for O4B1) |
| `0x732F0088` | `FB_CRC` — u32, frame CRC (log) |
| `0x732F008C` | `FB_FMT` — u32, 0 = 8 bpp / 1 = 4 bpp (O4B1); the color stream has its own state |

- **Double buffering.** The receiver writes into the buffer that is not on air (`g_fb == ST_FB(0) ? 1 : 0`);
  `tx_task` latches the active buffer only at the frame boundary (line 524→0), so a field or frame is
  never torn. While a stream is running the hook keeps its own per-buffer state (`stream_rx.h`):
  format `[2]`, group mask `uint64_t mask[2]` (60 groups), `seq`, `shown`. `[by code]`
- **Packet check.** Length + magic select O4S1 or O4S2; header FNV and payload FNV are verified before
  counting (`bad++` on mismatch), group number must be `< ng`, format word must be 2 for O4S2.
  A new `seq` or a format change starts a new frame in the inactive buffer with an empty mask.
  The frame is latched at the start of the field if the threshold number of groups (`need`) is present;
  otherwise `late++`. A row whose group is absent is taken from the other buffer if it has the same
  format, else it is sent black (`hole++`) with sync and burst intact. `[verified]`
- **Phase loop.** At the field start the hook measures `d` = difference between the nominal field start
  and the arrival time of group 0 (`[O4ST] d…`), smooths the error (`ef`, 1/8 per field) and at the next
  frame boundary sets the number of 977-sample lines in the frame: `g_frac = 112 − ef/16` (clamped
  ±112; 112 = nominal, 413×976 + 112×977 = 512 512 samples; 1 count ≈ 1.95 ppm). The content of the
  fields does not move, only the line grid stretches within ±218 ppm. `[verified]`
- **Cache.** The AP reads SHARERAM through non-cacheable MPU regions, but the stock TM 0x503 handler
  writes it cacheable; the hook runs `dc civac` on the control block (`FB_GEN`) and on the frame buffer
  before using it, and the pusher runs `dc civac` on the camera ring rows before reading. `[by code]`

---

## 4. Hook v6 (`hook_bulk.c`, `fm_core_live.c`, `fm_fast.h`)

- Entry `o4hook_entry` at `0x58000` (slot `0x898` = `0x00058001`), as before: stock init, then two
  tasks of priority `0x1a` — `tx_task` "o4tx" (stack `0x3800`) and `rx_task` "o4rx" (stack `0x1900`).
  Greeting: `[O4HOOK] fm bulk v6c2 hello b3 p12 from 0x58000 marker=1` (`b3` = `RX_BURST`, `p12` =
  `TICK_PHASE`). `[verified]`
- `tx_task`: waits 14 s, sets up stub + CTL + DMA ring, then per 1 ms tick generates slots into the
  ring; polls the frame control block; logs `[O4LV]` every 500 ticks. `[verified]`
- `rx_task`: opens `usb0bulk10` when it appears, reads packets with the stock device API, calls
  `st_packet()` for streams and the O4B1 parser otherwise; logs `[O4RX]` and `[O4ST]` every 500 ticks. `[verified]`
- v6c2 costs ~196 k clocks per slot on average (budget 624 k, 15 360 samples per slot), max ~320–405 k;
  the v5 static card was ~246 k / up to 470 k. The cost is dominated by memory: AP memory outside TCM
  is non-cacheable (MPU regions TEX=1, C=0, B=0; [02-memory.md](02-memory.md)), a single SHARERAM
  word read costs 63 clocks and a `.bss` word about 33. The first v6 build read the frame buffer and
  packets word by word and did FNV and copies from `.bss`: 411 k average, 680 k max, `tight` +47,
  `L` 4 (deadlines missed, no color accepted on air). v6c2 keeps the bits on air identical and
  batches: SHARERAM and packet copies in 8-word LDM/STM (`cpy_w`), FNV 8 words at a time, tables
  and the packet buffer in DTCM, an assembly color loop (`c6_pix`, 8 samples per pass) and
  `fm_run8`, chroma computed once per two rows (`fm_fast.h`; the C code is kept next to it for the
  host model). Per-slot costs before → after: picture line 17 510 → 8 580 (even) / 6 450 (odd)
  clocks (SHARERAM read 8 012 → 1 183, pixel calculation ~9 500 → 5 080), FNV of a 406-word packet
  13 470 → 1 290, packet copy 13 467 → 578. A/B builds with live counters on the bench: base 423 k,
  no color 303, no chroma-row read 372, new RX only 387, new generation only 217, all new 201 k
  (max 661 → 327 k); `cy max` came mostly from `rx_task` (same priority 0x1a) doing FNV and copies
  inside a `tx_task` slot. `[verified]`
- Image size 20 101 B of 32 768 B ITCM (12 667 B free); `.bss` is in `0x61180000`. Fallback image
  `hook_bulk_v6_noivopts.bin` (same bits on air, fewer clocks) is built with `-fno-ivopts`. `[verified]`

---

## 5. Color FM signal

The video signal is the same FM NTSC-M 525i as in the static mode ([07-ntsc.md](07-ntsc.md) §1–2):
15.36 Msps, slots of 15 360 samples, amplitude 850, deviation 5.04 MHz, sync at the bottom. v6 adds
the color subcarrier, burst and the 6-bit luma path. `[verified]`

### 5.1. Subcarrier

| Quantity | Value |
|---|---|
| Subcarrier | 3.579545 MHz (NTSC-M), 227.5 cycles per line on average |
| Phase step per sample | `SC_STEP = 1000913455` (`0x3BA8BA2F`) = `2³²·2625/11264`, error 0.002 Hz |
| Per frame | 512 512 samples = 119 437.5 cycles (four-field sequence comes out by itself) |
| State | `g_sc` — phase at sample 0 of the line being built; advanced on every line, all modes, never reset |
| SC/H | phase is not tied to sync; TV sets do not need it, edit equipment does |

### 5.2. Levels and samples

| Element | Phase increment per sample |
|---|---|
| Sync −40 IRE / blanking 0 IRE / white 100 IRE | `0xD6000000` / `0xEE000000` / `0x2A000000` |
| Luma, even sample | `0xEE000000 + 2·y6·7989150` |
| Luma, odd sample | `0xEE000000 + (y6[k] + y6[k+1])·7989150` (average of neighbours) |
| Chroma | `SMUAD(uv, fm_lut[θ >> 22]) << 5`; `uv` = `U·185` low half, `−V·185` high half |

`fm_lut[1024]` already holds `850·(cos, sin)`; no new tables are needed. One chroma code = 0.49988 IRE.
The color cell is 4 luma points = 8 samples; horizontally the first 4 samples are `¾ own + ¼ left`
and the next 4 `¾ own + ¼ right` (`SHADD16`); vertically chroma row `r >> 1` is repeated (no
interpolation). `[verified]`

### 5.3. Line layout

| Samples | Content |
|---|---|
| 0…71 | sync |
| 72…81 | blanking |
| **82…120** | **burst: 39 samples, 9 cycles (5.34–7.88 µs), U = −40 codes (−20 IRE), V = 0** |
| 121…145 | blanking |
| 146…953 | picture: 808 samples = 404 luma points × 2 |
| 954…976 | front porch |

- **Burst lines:** 9…262 and 272…524 (507 lines); on the 9 lines of vertical sync of each field there
  is no burst, as in the standard. The first half-line carries the normal 72-sample pulse. `[verified]`
- Burst is present only in the live color mode (`g_fb && fmt == 2`); in grayscale and fallback modes
  it is absent, so those modes are bit-identical to v5. `[verified]`
- Line grid: 976/977 samples (413 + 112 per frame), picture lines 22…261 and 285…524 (240 lines per
  field), black = code 0. `[verified]`

---

## 6. Bench results (v6c2, R5 5806.5 MHz, `SAT=1.1`)

`/data/local/tmp/s2bulk.log` fields (English names): `S seq=… cam_fps=… start_jit=min/avg/max
row_read=avg/max proc_submit=avg/max urb=avg/max ms(avg/max) cpu=… ms/frame unchanged=… late=…
miss=… resync=… err=… lo=… hi=…` (every 300 frames); `B seq=… frames=… late_max=… ms err=…` (paced
bars, every 300 frames); `P n=…` (profiling, `--prof N`).

Hook log lines (`stat.py` parses them):

```
[O4LV] t… c… n… L… tight…
[O4LV] cy avg… max… all… of …
[O4RX] t… ok… hdr… bad… drop… stray… pub… last… idx… fmt… crc… bytes… fix… emp… err… st…
[O4ST] t… pkt… bad… fr… skip… late… hole… lead…/… rep… fmt… ng… c6_…
[O4ST] d…/…/… n… ef… fr977=… gmin… smin…
```

Measured on the module and on air (analog TV confirmed the color picture):

| Quantity | Result | Limit |
|---|---|---|
| Slots: `L` / `tight` increment | 0 / 0 | 0 / 0 |
| Clocks per slot `cy`: average / window max / max since install | 196 k / 321 k / 405 k (with camera) | max < 600 k, budget 624 k |
| Frames/s, packets/s | 29.97, 1798 | 29.97 ± 0.5 |
| Format / groups in a frame | 2 / 60 | — |
| `bad` / `fix` / `err`, `skip` / `hole`, `late` | 0 | 0 |
| Phase `d`, `fr977` | ~14 500 µs, 110–112 | ~14 500 µs, ~112 |
| Smallest row margin `smin` | 790–900 µs | > 0 |
| Pusher `cpu`, `late`, `err` | 14.8 ms/frame, 0, 0 | < 25 ms/frame |
| Channel throughput (`bench --color`, no camera) | 4.94 MB/s, `errors=0` | ≥ 2.98 MB/s |
| SoC temperature, steady color camera | 71–72 °C | watch cooling |
| Receive, independent decoder (HackRF capture, tinkerglass-mod-analog v0.9.0): fields / torn lines | 48 (`SAT=1.0`) and 47 (`SAT=1.1`) / 0, color 40/40 and 39/39, burst 0.92 / 0.88 × nominal, corr Y 0.973 (field) / 0.995 (8-field) in both, corr Cb/Cr 0.847 / 0.872 (`SAT=1.0`) and 0.878 / 0.890 (`SAT=1.1`) | > 0.95 / > 0.6 |
| Receive, 75 % color bars (same decoder): fields / torn lines, burst, hue, saturation | 47 / 0 of 9 360 lines, 0.87, color 39/39, ≤ 5.9° (limit 6°), 0.90–0.97; RGB error 8.0 avg / 26 max vs 1.4 / 6 in the model | in limits |
| Receivers on the bench | analog TV `[verified]`; kepyur browser receiver (TP-Link Archer T4U v3 / T3U / T3U Plus over WebUSB) shows the live color picture `[verified]` | — |
| Row age, camera row write → on air (per-row stream, v5 O4S1; v6 keeps the scheme with 4-row groups) | 10.7 ms average, 17.2 ms max (whole-frame buffering: 70.5 / 77.0 ms); camera bottom row written 11.1 ms after the field starts on air (was 48.8 ms before) | ≤ 15 / ≤ 25 ms |

Receiver analysis, signal quality and latency details — [09-receivers.md](09-receivers.md).

Known observation: in one 10-minute run the camera stalled once for ~4.4 s (the pusher saw unchanged
rows, resynchronised twice and continued; the last frame stayed on air). The reason was not
established; it did not repeat in later runs. `[verified]`

---

## 7. Build and offline model

| Artifact | Size | md5 |
|---|---|---|
| `scripts/s2cam/hook_bulk_v6.bin` | 20 101 B | `039b55aecb5468b32a656d056805485f` |
| `scripts/s2cam/hook_bulk_v6_noivopts.bin` | 20 101 B | `96495cf6aba70d8859097759fc1bba3d` |
| `scripts/s2cam/s2bulk_v6` | 58 288 B | `10a0b2f433c3ed608deb10b9e0816f2a` |
| `scripts/s2cam/img/hook.img` | 20 736 B | `a53d9ea00a41285e483a809cc6b754be` |
| `scripts/s2cam/img/hook_noivopts.img` | 20 736 B | `08a94d32ef07a2a8f5d1fcc777fcfc29` |

(The `img/hook*.img` are plaintext IM\*H v2 containers: chunk `BLLK`, rel 0, len = `.bin` length, address
`0x58000`, entry `0x58000`; the same generator as the static image, `scripts/s2hook/refs/door.py`.)

```
# extension module (from scripts/s2cam)
arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -O2 -ffreestanding -fno-builtin -nostdlib -Wall \
    -Isrc -T src/hook.ld -Wl,--gc-sections -o hook_bulk_v6.elf src/hook_bulk.c   # add -fno-ivopts for the fallback
arm-none-eabi-objcopy -O binary hook_bulk_v6.elf hook_bulk_v6.bin

# pusher (aarch64 Android, NDK r27b)
aarch64-linux-android28-clang -O2 -ffp-contract=off -Wall -Wextra \
    -Wno-gnu-variable-sized-type-not-at-end -s -Isrc -o s2bulk_v6 src/s2bulk.c -lm
```

The builds are reproducible: the commands above give the `.bin` files in the table byte for byte
(the prebuilt `hook_bulk_v6.bin` was checked against the build of `src/`). `[verified]`

**Model** (offline, Python 3 + NumPy):
- `scripts/s2cam/model/gen_fm_color.py` — integer model of the color FM core, bit-exact with the C
  code: `frame_inc()` builds the phase increments of one frame, `stream()` returns I/Q int16 at
  15.36 Msps, `pack()` lays a frame out as 60 O4S2 payloads, `bars()` makes color bars, `limit()`,
  `quant()`, `rgb2yuv_ire()`. `--bars 75 --frames 4 --out x.iq` writes an I/Q file. `--selftest`
  compares the model with the C core and needs the prototype binary `proto/core_color`, which is not
  in the kit. `[verified]`
- `scripts/s2cam/model/cam.py` — reference NV12 → Y6/U/V conversion (the same steps as `conv_c6.h`);
  `load()` expects a captured camera sequence `data/seq.raw`, not included. `[by code]`

Source files (`scripts/s2cam/src/`):

| File | Contents |
|---|---|
| `hook_bulk.c` | AP extension module: entry, tasks, control block, buffers, logs |
| `fm_core_live.c` | integer FM NTSC-M core for live buffers, color, burst, subcarrier, fallback card |
| `fm_fast.h` | `fm_run8`, `c6_pix`, `cpy_w` (M7 assembly; C equivalent for the host) |
| `conv_c6.h` | NV12 slot → O4S2 group (4 luma rows 6 bit + 2 chroma rows) |
| `stream_tx.h` | pusher stream: camera sync, group pacing, stats, `bars` |
| `stream_rx.h` | hook stream receive: O4S1/O4S2, mask, latch, phase, per-row source |
| `rx_parse.h` | O4B1 full-frame receive (per-chunk copy, CRC, publish) |
| `o4b_proto.h`, `o4s_proto.h`, `o4s2_proto.h` | packet headers and constants |
| `card.h`, `card_small.h` | fallback test card (RLE; 404×240 and small 202×120) |
| `fm_tab_850.h` | `fm_inc[16]`, `fm_lut[1024]` (amplitude 850) |
| `s2bulk.c` | module-side pusher: modes, USB bulk queue, camera ring, packing, save |
| `prof.h`, `prof_bench.h`, `prof_old.h` | optional clock profiling (`-DPROF`) |
| `hook.ld` | linker script: ITCM `0x58000`, `.bss` `0x61180000` |

---

## 8. Limits and open items

- The color composite limit 120 IRE makes fully saturated bright yellow and cyan paler; normal scenes
  and 75 % bars are not affected. `[model]`
- On the bench, color bars showed hue errors up to 5.9° against a 6° tolerance (model: ≤ 1.2°); the signal
  bits are the same as in the model, so the difference accumulates in the RF path or in reception. `[verified]`
- Low-frequency FM noise (horizontal streaks on single fields: 84 % of the noise power below 200 kHz,
  peaks at 57, 94, 208, 302 kHz, black swing 2.5–3.2 IRE rms) and clicks (~5 900–6 400 per 10 s) are
  present in captures; sync is not affected. Source not identified (module or capture receiver); it
  keeps the third-party decoder's weak-picture mode on almost always. [09-receivers.md](09-receivers.md) §2.1. `[verified]`
- Field 2 repeats the same 240 rows as field 1: the third-party decoder shows a 2.25-row vertical
  jump 30 times/s. Not corrected. `[verified]`
- SC/H is not maintained; four-field color phase is automatic. `[model]`
- SoC temperature reaches 71–72 °C with the color camera running (53 °C without); cooling is advised. `[verified]`
- Runs longer than 10 minutes and the one-off 4.4 s camera stall were not investigated further. `[verified]`
- A module reboot changes the camera ring base; `flash_and_run.sh` looks it up again (or pass it as an
  argument). `[verified]`
