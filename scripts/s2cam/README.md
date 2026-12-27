# `scripts/s2cam/` — live camera video (color NTSC-M, extension module v6)

This kit puts the **module's own camera** on air as color NTSC-M 525i on channel R5 (5806.5 MHz): the
camera ring in the module's RAM is read by the pusher `s2bulk_v6`, sent over USB bulk `usb0bulk10` to
the v6 extension module, and the module transmits it from its FM/DMA path. It runs after the bench is
brought up as in the root [README](../../README.md) §1–3; the static test-card kit (`s2fm_hw/`,
`s2hook/live/`) is unchanged and keeps its own hook image `s2hook/live/img/hook.img`.

The camera mode is verified on the module and on air (analog TV and the kepyur browser receiver show
the live color picture); signal and protocol details are in
[reference/08-camera.md](../../reference/08-camera.md), receivers and capture results in
[reference/09-receivers.md](../../reference/09-receivers.md).

## Contents

| Path | What |
|---|---|
| `flash_and_run.sh` | Main entry: stage the v6 hook (`img/hook.img`), tune R5, push the pusher, start the stream, take counters. Touches hardware. |
| `s2bulk_run.sh` | On-module start script for the pusher (pushed to `/data/local/tmp`, run by `flash_and_run.sh`). |
| `stat.sh`, `stat.py` | Capture 6 s of the hook log (ttyS5) and print the counters with a verdict (`TOTAL: within limits`). |
| `log.sh` | ttyS5 log capture helper (`out/cap_NAME.bin`, `.txt`). |
| `common.sh` | Shared functions: `install_hook` (through `s2hook/live/install_hook.py`), `ring_base`, `push_x`. |
| `ion_base.py` | Finds the camera ring base in `/sys/kernel/debug/ion/stat` (client `dji_camera3`, 8 slots × `0x261000`). |
| `hook_bulk_v6.bin`, `hook_bulk_v6_noivopts.bin` | Extension module v6c2 binaries (20 101 B; the `noivopts` build is the clock fallback, same on-air bits). |
| `img/hook.img`, `img/hook_noivopts.img` | Their plaintext IM\*H images (chunk `BLLK` → `0x58000`). |
| `s2bulk_v6` | Pusher binary (aarch64 Android; needs libc, libm, libdl). |
| `MD5SUMS` | Checksums of the five artifacts above (`md5sum -c` from this folder). |
| `src/` | Sources of the hook and the pusher (C, ~20 files). |
| `model/` | Offline models: `gen_fm_color.py` (integer color FM model, bit-exact with the hook), `cam.py` (NV12 → Y6/U/V reference). |
| `out/` | Created at run time: staging logs, log captures, `stat_NAME.txt`. |

## Requirements

- The bench from the root README §2–3: root-ADB in RAM (`openo4/ram-root-new.sh`), radio up as `1020`,
  `s2ctl` pushed to `/data/local/tmp/o4ntsc/s2ctl` (root README §3), module visible as
  `123456789ABCDEF` in adb.
- The module camera must be running (the client `dji_camera3-dji_camera3-0` present in
  `/sys/kernel/debug/ion/stat`); it runs in the normal module boot. The ring base changes after a
  module reboot — `flash_and_run.sh` looks it up again (or pass it as `0x...`).
- openO4 venv for the DUML transport (`o4freq`, `o4shell`): `third_party/openO4/.venv`, created on the
  host per [../../third_party/README.md](../../third_party/README.md) (or `OPENO4_DIR`).
- For rebuilds from `src/` only: `arm-none-eabi-gcc` (hook) and Android NDK r27 `clang` (pusher); the
  prebuilt binaries in this folder are used by default.
- Commands are run from the kit root (`o4-radio-lab/`). For the camera mode the stage images of the
  static kit `scripts/s2hook/live/img/{ap,cp,dsp,l1c,scp}.img` are re-staged together with
  `scripts/s2cam/img/hook.img` (passed to `install_hook.py` via `HOOK_IMG`). The staging is the same
  LK service path as in the root README §6; nothing is written to flash.

## Quick run

```
scripts/s2cam/flash_and_run.sh            # v6 hook + R5 + pusher, color camera (default)
scripts/s2cam/stat.sh NAME                # 6 s of hook counters + verdict (exit 0 = within limits)
```

`flash_and_run.sh`:

1. checks `MD5SUMS` and that the module is in adb;
2. looks up the camera ring base (`ring_base` → `o4shell.py 'cat /sys/kernel/debug/ion/stat'` →
   `ion_base.py`) — for `color`/`gray` modes, unless passed as an argument;
3. stops the old pusher (`pidof s2bulk`);
4. stages the hook (`doordrv.py raw reset`, `install_hook.py fresh routes hook ap stage_all` with
   `HOOK_IMG=scripts/s2cam/img/hook.img`, then `armtrig`), waits 8.5 s, checks that the start log has
   `fm bulk v6c` and the radio is `1020`, tunes R5 with `scripts/tools/o4freq R5` (5806.5 MHz, 8 dBm);
5. pushes `s2bulk_v6` as `/data/local/tmp/s2bulk` and `s2bulk_run.sh`, starts it in the background
   with the mode and base;
6. after 5 s runs `stat.sh START` (unless `NOSTAT=1`).

Modes and keys:

| Key | Meaning |
|---|---|
| `--mode color` | camera, color O4S2 (default) |
| `--mode gray` | camera, grayscale O4S1 (4 bit, 899 packets/s) |
| `--mode bars` | color bars 75 % (or `LEVEL=100`), no camera needed; `bench` via `MODE=bench s2bulk_run.sh` |
| `--mode none` | hook only (install and tune, no stream) |
| `--no-flash` | change only the pusher/mode (hook stays installed) |
| `--noivopts` | stage `img/hook_noivopts.img` instead of `img/hook.img` |
| `BASE` (`0x...`) | camera ring base (e.g. `0x1a6c4000`); without it the base is looked up |

Environment passed through to the pusher: `SAT` (default 1.1), `DEPTH` (64), `TGT` (14500), `NEED`
(28), `LEVEL` (75). The first 45 s of a run are a soft start (target +1500 µs, need +4 groups); the
stream then switches to the nominal tune word.

Stop the stream:

```
adb -s 123456789ABCDEF shell 'kill $(pidof s2bulk)'
```

`stat.sh NAME [MINUTES]` captures 6 s of hook log (`out/cap_NAME.bin/.txt`) and runs `stat.py`; with
`MINUTES` it repeats every minute and prints the summary to `out/stat_NAME.txt`. It ends with the last
3 `S`/`B`/`P`/`ERR`/`WARN` lines of the pusher log (`/data/local/tmp/s2bulk.log`).

## What to expect

Successful run (numbers from the module, v6c2, `SAT=1.1`, R5 5806.5 MHz):

- `Verify OK: 13`, `O4HOOK] fm bulk v6c2 hello b3 p12 from 0x58000`, `O4: carrier 5806.5 MHz [R5
  (5806 MHz)] 8 dBm`, `hook img/hook.img installed`; radio `1020`.
- `stat.sh`:

```
ok       slot gaps L / tight, increment: 0 / 0 over 5.5 s
ok       clocks per slot: average / window max / max since install (limit 600k, budget 624): 196 / 321 / 327 k
ok       [O4RX] bad / fix / err, increment: 0 / 0 / 0
ok       frames/s (29.97): 29.97, packets/s 1798 (color 1798, gray 899), format 2, groups 60
ok       bad packets / skip / hole, increment: 0 / 0 / 0
ok       not-ready rows late, increment (<= 1 per 1000 frames): 0
         field phase 14545 us (min 14218, max 14620), fr977=110 (112 = nominal), gmin 29, smallest row margin smin 859 us
TOTAL: within limits
```

- pusher `S` line: `cam_fps=29.970`, `cpu=14.8 ms/frame`, `late=0 miss=0 resync=0 err=0`, `lo`/`hi`
  near the scene levels.
- Analog TV on channel R5 shows the live camera picture in color `[verified]`.
- During the soft start (first 45 s) `field phase` is ~15 800 µs and `gmin` is 32; after it the phase
  settles near 14 500 µs.

## Hardware checklist

1. **Color bars without the camera** (USB channel and hook under load):
   ```
   scripts/s2cam/flash_and_run.sh --no-flash --mode bars
   sleep 60; scripts/s2cam/stat.sh BARS
   ```
   Expect 1798 packets/s, format 2, groups 60, `L/tight` 0, `cy` average ~195 k / max < 600 k,
   `bad`/`fix`/`err` 0.
   Channel limit: `adb -s 123456789ABCDEF shell 'kill $(pidof s2bulk); sleep 1; MODE=bench
   /data/local/tmp/s2bulk_run.sh'` → `errors=0`, `rate` ≥ 2.98 MB/s (measured 4.94 MB/s).
2. **Camera, color, 10 minutes:**
   ```
   scripts/s2cam/flash_and_run.sh --no-flash --mode color
   sleep 60; scripts/s2cam/stat.sh COLOR 10
   ```
   Expect `TOTAL: within limits`; `late` 0 (≤ 1 per 1000 frames), `smin` > 0 (~800 µs), phase
   ~14 500 µs, `fr977` near 112, in the `S` line `cam_fps` 29.97, `cpu` 12–16 ms/frame, `late`/`err`
   0. The pusher prints `WARN resynchronizing with the camera` if the camera stalls.
3. **Saturation.** `SAT=1.1` is the default (the TV picture shows ~0.9 of the source saturation). Try
   `SAT=1.0` … `1.3` with `--no-flash` on the TV picture.
4. **After a module reboot:** root-ADB → radio → `flash_and_run.sh` again (the base is looked up), or
   `flash_and_run.sh --no-flash 0x...`.

## If something is wrong

| Symptom | What to do |
|---|---|
| `cy` max > 600 k or `tight` grows | `scripts/s2cam/flash_and_run.sh --noivopts` (same on-air bits, fewer clocks in the inner loops) |
| `L` grows | check USB/bench, reinstall the hook (`flash_and_run.sh`) |
| `late` grows, `smin` near 0 | `TGT=15500 NEED=32 scripts/s2cam/flash_and_run.sh --no-flash` (+1 ms latency) |
| `bad`, `fix`, `skip` grow | the USB channel does not hold 1798 packets/s; fall back to `--mode gray` (O4S1, 899 packets/s) |
| pusher `cpu` > 25 ms/frame | pass `--uvrows 1` to the pusher once: `adb shell '/data/local/tmp/s2bulk_run.sh BASE --uvrows 1'` |
| colored bands/spots not in the scene | compare `--mode bars`: if the bars are clean, the UV read or the ring base is at fault |
| garbage on air | the camera ring base changed (module reboot): rerun `flash_and_run.sh` without a base |
| no color, gray picture | check the TV color setting; check `format 2` in `stat.sh` output |
| `camera ring base not found` | the camera is not running (check `ion_base.py` on `/sys/kernel/debug/ion/stat`) |

## Differences from the working scripts

- Paths are repository-relative: `common.sh` uses `scripts/s2hook/live/install_hook.py`,
  `scripts/s2door/doordrv.py`, `scripts/tools/o4freq`, `scripts/tools/o4shell.py`, the venv
  `third_party/openO4/.venv` (`OPENO4_DIR` overrides it), and `scripts/s2hook/refs/door.py` for the
  images.
- `scripts/s2hook/live/install_hook.py`: the `hook` step reads `HOOK_IMG` (default `img/hook.img`), so
  the camera hook image `scripts/s2cam/img/hook.img` is staged without touching the static-card image.
- The working `mk_img.sh`/`inst.sh` are replaced by `common.sh::install_hook` and the prebuilt
  `img/hook*.img`; the binaries themselves are unchanged (hook) or rebuilt from the English sources.
- The v5 rollback kit, the receiver-side capture/decoder and the v5 pusher backup (`s2bulk_before_v6`)
  are not included.
- `s2bulk_v6` is rebuilt from `src/` with the English log/usage strings (the working binary printed
  Russian fields). The code and the on-air bytes are unchanged: verified by token comparison (only
  string literals and comments differ) and identical printf format specifiers.
- `stat.py` prints English messages (`TOTAL: within limits`); the regular expressions and exit codes
  are the same.
- Comments and docstrings in `src/` and `model/` are translated to English; log lines from the hook are
  the same ASCII lines as before.

## Offline checks

- `python3 -m py_compile` for `stat.py`, `ion_base.py`, `model/gen_fm_color.py`, `model/cam.py` — ok.
- `bash -n` for `common.sh`, `flash_and_run.sh`, `stat.sh`, `log.sh`; `dash -n` for `s2bulk_run.sh` — ok.
- `md5sum -c MD5SUMS` from this folder — ok.
- Hook rebuild from `src/` (commands in [reference/08-camera.md](../../reference/08-camera.md) §7) gives
  `hook_bulk_v6.bin` and `hook_bulk_v6_noivopts.bin` byte for byte; the pusher rebuild gives `s2bulk_v6`
  byte for byte.
- `model/gen_fm_color.py --bars 75 --frames 1 --out x.iq` writes 512 512 pairs (one frame).
- `ion_base.py` was checked on the module's `/sys/kernel/debug/ion/stat` (returns the base).

Checksums of the artifacts:

| File | md5 | SHA-256 |
|---|---|---|
| `hook_bulk_v6.bin` | `039b55aecb5468b32a656d056805485f` | `20478a5bc67c0f7038e2d205caa91e60a72816e3adb1d29f469377e107f07a39` |
| `hook_bulk_v6_noivopts.bin` | `96495cf6aba70d8859097759fc1bba3d` | `5fcfc9b91785ddc7d899dc3a81bcad96be6c35842b8980e71c9d6d41a7b070e2` |
| `s2bulk_v6` | `10a0b2f433c3ed608deb10b9e0816f2a` | `520e3f8063508cae756b5888d02c40140b35fc6597c8a35e36bd12964a08b151` |
| `img/hook.img` | `a53d9ea00a41285e483a809cc6b754be` | `79e0c311c83fa0758222520a70e1ddd740fb8efccafe4dc002034a06fcc01088` |
| `img/hook_noivopts.img` | `08a94d32ef07a2a8f5d1fcc777fcfc29` | `b87cf32fbfe9251f4309e8c289db0dbe13c69996c5e71470136a64108cd0f5ab` |

## Requires hardware

Hook staging (`install_hook.py`), carrier tuning (`o4freq`), the pusher on the module, ttyS5 log
capture (`log.sh`). The camera must be running. Offline only: builds, the model, `stat.py` on saved
logs.

## Composition

Intentionally absent: `__pycache__`, the openO4 venv (machine-dependent, see
[../../third_party/README.md](../../third_party/README.md)), the receiver-side test harness used
during development, camera frame captures (`data/`), the v5 kit and the receiver captures. The hook log
(`[O4*]`) and the pusher status lines are parsed by `stat.py`; see
[reference/08-camera.md](../../reference/08-camera.md) §6.
