# 04. TXDFE descriptor and DMA I/Q feed mode (29696)

The 144-byte (36-word) TXDFE descriptor, its dialects, the DMA mode for feeding your own samples from
SHARERAM, the slot ring and the L1C debug stub by which a continuous I/Q stream is implemented on the
module. Register and counter addresses — in [03-registers.md](03-registers.md); DMA bank and buffer map —
in [02-memory.md](02-memory.md); AMT carrier and submodes — in [05-interfaces.md](05-interfaces.md);
the NTSC signal itself and generator — in [07-ntsc.md](07-ntsc.md).

Status marks: `[verified]` — on the module/on the air; `[by code]` — static analysis of images;
`[model]` — QEMU/numerical model; `[hypothesis]` — not confirmed. Legend — in [README.md](README.md).

The descriptor is placed into a ring0 slot = `0x7120b700 + port*0x480 + (widx&7)*0x90` (36 LE words);
after all words — doorbell `+0x64` = number of descriptors. Tick 1 ms, 1000 slots/s.

---

## 1. 144-byte descriptor: words w0–w35

Below is a middle slot of a continuous burst (bw3, 7.68 Msps, live AMT snapshot on port 0). Words
irrelevant for feeding are omitted; the rest are taken from the snapshot.

| Word | Example (AMT const) | Fields / meaning |
|---|---|---|
| **w0** | `00280024` | `[31]` burst start, `[30]` end, CP; `0x..0024` from the snapshot |
| **w1** | `54038000` | symbol code/number of symbols and stages (see §3) |
| w6 | `00001000` | seg0 valid |
| **w7** | `0e000000` | `[24]` start, `[23]` end, `[22:16]` interp-delay; bits 27:25 = 111 for a constant |
| **w8** | `810e010e` | `[31]` constant mode, `[11:0]` I, `[27:16]` Q (= `0x10E`); `0` in memory mode |
| **w9** | `80000005` | `[31]` burst_en, **`[15]` SHARERAM-DMA**, `[14]` subchannel/port≥2, rate2, mode |
| w10 | `05780578` | filter defaults |
| **w11** | `80000578` | `[29:24]` rate2+1, `[23:12]` tail 0x16, `[11:0]` = `0x578` |
| **w12** | `0feb6fe5` | resampler Q29 (sample rate, see §3) |
| w14 | `0` | NCO word (in a T1 tone `0x02000000`) |
| **w16** | `b80f6280` | `[21:16]` stage mask (HB), bits 29/13; bypass DPD/CFR/IQMC/DCOC |
| w28 | `23800800` | report_en = 0 (status ring does not overflow) |
| **w33/w34** | `64000000` / `0` | `[17:0]` = `(addr−0x73100000)>>3` (qword offset in the bank) |
| **w35** | `00001e00` | `[31:24]` tag = `widx&0xff`, `[17:0]` number of samples (7680 here) |

- Burst start and end are encoded **in two words at once**: `w0` (bits 31/30) and `w7` (bits 24/23);
  for the end also `w11[23:12]=0x16`. Earlier versions read only `w7`. `[by code]`
- The tail descriptor is a copy of the main one with changed `w1`/`w7`/`w9`/`w16`/`w35` (see §4). `[by code]`

---

## 2. Descriptor dialects

One 144-B structure, but assembled in three ways with different layouts — they cannot be compared word
by word.

| Dialect | How it is built | Sample source | Status |
|---|---|---|---|
| **stock AMT** | packer `0x18508` (`bfi` from a config structure) | I/Q constant in `w8` (bit 31) | `[verified]` (carrier) |
| **earlynerd** | self-contained 36 words straight into the ring | DMA set in the words: `w9[15]`, `w33/w34`, `w12` | `[verified]` on G3 |
| **ours (stub)** | stock AMT descriptor converted to DMA by the stub at feed time | bank `0x73100000` | `[verified]` on the air |

- **Matching:** 144 B / 36 words, fields `w33/w34 = (addr−0x73100000)>>3`, `(rate2+1)&0x1f` in `w11`,
  report_en = 0 (`w28 = 0x..800800`). The stock bank builder (b `0x3ff58`/`0x40350`) and earlynerd
  compute the qword address the same way. `[by code]`/`[model]`
- **Different:** earlynerd carries `w1=(6<<28)|(4<<24)|(N<<14)`, `w9=0x80008195` (mode 0x15),
  `w12=0x20000000` (resampler = 1.0, 4 stages → 15.4375); the stock 15.36 uses 3 stages and
  `w12=0x0feb6fe5`. Both produce a stream, the sample rate differs (§3). `[by code]`/`[model]`
- **Ours** descriptor = AMT snapshot from which the stub clears the constant bit (`w8=0`), sets DMA
  (`w9[15]`), adjusts the stages/rate and the address. Words for 15.36 read live from ring0: `w1=6303C000`,
  `w7=00080000`, `w9=80008185`, `w11=87000578`, `w12=0FEB6FE5`, `w16=B81F4280`, `w35=..003C00`. `[verified]`
- The M1 descriptor (stock AMT with the DMA bit flipped) **gave no tone**: the DMA source was not
  connected (the selector `0x7305381c` / cfg+0x111 byte is needed). The earlynerd descriptor does not
  depend on the selector — DMA is set in the descriptor itself. That is why the working path is
  earlynerd/stub rather than finishing M1. `[by code]`

---

## 3. Sample rate

The path runs the rate up to 122.88 MHz: `7.68·16 = 15.36·8 = 30.72·4 = 122.88`. Then the resampler
`w12 = 16·rate/247 MHz·2²⁹ = 0x0FEB6FE5` (for 7.68 and 15.36 with the stock 3 stages). `[by code]`/`[model]`

| Word | 7.68 Msps | 15.36 Msps | Meaning |
|---|---|---|---|
| w1 | `5403C000` | `6303C000` | 15 symbols × 1024, number of stages |
| w7 (middle) | `00040000` | `00080000` | interp-delay 4 / 8 |
| w9 | `80008305` | `80008185` | DMA, rate `0xc` / rate2 = 6 |
| w11[29:24] | `0d` | `07` | rate2+1; do not touch `[11:0]=578` |
| w12 | `0FEB6FE5` | `0FEB6FE5` | **unchanged** |
| w16[21:16] | `0F` | `1F` | stage mask; clear bit 13 |
| w35[17:0] | `1E00` (7680) | `3C00` (15360) | samples per slot |

- **Why 4 stages give 15.399.** With `w12 = 0x1FEB6FE5` the rate is 15.39875 Msps (the slot ends 2.5 µs
  early every millisecond). The correct 4-stage word is `0x1FD6DFCA`. Stock for 15.36 removes one
  half-band stage (3 stages) and **keeps** `0x0FEB6FE5`. `[model]`
- The sample rate is confirmed live: 1 ms period, a smooth sine inside the slot, 1.2 ppm drift
  (for the 15.36 tone — −1.2 ppm, for FM NTSC — +1.2 ppm: the sign is not unified).
  At 7.68: 87 s and 43 s without lags; at 15.36: 188 s, 1000.0 slots/s, `L0`. `[verified]`
- **Path bandwidth ±3.5 MHz** [verified] (from the R5a capture the path is flat ±3 dB up to ±3.5 MHz,
  beyond that — noise). No data at ±6.5 MHz. `[hypothesis]`

---

## 4. First/middle/last slot and tail

A continuous burst = a "first" descriptor, many "middle" ones, a "last" + tail. Every 1 ms one
descriptor and one START; STOP only at the end. `[by code]`/`[verified]`

| Slot | w0 | w7 | w11 | doorbell |
|---|---|---|---|---|
| first (0xb5) | `80..` (bit 31) | `0f000000` | `80000578` | 1 |
| middle (0xb6) | `00..` | `0e000000` | `80000578` | 1 |
| last (0xb7) | `40..` (bit 30) | `0e800000` | `80016578` | 2 |
| tail | `40..` | `0f800000` | `80016578` | (in the same 2) |

- Tail (`mk_tail`): a copy of the main one; `w1 = 54004000`/`63004000` (1×512/1024), `w7 |= start|end`,
  `w9 &= ~(bit31|bit15|bit14|bit5)` → `00000305`/`00000185`, `w16 |= bit15`, `w35 = (0x2a<<18)|length`,
  tag `0x00a8`. `[by code]`/`[model]`
- The burst tail **has not been verified on hardware**: during the whole time the burst was a single one
  and never ended. `[by code]`
- doorbell — number of new descriptors (1 normally, 2 with a tail). widx grows **before** the slot is
  filled; slot readiness = the tag in `w35` equals `(widx−1)&0xff`. `[by code]`/`[verified]`

---

## 5. Ring and synchronization

- **Ring: 4 slots of `0xF000` B** in the bank: `0x73100000`, `0x7310F000`, `0x7311E000`, `0x7312D000`
  (end `0x7313BFFF`). NSLOT = 4, LEAD = 2. `[verified]`
- **LEAD rule.** The last two issued slots are still queued or on the air, only two are free. LEAD = 3
  would overwrite the playing slot. The proven stable variant is an 8-slot ring (C8) up to `0x7313BFFF`,
  a 6 ms margin. `[verified]`
- **Stub `0x7313E000`** — 228 B (`stub_fm.c`/`stub_fm.h`), position-independent; 10 B replacement at
  `0x73018028`: `movw/movt ip; bx ip`. The L1C debug call (s `0x73018028`) normally prints the
  descriptor; flag `0x731C0637 = 1` enables it for every port 0 descriptor, before the doorbell. `[verified]`
- **CTL `0x732F0000`:** `mode=2` (DMA), `base`, `period=61440` (4×15360). Fields — in
  [03-registers.md](03-registers.md). `[verified]`
- **Flag `0x731C0637 = 1` every tick** — tune (`o4freq`) clears it, so the AP extension module rewrites
  it every 1 ms. `[verified]`
- **Order:** stub and CTL on the 14th second → tune (`o4freq R5`) → burst. If AMT is already running, it
  must be stopped and restarted. `[verified]`
- **What the stub does:** on every port 0 descriptor, if it is a constant one, converts the whole burst
  (first, middle, last, tail) to the DMA form: clears the constant bit, sets DMA, adjusts
  stages/rate/mask, advances `pos` along the ring (`+7680`/`+15360`, wraps by `period`), puts the
  address in `w33/w34`. The edit takes effect before the doorbell, with no race with AP. `[verified]`/`[by code]`

---

## 6. DMA protocol

- **Bank `0x73100000..0x731FFFFF`** (1 MiB) is the only window TXDFE-DMA sees; a write above it reads
  as bus garbage. `[by code]`
- **Sample format:** 4 bytes = `(uint16)I | Q<<16` (I in the low word). 12 signed bits are significant
  (`−2048..+2047`). `[by code]`/`[verified]`
- **Alignment:** address is a multiple of 8 (qword); `w33/w34 = (addr−0x73100000)>>3`. `[by code]`
- **±1024 wraparound** [verified]: levels up to 968 grow linearly, above that they go down as `2048−x`.
  Keep any own I/Q below 1024 in magnitude (the peak was reduced 1800→900). Where the wraparound
  happens (before or after the interpolator) is not established. `[hypothesis]`
- **Stream:** tick 1 ms, **15360 samples/slot** (15.36 Msps) or 7680 (7.68), **1000 slots/s**. The bank
  gives 61 MB/s (15.36) — half of the stock 30.72 Msps mode. `[verified]`
- The phase at the ring seam must be continuous (for FM the phase accumulator is not reset between
  slots).

---

## 7. AP task timing and limits

| Parameter | Value | Status |
|---|---|---|
| Budget per slot | **624 000 clocks** (1 ms) | `[verified]` |
| FM tone 15.36 | average 86.5 thousand (14 %), max 164 thousand (26 %) | `[verified]` |
| FM NTSC card 15.36 | average 107 thousand, max 229 thousand (37 %) | `[verified]` |
| NTSC card R5 | max 194 thousand (31 %) | `[verified]` |
| LEAD | ≤ 2 (the last 2 slots are busy) | `[verified]` |

- **`VTASK_DELAY(1)` is mandatory every tick.** Without it (control build `NOYIELD`) the radio crashes
  in ~5 s, even when the generator keeps up. Do not hog the AP CPU. `[verified]`
- **Why the radio crashed:** the extension module task did not yield the CPU — slot generation took
  ~1.3 ms against a 1 ms budget, the inner `while` never ended and `VTASK_DELAY` was not called. Fixed:
  the line is computed once, slots are copied in `ldm/stm` blocks, no more than LEAD slots per tick,
  `VTASK_DELAY(1)` always, on overrun — resync and a lag counter. The second defect (±1024 wraparound,
  §6) was fixed by lowering the peak. After that — 481 s continuously, 0 lags. `[verified]`

---

## 8. How to check that the stream is running

| Sign | Value | Status |
|---|---|---|
| `+0x6c` (processed descriptors) | grows by **1000/s** | `[verified]` |
| `0x5208001c` (TXDFE IRQ) | `irq = 0` (no underrun/early-STOP) | `[verified]` |
| extension module log `L` | `L0` (no lags) | `[verified]` |
| queue `+0x68 − +0x6c` | 2 descriptors | `[verified]` |

Counter addresses and IRQ masks — in [03-registers.md](03-registers.md). Signal parameters — in
[07-ntsc.md](07-ntsc.md).

---

Related sections: [01-platform.md](01-platform.md), [02-memory.md](02-memory.md),
[03-registers.md](03-registers.md), [05-interfaces.md](05-interfaces.md), [07-ntsc.md](07-ntsc.md).
