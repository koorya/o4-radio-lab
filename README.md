# O4 Lite: synthetic FM NTSC-M 525i over the air (bench modification)

An open community procedure for the DJI O4 Lite radio module (Sparrow2, firmware 01.00.04.00 / build
29696): for the duration of a bench session the module is put into the manufacturer's standard service
modes, the encryption keys are taken from its own RAM, a test build with an extension module is
assembled from the stock images, and the module transmits FM NTSC-M 525i on channel R5 — either a
static test card (see "Picture") or, with the v6 extension module, live color video from the module's
own camera (see "Live camera video"). The signal is received by an analog TV set and by the **kepyur**
browser receiver (a TP-Link Archer T4U v3 / T3U / T3U Plus USB adapter over WebUSB); what a receiver
expects, the verification receivers and the measured signal quality and latency are in
[reference/09-receivers.md](reference/09-receivers.md).

The approach is known in the FPV/DJI modding community and builds on public projects (MIT):
[openO4](https://github.com/oxyp1e/openO4) — temporary RAM root-ADB and DUML transport,
[OpenDJI](https://github.com/LAP87/OpenDJI) — the IM\*H format, firmware map and the AP extension
module for Goggles 3, [fpv-fm-emulator](https://github.com/Zapadenec1982/fpv-fm-emulator) — 5.8 GHz FM
video numbers; [reference/04-descriptors-txdfe.md](reference/04-descriptors-txdfe.md) also mentions the
early TXDFE descriptor dialect from `earlynerd/tinkerglass-mod-fpvos`. For O4 Lite (build 29696) the
same standard Sparrow2 service paths are used that the community already described for Goggles 3: the
factory AMT test mode, the LK loader's service fastboot, the L1C debug call and the AP init-table
slot. Nothing is written to flash.

Everything done on the module lives only in the radio's RAM: a reboot or power cycle returns the stock
state. Details (memory maps, registers, TXDFE descriptor and IM\*H formats, FM standard) are not
repeated here — see [reference/](reference/). Commands are run from the kit root; the folder layout
mirrors the working one (`s2fm_hw/`, `s2cam/`, `s2hook/live/`, `s2door/`, `s2decrypt/`, `tools/`, …), so the
relative paths inside `run.sh`/`install_hook.py` match. Paths inside the kit are relative; environment
variables and differences from the original working kit are in [scripts/README.md](scripts/README.md).
The scripts come from the project's working kit. Checksums of the key artifacts are in
[scripts/README.md](scripts/README.md).

## Quick start (fresh unit, build 29696)

From a fresh clone to the picture on an analog TV. Commands are from the repository root; the serial
`123456789ABCDEF` is the one the scripts expect. Nothing is written to flash; a reboot returns the
stock state. Details of each step are in §2–§7 and in "Live camera video" below.

```bash
git clone https://github.com/koorya/o4-radio-lab.git
cd o4-radio-lab

# openO4 venv (offline, from third_party)
(cd third_party/openO4 && python3 -m venv .venv && \
 SP=$(ls -d .venv/lib/python*/site-packages) && \
 printf '%s\n%s\n' "$PWD" "$PWD/../pyusb" > "$SP/o4_vendor.pth" && \
 printf '#!/bin/sh\nexec "$(dirname "$0")/python" -m openo4.cli "$@"\n' > .venv/bin/openo4 && \
 chmod +x .venv/bin/openo4 && .venv/bin/python -c "import openo4.duml, usb; print('venv ok')")

# 1. root-ADB in RAM
scripts/openo4/ram-root-new.sh
adb -s 123456789ABCDEF shell id        # uid=0

# 2. radio up (1020)
third_party/openO4/.venv/bin/python scripts/tools/o4shell.py \
    'sysmode_client -e usb_disconnect --event; sleep 8; lsusb | grep 2ca3'
adb -s 123456789ABCDEF shell cat /sys/bus/usb/devices/2-1/idProduct   # 1020

# 3. s2ctl to the module
adb -s 123456789ABCDEF push scripts/s2ctl/s2ctl /data/local/tmp/o4ntsc/s2ctl
adb -s 123456789ABCDEF shell chmod 755 /data/local/tmp/o4ntsc/s2ctl

# 4. static test card:
(cd scripts/s2fm_hw && scripts/run.sh CARD)
#    or live color camera:
scripts/s2cam/flash_and_run.sh
```

Check: the analog TV on R5 (5806.5 MHz) shows the test card or the camera picture (the live color
camera is also shown by the browser receiver kepyur, https://gilankpam.github.io/kepyur/, with a
TP-Link Archer T4U v3 / T3U / T3U Plus adapter — [reference/09-receivers.md](reference/09-receivers.md));
for the camera `scripts/s2cam/stat.sh CHECK` prints `TOTAL: within limits` (wait ~1 minute after
start). To stop:
`adb -s 123456789ABCDEF shell 'kill $(pidof s2bulk)'`; return to stock — §9.

## Picture

![Test card "HELLO O4 ANALOG"](reference/hello-o4-analog.png)

The static version transmits a **still** (static) test card: the same black-and-white 525-line frame
(in the FM variant — interlaced 525i fields, 240 picture lines) is repeated continuously; there is no
video/camera. The live camera mode (color NTSC, extension module v6) is described in "Live camera
video" below and in [reference/08-camera.md](reference/08-camera.md).

How the static picture gets into the radio path:

1. `scripts/s2fm_hw/card.h` — the card itself: 240 lines of 489 samples each, RLE-compressed
   (`card_rle`), levels in `card_pal` (sync, blanking, 14 gray steps).
2. `gen_fm.py` expands the card into a 525×976 frame and computes the integer FM tables:
   `fm_inc[16]` (phase increment per level) and `fm_lut[1024]` (precomputed I/Q words) → `fm_tab_850.h`.
3. The extension module (`hook_fm_card.c`, `fm_core.c`, AP task) writes an I/Q slot to the ring in
   SHARERAM `0x73100000` on every 1 ms tick: 976 samples per line, 15 360 per slot (15.36 Msps),
   amplitude 850; the FM phase is continuous (`g_ph`).
4. The L1C stub (flag `0x731C0637 = 1`), on every TXDFE port 0 descriptor, switches it to SHARERAM-DMA
   from bank `0x73100000` — the descriptor takes samples from the ring.
5. TXDFE → AFE TX (DAC) → RFIC0 (PLL, mixer, PA) → antenna; carrier — R5, 5806.5 MHz.

More details: [reference/07-ntsc.md](reference/07-ntsc.md) (§3–6), descriptor and ring —
[reference/04-descriptors-txdfe.md](reference/04-descriptors-txdfe.md).

## 1. What you get and the acceptance criterion

On the air at R5 (**5806.5 MHz**) — FM NTSC-M 525i: sync at the bottom of the frequency scale, white
at the top, sync→white deviation 5.0 MHz, no pre-emphasis and no color subcarrier (black-and-white
picture). The screen shows the test card from the picture above.

Criterion: an analog receiver (TV set) shows this card — the picture appears `[verified]`. Signal
parameters (deviation, frequencies, timings) are in [reference/07-ntsc.md](reference/07-ntsc.md).
Receivers and what they expect — [reference/09-receivers.md](reference/09-receivers.md).

Goggles 3 are not used in this procedure. Everything is volatile (the extension module and the layout
are in the radio's RAM).

## 2. Bench and requirements

**Module:** DJI O4 Lite, `ro.product.device=e3t_za530`, external version 01.00.04.00
(`ro.dji.build.version=10.00.17.07`, build 29696). The module's USB gadget is `2ca3:0020`; the radio
comes up on the module's internal bus as `2ca3:1020` (host `lsusb` does not see it). Details —
[01-platform.md](reference/01-platform.md).

**Host:** `adb`, `arm-none-eabi-gcc` (+`objcopy`, `size`, `nm`), `python3` (+`numpy`, `scipy`,
`Pillow`), openO4 venv (created from `third_party/openO4` + `pyusb`, see
[third_party/README.md](third_party/README.md); the scripts look for it in `third_party/openO4`, the
path can be overridden with `OPENO4_DIR`).

**Third-party modules** — vendored snapshots in `third_party/` (sources and licenses alongside):
- [openO4](https://github.com/oxyp1e/openO4) (`46f10ac`, MIT) — RAM root-ADB and DUML transport;
- [OpenDJI](https://github.com/LAP87/OpenDJI) (`8ea7f4b`, MIT) — reference for the IM\*H format and
  encryption, LK image loading, firmware map, AP extension module template;
- [fpv-fm-emulator](https://github.com/Zapadenec1982/fpv-fm-emulator) (`19652c3`, MIT) — empirical
  numbers of 5.8 GHz FM video (recordings of a real transmitter, not a standard);
- [pyusb](https://github.com/pyusb/pyusb) (1.3.1, BSD-3-Clause) — openO4 dependency.

These are the specific versions on which the procedure was built and tested while they were available
online; details and offline environment setup — [third_party/README.md](third_party/README.md).

**Before starting:**
- Watch `/blackbox` on the module: when it overflows (~99 %, ENOSPC) the radio drops off the bus.
  Clean it only with the bench owner's consent.
- The radio writes calibration data to flash via TM 0x503 **file 0/1 — do NOT write there**; only
  file 2 (RAM window `im`) is allowed, and only with data (see §10).

## 3. Bench access: root-ADB in RAM

Order is strict: **reboot → root-ADB → radio** (changing `sys.usb.config` after the radio is up kills
it).

1. Bring up a temporary root-ADB in RAM (RAM-only, `/vendor` is untouched):
   ```
   scripts/openo4/ram-root-new.sh
   ```
   Check: `adb -s 123456789ABCDEF shell id` → `uid=0`.
2. Enable the radio from the DUML shell (context `dji_services`; `sysmode_client` does not work from
   adb su:s0):
   ```
   third_party/openO4/.venv/bin/python scripts/tools/o4shell.py \
       'sysmode_client -e usb_disconnect --event; sleep 8; lsusb | grep 2ca3'
   ```
   Check the radio (host `lsusb` does not see it — read on the module):
   `adb -s 123456789ABCDEF shell cat /sys/bus/usb/devices/2-1/idProduct` → `1020`.
3. Push the control utility `s2ctl` to the module:
   ```
   adb -s 123456789ABCDEF push scripts/s2ctl/s2ctl /data/local/tmp/o4ntsc/s2ctl
   adb -s 123456789ABCDEF shell chmod 755 /data/local/tmp/o4ntsc/s2ctl
   ```
   `s2ctl` opens the radio's `/dev/ttyS5` and sends fastboot commands (`agent`, `reset`, `brload`,
   `fb`, `fbcap`, `cap`, `fbcmd`), see [05-interfaces.md](reference/05-interfaces.md).

## 4. Image preparation

The images are built from the **decrypted stock partitions of your own unit**. Its KEK is needed.

> **Short path (unit on build 29696, picture and parameters unchanged).** Ready-made images are
> already in the kit: `scripts/s2hook/live/img/{ap,cp,dsp,l1c,scp}.img` and `img/hook.img` (FM
> extension module `hook_fm_card`), `scripts/s2fm_hw/hook_fm_card.bin`. The live camera mode has its
> own ready images: `scripts/s2cam/img/hook.img` and `hook_noivopts.img`. `run.sh` rebuilds nothing —
> it only stages these files. So steps 4–5 can be skipped and you can go straight to step 6. Steps
> 4–5 are needed if the unit is of another build, if the picture/parameters are changed
> (`mk_hook.sh`), or if the images are rebuilt from your own KEK/payloads.
>
> **Long path (steps 4–5) — in this repository.** Reference `scripts/s2door/KEK.bin` (this unit's
> KEK, 48 B) and the decrypted payloads `scripts/s2decrypt/out/plain/*_payload.bin` are included:
> steps 4.2–4.3 can be reproduced offline, without hardware, and serve as a reference. Another unit
> has its own KEK — obtain it via §4.1.

**4.1. Obtain your unit's KEK.** The KEK (3×16 B: TBIE/TKIE/FCIE) appears in LK RAM after
`flash modem-pub_key` (mode 2) at `0x611149a8` / `0x611149c0` / `0x611149d8`. Read it with a bench
32-chunk probe through the LK service path in mode 2 (`stage_read.py`, see
[05-interfaces.md](reference/05-interfaces.md), §3.5):
```
cd scripts/s2door
python3 -I stage_read.py 0x611149a8 48 KEK.bin      # 48 B = 3 keys
```
`stage_read.py` itself puts LK into fastboot (`reset; brload; fb`); if the radio is still under the
agent — first run `s2ctl` with `agent 0` (as in `install_hook.py fresh`).
Keep `KEK.bin` at `0600`; do not put key bytes into text documents. The reference copy of this unit's
KEK is `scripts/s2door/KEK.bin` (another unit has its own KEK). Format and scheme —
[06-firmware.md](reference/06-firmware.md).

**4.2. Decrypt the stock images.** Pull `ap/cp/dsp/l1c/scp/bootarea` from
`/vendor/modem_firmware/sparrow2/` and decrypt (`content_key = AES-128-ECB-Decrypt(K_TBIE, hdr+0x30)`,
payload AES-128-CTR):
```
cd scripts/s2decrypt
mkdir -p bin out/plain
adb -s 123456789ABCDEF pull /vendor/modem_firmware/sparrow2/ap.img bin/ap.img   # and cp,dsp,l1c,scp,bootarea
for f in ap cp dsp l1c scp bootarea; do
  python3 -I unwrap.py --kek-file ../s2door/KEK.bin --in bin/$f.img --outdir out/plain/ --json out/plain/${f}_summary.json
done
```
Check: all `plain_cksum` match (ap `0x46cf91a5`, cp `0x8240e8bd`, dsp `0x5d266452`, l1c `0x3a0fea61`,
scp `0x4c8a41ac`, bootarea `0x3e86cba7`). Payloads are in `out/plain/*_payload.bin` (reference ones
are in `scripts/s2decrypt/out/plain/`; SHA-256 — [06-firmware.md](reference/06-firmware.md), §3.4).

**4.3. Build the stage images:**
```
cd scripts/s2hook/live
python3 -I build_imgs.py        # -> img/{ap,cp,dsp,l1c,scp,hook}.img
```
What it does: replaces the AP slot pointer `0x898` (stock `0x0000b075` → `0x00058001`, the extension
module entry point), bakes the Band-4 extension into L1C (frequency table extension, check
`*(0x71047254)==0x0a8009eb`), rebuilds each partition into a plaintext IM\*H v2 container. Address
details — [06-firmware.md](reference/06-firmware.md), Band-4 — [03-registers.md](reference/03-registers.md).

> `build_imgs.py` takes payloads from `scripts/s2decrypt/out/plain/` (result of §4.2).

## 5. Building the extension module

`build_imgs.py` places the AM module (`hook_ntsc2.bin`) into `img/hook.img`. Therefore **`build_imgs.py`
first, then `mk_hook.sh`** — the latter overwrites `hook.img` with the FM module:
```
cd scripts/s2fm_hw
scripts/mk_hook.sh
```
Chain: `gen_fm.py --hook --ampl 850 --emit-h fm_tab_850.h` (phase/LUT tables) → `mk_c.py` (builds
`hook_fm_card.c` from the `refs/hook_fm15.c` skeleton + `fm_core.c` + `fm_tab_850.h` + `card.h`) →
`arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -O2 … -T refs/hook.ld` → `hook_fm_card.bin` → `door.build`
into `../s2hook/live/img/hook.img` (BLLK chunk → `0x58000`). `.bin` size ≤ 0x8000.

Check: the output contains the `fm_tab_850.h` line, the elf size (`arm-none-eabi-size`), `o4hook_entry`,
the final `md5sum` for `hook_fm_card.bin` and `hook.img`. Module internals — [07-ntsc.md](reference/07-ntsc.md).

## 6. Installation and run

One command — builds the layout, starts AP with the extension module, tunes R5 and captures the module
log:
```
cd scripts/s2fm_hw
scripts/run.sh NAME
```
`run.sh` does, step by step:

1. `doordrv.py raw reset` — reset the radio.
2. `install_hook.py fresh routes hook ap stage_all`:
   - **fresh** — `s2ctl agent 0; reset; brload /vendor/.../bootarea.img; fb` — enter LK service
     fastboot (`18d1:d00d`);
   - **routes** — `[0x6110bca4] ← 21 57 57 57`: AP route byte `0x6110bca5` = `0x57`, so the AP layout
     does not jump straight into AP;
   - **hook** — write `img/hook.img` at `0x58000`;
   - **ap** — lay out `img/ap.img` (slot `0x898` is already replaced with `0x58001`);
   - **stage_all** — lay out the other images and raw partitions: `scp.img`, then raw files from
     `/vendor/modem_firmware/sparrow2/` (`share_info.bin`, `amt.bin`, `pwr.bin`, `cp_nvram.bin`,
     `rf_nvram.bin`, `ipc.bin`), then `dsp.img`, `l1c.img`, `cp.img`, `ap.img`.
3. `install_hook.py armtrig` — writes the dsp route byte `[0x6110bcac] ← 0x06` and via the same
   `flash:modem-sparrow-dsp` starts `arch_chain_load(0x400)` → AP start; `do_system_init` calls the
   extension module at `0x58000`.
4. pause ~8.5 s (the radio comes up as `1020`).
5. `o4freq R5` — AMT carrier 5806.5 MHz (R5 5806 → NF+0.5). On its 14th second of work the extension
   module sets up the stub (`0x7313E000`) and CTL (`0x732F0000`, `mode=2, period=61440`) and switches
   the AMT burst to the DMA ring 4×0xF000 B (`0x73100000`, LEAD 2, 15.36 Msps). Memory layout —
   [02-memory.md](reference/02-memory.md), registers — [03-registers.md](reference/03-registers.md),
   descriptor — [04-descriptors-txdfe.md](reference/04-descriptors-txdfe.md).
6. `cap.sh NAME` — capture 3 s of the extension module log (`out/cap_NAME.bin`).

**Signs of success:** `Verify OK` for all images (in `out/stage_NAME.txt`), `[O4HOOK]`/`O4FM` lines in
`ttyS5`, radio `1020`, `L0` in the module log and a slot counter with step 1.

## 7. Check

Receiver: an analog TV set, channel R5 (5806.5 MHz). The screen shows the test card from the picture
above (the picture appears) `[verified]`. The live color camera (v6) is also shown by the browser
receiver **kepyur** (https://gilankpam.github.io/kepyur/, TP-Link Archer T4U v3 / T3U / T3U Plus over
WebUSB) `[verified]`; receiver expectations and signal quality — [reference/09-receivers.md](reference/09-receivers.md).

Module log (`out/cap_NAME.bin`, `O4FM` lines): `L0` (no lags), slot counter with step 1, ~107 thousand
clocks per slot (out of 624 thousand), port queue 2 descriptors.

Signal parameters and the numerical model — in [reference/07-ntsc.md](reference/07-ntsc.md).

## 8. If there is no picture on the receiver

Change one parameter at a time, in this order; after each — `scripts/run.sh NAME`:

| Symptom | Command |
|---|---|
| Negative or loss of sync | `scripts/mk_hook.sh --polarity -1` |
| Pale, weak sync | `scripts/mk_hook.sh --dev-pp 6.5` (try 6–7) |
| Receiver sits at 5806.0 and hisses | `scripts/mk_hook.sh --offset -0.5` |

The default variant returns `scripts/mk_hook.sh` with no keys. All three were tested only in the
numerical model (see [reference/07-ntsc.md](reference/07-ntsc.md), §1 and §4.1), not on the air. The
"5806.5" caption in the card does not change with `--offset`.

## 9. Shutdown and return to stock

```
cd scripts/s2door
python3 -I doordrv.py raw 'agent 1;reset;up'
```
Transmission stops, the radio returns to stock (`1020`). The extension module lived only in RAM. For a
full stock guarantee, reboot the module.

## 10. Limitations and known issues

- Before `reset; brload` `s2ctl agent 0` is mandatory (done by `install_hook.py fresh`); otherwise the
  LK service path will not open.
- From the extension module **do not read unknown AP registers** — reading `0x500130d8/dc`,
  `0x52000828` crashes AP.
- Watch `/blackbox`: overflow (ENOSPC) takes the radio off the bus.
- Call `dji_mb_ctrl` only with a response timeout `-o <us>` (otherwise the response is not awaited);
  `o4freq`/`o4shell` do it themselves.
- TM 0x503: write **only file 2** (RAM window `im`) and **only with data** — header-only corrupts the
  target buffer, and file 0/1 are flash with calibration data (corrupts `amt.bin`/`nvram`).
- The radio is on the internal bus — host `lsusb` does not show it; check alive/not via
  `cat /sys/bus/usb/devices/2-1/idProduct`. USB device numbers on the module's bus shift on every
  radio restart.
- On the air there is low-frequency FM noise (horizontal streaks on single fields) and click noise in
  captures; sync is not affected. Details — [09-receivers.md](reference/09-receivers.md), §2.1.

## Live camera video: color NTSC (extension module v6)

The kit also transmits the **module's own camera** live as color NTSC-M 525i on the same R5
(5806.5 MHz). The camera ring in the module's RAM (`dji_camera3`, NV12) is read by the pusher
`s2bulk_v6` and sent over USB bulk `usb0bulk10` to the v6 extension module (`hook_bulk_v6`), which
generates color NTSC with burst and 3.579545 MHz subcarrier: luma 404×240 (6 bit), chroma 101×120
(U/V 8 bit), 29.97 frames/s, 1798 packets/s (2.98 MB/s). On an analog TV the picture is live and
color `[verified]`; it is also shown live in color by the **kepyur** browser receiver
(https://gilankpam.github.io/kepyur/, a TP-Link Archer T4U v3 / T3U / T3U Plus over WebUSB)
`[verified]`. Lab verification with HackRF captures and an independent third-party decoder, signal
quality and streaming latency — [reference/09-receivers.md](reference/09-receivers.md).

The camera mode uses its own hook image (`scripts/s2cam/img/hook.img`); the static images stay as
they are. It is installed the same way as the static hook (same LK service path, nothing written to
flash) and needs the same bench state as §2–3 plus the module camera running. From the kit root:

```
scripts/s2cam/flash_and_run.sh          # v6 hook + R5 + pusher, color camera
scripts/s2cam/stat.sh NAME              # counters and verdict, exit 0 = TOTAL: within limits
```

Modes: `--mode color` (default), `--mode bars` (75 % color bars, no camera needed), `--mode gray`
(grayscale O4S1), `--mode none` (hook only); `--no-flash`, `--noivopts`; environment `SAT` (default
1.1), `DEPTH`, `TGT`, `NEED`, `LEVEL`. Stop: `adb -s 123456789ABCDEF shell 'kill $(pidof s2bulk)'`.

Check (`stat.sh NAME`): `L/tight` increment 0, clocks per slot average ~196 k / max < 600 k of 624 k,
29.97 frames/s, 1798 packets/s, format 2, 60 groups, `bad/fix/err/skip/hole/late` 0, field phase
~14 500 µs, `smin` ~800 µs; pusher `cpu` 14.8 ms/frame. Rows go on air while the camera is still
writing the frame: the measured row age (camera row write → air) is 10.7 ms average, 17.2 ms max
(70.5 / 77.0 ms with whole-frame buffering; measured on the per-row stream of v5, which v6 keeps
with 4-row groups — [reference/09-receivers.md](reference/09-receivers.md), §3).

Details — protocol O4S2, buffers, color signal and limits — in [reference/08-camera.md](reference/08-camera.md);
receiver analysis and capture results — in [reference/09-receivers.md](reference/09-receivers.md);
the kit and checklist — in [scripts/s2cam/README.md](scripts/s2cam/README.md).

## Not verified

- The `mk_hook.sh` variants from §8 — model only.
- Live camera: runs longer than 10 minutes; one camera stall of ~4.4 s in a 10-minute run was not
  explained (the pusher resynchronised and continued; it did not repeat).
- DMA burst tail: it does not end during a run.
- Transmitter bandwidth beyond ±3.5 MHz from the carrier; the ±1024 wraparound point relative to the
  interpolator.
- Low-frequency FM noise (horizontal streaks on single fields; 84 % of the noise power below 200 kHz,
  peaks at 57, 94, 208 and 302 kHz): seen in HackRF captures, source not identified (module or
  capture receiver); it does not affect sync — [reference/09-receivers.md](reference/09-receivers.md), §2.1.
- Receiver measurements in [reference/09-receivers.md](reference/09-receivers.md) come from HackRF
  captures and an offline decoder; kepyur was observed visually (live color camera only, not the
  static card), its frame rate and color error were not measured.
- Field 2 repeats the same 240 rows as field 1 (no half-line shift); the third-party decoder shows a
  2.25-row vertical jump 30 times/s — [reference/09-receivers.md](reference/09-receivers.md), §1.2.

## License

Own materials (documentation and scripts) — MIT, see [LICENSE](LICENSE). Third-party modules in
`third_party/` are under their own licenses (`LICENSE` in each folder). The images in
`scripts/s2hook/live/img/` are built from your own unit's stock images (build 29696).
