# pyusb — vendored package

- **Original:** https://github.com/pyusb/pyusb (PyPI `pyusb` 1.3.1)
- **License:** BSD-3-Clause (`LICENSE`).
- **Snapshot:** the `usb/` package (pure Python, libusb-1.0 via ctypes) from the environment on which
  openO4 ran; the license file from `pyusb-1.3.1.dist-info`.

## Why needed for the methodology

The only dependency of `openO4` (`pyproject.toml`: `pyusb>=1.2`): USB access to the module's DUML interface.
Placed into the openO4 venv `PYTHONPATH`/`site-packages` (see `../openO4/VENDOR.md`).
