#!/usr/bin/env python3
"""o4freq — AMT carrier on the O4 Lite module with a single command (factory test mode, no flashing).

  o4freq R5              carrier on RaceBand channel R5 (5806 MHz -> emits 5806.5; see below)
  o4freq R1..R8          any RaceBand channel
  o4freq 5806.5          arbitrary frequency in MHz (O4 grid — multiples of 0.5 MHz)
  o4freq off             leave AMT (the carrier goes off)
  --pow N                power -20..14 dBm (default 8)
  --ant M                antenna mask 1|2|4|8 (default 1)

How it works: TM 0x602 enter + 0x603 tune (submode 3 = carrier) via dji_mb_ctrl from the DUML shell
of openO4 (dji_services context — on this unit dji_mb_ctrl from adb-root su:s0 cannot use /tmp/flock).
If the radio is off (no 2ca3:1020 on the module bus), the script turns it on by itself
(sysmode_client -e usb_disconnect --event) and waits for it to come up.
The carrier stays on until it is retuned/turned off (o4freq off) or until the module/radio
reboots. Frequencies have the form xxxx.5: NF = freq - 3186.5 (MHz), so whole-MHz RaceBand channels
land at +0.5 MHz (R5 5806 -> 5806.5).
"""
import math
import os
import struct
import sys
import time

_OPENO4 = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                         "..", "..", "third_party", "openO4"))
sys.path.insert(0, os.environ.get("OPENO4_DIR", _OPENO4))
from openo4 import duml  # noqa: E402

RACEBAND = {"R1": 5658.0, "R2": 5695.0, "R3": 5732.0, "R4": 5769.0,
            "R5": 5806.0, "R6": 5843.0, "R7": 5880.0, "R8": 5917.0}
O4_MIN, O4_MAX = 5726.0, 5873.5


def msg(i, p):
    return "544D" + struct.pack("<HI", i, len(p)).hex() + p.hex()


def enter_msg():
    return msg(0x602, struct.pack("<HBBHH", 2, 0, 9, 0, 0))     # type 2, cfg4 9


def leave_msg():
    return msg(0x602, bytes(8))


def tune_msg(nf, dbm, ant):
    b = bytearray(0x11c)
    b[0:4] = bytes([0, 1, 3, 3])                                # mode 0, role 1, bw 3, submode 3 = carrier
    struct.pack_into("<hhHH", b, 4, dbm, 0, nf, ant)
    struct.pack_into("<HH", b, 0x28, 0x10E, 0x10E)              # I/Q amplitude
    struct.pack_into("<3H", b, 0x30, 700, 700, 700)             # PA supply
    b[0x36] = 1
    for o in (0x38, 0x54, 0x70, 0x71, 0x72, 0x90, 0x91, 0xA4, 0xB4):
        b[o] = 1
    return msg(0x603, bytes(b))


def send_tm(t, hexstr):
    """Send a TM message via dji_mb_ctrl (dji_services) and return (ack_id, status, raw)."""
    cmd = ("timeout 5 dji_mb_ctrl -S test -R diag -g 9 -t 0 -s 9 -c 0x2c -o 3000000 "
           + hexstr + " 2>&1 | grep -A1 'Resp message'")
    out = t.run(cmd, timeout=30)
    lines = [l.strip() for l in out.splitlines() if l.strip()]
    data = None
    for i, l in enumerate(lines):
        if "Resp message" in l and i + 1 < len(lines):
            try:
                data = bytes(int(x, 16) for x in lines[i + 1].split())
            except ValueError:
                data = None
    if not data or len(data) < 12 or data[0:2] != b"TM":
        return None, None, out.strip()
    ack_id = struct.unpack_from("<H", data, 2)[0]
    status = data[8] if len(data) > 8 else None
    return ack_id, status, data.hex()


def ensure_radio(t):
    out = t.run("lsusb | grep 2ca3:1020 || echo NO_RADIO", timeout=15)
    if "NO_RADIO" not in out:
        return True
    print("radio is off — turning it on (sysmode_client -e usb_disconnect --event) ...", flush=True)
    t.run("sysmode_client -e usb_disconnect --event", timeout=20)
    for _ in range(30):
        time.sleep(1)
        if "2ca3:1020" in t.run("lsusb | grep 2ca3:1020 || echo NO_RADIO", timeout=15):
            time.sleep(4)   # let the radio finish booting
            return True
    print("radio did not come up within 30 s (no 2ca3:1020 on the module bus)", file=sys.stderr)
    return False


def main():
    argv = sys.argv[1:]
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    pow_dbm, ant = 8, 1
    target = None
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--pow":
            pow_dbm = int(argv[i + 1]); i += 2
        elif a == "--ant":
            ant = int(argv[i + 1]); i += 2
        else:
            target = a; i += 1
    if target is None:
        print(__doc__, file=sys.stderr)
        return 2
    if not (-20 <= pow_dbm <= 14) or ant not in (1, 2, 4, 8):
        print("limits: --pow -20..14, --ant 1|2|4|8", file=sys.stderr)
        return 2

    t = duml.open_transport()
    try:
        if not ensure_radio(t):
            return 1
        if target.lower() in ("off", "none", "0"):
            ack, st, raw = send_tm(t, leave_msg())
            print("O4: AMT off" if ack == 0x652 and st == 1 else f"O4: off without ack ({raw})")
            return 0 if ack == 0x652 else 1

        ch = target.upper()
        if ch in RACEBAND:
            mhz = RACEBAND[ch]
            label = f"{ch} ({mhz:.0f} MHz)"
        else:
            try:
                mhz = float(target)
            except ValueError:
                print(f"cannot parse frequency {target!r}; use R1..R8, MHz or off", file=sys.stderr)
                return 2
            label = f"{mhz:g} MHz"

        nf = math.floor(mhz - 3186.5 + 0.5)
        emitted = nf + 3186.5
        if not (O4_MIN <= emitted <= O4_MAX):
            print(f"warning: {emitted:.1f} MHz is outside the usual O4 range ({O4_MIN:g}..{O4_MAX:g}) — "
                  f"the radio may reject it or hit an assert", file=sys.stderr)

        ack, st, raw = send_tm(t, enter_msg())
        if ack != 0x652 or st != 1:
            print(f"O4: enter not acknowledged ({raw})", file=sys.stderr)
            return 1
        ack, st, raw = send_tm(t, tune_msg(nf, pow_dbm, ant))
        if ack == 0x653 and st == 1:
            print(f"O4: carrier {emitted:.1f} MHz  [{label}]  {pow_dbm} dBm, ant {ant}")
            return 0
        print(f"O4: tune without ack ({raw})", file=sys.stderr)
        return 1
    finally:
        t.close()


if __name__ == "__main__":
    sys.exit(main())
