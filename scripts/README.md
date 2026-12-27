# Working script set `scripts/`

A self-contained set for the bench: installing the FM extension module into the DJI O4 Lite radio module, broadcasting
synthetic NTSC-M on air (static test card, or live color video from the module camera with the v6 module) and
capturing the extension module log. The layout mirrors the project's working folders.
All paths inside the set are relative (from the file's location); the reference `KEK.bin` and
plain payloads are attached (see [Composition: what is included and what is not](#composition-what-is-included-and-what-is-not)).

## Directories

| Directory | Purpose |
|---|---|
| `openo4/` | Temporary root-ADB on the module: `ram-root-new.sh` (bring up), `ram-root-off.sh` (roll back). Everything in RAM, lost after a reboot. |
| `s2ctl/` | The Sparrow2 loader: source `s2ctl.c` and the ready binary `s2ctl` (ARM aarch64, Android, NDK r27b). Pushed to the module into `/data/local/tmp/o4ntsc`. |
| `s2ctl_scenarios/` | Scenarios for `s2ctl` (LK dump, UART/baud scan, fbscan) and `run.sh SCRIPT [keep]` — running a scenario with a return to stock. |
| `s2decrypt/` | Offline decryption of IM\*H containers: `unwrap.py` (needs `KEK.bin`, see below). |
| `s2door/` | The host driver of the LK service image-loading path: `doordrv.py` (adb + `s2ctl fbcap`), image generator `door.py`, IM\*H parser `imah.py`, log parser `parsecap.py`, LK dump/scan (`lkdump.py`, `stage_read.py`, `blscan.py`) and utilities (`dis.py`, `xref.py`). |
| `s2fm_hw/` | The FM extension module for hardware: table generator `scripts/gen_fm.py`, build `scripts/mk_hook.sh`, module log (`cap.sh`), orchestration `scripts/run.sh`. Module sources and `refs/`. |
| `s2hook/live/` | Installation onto the module: `install_hook.py` (staging via the LK service path), `build_imgs.py` (building the stage images), the ready images `img/` (`ap/cp/dsp/l1c/scp.img`, `hook.img`). |
| `s2hook/refs/` | `door.py` — building IM\*H images for `build_imgs.py`, `mk_hook.sh` and `s2cam/`. |
| `s2cam/` | Live camera color NTSC (extension module v6): `flash_and_run.sh`, on-module pusher `s2bulk_v6` and `s2bulk_run.sh`, counters `stat.sh`/`stat.py`, `log.sh`, `ion_base.py`; hook binaries and images `img/hook*.img`; sources `src/` and offline model `model/`. See `s2cam/README.md`. |
| `s2fm_spec/` | The numeric and QEMU model of the FM (offline): `gen_fm.py`, `fm_core/`, `emu/`, `extra.py`. |
| `tools/` | DUML via openO4 (vendored — in `../third_party/openO4`): the `o4freq`/`o4freq.py` wrapper (carrier/frequency), `o4shell.py` (a command on the module), `tm.py`; the generator `ntsc_iq.py`. |

Key control files: `s2hook/live/install_hook.py`, `s2hook/live/build_imgs.py`,
`s2fm_hw/scripts/mk_hook.sh`, `s2fm_hw/scripts/run.sh`, `s2fm_hw/scripts/cap.sh`,
`s2cam/flash_and_run.sh`, `s2cam/stat.sh`, `s2door/doordrv.py`, `s2decrypt/unwrap.py`.

## Host requirements

- `adb` (platform-tools); the module is reachable as `123456789ABCDEF`.
- `arm-none-eabi-gcc`, `-objcopy`, `-size`, `-nm` — for `mk_hook.sh` (and rebuilding `s2cam` hooks).
- `python3` + `numpy`, `scipy`, `Pillow` — for the models and generation (`gen_fm.py`, saving PNGs);
  the camera model `s2cam/model/gen_fm_color.py` needs `numpy` only.
- Android NDK r27 `clang` — only to rebuild `s2cam/s2bulk_v6` from source (the binary is included).
- openO4 with a venv (`pyusb`) — for the `o4freq`/`o4shell` DUML transport: source in `../third_party/openO4`,
  `pyusb` in `../third_party/pyusb`, offline venv build — `../third_party/README.md`.
- Third-party modules (openO4, OpenDJI, fpv-fm-emulator, pyusb) and links to their GitHub originals —
  `../third_party/README.md`.
- A built `s2ctl`, uploaded to the module into `/data/local/tmp/o4ntsc` (from `s2ctl/`).

## Run order

Commands are from `scripts/`.

**Short path (unit on build 29696, picture and parameters unchanged).** The ready images and the module binary
are already in the set: `s2hook/live/img/{ap,cp,dsp,l1c,scp}.img` + `img/hook.img` (the FM module) and
`s2fm_hw/hook_fm_card.bin`. `run.sh` rebuilds nothing. Steps 2–4 (KEK, decryption, building the
images/module) can be skipped, going from step 1 straight to step 5 (`run.sh`).

1. **root-ADB.** `openo4/ram-root-new.sh` — temporary root-ADB (without writing to `/vendor`).
   Rollback — `openo4/ram-root-off.sh` (or a module reboot).
2. **KEK / decryption.** Put `KEK.bin` (48 B: TBIE+TKIE+FCIE) next to it and decrypt the stock
   images into plain payloads:
   `python3 -I s2decrypt/unwrap.py --kek-file KEK.bin --in <part>.img --outdir s2decrypt/out/plain/`.
   The output is `s2decrypt/out/plain/<part>_payload.bin`.
3. **build_imgs.py.** `cd s2hook/live && python3 -I build_imgs.py` — builds `img/ap|cp|dsp|l1c|scp.img`
   from the plain payloads and `img/hook.img` as the AP stub. It takes the payloads from `../../s2decrypt/out/plain/`.
   (In the set `img/` are already built by the FM module; the step is needed when the payloads/patches change, and after it
   `mk_hook.sh` is mandatory.)
4. **mk_hook.sh.** `cd s2fm_hw && scripts/mk_hook.sh [gen_fm.py keys]` — rebuilds the tables →
   `hook_fm_card.c` → `.elf`/`.bin` and **overwrites** `s2hook/live/img/hook.img` with the working FM module.
   The order is mandatory: first `build_imgs.py`, then `mk_hook.sh` (otherwise the AP stub stays in `hook.img`).
5. **run.sh.** `s2fm_hw/scripts/run.sh NAME` — reset, staging of the ready `img/*.img` via `install_hook.py`,
   starting AP with the extension module, tuning to R5 (`tools/o4freq`), then the module log (`cap.sh`).
6. **Module log.** `s2fm_hw/scripts/cap.sh NAME` — 3 s of the extension module log (`out/cap_NAME.bin`,
   `O4FM` lines).
7. **Return to stock.** `s2ctl_scenarios/run.sh <scenario>` without `keep` returns the stock radio;
   `openo4/ram-root-off.sh` removes root-ADB.

**Live camera mode (extension module v6).** On the same bench (steps 1 and 3 done: root-ADB, radio
`1020`, `s2ctl` pushed) and with the module camera running:

```
s2cam/flash_and_run.sh          # stages s2cam/img/hook.img, R5, pushes s2bulk_v6, starts the color stream
s2cam/stat.sh NAME              # 6 s of hook counters + verdict
```

Modes, keys and the checklist are in `s2cam/README.md`; protocol, signal and numbers — in
`reference/08-camera.md`. The camera hook image is separate: `s2cam/img/hook.img` (and
`img/hook_noivopts.img`); `s2hook/live/img/hook.img` remains the static-card image. Stop the stream
with `adb -s 123456789ABCDEF shell 'kill $(pidof s2bulk)'`.

## Paths and environment variables

- All internal links are relative to the file's location (`HERE`/`$W`): `install_hook.py` →
  `../../s2door`, `build_imgs.py` → `../../s2decrypt/out/plain`, `run.sh` → `$W/../tools/o4freq`,
  `$W/../s2door`, `$W/../s2hook/live`, `mk_hook.sh` → `$W/../s2hook/live` and `../refs/door.py`,
  `gen_fm.py` → `refs/card.h`, `check.py` → the `s2fm_spec/` directory.
- `OPENO4_DIR` — the openO4 directory (default `third_party/openO4` relative to the file):
  used by `tools/o4freq` (venv python), `tools/o4freq.py`/`tools/o4shell.py` (`sys.path`),
  `s2cam/common.sh` (`ring_base`, `o4freq`) and `openo4/ram-root-*.sh` (`$OPENO4_DIR/.venv/bin/openo4`).
- `s2cam`: `common.sh` resolves `../s2hook/live/install_hook.py`, `../s2door/doordrv.py`,
  `../tools/o4freq`, `../tools/o4shell.py`, `../../third_party/openO4/.venv`; `HOOK_IMG` selects the
  hook image for `install_hook.py` (default `img/hook.img`). Run output goes to `s2cam/out/`.
- `LINES_N` — how many `O4FM` log lines to show in `cap.sh` (default 12).
- The module: serial `123456789ABCDEF`, working directory on the device `/data/local/tmp/o4ntsc`
  (`s2door/doordrv.py`). `s2door/live/` is created automatically on import of `doordrv`.

## Differences from the working originals

The table below shows the set's differences from the project's original working folders.
The public set: `cap.sh` — module log capture; `run.sh` without a capture argument;
`ram-root-new.sh`/`ram-root-off.sh` are not tied to a specific host service (`SERVICE` — only if
explicitly set).

| File | What was changed |
|---|---|
| `s2hook/live/install_hook.py` | `DOOR` → relative `../../s2door`; the `hook` step reads `HOOK_IMG` (default `img/hook.img`) so the camera hook image is staged without touching the static one. |
| `s2hook/live/build_imgs.py` | `P` (plain payloads) → `../../s2decrypt/out/plain`; docstring fixed. |
| `s2fm_hw/scripts/run.sh` | `o4freq` launch → `"$W/../tools/o4freq"`; calls `cap.sh $N`. |
| `s2fm_hw/scripts/mk_hook.sh` | added `mkdir -p out` (the model directory is created itself). |
| `s2fm_hw/scripts/cap.sh` | extension module (ttyS5) log capture. |
| `tools/o4freq` | wrapper via `OPENO4_DIR` (default — `../../third_party/openO4`) and `o4freq.py` next to it. |
| `tools/o4freq.py`, `tools/o4shell.py` | `sys.path` → `OPENO4_DIR` (default — `../../third_party/openO4`). |
| `openo4/ram-root-new.sh`, `ram-root-off.sh` | `OPENO4` default → `$SELF/../../third_party/openO4/.venv/bin/openo4`; `SERVICE` default empty. |
| `s2fm_hw/hook_fm_card.bin` | the ready module binary returned to the set (md5 `de10a8ff512afd09d0577823c2ded0f2`); `img/hook.img` is its image. |
| `s2fm_spec/fm_core/check.py` | hard path `H=...` → the `s2fm_spec/` directory relative to the file. |
| `s2door/doordrv.py` | on import `s2door/live/` is created (`os.makedirs(..., exist_ok=True)`). |
| `s2cam/` scripts | repository-relative paths; English messages; v5 rollback, the receiver-side capture/decoder and the `s2bulk_before_v6` backup dropped; `log.sh`/`stat.sh` write to `s2cam/out/`. |
| `s2cam/s2bulk_v6` | rebuilt from `src/` with English log/usage strings (working binary had Russian fields); code and on-air bytes unchanged (only string literals differ; printf specifiers identical). md5 `10a0b2f433c3ed608deb10b9e0816f2a`. |
| `s2cam/src/`, `s2cam/model/` | comments, docstrings and user strings translated to English; log lines of the hook unchanged. |

## Verified offline

- `py_compile` of all `.py` — rc=0.
- Selftests: `s2decrypt/unwrap.py --selftest`, `s2door/imah.py selftest`,
  `s2door/parsecap.py --selftest` — all PASS (rc=0).
- `bash -n` on the shell scripts — ok.
- `mk_hook.sh` from the new location produces the bit-for-bit same module: `hook_fm_card.bin`
  (md5 `de10a8ff512afd09d0577823c2ded0f2`), `s2hook/live/img/hook.img`
  (md5 `60170a5228fe1a8a98253a23c783ee2a`); the tables `fm_tab_850.h`
  and `hook_fm_card.c` match the originals.
- `build_imgs.py` reproduces `ap/cp/dsp/l1c/scp.img` bit for bit; the reference payloads and KEK
  are in the set (see “Composition: what is included and what is not”).
- All six images in `s2hook/live/img/` and `s2fm_hw/hook_fm_card.bin` match the working
  originals. Checksums of the set's artifacts:

| File | md5 | SHA-256 |
|---|---|---|
| `s2fm_hw/hook_fm_card.bin` | `de10a8ff512afd09d0577823c2ded0f2` | `639b6f45108fd8bdc992ef38c549ca3213bf3c006bdf3aba90dda9759ca504d8` |
| `s2hook/live/img/ap.img` | `8c9526ef038b48519033890d7dc19b40` | `bc9ae6e9e8075770b3aee1fcd60777a96f6eede59beef243169a73ee0ebc23df` |
| `s2hook/live/img/cp.img` | `38236f6f8bbd487e319153dc1e6303ff` | `45d7ec49ba1f470e9e0fd9698fd86428efb9c3618f846942de2f26a2cfb5da79` |
| `s2hook/live/img/dsp.img` | `7e29a93dc7a8e29be2c71ca4fac46e74` | `90b751766644041d2ba4bb26832628b72b40563864db85b2261a43b93db9cc0e` |
| `s2hook/live/img/hook.img` | `60170a5228fe1a8a98253a23c783ee2a` | `f7621dae7f94dd901c9742c6e0083339835941d821152f72e06ed62138327f81` |
| `s2hook/live/img/l1c.img` | `bfc99820151c99a5ee2b6203343afeb6` | `fa0c0a1e34995f3a0c8b7cb39607e1731a61a15370353787be20e5cce8a65483` |
| `s2hook/live/img/scp.img` | `150899e097ca4baa25386174e758bea2` | `4d9a7cbd82bbeb63655af4655e10e47fd17d1603d60bd59902d5a87f8f282c5c` |
| `s2cam/hook_bulk_v6.bin` | `039b55aecb5468b32a656d056805485f` | `20478a5bc67c0f7038e2d205caa91e60a72816e3adb1d29f469377e107f07a39` |
| `s2cam/hook_bulk_v6_noivopts.bin` | `96495cf6aba70d8859097759fc1bba3d` | `5fcfc9b91785ddc7d899dc3a81bcad96be6c35842b8980e71c9d6d41a7b070e2` |
| `s2cam/s2bulk_v6` | `10a0b2f433c3ed608deb10b9e0816f2a` | `520e3f8063508cae756b5888d02c40140b35fc6597c8a35e36bd12964a08b151` |
| `s2cam/img/hook.img` | `a53d9ea00a41285e483a809cc6b754be` | `79e0c311c83fa0758222520a70e1ddd740fb8efccafe4dc002034a06fcc01088` |
| `s2cam/img/hook_noivopts.img` | `08a94d32ef07a2a8f5d1fcc777fcfc29` | `b87cf32fbfe9251f4309e8c289db0dbe13c69996c5e71470136a64108cd0f5ab` |
- The reference `s2decrypt/out/plain/*_payload.bin` match by SHA-256 the table
  `reference/06-firmware.md` §3.4: ap `bd357a65…`, cp `da7c5bdb…`, dsp `cd901f94…`, l1c `f8a731dc…`,
  scp `05b28269…`; bootarea — `cd480e2ea18f4d57dd1c3870484d88dcb0b126b81dbea296318c2a61720f1323`.
- Vendored openO4 + pyusb: offline venv (Python 3.13, no network) — `import openo4.duml, usb` ok,
  `openo4 --help` works (see `../third_party/README.md`).
- `s2cam` kit: `py_compile` of its Python files and `bash -n`/`dash -n` of its scripts — ok;
  `md5sum -c MD5SUMS` in `s2cam/` — ok; the hook rebuild from `s2cam/src/` reproduces
  `hook_bulk_v6.bin` (`039b55ae…`) and `hook_bulk_v6_noivopts.bin` (`96495cf6…`) byte for byte; the
  pusher rebuild reproduces `s2bulk_v6` (`10a0b2f4…`); `model/gen_fm_color.py --bars 75 --frames 1
  --out x.iq` writes 512 512 I/Q pairs; token comparison of the translated sources shows only
  comments and string literals changed.
- `s2cam` kit was run on the module (v6c2, R5, color camera): `stat.sh` verdict `TOTAL: within
  limits` (details — `reference/08-camera.md` §6); receivers, signal quality and latency numbers —
  `reference/09-receivers.md`.

## Requires hardware

Staging via the LK service path (`install_hook.py`, `run.sh`, `s2cam/flash_and_run.sh`), carrier tuning
(`o4freq`/`o4shell`), module log capture (`cap.sh`, `s2cam/log.sh`), `s2ctl` operation on the module and
the pusher on the module (`s2cam`); the camera mode also needs the module camera running. Reading your own unit's KEK
(README §4.1) is needed for a different unit or a different build; with the reference `KEK.bin` steps
4.2–4.3 run offline.

## Composition: what is included and what is not

The reference `scripts/s2door/KEK.bin` (48 B, this unit's KEK) and the plain payloads
`scripts/s2decrypt/out/plain/*_payload.bin` (the decryption result; on another unit the KEK is its own — it is
read per README §4.1) are attached.

Intentionally absent: `__pycache__`/`*.pyc`, build artifacts (`*.elf`, build junk), the openO4 venv
(machine-dependent — created on the host from `../third_party/openO4` + `../third_party/pyusb`);
in `s2cam/`: the receiver-side test harness, camera frame captures (`data/`) and the v5 kit. The third-party modules themselves are in `../third_party/`.
