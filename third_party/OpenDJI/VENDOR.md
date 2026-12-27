# OpenDJI — vendored snapshot

- **Original:** https://github.com/LAP87/OpenDJI
- **Commit:** `8ea7f4bda79d442f406f549ee07e018b128dc46a` (2026-12-24)
- **License:** MIT (`LICENSE`).
- **Snapshot:** the commit's working tree without `.git`, `__pycache__` and `findings/reversing/`
  (excluded: ~200 MB of reverse-engineering binary dumps, not needed for the methodology). The rest of the tree is as in the commit.

Links inside the OpenDJI documentation to `../reversing/...` do not resolve in this snapshot — a consequence
of the exclusion; it does not affect the methodology.

## Why needed for the methodology

Reference and samples on which the methodology's formats and procedures are built (our scripts are our
own implementations, OpenDJI code is not imported):

- `findings/sdr/sparrow2-container-encryption.md` — the IM*H container format and the TBIE/TKIE/FCIE
  encryption scheme (→ `reference/06-firmware.md`, `scripts/s2decrypt/unwrap.py`);
- `findings/sdr/sparrow2-firmware-map.md`, `findings/sdr/tx-path.md` — the Sparrow2 firmware map and the
  TX path (→ `reference/01-platform.md`, `03-registers.md`);
- `findings/o4/` — the O4 Air Unit design;
- `sdr/s2_ap_bringup.py`, `sdr/s2_ap_hook.c` — the AP hook pattern and Band-4 patches on G3
  (→ `scripts/s2hook/live/build_imgs.py`, `reference/06-firmware.md`);
- `sdr/sparrow2_lk_dump.py` — capturing plaintext images via the G3 LK console;
- `findings/dsp/` — the CEVA-X ISA.
