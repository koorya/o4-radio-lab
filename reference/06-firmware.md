# 06. Firmware, images and statics (build 29696)

The layout of the radio firmware `/vendor/modem_firmware/sparrow2/`, the IM\*H v2 container format, TBIE/TKIE/FCIE
encryption and the statics of the decrypted build 29696 images (AP, LK, L1C/L1C2, CP, SCP, DSP), as well as
the procedure for obtaining your own plaintext images. The memory map of where the images land is in
[02-memory.md](02-memory.md); the register maps are in [03-registers.md](03-registers.md); the LK
loader/verifier interface and the service image-loading path are in [05-interfaces.md](05-interfaces.md); the descriptor
and the DMA bank are in [04-descriptors-txdfe.md](04-descriptors-txdfe.md).

Status marks: `[verified]` — on the module/on air; `[by code]` — static analysis of images/code;
`[model]` — QEMU/numeric model; `[hypothesis]` — not confirmed. Legend is in [README.md](README.md).
**Key/KEK bytes are not included in the documentation** — only addresses, names, format and the order of obtaining them.

The module build is **29696** (`SPARROW2_ZA530_TEST`, LK `P4DKF_LOCAL`, AP built later than the G3 variant
`za530_lite`). The `ap/cp/dsp/l1c/scp` containers match the O4 Air Unit build 29696 reference by SHA-256.

---

## 1. Layout `/vendor/modem_firmware/sparrow2/`

At radio startup the host sends 12 images over USB fastboot (`modem-pub_key`, `scp`, `info`, `amt`, `pwr`,
`cpnvram`, `rfnvram`, `ipc`, `dsp`, `l1c`, `cp`, `ap`); LK verifies them and lays them out by chunk tables
(IM\*H) or by cmd addresses (raw SDRH). The images are fresh on every start. [verified]

### 1.1. Files and partitions

| File | Type | partition id (`flash:modem-sparrow-*`) | Contents |
|---|---|---|---|
| `ap.img` | IM\*H | `ap` (0xB) | AP (Cortex-M7), VA `0x400` |
| `cp.img` | IM\*H | `cp` (0xA) | CP (BLLK `0x70000000` + CP2) |
| `l1c.img` | IM\*H | `l1c` (0x11) | L1C (BLLK `0x71000000` + L1C2 overlay) |
| `dsp.img` | IM\*H | `dsp` (0x12) | DSP (CEVA-X), load `0x73200000` |
| `scp.img` | IM\*H | `scp` (0x14) | SCP, load `0x62000000` |
| `bootarea.img` | IM\*H (@`0x400`) | `pub_key` | LK stage (`0x61100000`) + BLFA (`0x57000`) |
| `share_info.bin` | SDRH | `info` (0x13) | shared information |
| `amt.bin`, `pwr.bin`, `cp_nvram.bin`, `rf_nvram.bin`, `ipc.bin` | SDRH | `amt`/`pwr`/`cpnvram`/`rfnvram`/`ipc` | calibrations/nvram/IPC |

`bootarea.img` is prefixed with `0x400` B of `ImgRSAPublicKey96`; the container itself starts at `+0x400`. file 0/1 in TM `0x503`
(`amt.bin`/`rf_nvram`) are flash with calibrations, restored from `backup/cali/`. [by code]/[verified]

### 1.2. Where LK lays out raw SDRH (cmd addresses)

| Partition | Address | Note |
|---|---|---|
| `amt` | `0x73005000` | len `0x68800` |
| `pwr` | `0x73000000` | 15 × `0x2000` |
| `rfnvram` | `0x73002800` | |
| `cpnvram` | `0x61000800` | |
| `ipc` | `0x61000000` | |

IM\*H images (`scp/l1c/cp/dsp/ap`) are laid out by chunk table (§4) with a “kick off …” for scp/l1c/cp
(dsp without “kick off”). [verified]

---

## 2. The IM\*H v2 container

A single format for `ap/cp/dsp/l1c/scp/bootarea`: `magic IM*H` + header + signature area (`0x180`) +
payload. Parsing/building is `imah.py`/`door.py`; offline decryption is `unwrap.py` (§3).

### 2.1. Header field table

Offsets from the start of the container (`bootarea` — `+0x400`). “Vendor” is what is set in the module images.

| Offset | Size | Field | Vendor value | Test image (mode 0) |
|---|---|---|---|---|
| `+0x00` | 4 | magic | `IM*H` (`0x482a4d49`) | `IM*H` |
| `+0x04` | 4 | header_version | `2` | `2` |
| `+0x08` | 4 | size | = total_size (= `+0x1C`) | computed |
| `+0x0C` | 4 | product_id | `0x00b10000` (Sparrow2 modem) | `0xb10000` |
| `+0x10` | 4 | header_size | `0xC0 + 0x20·N` (`0xE0` with 1, `0x100` with 2 chunks) | computed |
| `+0x14` | 4 | signature_size | `0x180` | `0x180` |
| `+0x18` | 4 | payload_size | `align_up(max(rel+len), 32)` | computed |
| `+0x1C` | 4 | total_size | `header_size+signature_size+payload_size` (multiple of 32) | computed |
| `+0x20` | 4 | format_flags | `0x01000000` | `0x01000000` |
| `+0x24` | 4 | scb/role | `0x00000003` (⇒ `hdr[0x26]==0`) | `03 00 00 00` |
| `+0x28` | 4 | **auth** | `PRAK` (RSA-3072) | `PRAK` (in mode 0 RSA is not checked) |
| `+0x2C` | 4 | **enc** | `TBIE` (all 6 images) | `TBIE` |
| `+0x30` | 16 | scramble_key_encrypted | wrapped content key (unique per file) | zeros |
| `+0x40` | 32 | name | `ap`/`cp`/`dsp`/`l1c`/`scp`/`bootloader` | partition name ≤ 32 B |
| `+0x60` | 4 | aux fourcc | `TBLD` (for `scp` — `TSCP`) | 0 |
| `+0x64` | 4 | aux field0 | `0` (for `scp` `0x02030000`) | 0 |
| `+0x68` | 4 | aux build-date | packed build date | 0 |
| `+0x6C` | 4 | **encr_cksum** | `−(sum32(hdr)+sum32(payload))` (word-sum; always checked) | computed |
| `+0x90` | 8 | entry_point | addr of the first chunk; `bootarea` `0x61100de5` | addr of the first section |
| `+0x98` | 4 | **plain_cksum** | word-sum LE u32 over the plaintext payload | computed |
| `+0x9C` | 4 | chunk_count (N) | 1 or 2 (≤ 32) | N sections |
| `+0xA0` | 32 | **payload_digest** | SHA-256 of the **encrypted** payload | computed |
| `+0xC0` | `0x20·N` | chunk table | see §2.2 | built |

> `bootarea`: the encryption field (`+0x2C`) = `TBIE` (not `TBLD`; `TBLD` is the fourcc of the aux descriptor in `+0x60`).
> It is decrypted with the same TBIE key (slot 0). [by code]

### 2.2. Chunks and the table (`rel`)

A chunk record (`0x20` B, from `+0xC0`): `tag[4]`, `rel u32` (offset in payload), `len u32`, `flags u32` (0),
`addr u64` (load address), `reserved u64` (0). The data lands at `rel` (aligned to 32),
`payload_size = align_up(max(rel+len), 32)`. Chunks of the vendor images:

| File | chunk | rel | len (B) | load addr |
|---|---|---|---:|---|
| `ap` | `BLLK` | `0x0` | 352 380 | `0x400` |
| `cp` | `BLLK` / `CP2` | `0x0` / `0x6e4e0` | 451 800 / 56 808 | `0x70000000` / `0x733ca000` |
| `dsp` | `BLLK` | `0x0` | 255 040 | `0x73200000` |
| `l1c` | `BLLK` / `L1C2` | `0x0` / `0x4caa0` | 314 012 / 331 516 | `0x71000000` / `0x73018000` (end `0x73068EFC`) |
| `scp` | `BLM0` | `0x0` | 38 116 | `0x62000000` |
| `bootarea` | `BLLK` / `BLFA` | `0x0` / `0x15040` | 86 064 / 128 | `0x61100000` / `0x57000` |

### 2.3. Rules for building a test container (mode 0)

For the LK service path (mode 0, `door.build`): `magic IM*H`, `product 0xb10000`, `header_size = 0xC0+0x20·N`,
`signature_size 0x180`, `hdr[0x24..0x27]=03 00 00 00` (`hdr[0x26]==0`), `auth PRAK`, `enc TBIE`.
A correct **`encr_cksum` (+0x6C)** is mandatory (§2.1, otherwise `checksum verify failed`). The name (`+0x40`)
must match the partition name in `flash:` (LK strips the `_NNNN` suffix). The payload is plaintext.
`plain_cksum/digest` are filled for compatibility (in mode 0 their check is bypassed). The loader writes to
`chunk.addr`; `src = payload_base + rel` (see [05-interfaces.md](05-interfaces.md), §3). The pool name for the
RAM write is `dsp` (keep the dsp route byte at `0x57` until the trigger). `imah.py` and `door.py` pass the self-test
(1 and 32 sections; `off=0x400` for bootarea is found by magic). [by code]/[verified]

---

## 3. Image encryption (TBIE/TKIE/FCIE)

The root key is in the radio chip eFuse (reading is locked by bit 25 `0x4804003c`, cannot be retrieved). The derived
per-unit KEKs appear in LK RAM (table `0x611149a8`, see [05-interfaces.md](05-interfaces.md), §3.4)
after `flash modem-pub_key`.

### 3.1. Scheme

1. **content_key = AES-128-ECB-Decrypt(K_fourcc, hdr[+0x30:+0x40])** — `K_fourcc` is selected by the fourcc
   in `+0x2C`: `TBIE`→slot 0, `TKIE`→1, `FCIE`→2 (all 6 images — `TBIE`, slot 0).
2. **payload** from file offset `header_size + signature_size`, length `payload_size`, is decrypted with
   **AES-128-CTR** as a single stream: counter block = `12 zero B nonce ‖ BE32(counter)`, `counter` from 0,
   +1 every 16 B.
3. Control: `plain_cksum (+0x98)` — word-sum LE u32 over the **plaintext** payload; `digest (+0xA0)` — SHA-256
   of the **encrypted** payload (not plaintext).

[by code]/[verified]

### 3.2. KEK

The KEK file is 48 B = 3 × 16 B in the order **TBIE, TKIE, FCIE** (`unwrap.py --kek-file`). It is taken from the table
`0x611149a8` (3 records × `0x18`: 16-B key + fourcc-id at `+0x10`). The bytes are not put into text documents;
the reference copy for this unit is `scripts/s2door/KEK.bin`. [verified]

### 3.3. `unwrap.py` and the known false “NOT verified”

- Run: `python3 -I unwrap.py --kek-file KEK.bin --in X.img --outdir plain/`; `--selftest` (NIST
  AES-128 ECB/CTR + stream coverage + round-trip, PASS); `--struct` (parse without a key).
- `unwrap.py` prints “NOT verified” for all 6 containers **even though the decryption is correct**: it compares
  `digest (+0xA0)` only against plaintext candidates, while in the images digest = SHA-256 of the **ciphertext**. Meanwhile
  `plain_cksum (+0x98)` matches (word-sum LE over plaintext) and the SHA-256 of the decrypted payload matches the
  reference table — both checksums are in fact correct. [verified]

### 3.4. SHA-256 of the decrypted payloads (build 29696)

| Image | payload, B | plain_cksum (+0x98) | SHA-256 of the decrypted payload |
|---|---:|---|---|
| ap | 352 384 | `0x46cf91a5` | `bd357a65ceca0ce6a396ea4a1026114674fc01379f728440c89d4ca9925aa116` |
| cp | 508 640 | `0x8240e8bd` | `da7c5bdb4572c2064f66591360421310e2aa8d1c23f7d87261f025c821d8454b` |
| dsp | 255 040 | `0x5d266452` | `cd901f94be3dd2507cbd55da973b9f0d295e3bc9449b12e3dc91081d4325f0a5` |
| l1c | 645 536 | `0x3a0fea61` | `f8a731dcc0aca38e66a9feb8093deffdaa35b5e0ea2212cdad89271ca6a7532f` |
| scp | 38 144 | `0x4c8a41ac` | `05b28269bbe4f279be717c80fbac310db71e8b9c09fa206136d8c86825433e9a` |
| bootarea | 86 208 | `0x3e86cba7` | (no reference; `BLLK` = live LK dump at 85 940/86 064 B) |

All `plain_cksum` matched the header field; `bootarea_BLLK` differs from the live LK dump only in
124 B (runtime-filled pointers, zero in the image). [verified]

The reference files `scripts/s2decrypt/out/plain/*_payload.bin` are attached (SHA-256 match the
table; `bootarea_payload.bin` — `cd480e2ea18f4d57dd1c3870484d88dcb0b126b81dbea296318c2a61720f1323`).

---

## 4. Statics of the 29696 images

The decrypted payloads are in `out/plain/`. VA: AP = off+`0x400`; LK = off+`0x61100000`; L1C = off+`0x71000000`;
L1C2 = off+`0x73018000`.

### 4.1. AP (`ap_BLLK.bin`, VA `0x400`, 352 380 B, end `0x5647C`)

- **`do_system_init` `0x0000f8e8`** — a loop over the initializer table `0x81c..0x8a4` (17 pairs
  `{name_ptr, func_ptr}`, step 8 B). Slot `0x898` is the func-ptr of the `bsp_version_init` record (stock
  `0x0000b075`); `0x8a0` is `omc_init` (`0x00024e7d`). Replacing `[0x898]=X|1` sets the extension module entry point. [by code]
- **Reference symbols:** `AP_LOG 0x00006a99`, `KAL_TASK_CREATE 0x00020355`, `VTASK_DELAY 0x00035cc1`,
  `XTASK_GET_TICK 0x00039d29`, `DEV_FIND_NAME 0x0000ee11`, `DEV_OPEN_ID 0x0000ee6d`, `DEV_READ 0x0000ee99`,
  `DEV_WRITE 0x0000ef25`. The AP vector `0x400` (SP `0x2006e500`, entry `0x37ad`). [by code]
- **MPU:** R0 `0x0..0xFFFFF` RX (ITCM), R4 `0x61000000..0x61200000` RW/XN (extension module `.bss` — `0x61180000`),
  R1 DTCM `0x20000000`, Ra SHARERAM `0x73000000`. The free executable ITCM is `0x58000..0x5FFFF`. [by code]

### 4.2. LK (`bootarea_BLLK.bin`, VA `0x61100000`, 86 064 B)

| Object | Address |
|---|---|
| vector / download buffer | `0x61100000` / `0x61128000` |
| flash dispatcher | `0x61103916` |
| partition name table | `0x61107c04` |
| route `tbb` / byte table | `0x6110bca0` / `0x6110bca4` |
| AP load path / `arch_chain_load` | `0x6110bcb0` / `0x61100bbc` |
| IM\*H verifier / chunk loader | `0x6110b050` / `0x6110ad80` |
| `memcpy` / `boot_verify_init` | `0x6110877a` / `0x61103734` |
| KEK table / count | `0x611149a8` / `0x611149f0` |

The routes, the verifier's keyid branching and the LK service path are in [05-interfaces.md](05-interfaces.md), §3. [by code]

### 4.3. L1C / L1C2

L1C = `l1c_BLLK.bin` (VA `0x71000000`, 314 012 B); L1C2 overlay = `l1c_L1C2.bin` (VA `0x73018000`,
331 516 B, end `0x73068EFC`). The TXDFE cluster in bllk is byte-identical to G3, offset **+0x270** (data/lines
+0x1d0, bank builder +0x158, txdump +0x130). The bllk↔seg1 dispatch is through veneer trampolines, not
a vtable; the L1C2 tail `0x73060100..0x73068EFC` is the seg1→bllk veneer table (`0x73061640..0x73062e78`,
621 trampolines) + loggers/getters. [by code]

| role | 29696 | G3 |
|---|---|---|
| descriptor builder 144 B (`descbuilder`) | `0x18508` | `0x18298` |
| TX-DMA trigger / doorbell (`+0x64`) | `0x18d64` | `0x18af4` |
| ISR `txdfe_int0` / ISR table | `0x19040` / `0x47f18` | `0x18dd0` / `0x47d48` |
| TOP-writer / TOP-selector / counter | `0x19130` / `0x190c0` / `0x190e4` | `0x18ec0` / `0x18e50` / `0x18e74` |
| slot-builder (bank) / qword offset / bank literal | `0x3ff58` / `0x40350` / `0x40414` | `0x3fe00` / `0x401f8` / `0x402bc` |
| txdump-arm | `0x39838` | `0x39708` |
| DMA source selector (seg1) | `0x7305381c` | `0x730531d0` |
| shadow DMA block (DTCM) | `0x2007a900` | `0x2007b010` |
| slot scheduler / dispatcher / collector | `0x730498de` / `0x73049bc2` / `0x730545a8` | `0x73049292` / `0x73049576` / `0x73053f54` |
| configurator (writes cfg) / cfg block | `0x730336ac` / `0x731c05d8` | `0x73033790` / `0x731c05d8` |
| RFIC SPI base table (DTCM) | `0x2000284c` | `0x2000284c` |
| IqCali / sample-DMA / bringup / init-FSM / submit | `0x7301d020` / `0x73018a7c` / `0x73037bf0` / `0x7304a1aa` / `0x7302526c` | `0x7301d0ec` / `0x73018b60` / `0x730375e4` / `0x73049b5e` / — |

- **The selector `0x7305381c`** selects the DMA source by `r0/r1` and the byte `[0x731c06e9]` (= `cfg+0x111`):
  r0==1 & byte≠0 & r1≠8 → bank `0x73100000`; byte==0 → `im 0x73200000`/`0x73280000`; r1==8 → `0x73180000`.
  It is called by the dispatcher `0x43518` on every tick via the veneer `0x4d22`. [by code]
- **Scheduler:** `role==1 && link_mode∈{2,3}` → the AMT-UAV slot collector. The descriptor builder + trigger
  are statically reachable only from IQ-cal/bringup (loopback); there is no stock “host → arbitrary I/Q into TXDFE”
  (AMT/slots control only the selector and DSP scalars). [by code]
- **TXBRP0 `0x52092000`** is the channel coder (the “ordinary” TXDFE mode): job rings A/B in DTCM
  (`0x2000de80` 12×56 B, `0x2000cf80` 34×56 B), the flow is data→TXBRP→modulator `0x52090000`→TXDFE; you cannot substitute your own I/Q
  there. The only entry for your own samples is DMA (`w9` bit 15, bank `0x73100000`), see
  [04-descriptors-txdfe.md](04-descriptors-txdfe.md). [by code]

### 4.4. The L1C Band-4 table and patches

The frequency table (12-B record: `{nf_pack u16×2, base_khz u32, count u32}`) is at `0x71047224…`. The stock one
covers a narrow range (Band-4 start 5725.5 MHz). Pre-patch check: `*(0x71047254)==0x0a8009eb`.
The extension patches (the same as G3's, +0x1d0) are baked into `l1c.img`: [by code]/[verified]

| purpose | 29696 VA | value |
|---|---|---|
| disable uncal entry[3] | `0x71047248` | `0x00000000` |
| entry[4] nf 2284..2783 (check) | `0x71047254` | `0x0ADF08EC` |
| base_khz = 5470500 | `0x71047258` | `0x00537924` |
| disable uncal entry[5] | `0x71047260` | `0x00000000` |
| band[2/3].start=0 | `0x710495C4` | `0x00000888` |
| band[4/5].start=0 | `0x710495C8` | `0x000008EC` |
| band[3].count=0, band[4].count=500 | `0x710495D8` | `0x01F40000` |
| band[5].count=0, band[6].count | `0x710495DC` | `0x02270000` |

### 4.5. CP / SCP / DSP (brief)

- **CP** (`0x70000000` + CP2 `0x733ca000`): parses TM, forwards AMT to L1C (cmd `0x1d`→`0x12`),
  builds the `0x653` ack from L1C's `0x510`; bank `0x73100000` descriptor builders (`0x1f850`), stock defaults
  of scan records `0x6ad5c..0x6ad6c` (`bw0=4/nf0=0x0a00`, `bw1=5/nf1=0x0856`). [by code]
- **SCP** (`BLM0`, `0x62000000`, 38 116 B) — the name/placement were found; not analyzed in detail. [by code]
- **DSP** (`BLLK`, `0x73200000`, 255 040 B) — CEVA-X code, does not disassemble as ARM; started by the
  L1C loader (boot-stub `0x73340000`, outside the host window). AMT waveform generation (carrier/noise/submodes)
  and the mailbox `0x64f6/0xc455` are in the DSP, outside the ARM statics. [by code]/[hypothesis]

### 4.6. Differences from G3/za530_lite and build 2025-05

- **The G3 set `za530_lite` (Apr 1 build) is of a different dimensionality:** AP
  316 716 vs **352 380**; L1C2 295 168 (`..0x73060100`) vs **331 516** (`..0x73068EFC`); CP2 32 768
  @`0x73078000` vs **56 808 @`0x733ca000`**. The TXDFE cluster addresses are shifted uniformly (§4.3); conclusions about
  `cp_seg1` cannot be carried over to the different CP2 address. [by code]
- **Build 2025-05** (the radio was a new unit before reflashing, LK `May 28 2025`) is older than 29696, the statics
  `za530_lite 2026-04` do not match; after reflashing to 04.00 the sizes of `/vendor/.../sparrow2/` matched
  29696 (nvram intact). [verified]
- **O4 Lite has a single RFIC (RFIC0)** — the G3 layout “RFIC1/AFE ch2/port2/FEM `0x14`” is not applicable (see
  [03-registers.md](03-registers.md)). The module's DTCM path/FEM tables are laid out differently from G3's
  (FEM lines `0x0d..0x1d` instead of `0x10..0x15`), and are filled at boot — they are not in the static images. [by code]/[verified]

---

## 5. Procedure for obtaining your own plaintext images

Everything is offline on local files; do not touch the bench/network where not stated otherwise.

1. **Obtaining your unit's KEK** (one LK session, mode 0 → mode 2): `stage_read.py T LEN OUT` prepares a
   probe (read at address `T` from the KEK table `0x611149a8`, rel from base `X=0x61150000`), places it at
   `X` with the chunk loader, for the session sets three words in LK (`0x611039fc`←X, `0x611039ae`←`ldr r7`,
   `0x611039b4`←keyid `0x614`), does `flash modem-pub_key bootarea.img` (mode 2), runs the probe — the bytes
   come out on `ttyS5`, cut out by `parsecap.py`. You get 3×16 B (TBIE/TKIE/FCIE) → the KEK file (48 B, `0600`;
   the reference copy is `scripts/s2door/KEK.bin`). The mode 2 details are in [05-interfaces.md](05-interfaces.md), §3. [verified]
2. **Decryption:** `unwrap.py --kek-file KEK.bin --in <part>.img --outdir plain/` for all 6
   containers; verify `plain_cksum` and the SHA-256 of the decrypted payload against the §3.4 table. The chunks are in
   `out/plain/<name>_<tag>.bin`, the payload is `<name>_payload.bin`. [verified]
3. **Building your own images with `build_imgs.py`** (plaintext IM\*H via `door.build`, stock chunk tables +
   decrypted payloads): [verified]
   - **`ap.img`:** in the payload at offset `0x498` (VA `0x898`) the slot ← `0x00058001` (the extension module entry
     point); chunk `BLLK` len 352 380 @`0x400`.
   - **`hook.img`:** 1 chunk `BLLK` @`0x58000`, name `dsp` (keep the dsp route at `0x57` until the trigger).
   - **`l1c.img`:** the §4.4 band patches are baked into the payload (check `*(0x71047254)==0x0a8009eb`); chunks
     `BLLK` len 314 012 @`0x71000000`, `L1C2` rel `0x4caa0` len 331 516 @`0x73018000`.
   - **`dsp.img`/`cp.img`/`scp.img`:** stock chunk tables (§2.2) + their own payloads.
4. **Staging via the LK service path** (`install_hook.py`): `[0x6110bca5]=0x57` (stop the ap auto-jump) →
   stage all partitions (IM\*H + raw SDRH §1.2) → `[0x6110bcac]=0x06` (route dsp = AP load path) →
   `flash:modem-sparrow-dsp` → `arch_chain_load(0x400)`; on `ttyS5` — `[O4HOOK]` and `do_system_init done`.
   Rollback: `[0x6110bca5]=0x06`, `[0x6110bcac]=0x57`, `[0x898]=0x0000b075`. Everything is in RAM. [verified]

---

Related sections: [01-platform.md](01-platform.md), [02-memory.md](02-memory.md),
[03-registers.md](03-registers.md), [04-descriptors-txdfe.md](04-descriptors-txdfe.md),
[05-interfaces.md](05-interfaces.md), [07-ntsc.md](07-ntsc.md).
