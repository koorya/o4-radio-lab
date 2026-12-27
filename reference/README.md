# Reference: O4 Lite radio module (Sparrow2), its TX path and synthetic NTSC

The reference describes the system as it is: platform, memory and buffers, registers, the TXDFE
descriptor and DMA, interfaces, firmware/images, the NTSC signal with the generator (static test
card and live color camera), and receivers/verification. The
reproduction procedure is in [../README.md](../README.md), the working kit in
[../scripts/README.md](../scripts/README.md), third-party modules and their GitHub originals in
[../third_party/README.md](../third_party/README.md).

The reference was compiled from public community materials (openO4, OpenDJI, fpv-fm-emulator), static
analysis of Sparrow2 stock images (build 29696) and measurements on our own bench; all procedures rely
on the manufacturer's standard service modes (AMT, LK service fastboot, L1C debug call, AP init
table).

## Sections

| File | About |
|---|---|
| [01-platform.md](01-platform.md) | Module and firmware identity, image composition, TX path and control blocks, O4 Lite vs G3 differences, who controls what, channel grid. |
| [02-memory.md](02-memory.md) | Address space and buffer map: AP/LK/CP/SCP/L1C/L1C2/DSP, LK RAM, DMA/SHARERAM bank, L1C DTCM, AP extension module buffers. |
| [03-registers.md](03-registers.md) | Register maps of TX blocks: TXDFE, AFE TX, RFIC0/RFIC1 (SPI, PLL, enable), FEM/GPIO, TP, TXBRP, NCO/AMT structure, CTL. |
| [04-descriptors-txdfe.md](04-descriptors-txdfe.md) | 144-byte TXDFE descriptor (words, dialects, sample rate), ring and stub, DMA protocol, AP task timing. |
| [05-interfaces.md](05-interfaces.md) | DUML/TM (0x503, 0x602/0x603 etc.), LK service fastboot and IM\*H loading, SPI to RFIC, ttyS5, AP extension module and L1C stub. |
| [06-firmware.md](06-firmware.md) | Firmware layout, IM\*H v2 format, image encryption and KEK, static analysis of AP/LK/L1C, procedure for obtaining your own plaintext images. |
| [07-ntsc.md](07-ntsc.md) | 5.8 GHz FM video standard and NTSC-M 525i, the picture, generator and tables, extension module algorithm, AM variant. |
| [08-camera.md](08-camera.md) | Live camera color NTSC (v6): camera ring and pusher, O4S1/O4S2 protocols, buffers and phase loop, color signal (burst, subcarrier, 6-bit luma), bench results, build and model. |
| [09-receivers.md](09-receivers.md) | Receivers and verification: what an analog FM NTSC receiver (tinkerglass-mod-analog decoder) expects vs our signal, bench receivers (analog TV, kepyur browser receiver, HackRF captures), signal quality (low-frequency noise, clicks, color error), streaming latency. |

## Status marks

- `[verified]` — verified on the module or on the air.
- `[by code]` — static analysis of firmware images and code.
- `[model]` — QEMU or numerical model.
- `[hypothesis]` — not confirmed.
- No mark — a fact verified on hardware; format fields and structures (headers, tables) are described
  from the format itself.

## Notations

- Addresses — hex (`0x73100000`), sizes — bytes (`0xF000 B`), frequencies — MHz (`5806.5 MHz`),
  sample rate — `15.36 Msps`.
- `AP-view` L1C DTCM addresses: `0x7120xxxx` = `0x51200000 | local`, local — `0x2000xxxx`.
- Key bytes and KEK are not given in the reference: only addresses, format and how to obtain them.
