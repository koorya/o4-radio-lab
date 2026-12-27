# 02. Sparrow2 memory and buffer map (29696)

The complete address-space map of the O4 Lite radio module (build 29696): where images are loaded, what
is in LK RAM, in the DMA/SHARERAM bank, in L1C DTCM and in the AP extension module buffers. An
overview of the path and block purposes is in [01-platform.md](01-platform.md); TXDFE/RFIC/AFE
registers — in [03-registers.md](03-registers.md); carrier and AMT structure — in
[05-interfaces.md](05-interfaces.md).

Address aliases: L1C DTCM local `0x2000xxxx` is visible from AP as `0x7120xxxx` (AP-view = `0x51200000 | dtcm`);
SHARERAM `0x73000000..0x733FFFFF` is shared by AP (MPU region), L1C and DSP. L1C2 overlay `0x73018000+off`.

Status marks: `[verified]` — on the module; `[by code]` — static analysis; `[hypothesis]` — not
confirmed. Legend — in [README.md](README.md). Key/KEK bytes are not given.

## 1. Address spaces and image loading

| Region | Address | Contents |
|---|---|---|
| AP vector | `0x00000400` | SP=`0x2006e500`, entry=`0x000037ad`; target of `chain_load(0x400)` from LK |
| AP code (ITCM, MPU R0 RX) | `0x00000000..0x000FFFFF` | AP image `0x400..0x5647c`; physical ITCM ≥512 kB (`0x0..0x7FFFF`) |
| AP resident chunk (BLFA) | `0x00057000..0x0005707F` | 128 B from `bootarea.img` |
| AP free executable ITCM | `0x00058000..0x0005FFFF` | AP extension module code (above the image and BLFA, inside the RX region) `[verified]` |
| AP data/stack (DTCM, MPU R1 RW) | `0x20000000..0x200FFFFF` | AP stack (SP `0x2006e500`), heap, data |
| AP extension module .bss (MPU R4 RW, XN) | `0x61000000..0x61200000` | extension module buffers/`.bss` at `0x61180000` |
| LK (bootarea BLLK) | `0x61100000` | loader/fastboot, verifier, chunk loader, key table |
| CP (BLLK) | `0x70000000` | TM/DUML parsing, air scheduling, IPC to L1C |
| CP2 | `0x733ca000` | continuation of CP (parsing TM 0x602/0x603) |
| SCP (BLM0) | `0x62000000` | service processor |
| L1C (BLLK, Cortex-M7) | `0x71000000` | PHY/slots, TXDFE driver, AMT scheduler |
| L1C2 (overlay in SHARERAM) | `0x73018000..0x73068EFC` | RF driver, IQ cal, DMA selector, seg1↔bllk veneers |
| DSP (CEVA-X) staging / im | `0x73200000` | `dsp.img` payload / `im` window (`..0x73340000`) |
| DSP boot-stub | `0x73340000` | copied by the L1C loader `0x7101c150`; outside the host window |
| DSP PMEM / DMEM | PMEM `0x0..0x3FFFF`, DMEM `0x72000000` | DSP code/data (DSP internal address space) |

AP window/table loading: AP via IPC/DMA loads `pwr.bin`→`0x73000000` (15×`0x2000`), tables/DSP →
`0x73200000`/`0x73340000`. DSP start: the L1C loader copies the boot-stub to `0x73340000`, writes
`0x500D0004/08`, `0x50013090/94`, then the stub itself DMAs the code from `0x73200000`. `[by code]`

## 2. LK RAM (`0x61100000`, bootarea)

| Address | Size | Contents | Who writes / reads |
|---|---|---|---|
| `0x611149a8` | 3×16 B | per-unit KEK table: key0 `0x611149a8`, key1 `0x611149c0`, key2 `0x611149d8` | written by `boot_verify_init` (`0x61103734`) on `flash modem-pub_key`; read by the verifier `[by code]` |
| `0x611149f0` | 4 B | key table end-word (3) | — |
| `0x61128000` | — | fastboot download buffer (chunk source for the loader) | fastboot download / loader `0x6110ad80` |
| `0x61128000..0x61148000` | `0x20000` | fastboot pool/buffers (overwritten by pubkey-flash) | LK |
| `0x61150000` | — | probe image outside the download pool (for bench RAM reads in mode 2) | loader `0x6110ad80` `[verified]` |
| `0x6110bca4..` | ~11 B | load routes (route-tbb), partition byte = `id−0xa` | LK (changed by service staging); dispatcher `0x6110bca0` |
| `0x6110bca5` | 1 B | route byte of partition `ap` (stock `0x06` = AP load path) | service staging ↔ LK |
| `0x6110bcac` | 1 B | route byte of partition `dsp` (stock `0x57`; `0x06` = AP load trigger) | service staging ↔ LK |
| `0x6110ad80` | — | chunk loader (`dst=chunk.addr`, `src=0x61128000+hs+sig+rel`; no range check in the service path) | LK |
| `0x6110b050` | — | IM*H verifier (test-image mode: magic/sizes/name/hdr[0x26]/encr_cksum) | LK |
| `0x61100bbc` | — | `arch_chain_load`: SP=`[0x400]`, entry=`[0x404]`, jump to AP | LK |
| `0x6110bcb0` | — | AP load path (teardown USB → chain_load `0x400`) | LK |

Details of the service path, verification and KEK — in [06-firmware.md](06-firmware.md).

## 3. SHARERAM / DMA bank (`0x73000000..0x733FFFFF`)

The TXDFE-DMA bank is `0x73100000..0x731FFFFF` (1 MiB); DMA hardware sees only it
(`..0x731ffff8`). The rest is the L1C2 overlay, stock/working buffers, the im window, CP2.

| Address | Size | Contents | Who writes / reads |
|---|---|---|---|
| `0x73000000` | 15×`0x2000` | `pwr.bin` (power tables) | AP loader / L1C `[by code]` |
| `0x73002800` | — | `rf_nvram` | LK layout |
| `0x73005000` | — | `amt.bin` | LK layout |
| `0x73018000..0x73068EFC` | ~`0x50EFC` | L1C2 overlay code (veneers `0x73061640..0x73062e78` etc.) | loaded; executed by L1C |
| `0x73100000..0x7313BFFF` | 8×`0xF000` | working ring of I/Q slots of your own signal (NTSC/FM, C8) | AP extension module / TXDFE-DMA `[verified]` |
| `0x73100000`, `0x7310F000`, `0x7311E000`, `0x7312D000` | 4×`0xF000` | 4-slot ring (FM variant, end `0x7313BFFF`) | AP extension module / TXDFE-DMA `[verified]` |
| `0x73100000..0x7313C307` | 2×`0x1E184` | stock TXDFE-DMA buffers (bringup/IQ cal) | L1C bringup `[by code]` |
| `0x73140000` | `0x40000` | channel coder (TXBRP) block data | source not traced / TXBRP `[by code]` |
| `0x73180000` | — | `ip` window (alternative DMA source); in the stub — counter/CTL (`+4` mode, `+8` base, `+0xc` period…) | L1C / stub module |
| `0x73190000+`, `0x73192c84` | — | L1C calibration tables, TXDFE coefficient bank | L1C (do not touch) |
| `0x731C05D8` | — | L1C config block (`+1`=role, `+0xe`=link_mode, `+0x111`=selector byte) | configurator `0x730336ac` / scheduler |
| `0x731C0637` | 1 B | L1C debug call flag (`=1` enables the stub at `0x73018028`) | AP extension module writes every tick; L1C reads `[verified]` |
| `0x731C06E9` | 1 B | DMA source selector (= cfg+0x111): `0`→im, `≠0`(`0xc`)→bank | L1C configurator `[by code]` |
| `0x731d6400` | — | TXDFE sub-descriptors | L1C |
| `0x73200000..0x73340000` | — | `im` window (DSP image staging, HARQRAM); TM 0x503 file 2 | AP im_write (`0x31294`) / DSP |
| `0x73280000` | `0x40000` | buffer B (receive capture / allocator); not read by TXDFE in AMT | receive capture `[by code]` |
| `0x732c0000` | `0x40000` | buffer B (second carrier of allocator `0x7127a900`) | L1C `[by code]` |
| `0x732F0000` | — | DMA stub CTL block (`cnt/mode/base/period/pos/active/tails`) | AP extension module `[verified]` |
| `0x73340000`, `0x733f0d9c` | — | DSP boot-stub and scratch (outside host window `0x73100000..0x7333ffff`) | DSP loader |
| `0x733ca000` | 56808 B | CP2 | loaded |

The shadow DMA block of the selector is at local `0x2007a900` (AP-view `0x7127a900`): a software
allocator for two carriers, fields `+4/+8` = current pointer (`0x73280000`/`0x732c0000`), `+0xc/+0x10` =
base, `+0x14/+0x18` = size `0x40000`. TXDFE does not read it directly — filling it with a tone does not
change the air signal. `[by code]`

AP-view window onto L1C DTCM: `0x71200000...` (= local `0x20000000`); reading unknown MMIO from AP
crashes the radio — read in small portions only. `[verified]`

## 4. L1C DTCM / structures (local `0x2000xxxx` = AP `0x7120xxxx`)

| Address (AP-view) | Contents | Who writes / reads |
|---|---|---|
| `0x7124418c` | scan slot: `0x00040a00` = `bw0<<16 \| nf0` | AP extension module (tune) / L1C scheduler `[verified]` |
| `0x71244194` | scan slot: `0x0a420001` = `nf1<<16 \| flag` | AP extension module / L1C `[verified]` |
| `0x71244198` | `4` (bw1) | L1C `[verified]` |
| `0x71244220` | NF list for scanning (e.g. `0x0220..0x0a5e`) | L1C `[verified]` |
| `0x712443c8` | `0x0009f600` (nf 0x9f6 ≈ 5736.5 MHz); unchanged during scan | L1C `[verified]` |
| `0x7120284c` | SPI base table (idx0 → `0x52008800`) | L1C `[by code]` |
| `0x71286BF0` | AMT structure (context 0); fields below | L1C tune (`0x730546e2`) / scheduler every 1 ms |
| `0x71286C20` (+0x30) | NCO, s32 Hz, step 1024 Hz | AP extension module / L1C `[verified]` |
| `0x71286C24` (+0x34/0x36) | I/Q constant (`I16 \| Q16<<16`, 12 bits each), stock `0x010E010E` | AP extension module / L1C `[verified]` |
| `0x7120b700` | port 0 ring0 (8 slots × `0x90` B = 144 B) | L1C `0x18508` / TXDFE `[verified]` |
| `0x7120c000` | port 2 ring0 (= `0x2000b700+2*0x480`) | L1C / TXDFE `[verified]` |
| `0x7120cc00` | port 2 ring1 | L1C / TXDFE `[verified]` |
| `0x7120b680 + 4·port` | port widx (port 0 `0x7120b680`, port 2 `0x7120b688`); slot = `(widx&7)*0x90` | L1C / AP extension module `[verified]` |
| `0x7120de80` (local `0x2000de80`) | TXBRP ring A (12 records × 56 B, coder tasks) | L1C `0x19b28` / TXBRP0 `[by code]` |
| `0x7120cf80` (local `0x2000cf80`) | TXBRP ring B (34 records × 56 B) | L1C `0x19e28` / TXBRP0 `[by code]` |
| local `0x20005c80` | modulator task ring (154×72 B) | L1C / modulator `0x52090000` `[by code]` |
| local `0x2000c900` (`0x7120c900`) | TXDFE port result ring (8) | TXDFE / L1C `[by code]` |

AMT structure `0x71286BF0` fields (from `0x603`): `+0` bw, `+1` template variant, `+2` NF, `+4` test type
(1/7 → constant mode), `+0x10/+0x12` start, `+0x1c/+0x1e` end (`0xffff`/`0x2800` ≈ "infinite"), `+0x2c`
power, `+0x30` NCO, `+0x34/+0x36` I/Q, `+0x3b` handler variant. The structure is re-read on every slot
(1 ms). `[by code]` Details — in [05-interfaces.md](05-interfaces.md).

`0x52092000` — TXBRP (channel coder); rings A/B are its task rings (bits), not I/Q samples.

## 5. AP extension module buffers

| Address | Size | Contents | Who writes / reads |
|---|---|---|---|
| `0x2002F0F0` (DTCM) | `uint32_t[976]` | frame line ring on the task stack (stable NTSC/FM path) | AP extension module task `[verified]` |
| `0x2002EFB0` (DTCM) | — | AP extension module task stack (`stack_size` `0x2000`) | AP task `[verified]` |
| ITCM (`const`) | 1024×4 B | FM phase LUT (precomputed I/Q words), `fm_tab_850.h` | extension module (read) `[verified]` |
| `0x61180000` | — | extension module `.bss`/buffers (MPU R4, RW, XN; non-cacheable) | extension module |
| `0x7313E000` | 228 B | DMA stub in SHARERAM (10 B replacement at `0x73018028`) | AP extension module `[verified]` |

Frame/line structure (own NTSC): two variants, details in [07-ntsc.md](07-ntsc.md):

- **FM 525i, 15.36 Msps:** extension module grid — line exactly 976 samples, half-line 488, frame
  525·976 = 512 400 samples; standard NTSC grid — line 976.213, frame 512 512. Ring slot = 15 360
  samples (1 ms). `[verified]`
- **AM, 7.68 Msps:** progressive 525-line frame (3 wide sync lines), 256 256 samples/frame; ring slot =
  7680 samples (1 ms). `[verified]`

Sample — `(uint16)I | Q<<16`; in FM the amplitude is 850 (peak after interpolation ~908, below the
±1024 wraparound). FM phase is not reset between slots or frames. `[verified]`

Why buffers are in DTCM: AP memory outside TCM (`.bss` at `0x61180000`, SHARERAM) is non-cacheable
(MPU TEX=1, C=0, B=0): a single SHARERAM word read costs 63 clocks, a `.bss` word about 33. Hence
the line buffer is on the task stack: tables are in ITCM (`const`), 32 samples into a stack buffer,
then `stm`. In the live camera mode (v6c2) SHARERAM and packet copies go in 8-word LDM/STM batches
(127-word line read 8 012 → 1 183 clocks), FNV runs over 8 words at a time (406 words 13 470 →
1 290), and tables, row and packet buffers live in DTCM — [08-camera.md](08-camera.md) §4. `[verified]`

## 6. Region summary (who writes / reads)

| Region | Purpose | Writes | Reads |
|---|---|---|---|
| `0x0..0x7FFFF` AP ITCM | AP code + extension module | LK (before AP start) | AP (RX) |
| `0x20000000+` AP DTCM | AP stack/data | AP | AP |
| `0x61100000+` LK RAM | loader, keys, download buffer | LK / service staging | LK / verifier |
| `0x61180000` | extension module `.bss` | AP extension module | AP extension module |
| `0x71xxxxxx` L1C DTCM | scan slots, AMT structure, TXDFE rings, widx | L1C / AP extension module | L1C / TXDFE / AP extension module (view) |
| `0x73100000..0x731FFFFF` | DMA bank (I/Q of your own signal) | AP extension module / DSP / CP | TXDFE-DMA |
| `0x73140000` | TXBRP blocks | source not traced | TXBRP0 |
| `0x73200000..0x73340000` | im / DSP staging | AP im_write / DSP | DSP |
| `0x73280000`/`0x732c0000` | receive capture / allocator | receiver / L1C | L1C (not TX) |
| `0x731C05D8`/`0x731C0637`/`0x731C06E9` | L1C config, stub flag, DMA selector | L1C / AP extension module | L1C |
| `0x732F0000` | stub CTL | AP extension module | stub (L1C context) |

Related sections: [01-platform.md](01-platform.md), [03-registers.md](03-registers.md),
[05-interfaces.md](05-interfaces.md), [06-firmware.md](06-firmware.md).
