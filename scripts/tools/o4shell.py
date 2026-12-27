#!/usr/bin/env python3
"""o4shell.py — выполнить команду на модуле O4 Lite через openO4 DUML-транспорт.

Зачем: на прошивке модуля 01.00.03.00 (юнит 9BTKMB2001015A) root-ADB (u:r:su:s0) сильно зарезан SELinux:
не может писать в /tmp (dji_mb_ctrl падает на flock `/tmp/dji_mb_ctrl_0x1e00.flock`) и не может
sysmode_client (rc 255). Из DUML-shell (контекст u:r:dji_services:s0, который даёт openO4) работают
и dji_mb_ctrl, и sysmode_client.

Запуск (нужен venv openO4 с pyusb):
  "$OPENO4_DIR/.venv/bin/python" tools/o4shell.py 'dji_mb_ctrl ...'   (OPENO4_DIR по умолчанию — third_party/openO4)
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
