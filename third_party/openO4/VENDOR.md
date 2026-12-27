# openO4 — vendored snapshot

- **Original:** https://github.com/oxyp1e/openO4
- **Commit:** `46f10acababfeb35eab064341739d5dd57b83692` (2026-12-16)
- **License:** MIT (`LICENSE`).
- **Snapshot:** the commit's working tree without `.git`, `.venv`, `__pycache__`, `*.egg-info`.
- **Local variant (not part of the upstream commit):** `ram-root-new.sh`, `ram-root-off.sh`,
  `ram-root.sh` — added for the unit `O4-9BTKMB2001015A`: root-ADB in RAM via the DUML shell, without
  writing to `/vendor` (renaming/masking the `dji-goggles@<unit>` service, disabling the `detect`
  gate). The other files correspond to the commit (the upstream working tree is unchanged).

## Why needed for the methodology

- `ram-root-new.sh` / `ram-root-off.sh` — bring up and remove the temporary root-ADB.
- `openo4 shell` (DUML transport over USB) — the DUML arbiter: through it the radio is powered on
  (`sysmode_client`) and commands are run on the module.
- `openo4.duml` is imported by `scripts/tools/o4freq.py` and `scripts/tools/o4shell.py`.

The tool for permanent installation into `/vendor` (`openo4 install`) is **not used** in the methodology:
everything lives in RAM and is removed by a reboot.

## Environment (offline)

The vendored `pyusb` is in `../pyusb` (an openO4 dependency). Without network the environment is built as follows
(verified on Python 3.13):

```
cd third_party/openO4
python3 -m venv .venv
SP=$(ls -d .venv/lib/python*/site-packages)
printf '%s\n%s\n' "$PWD" "$PWD/../pyusb" > "$SP/o4_vendor.pth"
printf '#!/bin/sh\n"$(dirname "$0")/python" -c "import sys; from openo4.cli import main; sys.exit(main())"\n' > .venv/bin/openo4
chmod +x .venv/bin/openo4
.venv/bin/python -c "import openo4.duml, usb; print('ok')"
```

(The .pth file adds `openO4` and `pyusb` to `sys.path`; the wrapper `.venv/bin/openo4` replaces the
console script from `pyproject.toml`. The venv is machine-dependent — it is not put into the set, it is created on the
host.)
