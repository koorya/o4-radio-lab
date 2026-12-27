# 01. O4 Lite platform (Sparrow2) and its radio part

A system description of the O4 Lite radio module (Air Unit) on the Sparrow2 SoC: identity, radio
firmware composition, the 5.8 GHz transmit path and its control, differences from Goggles 3 (G3)
hardware, channels and frequencies. Details of images and keys are in [06-firmware.md](06-firmware.md);
the memory and buffer map is in [02-memory.md](02-memory.md).

Status marks: `[verified]` — on the module/on the air; `[by code]` — static analysis of images;
`[hypothesis]` — not confirmed. Legend — in [README.md](README.md).

## 1. Identity and firmware

| Parameter | Value |
|---|---|
| USB product string | `O4-9BTKMB2001015A` |
| USB VID:PID (Linux gadget outside) | `2ca3:0020`, DUML interface 4 (usbfs) |
| Radio on the module's internal bus | `2ca3:1020` (enabled) |
| Radio in BootROM / fastboot / brload | `2ca3:0040` / `2ca3:d00d` / `18d1:d00d` |
| `ro.product.device` | `e3t_za530` |
| `dji.prop.external_version` | `01.00.04.00` |
| `ro.dji.build.version` | `10.00.17.07`, build **29696** |
| Radio LK | `P4DKF_LOCAL`, target `SPARROW2_ZA530` |
| eMMC partitions | 23 partitions; `/vendor` = `/dev/block/mmcblk0p17`, slot 1, dm-verity enforcing |

- The radio images are in `/vendor/modem_firmware/sparrow2/`. On build 29696 their sizes are: `ap.img`
  352992, `cp.img` 509280, `l1c.img` 646176, `dsp.img` 255648, `ipc.bin` 608. `[verified]`
- Module NVRAM: `rf_nvram.bin` (shared with stock), `amt.bin` (per unit). `[verified]`
- Differences from an earlier module firmware (`01.00.03.00` / `10.00.14.45`, build 20974, LK
  `May 28 2025`): a different radio build, different image sizes. **29696** is taken for the bench; the
  whole reference applies to it. `[verified]`
- Differences from za530_lite 2026-04 (the build taken from G3 as the "O4 Lite variant", AP from
  `Apr 1`): a close but not identical build (different `ap.img` md5, different image sizes and
  addresses). The exact 29696 images were obtained by decrypting the module's containers; L1C2 is
  longer (`0x73018000..0x73068EFC` vs. ending at `0x73060100` on G3), CP2 at `0x733ca000`. The
  addresses below are for 29696. `[by code]`

The images are decrypted through the standard LK service path (test-image mode 0 / mode 2); the
per-unit KEK (3×16 B) is handed out in LK RAM. Procedure and key material — in
[06-firmware.md](06-firmware.md); KEK bytes are not printed in the documentation.

## 2. Radio firmware composition

IM*H v2 containers in `/vendor/modem_firmware/sparrow2/`; LK lays out the chunks at their load
addresses. Roles of the images briefly; details in [06-firmware.md](06-firmware.md), RAM map in
[02-memory.md](02-memory.md).

| Image (chunk) | Load address | Processor / role |
|---|---|---|
| `ap.img` (BLLK) | `0x00000400` | AP (Cortex-M7): radio init, USB, supervisor; `do_system_init` |
| `bootarea.img` (BLLK) | `0x61100000` | LK (loader/fastboot, verifier, chunk loader) |
| `bootarea.img` (BLFA) | `0x00057000` | resident AP ITCM chunk (128 B) |
| `cp.img` (BLLK) | `0x70000000` | CP: air/power scheduling, TM/DUML parsing, IPC to L1C |
| `cp.img` (CP2) | `0x733ca000` | continuation of CP (parsing TM 0x602/0x603 etc.) |
| `l1c.img` (BLLK) | `0x71000000` | L1C (Cortex-M7): PHY/slots, TXDFE driver, AMT scheduler |
| `l1c.img` (L1C2) | `0x73018000` | L1C overlay in SHARERAM: RF driver, IQ cal, DMA selector, veneers |
| `dsp.img` | `0x73200000` | DSP (CEVA-X): modem; boot stub is copied to `0x73340000` |
| `scp.img` (BLM0) | `0x62000000` | SCP (service processor) |

LK lays out raw SDRH data at cmd addresses: `amt.bin`→`0x73005000`, `pwr.bin`→`0x73000000`
(15×`0x2000`), `rf_nvram`→`0x73002800`, `cp_nvram`→`0x61000800`, `ipc.bin`→`0x61000000`. `[by code]`

## 3. TX path and control block diagram

The chain "command → digital → RF → air" and who controls what.

```
CP (TM 0x602/0x603) --IPC id 0x12--> L1C (1 ms slot scheduler)
   L1C: AMT structure, scan slots, TXDFE descriptor ring, TP program
      |                                   |                         |
      v                                   v                         v
   TXDFE (0x52080000, ports 0..3)     AFE TX (0x48059400+)      RFIC0 (0x52008800)
      |  DMA bank SHARERAM 0x73100000     DAC 245.76 MHz          LO/PLL, mixer, PA
      v
   TXBRP (0x52092000) / modulator (0x52090000)  -- hardware stream for the "normal" mode
      |
      v
   FEM / antenna switch (GPIO 0x5200C81x)  --> antenna
```

### 3.1. Block addresses

| Block | Base / address | Purpose |
|---|---|---|
| TXDFE_TOP | `0x52080000` | TXDFE top: IRQ masks (`+0x10/14`, `+0x24/28`, `+0x38/3c`), status `+0x1c` (4 nibbles per path) |
| TXDFE DMA channel | `0x52081000 + port*0x3000` | per port: doorbell `+0x64`, submitted `+0x68`, processed `+0x6c`, buffers `+0x50..0x60`, mode `+0x78=0x80080080` |
| TXDFE ring0/ring1 (registers) | port 2: ring0 `0x52087054`, ring1 `0x5208705c` | port ring pointers (AP-view rings — in [02-memory.md](02-memory.md)) |
| AFE TX | `0x48059400 + port*0x100` | DAC/analog: ch0 `0x48059400`, ch2 `0x48059600`; enable `+0x10/00/14`, then `+0x04/08/80/84=1` |
| RFIC0 (SPI) | `0x52008800`, trigger `0x00A42001` | the only live RFIC of the module: PLL/LO, mixer, gain, TX enable |
| RFIC1 (SPI) | `0x52009000`, trigger `0x00A42021` | present in the base table but not populated — reads as zeros |
| SPI base table | DTCM `0x2000284c` (AP `0x7120284c`) | `base(idx)=[0x2000284c+idx*4]`, `trig=0x00A42001\|idx<<5` |
| FEM / GPIO | `0x5200C810/C814/C818/...` | PA/LNA/5.8 GHz antenna switch |
| TP (RFC timed-strobe) | timer `0x52000000`, B windows `0x52000800+0x800*i` | TX gate strobe, lane START/STOP, events in 122.88 MHz ticks |
| TXBRP (channel coder) | `0x52092000` (+`0x52093000`) | transport-block coder of the "normal" mode; unrelated to AMT/DMA samples |
| modulator | `0x52090000` | hardware sample stream of the "normal" mode; its own task ring |
| DMA bank / SHARERAM | `0x73100000..0x731FFFFF` | I/Q source for TXDFE-DMA (hardware sees only this bank) |
| DSP/channel start control | `0x50013000` (`+0xd8/dc` gate), `0x500D0004/08`, `0x50013090/94` | channel release/clock; `0x50013150..15f` (CP/TX release) **do not touch** `[verified]` |

### 3.2. TXDFE descriptor structure and NCO/AMT

- The TXDFE descriptor is **144 B (36 u32)**, placed into the port ring. The sample source is set by
  words: `w8` bit 31 — constant mode (I/Q right in `w8`); `w9` bit 15 — SHARERAM-DMA, address in
  `w33/w34` = `(addr−0x73100000)>>3`; otherwise the "normal" hardware stream. Builder — `0x18508`
  (L1C), doorbell — `0x18d64`. `[by code]`
- DMA sample format: 4 B = `I16 | Q16<<16`, 12 signed bits are significant; TXDFE wraps samples at
  ±1024 — keep |I|,|Q| < 1024. `[verified]`
- Resampler — `w12` (Q29 = `16·fs/247e6·2^29`); the path runs up to 122.88 MHz (7.68·16 = 15.36·8 =
  30.72·4). For 7.68 Msps `w12=0x0FEB6FE5`, 3 half-band stages. `[verified]`
- NCO/AMT structure: in AMT mode the samples are the I/Q constant from `w8`, the carrier shift via the
  NCO field of the AMT structure (`0x71286C20`, step 1024 Hz). Details — in [02-memory.md](02-memory.md)
  and [05-interfaces.md](05-interfaces.md).

## 4. O4 Lite vs G3 specifics

| Aspect | G3 (Goggles 3, za530_pro) | O4 Lite (module, 29696) |
|---|---|---|
| Number of RFICs for 5.8 GHz | RFIC1 (`0x52009000`), path "5.8 → RFIC1" | **one RFIC — RFIC0** (`0x52008800`); RFIC1 not populated `[verified]` |
| TXDFE 5.8 GHz port | port 2 / lane 2 (doorbell `0x52087064`) | AMT carrier goes through **port 0** (ring0 `0x7120b700`, doorbell `0x52081064`) `[verified]` |
| AFE channel | ch2 (`0x48059600`) | the module's AMT enables **ch0** (`0x48059400`) `[verified]` |
| FEM / antenna | `0x5200C814 = 0x14/0x57` (another revision) | `0x5200C814 = 0x05` with an active carrier; switch lines differ (DTCM table pair `0x0d..0x1d`) `[verified]` |
| ring0/widx addresses | ring0 `0x2000b700+port*0x480`, widx `0x2000bd88` (port 2) | ring0 `0x2000b700+port*0x480`, widx = `0x2000b680+port*4` (port 0 `0x7120b680`, port 2 `0x7120b688`) `[verified]` |

What is inherited from G3: the TXDFE code cluster in L1C is byte-identical to G3 (builder `0x18508`,
doorbell `0x18d64`, ISR `0x19040`, TOP-writer `0x19130`), uniformly shifted by +0x270; the 144-B
descriptor format, the DMA bank `0x73100000` and the packed 5-word scan-slot format are the same.
`[by code]`

On the module 5.8 GHz is served by RFIC0/port 0/AFE ch0; the G3 layout (RFIC1/port 2/AFE ch2) does
not apply to the module.

## 5. Who controls what

- **Standard AMT stream** (carrier/test mode): TM `0x602` enter + `0x603` tune → CP → IPC id `0x12` →
  L1C. The L1C scheduler builds 1 ms slots and on the first slot performs the RFIC0 enable sequence
  (PLL `00=1F`, pages, enable `16=0F;10=07;16=6B`), AFE0, FEM, then sends descriptors to TXDFE port 0.
  This is the only path proven to put a signal on the air on the module. `[verified]`
- **Standard tune** (no Android): writing packed scan slots to L1C DTCM (`0x7124418c/0x71244194`)
  makes L1C retune RFIC0 over the NF list (`0x71244220`); a hold mode is needed to fix the channel.
  `[verified]` Format — in [02-memory.md](02-memory.md) and [05-interfaces.md](05-interfaces.md).
- **Path for your own signal** (NTSC/FM): the AP extension module (attached through the LK service
  fastboot, own code in the free ITCM `0x58000`) brings AMT up in the standard way (`o4freq`), places
  a stub in L1C at `0x73018028` (flag `0x731C0637=1`) which switches every port 0 descriptor to
  SHARERAM-DMA from bank `0x73100000`, and the AP task fills the ring with I/Q slots. There is no
  native "host → arbitrary I/Q to TXDFE" path in the firmware — the path is reused. `[verified]` /
  `[by code]`

No standard host path "arbitrary I/Q stream → TXDFE" was found statically in L1C/L1C2: descriptor
building + trigger are reachable only from boot calibration (IQ-cal/bringup, loopback); the
AMT/slot scheduler only controls the source selector and DSP scalars. `[by code]`

## 6. Channels and frequencies

- O4 grid: `NF = f − 3186.5 MHz`; `f = NF + 3186.5 MHz`. The AMT grid is a multiple of 0.5 MHz.
  `[verified]`
- The `0x603` carrier sets NF (u16). NF `0xA36` (2614) = **5800.5 MHz**; NF `0x9F6` (2550) ≈ 5736.5 MHz.
- RaceBand (channel centers) and how they fall on the AMT grid (+0.5 MHz):

| Channel | Center, MHz | AMT (o4freq), MHz |
|---|---|---|
| R1 | 5658 | 5658.5 |
| R2 | 5695 | 5695.5 |
| R3 | 5732 | 5732.5 |
| R4 | 5769 | 5769.5 |
| R5 | 5806 | 5806.5 |
| R6 | 5843 | 5843.5 |
| R7 | 5880 | 5880.5 |
| R8 | 5917 | 5917.5 |

- `o4freq` working range: 5726–5873.5 MHz (`O4_MIN..O4_MAX`); the `0x653` ack is accepted outside it
  too (R1 5658.5 and R7 5880.5 were emitted), but that is outside "normal" O4. `[verified]`
- The L1C calibration table (Band-4) in stock covers a narrow upper range from 5725.5 MHz (check
  address `0x71047254` = `0x0a8009eb`); the extension is made by the changes in
  [06-firmware.md](06-firmware.md).
- Boot-tune frequency: after stock load RFIC0 is tuned to ≈**5737 MHz** (PLL `07=2e/06=28/05=27/04=55`,
  lock), i.e. it is RFIC0 that carries the upper band. `[verified]`

Details of the carrier, AMT submodes and NCO — in [05-interfaces.md](05-interfaces.md) and
[03-registers.md](03-registers.md).

Related sections: [02-memory.md](02-memory.md), [03-registers.md](03-registers.md),
[05-interfaces.md](05-interfaces.md), [06-firmware.md](06-firmware.md).
