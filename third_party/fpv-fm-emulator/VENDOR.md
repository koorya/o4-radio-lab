# fpv-fm-emulator — vendored snapshot

- **Original:** https://github.com/Zapadenec1982/fpv-fm-emulator
- **Commit:** `19652c31b614b658bac6934bb6236e9dd2d50253` (2026-12-22)
- **License:** MIT (`LICENSE`).
- **Snapshot:** clone without `.git` and `__pycache__`.

## Why needed for the methodology

A source of the 5.8 GHz FM video standard numbers: sync→white deviation 5.04 MHz (±2.52), sync depth
1.44 MHz, polarity (sync at the bottom in frequency), absence of pre-emphasis, video bandwidth 4.2 MHz,
absence of an audio subcarrier in the reference recording (`docs/vtx-calibration.md`, `vtx.py`). The check
parameters of the generator `scripts/s2fm_hw/scripts/gen_fm.py` and the tables of
`reference/07-ntsc.md` are taken from here too. The emulator's code is not run in the methodology.
