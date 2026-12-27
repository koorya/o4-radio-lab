#!/usr/bin/env python3
"""o4shell.py — run a command on the O4 Lite module over the openO4 DUML transport.

Why: on module firmware 01.00.03.00 (unit 9BTKMB2001015A) root ADB (u:r:su:s0) is heavily restricted by SELinux:
it cannot write to /tmp (dji_mb_ctrl fails on flock `/tmp/dji_mb_ctrl_0x1e00.flock`) and cannot run
sysmode_client (rc 255). From the DUML shell (context u:r:dji_services:s0, provided by openO4) both
dji_mb_ctrl and sysmode_client work.

Usage (needs the openO4 venv with pyusb):
  "$OPENO4_DIR/.venv/bin/python" tools/o4shell.py 'dji_mb_ctrl ...'   (OPENO4_DIR defaults to third_party/openO4)
"""
import os
import sys

_OPENO4 = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                         "..", "..", "third_party", "openO4"))
sys.path.insert(0, os.environ.get("OPENO4_DIR", _OPENO4))
from openo4 import duml  # noqa: E402


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__, file=sys.stderr)
        return 2
    cmd = " ".join(sys.argv[1:])
    t = duml.open_transport()
    try:
        out = t.run(cmd, timeout=900.0)
    finally:
        t.close()
    if out:
        print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
