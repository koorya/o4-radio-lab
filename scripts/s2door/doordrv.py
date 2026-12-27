#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""doordrv.py -- host driver for the LK copy door (adb + s2ctl fbcap on the module).

Usage:
  python3 -I doordrv.py read 0x611149a4 76        read LK RAM
  python3 -I doordrv.py write 0x611039fc 00801261  write bytes (chunks of 4, or --len)
  python3 -I doordrv.py raw 'reset;brload ...'     run arbitrary s2ctl lines
  python3 -I doordrv.py fbcmd getvar:product
The LK must already be in fastboot 18d1:d00d (see the `lk` subcommand).
"""
import argparse
import os
import subprocess
import sys

DIR = os.path.dirname(os.path.abspath(__file__))
os.makedirs(os.path.join(DIR, "live"), exist_ok=True)
ADB = ["adb", "-s", "123456789ABCDEF"]
DEV = "/data/local/tmp/o4ntsc"
PART = "modem-sparrow-dsp"
PY = sys.executable


def adb(args, inp=None, check=True):
    return subprocess.run(ADB + args, input=inp, capture_output=True, check=check)


def door(*args):
    r = subprocess.run([PY, "-I", os.path.join(DIR, "door.py")] + list(args),
                       capture_output=True, text=True, check=True)
    return r.stdout


def s2ctl(lines, timeout=180):
    script = ("\n".join(lines) + "\n").encode()
    r = subprocess.run(ADB + ["shell", f"timeout {timeout} {DEV}/s2ctl"], input=script,
                       capture_output=True)
    return r.returncode, r.stdout.decode("utf-8", "replace")


def extract(cap_path):
    out = cap_path + ".bytes"
    subprocess.run([PY, "-I", os.path.join(DIR, "parsecap.py"), cap_path, "--out", out],
                   capture_output=True, check=True)
    return open(out, "rb").read()


def flash_images(imgs, part=PART, capname="cap", ms=120):
    """Push images, fbcap each, pull captures, return list of door byte chunks."""
    lines = []
    for k, path in enumerate(imgs):
        adb(["push", path, f"{DEV}/{os.path.basename(path)}"])
        lines.append(f"fbcap {part} {DEV}/{os.path.basename(path)} {DEV}/{capname}{k}.bin {ms}")
    rc, out = s2ctl(lines)
    res = []
    for k in range(len(imgs)):
        cap = os.path.join(DIR, "live", f"{capname}{k}.bin")
        adb(["pull", f"{DEV}/{capname}{k}.bin", cap])
        res.append(extract(cap))
    return rc, out, res


def cmd_read(a):
    prefix = os.path.join(DIR, "live", "rd")
    door("read", "--addr", hex(a.addr), "--len", str(a.len), "--out-prefix", prefix,
         "--extra", hex(a.extra))
    n = (a.len + 31) // 32
    imgs = [f"{prefix}{k}.img" for k in range(n)]
    rc, out, chunks = flash_images(imgs, ms=a.ms)
    data = b"".join(chunks)[:a.len]
    print(f"read 0x{a.addr:x}+{a.len}: rc={rc} got {sum(len(c) for c in chunks)} bytes")
    for i in range(0, len(data), 16):
        seg = data[i:i + 16]
        print(f"{a.addr + i:08x}: {seg.hex(' '):<47}  {''.join(chr(c) if 32 <= c < 127 else '.' for c in seg)}")
    if a.out:
        open(a.out, "wb").write(data)
    if rc != 0:
        print("--- s2ctl output ---\n" + out)


def cmd_write(a):
    data = bytes.fromhex(a.data.replace(" ", ""))
    out = os.path.join(DIR, "live", "wr.img")
    door("write", "--addr", hex(a.addr), "--data", data.hex(), "--out", out, "--extra", hex(a.extra),
         "--chunk-len", str(a.chunk_len))
    rc, sout, chunks = flash_images([out], capname="capw")
    ok = rc == 0 and b"Verify success" in open(os.path.join(DIR, "live", "capw0.bin"), "rb").read()
    print(f"write 0x{a.addr:x} <- {data.hex()} : rc={rc} verify={'OK' if ok else 'FAIL'} door_bytes={len(chunks[0])}")
    if not ok:
        print(repr(open(os.path.join(DIR, "live", "capw0.bin"), "rb").read()))
        print(sout)
    return 0 if ok else 1


def cmd_flash(a):
    rc, out, chunks = flash_images([os.path.abspath(a.img)], capname="capf", ms=a.ms)
    cap = open(os.path.join(DIR, "live", "capf0.bin"), "rb").read()
    print(f"flash {a.img}: rc={rc} door_bytes={sum(len(c) for c in chunks)}")
    print(repr(cap[-320:]))
    return rc


def cmd_raw(a):
    rc, out = s2ctl(a.lines if a.lines else a.script.split(";"))
    print(out)
    return rc


def cmd_fbcmd(a):
    rc, out = s2ctl([f"fbcmd {a.cmd}"])
    print(out)
    return rc


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="c", required=True)
    p = sub.add_parser("read"); p.add_argument("addr", type=lambda s: int(s, 0)); p.add_argument("len", type=int)
    p.add_argument("--extra", type=lambda s: int(s, 0), default=0); p.add_argument("--out", default=None); p.add_argument("--ms", type=int, default=120)
    p.set_defaults(f=cmd_read)
    p = sub.add_parser("write"); p.add_argument("addr", type=lambda s: int(s, 0)); p.add_argument("data")
    p.add_argument("--extra", type=lambda s: int(s, 0), default=0); p.add_argument("--chunk-len", type=int, default=4)
    p.set_defaults(f=cmd_write)
    p = sub.add_parser("flash"); p.add_argument("img"); p.add_argument("--ms", type=int, default=600)
    p.set_defaults(f=cmd_flash)
    p = sub.add_parser("raw"); p.add_argument("script"); p.add_argument("lines", nargs="*")
    p.set_defaults(f=cmd_raw)
    p = sub.add_parser("fbcmd"); p.add_argument("cmd")
    p.set_defaults(f=cmd_fbcmd)
    a = ap.parse_args()
    rc = a.f(a)
    sys.exit(rc or 0)


if __name__ == "__main__":
    main()
