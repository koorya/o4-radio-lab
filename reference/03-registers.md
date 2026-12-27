# 03. TX hardware block register maps (29696)

A system description of the Sparrow2 transmit-path hardware blocks (O4 Lite, build 29696): addresses,
fields, verified values and what of this is read/written from the AP side. Memory and buffer map — in
[02-memory.md](02-memory.md); 144-byte TXDFE descriptor and DMA mode — in
[04-descriptors-txdfe.md](04-descriptors-txdfe.md); enable sequence and carrier — in
[05-interfaces.md](05-interfaces.md); NTSC signal — in [07-ntsc.md](07-ntsc.md).

Status marks: `[verified]` — on the module/on the air; `[by code]` — static analysis of images;
`[model]` — QEMU/numerical model; `[hypothesis]` — not confirmed. Legend — in [README.md](README.md).

Address aliases: L1C DTCM local `0x2000xxxx` is visible from AP as `0x7120xxxx` (AP-view = `0x51200000 | dtcm`).
L1C BLLK VA = offset; L1C2 overlay `0x73018000+off`. Timer tick — 1/122.88 MHz.
Key/KEK bytes are not given. Reading `0x52000828`, `0x500130d0/d8`, `0x50013150..15f` from AP crashes
the radio — such registers are marked ⚠.

---

## 1. TXDFE (`0x52080000`, ports 0–3)

The digital transmitter front end. TOP block `0x52080000` (IRQ masks, status), DMA channels
`ch = 0x52081000 + port*0x3000` (port 0 → `0x52081000`, port 2 → `0x52087000`). On NF 0xA36 (5.8 GHz)
the standard AMT uses **port 0 only** (ring0 `0x7120b700`, the other ports = 0). `[verified]`

### 1.1. TOP block `0x52080000`

| Address | R/W | Value | Meaning | Status |
|---|---|---|---|---|
| `0x52080010/24/38` | W | `0x0FFFFFFF` | **masking** of IRQ errors (so an assert does not crash L1C) | `[verified]` |
| `0x52080010/24/38` | W | `0` | unmasking; that is what the live dump has | `[by code]` |
| `0x52080014/28/3c` | W | `0x0FFFFFFF` | status clear (was erroneously called "enable") | `[by code]` |
| `0x5208001c` | R | 4 nibbles per port | IRQ status; bit 1 = START on an empty FIFO, bit 3 = STOP with a running filter; `0` = no errors | `[verified]` |
| `0x52080000 + path*0x300 + idx*0x18` | W | 0x18 B config | TOP sub-block per path (built by `0x19130`); no call for the constant | `[by code]` |

ISR `txdfe_int0` (b `0x19040`, IRQ 0xb5) reads `+0x1c`; on bits 1/3 it sends L1C message `0xc00f` →
assert `0x400/0x449..0x46b` (port and bit by nibble). Therefore IRQs are masked before your own bursts.
`[by code]`

### 1.2. DMA channel `ch = 0x52081000 + port*0x3000`

| Offset | R/W | Value | Meaning | Status |
|---|---|---|---|---|
| `+0x50` | W | `1` | channel enable | `[by code]` |
| `+0x54` | W | ring0 base | descriptor ring; port 2 reads as `0x7120c000` | `[verified]` |
| `+0x58` | W | `8` | ring0 depth (8 slots of 0x90 B, not the element size) | `[by code]` |
| `+0x5c` | W | ring1 base | result ring; port 2 reads as `0x7120cc00` | `[verified]` |
| `+0x60` | W | `8` | ring1 depth | `[by code]` |
| **`+0x64`** | W | 1 or 2 | **doorbell** = number of added descriptors (2 = pair with a tail) | `[verified]` |
| `+0x68` | R | counter | submitted descriptors (widx echo) | `[verified]` |
| **`+0x6c`** | R | counter | **processed** descriptors; grows at 1000/s with a stream | `[verified]` |
| `+0x18` | R | — | power accumulator/meter; changes during transmission | `[hypothesis]` |
| `+0x78` | W | `0x80080080` | channel mode/control | `[by code]` |

- **ring0 = `0x7120b700 + port*0x480`** (slot = `(widx&7)*0x90`, 36 words). Port 0 = `0x7120b700`,
  port 2 = `0x7120c000`. `[verified]`
- **widx[port] = `0x7120b680 + 4*port`** — software write counter (DTCM, not MMIO). Port 0 =
  `0x7120b680`, port 2 = `0x7120b688`. Grows by 1 per descriptor **before** the slot is filled. `[verified]`
- port 0 doorbell = `0x52081064`, port 2 = `0x52087064`. `[verified]`
- Queue = `+0x68 − +0x6c`; in the AMT snapshot = 2 (two unprocessed descriptors). `[verified]`
- Fields `+0x14/18/1c` are not written by the firmware; probably hardware meters. `[by code]`

### 1.3. Channel gate `0x500130d8 / 0x500130dc`

The pair "mask in `+0xd8`, the same in `+0xdc`", 2 bits per block, written at init (not in a slot):

| Block | Mask | Status |
|---|---|---|
| TXDFE port p (s `0x73018a7c`) | `(1<<(p+1))+1`; port 0 = `0x3` | `[by code]` |
| TXBRP n (s `0x73018b50`) | `3<<(0x14+2n)`; n=0 = `0x300000` | `[by code]` |

Looks like a set/clear reset pulse. ⚠ Reading these registers from AP crashes the module. `[verified]`

### 1.4. What is accessible from AP

Writes to ring0/widx/doorbell/IRQ masks and reads of `+0x54/+0x68/+0x6c`, `0x5208001c` work.
`+0x6c` grows after your own descriptors are submitted (0→0xd3 in ~29 s on port 2 in an early
measurement; 1000/s with a continuous stream). ⚠ A wide dump of windows
`0x52080000/0x52081000/0x48059400/0x5200c800/0x52008000` by 0x40 words crashed the radio — read in
small portions. `[verified]`

---

## 2. AFE TX (`0x48059400 + ch*0x100`)

The analog front end/DAC. Channel ch0 = `0x48059400`, ch2 = `0x48059600` (step `0x100`). On the module
under AMT **only ch0** is enabled. `[verified]`

| Reg. | Enable (in order) | Disable (reverse order) |
|---|---|---|
| `+0x10, +0x00, +0x14` | `← 1`, pause ~10 µs | `← 0` last |
| `+0x04, +0x08, +0x80, +0x84` | `← 1` | `← 0` first |

- In live AMT `0x48059400`: `+00/+04/+10/+14/+80/+84 = 1`; ch1–3 = 0. `[verified]`
- Without enabling AFE TX the DAC sleeps — this is "the TX half of AFE is off after bringup". `[by code]`
- AP access to `0x48058xxx/0x48059xxx` as a single word is confirmed; a wide dump crashed the radio.
  `[verified]`

---

## 3. RFIC0 (`0x52008800`) and RFIC1 (`0x52009000`)

The RF IC. Bases are taken from the DTCM table (b `0x14380`): `base(idx) = [0x2000284c + idx*4]`,
`trig(idx) = 0x00A42001 | idx<<5`. idx0 = RFIC0 (`0x52008800`, trigger `0x00A42001`), idx1 = RFIC1
(`0x52009000`, `0x00A42021`). **On O4 Lite only idx0 is live; RFIC1 reads as zeros** — 5.8 GHz goes
through RFIC0. `[verified]` ⚠ Discrepancy: a live dump of `0x7120284c` showed the TP B-window table (§5),
not the SPI bases; the cross-check is not finished. `[hypothesis]`

### 3.1. SPI controller (the same for both bases, P = base)

| Offset | Meaning |
|---|---|
| `+0x10` | mode: `0x780` — write, `0x00C00781` — read |
| `+0x14` | write `reg<<8\|val`; read `reg<<8\|0x8000` |
| `+0x18` | byte read |
| `+0x1c` | start/queue address (`0x00A42001` / `0x00A42021`) |
| `+0x44` | bit 1 — write done, bit 2 — read done |
| `+0x50` | acknowledge: `2` clears bit 1, `4` — bit 2 |

```
SPI_WR: P+10=0x780;        P+50=6; P+14=reg<<8|val;    P+1C=trig; wait P+44 & 2; P+50=2
SPI_RD: P+10=0x00C00781;   P+50=6; P+14=reg<<8|0x8000; P+1C=trig; wait P+44 & 4; byte=P+18; P+50=4; P+10=0x780
```
`[by code]`+`[verified]` (RFIC0 is read from the AP extension module). Writing from AP: SPI0 writes; on
SPI1 a read returns 0.

### 3.2. Register map 00–7f

Register `0x7C` — page; `0x78` — group write mask (`C3` = TX pages 2,3,8,9; `3C` = RX 4,5,6,7; `0` =
clear). Live RFIC0 snapshot on AMT (5800.5 MHz), bank0: `[verified]`

```
00=1f 01=dd 03=e5(lock) 04=cb 05=89 06=44 07=2f
08..0f: 00 11 70 80 ee 20 6b 1e    10..17: 06 0b 70 80 06 fc 6b 02
18..1f: 00 72 03 c0 0b 80 04 02    20..27: 00 7c 03 c0 0b 16 e4 1b
28..2f: 00 7c 03 c0 0b 00 0a 10    30..37: 00 72 03 c0 0b 05 40 2d
38..3f: 00 11 70 80 0c fa 6b 00    40..47: 00 11 70 80 1a 26 6b 06
78..7f: 00 00 00 00 00 01 03 04
```

### 3.3. PLL (frequency)

`F = 52 MHz·(N + 64 + frac/2²¹) = 3186.5 MHz + NF`. Registers: `07 = N[7:0]`, `06 = frac[21:16]<<2 | N[9:8]`,
`05 = frac[15:8]`, `04 = frac[7:0]`. Start — `00 = 1F`, lock — bit 7 of reg. `03`. `[by code]`

| Frequency | NF | PLL words | Status |
|---|---|---|---|
| ~5737 MHz (boot) | ~0x9f6 | `07=2e 06=28 05=27 04=55`, `03=a6` lock | `[verified]` |
| 5800.5 MHz | 0xA36 | `07=2f 06=44 05=89 04=cb`, `03=e5` lock | `[verified]` |

### 3.4. RF output enable and gain

| Action | Write | Status |
|---|---|---|
| enable path 1 | `16=0F; 10=07; 16=6B` | `[verified]` (words), air `[hypothesis]` |
| enable path 2 | `3E=0F; 38=07; 3E=6B` | `[by code]` |
| TX group | `78=C3` (then page 2 `40=code`, `7C=00`, `78=00`) | `[by code]`/`[model]` |
| gain | `17` (path 1) / `3F` (path 2) | values from DTCM `0x20000f8a` `[by code]` |
| disable | `10=00`, `38=00` | `[by code]` |

The full RFIC0 TX enable sequence (events 65/6c/66/67/6e/69/68) is in [05-interfaces.md](05-interfaces.md).
The SPI base table and path/band selection (`params+0x3a[8:7]`, upper band at NF>0x4b0, b `0x1336c`)
are there too. On AMT the RFIC0 snapshot reproduces the carrier.

---

## 4. Antenna switch FEM/GPIO (`0x5200C810/C814/C818`)

PA/LNA enable and antenna selection. Direct control of line n: register `0x5200C810 + 4*(n>>3)`, bit
`n&7` (for n≥0x18 first `n += 0x28`, then for `0x48≤n≤0x50` — `n = 0x98 − n`). `[by code]`

| Register | Port | Value (module) | G3 | Status |
|---|---|---|---|---|
| `0x5200C810` | 0 | `0x05` (2.4 GHz, path 1) | — | `[by code]` |
| **`0x5200C814`** | 1 | **`0x05`** (live AMT 5.8 GHz) | `0x14` path 1 / `0xA0` path 2 | `[verified]` |
| `0x5200C818` | 2 | `0`, path select bit (event 9b) | — | `[by code]` |

- The module's `0x5200C814` byte on AMT = **`0x05`**, not the G3 `0x14/0xA0`. `[verified]`
- FEM lines come from the DTCM table `0x71236000` (16 records, step 0x48, line pairs `0x0d..0x1d`) —
  different from G3 (10..15). The purpose of the lines (PA/LNA/mode) is not confirmed by the schematic.
  `[hypothesis]`
- TP word per port byte: `0x28000000 | port<<24 | val<<16 | ticks`; per line:
  `0x20000000 | port<<23 | bit<<17 | val<<16 | ticks`. `[by code]`
- The RFFE controller `0x5200A800 + 0x800*port` on this board is disabled by configuration (cfg+0xe2 = 0) —
  FEM is controlled by GPIO only. `[by code]`

---

## 5. TP — timed strobes (`0x52000800`)

Event timer (START/STOP/gate/GPIO/SPI by time). Timer base `0x52000000`, windows per slot:
B[i] = `0x52000800 + 0x800*i`, A[i] = `0x5200D000 + 0x1000*i`, D[i] = `0x5200D800 + 0x1000*i`. Slot 15:
A = `0x5201C000`, D = `0x5201C800`, B = `0x52008000`. Tick 122.88 MHz. `[by code]`

### 5.1. Slot B registers

| Offset | Meaning |
|---|---|
| `+0x10` | start = 1; bit 1 = busy/running |
| `+0x14` | mode \| `0x10` |
| `+0x18` | start time: `[31:20]` frame, `[19:0]` tick; `0xFFFFFFFF` = immediately |
| `+0x1c` | parameter (= 0) |

Start (immediate): `+0x10=0; +0x18=0xFFFFFFFF; +0x14=0x10; +0x10=1`. `[by code]`

### 5.2. Program words (low 16 bits — wait **before** the action, in ticks)

| Word | Meaning |
|---|---|
| `0x0000tttt` | pause (a long one is cut at `0x0000ffff`, 65535 is subtracted) |
| `0x2xxxtttt` | GPIO: `0x28…\|port<<24\|val<<16` (byte) or `0x20…\|port<<23\|bit<<17\|val<<16` (line) |
| `0x38800000 \| m<<18` | TX gate (transmit gate) |
| `0x38000000 \| m<<18` | RX gate |
| `0x30010000 \| m<<18` | START TXDFE |
| `0x30000000 \| m<<18` | STOP TXDFE |
| `0x84000000 \| (n−1)<<20` | n MMIO records from window D |
| `0xA0000000 \| i<<18 \| c` | conditional jump to word i by flag `0x5201D000+4c` |
| `0x10000000, 1, 1` | END |

`m` = lane mask (`1<<port`). Examples: port 0 — `0x38840001` (TX gate), `0x30050a55`/`0x30050a8c`
(START, `0x0a8c`=2700 ticks of lead); lane 2 — `0x38900001` (TX gate), `0x30110a8c` (START),
`0x301001ea` (STOP); path 2 GPIO — `0x21030001` vs `0x21000001`. `[by code]` Class 5 words
(`0x51800028`, `0x50805942`) are interrupts to the L1C processor, not needed for transmission. `[by code]`

### 5.3. Address table ambiguity

The TP B-window table (`0x52000800+0x800*i`) was read live at `0x7120284c`. Statically, the same address
`0x2000284c` (b `0x14380`) holds the SPI controller base table (§3). The address match is unresolved —
check on bench access. `[hypothesis]`

---

## 6. TXBRP0 — channel coder (`0x52092000`)

The transmit channel coder (not the sample channel). DTCM rings A (`0x7120de80`, 12 records of 56 B) and
B (`0x7120cf80`, 34 records) are **tasks for the coder**, not I/Q samples. Bases `0x200000e0` =
{`0x52092000`, `0x52093000`}. `[by code]`

| Reg. | Meaning |
|---|---|
| `+0x10 / +0x30` | ring A / B enable (= 1 at init) |
| `+0x14 / +0x34` | ring A / B base |
| `+0x18 / +0x38` | number of records (12 / 34) |
| `+0x1c / +0x3c` | doorbell: how many tasks were added |
| `+0x2c / +0x4c` | completed |
| `+0x94` | interrupt clear = 1 |

In the "normal" TXDFE mode samples go as a hardware stream through coder → modulator `0x52090000` →
TXDFE; you cannot put your own I/Q there. Record B reads as a task (block size in bits, data address
`0x73140000`, scrambler), not samples. In AMT there are no new tasks. Your own I/Q — DMA mode only (see
[04-descriptors-txdfe.md](04-descriptors-txdfe.md)). `[by code]`/`[verified]` (filling the ring with a
tone did not change the air signal)

---

## 7. Hardware NCO and AMT structure (`0x71286BF0`)

The AMT structure in L1C DTCM (context 0), read by the scheduler every 1 ms. Fields accessible from AP:

| Address | Field | Units | Status |
|---|---|---|---|
| `0x71286C20` | NCO (struct+0x30) | signed Hz, step 1024 | `[verified]` |
| `0x71286C24` | I/Q (struct+0x34) | `(uint16)I \| Q<<16`, 12 bits each | `[verified]` |

- `0x71286C24 = 0` → the carrier disappears; `0x010E010E` → it is there (I=Q=0x10E). `[verified]`
- `0x71286C20 = +102400` → the tone shifts by ~+95 kHz; `−102400` → down. Field step 1024 Hz
  (`w14 = tab[bw]·(f>>10)`, for bw3 `f = w14·61.75 MHz/2³²`). `[verified]`
- One update per 1 ms; there is no sample buffer of its own in the structure — not suitable for NTSC.
  `[verified]`

Details of the structure, submodes and carrier control — in [05-interfaces.md](05-interfaces.md).

---

## 8. Stub CTL block (`0x732F0000`) and flag (`0x731C0637`)

The control structure of the L1C debug stub (in SHARERAM, written by AP) that converts the AMT burst
to DMA:

| Offset | Field | Value |
|---|---|---|
| `+0x00` | `cnt` | descriptors converted |
| `+0x04` | `mode` | `0` leave alone, `2` = DMA |
| `+0x08` | `base` | buffer start in qwords: `(addr−0x73100000)>>3` |
| `+0x0c` | `period` | signal period in samples, `61440` (4 slots × 15360) |
| `+0x10` | `pos` | current position in samples |
| `+0x14` | `active` | burst started in DMA |
| `+0x18` | `tails` | tails converted |

- Flag `0x731C0637 = 1` every tick enables the stub call (s `0x73018028`) before the doorbell; **tune
  (`o4freq`) clears it**, so the AP extension module rewrites the flag every 1 ms. `[verified]`
- The stub is called on every port 0 descriptor (1000/s), descriptor edits take effect. `[verified]`

The DMA mode and descriptor mechanics — in [04-descriptors-txdfe.md](04-descriptors-txdfe.md).

---

## 9. Summary: what was checked live

| Fact | Status |
|---|---|
| TXDFE port 2 ring0 `0x7120c000`, widx `0x7120b688`, `+0x6c` grows | `[verified]` |
| `+0x6c` grows at 1000/s with a continuous stream; queue = 2 | `[verified]` |
| RFIC0 is read/written from AP; RFIC1 (`0x52009000`) returns 0 | `[verified]` |
| RFIC0 PLL boot ~5737, retune to 5800.5 with words `07=2f 06=44 05=89 04=cb` | `[verified]` |
| RFIC0 snapshot on AMT (00–7f), `03=e5` lock | `[verified]` |
| AFE on AMT: only ch0 enabled (`0x48059400`) | `[verified]` |
| FEM `0x5200C814 = 0x05` on AMT (not G3 `0x14/0xA0`) | `[verified]` |
| NCO `0x71286C20`, I/Q `0x71286C24` control the carrier | `[verified]` |
| stub `0x73018028` + flag `0x731C0637` + CTL `0x732F0000` | `[verified]` |
| TXBRP0 `0x52092000` = coder, A/B are task rings, not samples | `[by code]` |
| RFIC enable `16=0F;10=07;16=6B`, `78=C3`, gain `17` | words `[by code]`/`[model]`, air `[hypothesis]` |
| module FEM lines (`0x71236000`, `0x0d..0x1d`) | `[hypothesis]` |
| `0x2000284c` SPI bases vs TP B-windows | `[hypothesis]`, ambiguity |
| ring1 fields, `+0x18` meter, `+0x78` bits | `[hypothesis]` |

⚠ Do not read from AP: `0x52000828`, `0x500130d0/d8/dc`, `0x50013150..15f` — they crash the radio.
`[verified]`

---

Related sections: [01-platform.md](01-platform.md), [02-memory.md](02-memory.md),
[04-descriptors-txdfe.md](04-descriptors-txdfe.md), [05-interfaces.md](05-interfaces.md),
[07-ntsc.md](07-ntsc.md).
