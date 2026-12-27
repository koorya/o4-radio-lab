# 05. O4 Lite (Sparrow2) interfaces and protocols

How the radio module's access channels are built and used: the DUML/TM diagnostic tunnel
(AMT carrier, writing to radio RAM), the LK fastboot mode and the service image-loading path, SPI to the RFIC,
the `ttyS5` log UART, AP-/L1C extension modules. The memory map is in
[02-memory.md](02-memory.md), the register maps (TXDFE, RFIC, AFE, FEM/GPIO, TP, TXBRP, NCO/AMT) are in
[03-registers.md](03-registers.md), the descriptor and the DMA I/Q feed are in [04-descriptors-txdfe.md](04-descriptors-txdfe.md),
the firmware and the image statics are in [06-firmware.md](06-firmware.md), NTSC itself and the generator are in [07-ntsc.md](07-ntsc.md).

Status marks: `[verified]` — on the module/on air; `[by code]` — static analysis of images/code;
`[model]` — QEMU/numeric model; `[hypothesis]` — not confirmed. Legend is in [README.md](README.md).
Key/KEK bytes are not given here — only addresses, names, format and order (see [06-firmware.md](06-firmware.md)).

---

## 1. DUML/TM on the module (AMT, nvram write)

The radio's standard diagnostic tunnel: TM frames are carried over the DUML transport (host `0x0900`);
the radio replies with a frame carrying `id+1`. Through it work the AMT factory test mode (carrier/submodes) and
writes to radio RAM.

### 1.1. Transport and startup

- Sending a single TM frame: `dji_mb_ctrl -S test -R diag -g 9 -t 0 -s 9 -c 0x2c -o 3000000 <hex>`.
  `-g 9 -t 0` — the radio's address on the module (host `0x0900`); `-o <µs>` — wait for a reply (without it the reply is not
  printed). The reply is the string after `Resp message`. [verified]
- TM frame: `544D <id LE16> <len LE32> <payload>` (ASCII `TM` + id + payload length + data). The reply is a
  TM with `id+1`, status byte `[8]` (`01` = OK). [verified]
- **Startup constraints.** On module firmware 01.00.03.00/04.00 the root-ADB context (`u:r:su:s0`) is cut off by
  SELinux: `dji_mb_ctrl` fails on `flock /tmp/...`, `sysmode_client` is unavailable. TM are sent from the
  openO4 DUML shell (context `dji_services`) via `o4shell.py` (`o4shell.py '<command>'`). The radio
  is powered on with `sysmode_client -e usb_disconnect --event` from the same shell; after that `sys.usb.config`
  must not be changed (changing the USB config powers the radio off). The sign of a live radio is `2ca3:1020` on the module's
  internal bus. [verified]
- During a bench boot through the LK service path (AP extension module, `agent 0`), TM may not reply (`-1002`)
  while the radio is in a broken state; from the normal boot through the agent, TM/AMT work
  (see [06-firmware.md](06-firmware.md), §5). [verified]

### 1.2. TM-id map (id is LE u16; reply = id+1)

| TM-id | Purpose | Reply | Reply contents |
|---|---|---|---|
| `0x519` | version/identification (probe) | `0x51a` | «Sparrow» + hw-id |
| `0x517` | version (probe) | `0x518` | `31 12 3c 5f 00 00 01 01` |
| `0x509` | probe | `0x50a` | «0000» |
| `0x507` / `0x50f` / `0x511` | probes | `0x508`/`0x510`/`0x512` | `01/00/01 …` |
| **`0x602`** | AMT **enter/leave** | `0x652` | status `01` |
| **`0x603`** | AMT **tune** (carrier/submode) | `0x653` | `01 00 00 00` |
| **`0x503`** | nvram **write** to radio RAM | `0x504` | ack `{file,01,sn,total,off,len}` |
| `0x60a` | AMT telemetry event-id (not a command) | `0x65a` | `01 00 00 00` on any payload |

The TM-id is shifted by +2 relative to G3 (`0x1905→0x51a`). `0x500/0x501/0x502` and most `0x5xx` on the module
are silent; nvram `read` (`0x501` on G3) is not exposed on the module. [verified]

### 1.3. AMT: `0x602` enter / `0x603` tune

The carrier and submodes are enabled by the AMT factory mode. The carrier is assembled by L1C (a 1 ms slot scheduler);
the CP only parses the command and forwards it to L1C over IPC (cmd `0x1d`→`0x12`). The carrier samples are the
**I/Q constant `0x10E`** inside the descriptor (`w8`), not a buffer. [by code]

- **`0x602` (8 B):** `u16 type, u8, u8 cfg4, u16, u16`. Enter — type `2`, `cfg4 9`; leave — all zeros. Reply `0x652`. [verified]
- **`0x603` (0x11C B):** payload fields (carrier = submode 3):

| Offset | Field | Value/format |
|---|---|---|
| `[0]` | mode | 0 |
| `[1]` | role | 1 (valid `{0,1,2,3,9}`) |
| `[2]` | bw | 3 (bw `0..6` → 0.75…≥20 MHz; `7` → assert) |
| `[3]` | submode | 3 = carrier (see below) |
| `[4..5]` | power, s16 dBm | −20…14 |
| `[8..9]` | **NF**, u16 | `NF = MHz − 3186.5` |
| `[0xA..0xB]` | antenna mask | 1/2/4 radiate, 8 — no |
| `[0x28],[0x2a]` | I, Q (u16) | `0x10E` (read only in submode 7) |
| `[0x30..0x34]` | PA supply | `700,700,700`, `[0x36]=1` |
| `[0x38],[0x54],[0x70..0x72],[0x90],[0x91],[0xA4],[0xB4]` | flags | 1 |

- **Submodes (on air, working unit):** submode `1`/`3` — carrier (tone on the carrier); `2` — wideband
  noise-like signal ~5.8 MHz (center = carrier, width grows with bw); `7` — ack, silence; `0`/`6`/`8` —
  assert `0x237/0x76e` at `cfg4=9`, since the special branch requires `cfg4==2`. On enter with `cfg4=2`: `sub8` —
  burst transmissions (0.5 ms every 2.5 ms, ±8 MHz), `sub0/6` — silence. [verified]
- **Submode validator** in L1C: `{0,6,8}` → special branch (gate `cfg4==2`, role `{0,1,2,3,9}`); the rest →
  ordinary branch (carrier/noise). The submode field goes to the DSP as a scalar; 4/5/7/9/10 are submodes the DSP does not
  radiate. [by code]
- **Carrier structure `0x71286BF0`** (AP-view; context 0): `[+0x30]` NCO offset (Hz, step 1024),
  `[+0x34]` I, `[+0x36]` Q (u16, default `0x10E`). The fields are read by L1C every 1 ms. With a live
  AP extension module, writing `[0x71286C24]=0` blanks the carrier, `[0x71286C20]` shifts the tone
  (±102.4 kHz verified). The structure has no sample buffer of its own. [verified]
- **The RFIC/AFE/FEM enable sequence** runs only in the first slot of a transmission; middle
  slots carry only the TXDFE kick-off words. The event table (RFIC0 `16=0F→10=07→16=6B` path 1 or
  `3E/38/3E=6B` path 2, `78=C3`, AFE0, FEM) is in [03-registers.md](03-registers.md) and [06-firmware.md](06-firmware.md). [by code]

### 1.4. nvram write to radio RAM: `0x503`/`0x504`

A channel for writing to radio RAM while the RF is live. The stock agent does not use it (its nvram sync is
`fastboot flash:modem-sparrow-amt` at radio startup). The format was taken from code and confirmed live.

- **Request `0x503`:** `{file u8, dir u8=0, sn u16, total u16, off u32, len u32, data[len]}` — the data is in
  the same TM frame (14-B header + chunk). `sn=1` opens a session, after that `sn==cur+1 &&
  sn<=total` are accepted. [verified]
- **Ack `0x504`:** `{file, 01, state.cur_sn, state.total, req.off, req.len}` — `sn/total` are from the session
  state (not echoed); `ack.sn != req.sn` → the packet was rejected. `total` behaves like `max`, it does not decrease. [verified]
- **file 2 = `im`** = the radio RAM window `0x73200000..0x73340000` (dst = `off + 0x73200000`, the MPU is off during
  the copy). **file 0/1 are flash with calibrations, do not write** (a `header-only` request with `len>0`
  writes garbage and corrupts the target file; fixed by `reset`). [verified]
- **The `im` window and the TXDFE-DMA bank.** The address is obtained by adding `off + 0x73200000`; only the
  upper bound is checked (unsigned `off+len+0x73200000 ≤ 0x73340000`), there is no lower bound. Therefore
  `off=0xFFF00000` corresponds to `0x73100000` — the TXDFE-DMA sample bank (see
  [04-descriptors-txdfe.md](04-descriptors-txdfe.md)); `off=0xFFFC06E9` → the source selector byte
  `0x731c06e9`. Live, chunks ≤ ~960 B pass (ack `01`), but writing to the bank/`im` does not affect AMT sub2/sub3
  (the stock AMT does not read these areas). [verified]/[by code]

### 1.5. `o4freq` — carrier in a single command

`o4freq.py` brings up the radio (if needed) and runs `0x602` enter + `0x603` tune (submode 3) over the
DUML shell. Frequency: `NF = floor(f − 3186.5 + 0.5)`, the radiated frequency is `NF + 3186.5` — so the grid is a multiple of
0.5 MHz, and the RaceBand channels land on `+0.5` (R5 5806 → 5806.5). The O4 working range is 5726…5873.5 MHz.
Call: `o4freq R1..R8 | <MHz> | off [--pow N] [--ant 1|2|4|8]`. [verified]

- **Assert / reboot.** `0x603` outside AMT mode → L1C core assert (`0x232/0x19b5`), the radio
  reboots ~20 s without replies; antenna mask 3 with type 2 → `0x2b1/0x1d3f`; submode 0/6 at `cfg4=9`
  → `0x237/0x76e`. After an assert the radio comes back with a new USB device number. The carrier holds until
  retune/off (`o4freq off`) or a radio reboot. [verified]

---

## 2. LK fastboot mode

The radio's LK bootloader (Cortex-M7, `0x61100000`) provides USB fastboot for image staging. This is the standard entry
for the service image-loading path (§3) and for installing your own code (see [06-firmware.md](06-firmware.md)).
The LK console with command input is unavailable on the module (`ttyS5` is output only), only USB fastboot works.

- **The `s2ctl` tool** (on the module `/data/local/tmp/o4ntsc/s2ctl`, reads commands from stdin): `agent 0|1`
  (stop/start `dji.sdrs_agent_service`), `reset` (gpio1), `brload <bootarea.img>` (load the LK stage
  via BootROM), `fb` (wait for fastboot), `flash <part> <file>` / `dl <file>` (download), `fbcmd <cmd>`
  (getvar etc.), `fbcap <part> <file> <out> <ms>` (flash + capture `ttyS5`), `cap <ms> <out>`, `up`
  (wait for `2ca3:1020`). Everything is in RAM, flash is not written. [verified]
- **Entering LK:** `agent 0; reset; brload /vendor/modem_firmware/sparrow2/bootarea.img; fb`. **`agent 0`
  is mandatory** before `reset;brload` (otherwise `dji.sdrs_agent` intercepts the BootROM, `brload` → `last answer
  4a`). If the radio is off — raise power with `o4shell.py 'sysmode_client -e usb_disconnect --event'`. [verified]
- **USB identifiers:** BootROM `2ca3:0040`, fastboot LK `18d1:d00d`, radio (running) `2ca3:1020`,
  Linux gadget `2ca3:0020`. LK `getvar:version` = `0.5`, `product` = `eagle-fpga`; there are no oem commands. [verified]
- **Fastboot commands:** `download:<len>` (buffer `0x61128000`), `flash:modem-sparrow-<part>` (staging the
  image by its chunk table — verification runs for any route, see §3). [by code]
- **`ttyS5`** (921600 8N1) is captured in parallel with flash: `fbcap` prints the LK log and the output bytes
  of a bench read (§3, §5). [verified]

---

## 3. The IM\*H v2 format and the LK service image-loading path

The images `/vendor/modem_firmware/sparrow2/*.img` are IM\*H v2 containers (`auth PRAK`, `enc TBIE`, payload
AES-128-CTR). The full header field table and encryption are in [06-firmware.md](06-firmware.md); here —
the LK loader and verifier interface through which bench image staging and radio RAM read/write (the LK service path)
are performed.

### 3.1. The chunk loader `0x6110ad80`

For any `flash:` route LK first verifies the header and lays out the chunks. The loader:
`N = *(hdr+0x9C)` (≤ 32 chunks), `payload_base = image + header_size + signature_size`;
per chunk — `src = payload_base + chunk.rel`, `dst = chunk.addr`, `len = chunk.len`, `memcpy`
(`if dst==0 skip`). The destination address is taken from the image header; there is no range check in this path —
LK writes to any address in its address space (ITCM `0x0…`, UART THR `0x48020000`, LK RAM
`0x6110…`, AP `0x6118…`). On-module calibration: `image = 0x61128000` (download buffer) in mode 0,
`src = 0x61128000 + 0xC0 + 0x20·N + 0x180 + chunk.rel`. `len` is arbitrary (1/4/51/64 B verified). [verified]/[by code]

- **Reading LK RAM:** 32 chunks of 1 B, `dst = 0x48020000` (UART THR), `rel = T − 0x61128000 − (hs+sig)` —
  the bytes at address `T` come out on `ttyS5` between `Begin verify image:<name>` and `I:Verify success.`. The full
  LK (`0x15430` B) is ~170 batches. [verified]
- **Writing LK RAM:** a chunk `{rel=offset in payload, len, addr=T}` — the data from payload lands at `T`. [verified]

### 3.2. Load routes (`tbb` via `0x6110bca4`)

The LK route byte dispatcher is `tbb [pc,r5]` via `0x6110bca0`, where `r5 = partition_id − 0xA`; the byte
table is `0x6110bca4..`, target = `0x6110bca4 + 2·byte`. Byte values:

| byte | effect |
|---|---|
| `0x06` | AP load path: `0x6110bcb0` → teardown USB → `arch_chain_load(0x400)` |
| `0x57` | verify and lay out only, no jump (`0x6110bd52`) |
| `0x21` / `0x35` / `0x4b` | special paths (release of CP/L1C/SCP cores: `0x50013150/58`, `0x50013138/40`, `0x4000406c`) |

Stock binding (r5 = id−0xA): `cp`=`0x6110bca4`=`0x21`, **`ap`=`0x6110bca5`=`0x06`** (auto-jump into
AP), `pwr`/`amt`/`info`=`0x57`, `l1c`=`0x6110bcab`=`0x35`, **`dsp`=`0x6110bcac`=`0x57`** (trigger
candidate), `scp`=`0x6110bcae`=`0x4b`. Writing `0x6110bca5=0x57` cancels the auto-jump when staging `ap`;
writing `0x6110bcac=0x06` turns `flash:modem-sparrow-dsp` into the AP load path. [by code]

### 3.3. The verifier `0x6110b050` and keyid branching

The verifier checks, in order: magic `IM*H` → sizes (`hs/sig/ps` consistent and ≤ buffer) → type
(`arg r2==0` → skip) → name (`hdr+0x40` against the partition name from `flash:`, the `_NNNN` suffix is stripped)
→ `hdr[0x26]` (plaintext/ciphertext) → `encr_cksum` → branch by keyid. Branching by keyid bits:

| bit | meaning |
|---|---|
| bit0 | 1 → decrypt+RSA branch (`0x6110b14a`); 0 → `0x61103a18`(=0) → loader |
| bit1 | 0 → loader `0x6110ad80`; 1 → `0x6110ae3c` |
| bit2 | a correct `encr_cksum` is required (word-sum, +0x6C) |
| bit4 | in the loader — copy to `chunk.addr` |
| bit9 / bit10 | allow plaintext / ciphertext (by `hdr[0x26]`) |

- **Test image mode (mode 0, keyid `0x214`):** the RSA check in this branch is reduced to a stub
  `0x61103a18` (`movs r0,#0; bx lr`), the KEK slots are zero; of the checks, mandatory are magic, consistent
  sizes, `name==partition`, `hdr[0x26]/keyid`, `encr_cksum`. This is the service path for test (factory
  test) images. [by code]/[verified]
- **Mode 2 (keyid `0x614`, bits {2,4,9,10}):** after `flash modem-pub_key bootarea.img` the KEK table is filled,
  and plaintext images pass through (word-sum, no RSA). Enabled by three words in RAM
  (see §3.5). [by code]/[verified]

### 3.4. The key table `0x611149a8` and `encr_cksum`

- **KEK table:** `0x611149a8` — 3 records of `0x18` B (16-B key + fourcc-id `TBIE`/`TKIE`/`FCIE` at
  `+0x10`); the end/count word `0x611149f0` (= 3). In mode 0 the table is zero. It is filled along the
  `boot_verify_init 0x61103734` path at `flash modem-pub_key` (eFuse gate bit25 `0x4804003c`, `SE_PRODUCT_LCS`
  → mode 2); the store instruction itself goes via the SE/ROM subpath, outside the static window. This table is the source of the
  48-B KEK (see [06-firmware.md](06-firmware.md)). **The key bytes are not included.** [by code]/[verified]
- **`encr_cksum` (+0x6C):** `−(sum32(hdr[0:header_size], with +0x6C=0) + sum32(payload)) mod 2^32`
  (`sum32` = word-sum LE u32). Checked in any mode (otherwise `checksum verify failed`). [verified]

### 3.5. The `stage_read.py` and `parsecap.py` procedures

- **`stage_read.py T LEN OUT`** — bench read of LK RAM in mode 2 in a single session. Prepares a probe
  (a 32-chunk read image at address `T`, rel computed from base `X=0x61150000`, outside the download buffer
  `0x61128000`, which the pubkey flash overwrites over `0x20000` B), places the probe at `X` with the chunk loader,
  for the session sets three words in LK, does `flash modem-pub_key bootarea.img` (mode 2), then
  runs the probe itself as `modem-sparrow-dsp` — the bytes come out on `ttyS5`. The three words (LK addresses):
  [by code]/[verified]

| address | what is set | why |
|---|---|---|
| `0x611039fc` | pool word ← `X` (`0x61150000`) | probe source in mode 2 |
| `0x611039ae` | `movs r0,#1` → `ldr r7,[pc,#0x4c]` | reads the pool (a fresh I-cache line of the mode 2 branch) |
| `0x611039b4` | `movw r3,#0x613` → `#0x614` | keyid plaintext |

  The `0x611039c0` variant from the community recipe does not work — the I-cache line `0x611039C0..DF` is cached
  by the mode 0 path (`b 0x611039c6`); replacing in a fresh line of the mode 2 branch (`0x611039ae`) works. [verified]
- **`parsecap.py CAP.bin --out bytes.bin`** — cuts the bench-read bytes out of a text capture of
  `ttyS5`: for each window the start is after the newline past `Begin verify image`, the end is at `Verify success`,
  then the outer framing (CR/LF and the `I:` level prefix) is trimmed, the byte in the middle of the window is kept.
  One session holds many windows — they are concatenated in order. `--selftest` — PASS. [by code]

---

## 4. SPI to the RFIC (TX register access)

The RFIC is addressed through an indexable table of SPI controller bases in DTCM `0x2000284c`
(AP-view `0x7120284c`): `base(idx) = [0x2000284c + idx*4]`, `trig(idx) = 0x00A42001 | idx<<5`.
`idx 0 → 0x52008800` (RFIC0, trigger `0x00A42001`), `idx 1 → 0x52009000` (RFIC1, `0x00A42021`).
**On O4 Lite only RFIC0 is live** — RFIC1 reads as zeros; the G3 layout “5.8 GHz via RFIC1” is not applicable.
The SPI controller register map (`+0x10` mode, `+0x14` data, `+0x18` read, `+0x1c` trigger) and the
RFIC register map are in [03-registers.md](03-registers.md). [by code]/[verified]

- **Read/write from AP** (from the extension module): write the word `reg<<8|val` to `+0x14`, trigger in `+0x1c`,
  read via `+0x18`. Enabling the RF output (TX stage) is a separate step `0x1336c` (bllk): `7C=00; 17=gain;
  16=0F; 10=07; 16=6B` (path 1) / `3E=0F; 38=07; 3E=6B` (path 2) + `78=C3`; the path is selected by
  `params+0x3a[8:7]`, the upper range when NF>0x4b0; band-dependent values come from the DTCM table
  `0x20000f8a`. [by code]
- **Caution:** reading `0x500130d8/dc`, `0x52000828` from AP crashes AP (radio → BootROM); `0x52008810/14`,
  `0x5208705x` can be read. From the extension module RFIC0 reads (PLL words, lock in `03`), RFIC1 — zeros. [verified]

---

## 5. ttyS5 / log

`ttyS5` (921600 8N1) is the radio log UART (`SDRAP`) and the output of the LK service path. Capture is `s2ctl fbcap <part>
<file> <out> <ms>` (flash + capture at once) or `cap <ms> <out>`. A parallel `cat /dev/ttyS5`
takes bytes away from the agent (radio logs come out empty) — capture only via `s2ctl`. [verified]

| Marker | Meaning |
|---|---|
| `Begin verify image:<name>` … `I:Verify success.` | the frame of one pass of the LK service path; between them — the bench-read bytes |
| `magic number check fail` / `checksum verify failed` | rejection by the verifier `0x6110b050` |
| `[O4HOOK]` | AP extension module output (`AP_LOG`) |
| `[O4FM]` / `[O4D]` | output of the FM extension module and DTCM dumps |
| `do_system_init done` | AP passed initialization (the extension module ran) |

---

## 6. Extension modules

Paths for running your own code on the radio. Installing the AP extension module via the LK service fastboot is in
[06-firmware.md](06-firmware.md), §5.

### 6.1. The AP extension module in ITCM `0x58000`

- **Entry point:** the free executable ITCM `0x58000..0x5FFFF` (the AP image ends at `0x5647C`, the `BLFA` chunk
  is `0x57000..0x5707F`; MPU region R0 `0x0..0xFFFFF` RX). The code is placed by LK before the AP starts. [by code]
- **Startup:** replacing the `do_system_init` init-slot pointer: `[0x00000898] = X|1` (= `0x00058001`);
  `do_system_init` calls the extension module during AP bring-up, and the module internally calls the stock
  `STOCK_OMC_INIT = 0x0000b075`. The alternative slot is `0x8a0` (`omc_init`, stock `0x00024e7d`). [by code]/[verified]
- **AP reference symbols:** `AP_LOG 0x00006a99` (printf log to `ttyS5`), `KAL_TASK_CREATE 0x00020355`
  (create a task from the extension module), `VTASK_DELAY 0x00035cc1`, `XTASK_GET_TICK 0x00039d29`,
  `DEV_FIND_NAME/OPEN_ID/READ/WRITE` (`0xee11/0xee6d/0xee99/0xef25`). [by code]
- **Extension module data** is in MPU region R4 `0x61000000..0x61200000` (RW/XN), base `0x61180000` (ITCM for AP —
  RO). Access to SHARERAM `0x73000000..0x733FFFFF` from AP is through the MPU region. [by code]/[verified]
- **Limits:** `VTASK_DELAY(1)` every tick is mandatory (without it AP crashes in ~5 s); do not read from AP
  `0x500130d8/dc`, `0x52000828` (they crash AP). [verified]

### 6.2. The L1C debug stub

- **Replacing 10 B at `0x73018028`** (`movw/movt ip; bx ip`) redirects the stock L1C debug call to a
  stub in SHARERAM (`0x73108000`/`0x7313E000`). The stub is position-independent (`stub_fm.c`/`stub_dma.c`,
  ~184–228 B). [verified]
- **The flag `0x731C0637 = 1`** enables the stub call on **every port 0 descriptor (1000/s), before the doorbell**;
  tune (`o4freq`) clears the flag, so the AP extension module rewrites it every 1 ms. The stub fixes the
  descriptor before the doorbell (no race with AP): it clears the constant bit, sets DMA, advances `pos` along the ring.
  Details are in [04-descriptors-txdfe.md](04-descriptors-txdfe.md). [verified]

---

Related sections: [01-platform.md](01-platform.md), [02-memory.md](02-memory.md),
[03-registers.md](03-registers.md), [04-descriptors-txdfe.md](04-descriptors-txdfe.md),
[06-firmware.md](06-firmware.md), [07-ntsc.md](07-ntsc.md).
