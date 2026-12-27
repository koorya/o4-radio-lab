# Third-party modules the methodology relies on

Here are snapshots of external GitHub repositories without which the methodology does not work or on
whose materials it is built. Each module is in its own folder with its own `VENDOR.md` and license.

| Module | Original | Commit / version, date | License | Why needed | Where used |
|---|---|---|---|---|---|
| `openO4/` | https://github.com/oxyp1e/openO4 | `46f10ac` (2026-12-16) + local `ram-root-*.sh` | MIT | root-ADB in RAM (`openo4 shell` over DUML) and DUML transport | `scripts/openo4/ram-root-*.sh`, `scripts/tools/o4freq.py`, `o4shell.py` (import of `openo4.duml`) |
| `OpenDJI/` | https://github.com/LAP87/OpenDJI | `8ea7f4b` (2026-12-24) | MIT | reference/samples: the IM*H container and encryption, LK image loading, firmware map, AP extension module template and Band-4 (G3) | `reference/01-platform.md`, `03-registers.md`, `06-firmware.md`; implementation — `scripts/s2door/`, `s2decrypt/`, `s2hook/live/build_imgs.py` |
| `fpv-fm-emulator/` | https://github.com/Zapadenec1982/fpv-fm-emulator | `19652c3` (2026-12-22) | MIT | empirical 5.8 GHz FM video numbers (recordings of a real transmitter: 5.04/1.44 MHz, polarity, no pre-emphasis; not a standard) | `reference/07-ntsc.md`, parameters of `scripts/s2fm_hw/scripts/gen_fm.py` |
| `pyusb/` | https://github.com/pyusb/pyusb (PyPI 1.3.1) | 1.3.1 | BSD-3-Clause | openO4 dependency (USB access) | openO4 venv `PYTHONPATH`/`site-packages` |

The snapshots are kept without `.git`, `.venv`, `__pycache__`; for `OpenDJI`, `findings/reversing/` is excluded
(~200 MB of binary dumps, not needed). Details and local differences are in each folder's `VENDOR.md`.

## History and provenance

The methodology was assembled, verified and documented on **these specific variants** of the external
repositories — the ones available on the internet at the time the bench was operating (December 2026):
openO4 `46f10ac`, OpenDJI `8ea7f4b`, fpv-fm-emulator `19652c3`, pyusb 1.3.1. The originals may
change, lose the needed branches or disappear; therefore the working copies are kept nearby, in
`third_party/`, and are the reference. The GitHub links above are for verification, updating and
attribution.

- **openO4** — upstream it is a tool for permanent installation into `/vendor`; the methodology uses only
  its DUML transport (`openo4 shell`, `openo4.duml`), and brings up root-ADB RAM-only with the local
  variant `ram-root-new.sh` (added to the snapshot, not part of the upstream commit).
- **OpenDJI** — used as reference and samples; the set's own scripts
  (`s2door/door.py`, `imah.py`, `s2decrypt/unwrap.py`, `stage_read.py`) do not import OpenDJI code.
- **fpv-fm-emulator** — read as a source of empirical parameters; its code is not run.
- **pyusb** — the version from the openO4 working environment was taken (1.3.1).

A reference source without a local copy: `earlynerd/tinkerglass-mod-fpvos` (and its fork
`bkleiner/tinkerglass-mod-fpvos`) — mentioned in `reference/04-descriptors-txdfe.md` as an
early dialect of the TXDFE descriptor; at the time of the work the repository was not available locally, the set's code
does not reference it.

## openO4 offline environment

Verified on Python 3.13 without network:

```
cd third_party/openO4
python3 -m venv .venv
SP=$(ls -d .venv/lib/python*/site-packages)
printf '%s\n%s\n' "$PWD" "$PWD/../pyusb" > "$SP/o4_vendor.pth"
printf '#!/bin/sh\n"$(dirname "$0")/python" -c "import sys; from openo4.cli import main; sys.exit(main())"\n' > .venv/bin/openo4
chmod +x .venv/bin/openo4
.venv/bin/python -c "import openo4.duml, usb; print('ok')"
```

`scripts/tools/o4freq`, `o4freq.py`, `o4shell.py` and `scripts/openo4/ram-root-*.sh` by default
look for openO4 exactly here (`third_party/openO4`); the path is overridden by the `OPENO4_DIR` variable.
The venv is machine-dependent and is not part of the set — it is created on the host.
