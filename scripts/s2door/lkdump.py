#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""lkdump.py -- dump LK RAM via the keyless copy door (batched, one s2ctl run).

python3 -I lkdump.py --addr 0x61100000 --len 86064 --out live/lk_61100000.bin [--ms 80]
Requires keyless LK in fastboot (reset; brload bootarea.img). Builds 32-chunk
read images, pushes one tar, runs all fbcap lines in a single s2ctl call,
pulls the captures tar and extracts the bytes with parsecap.
"""
import argparse
import os
import subprocess
import sys
import tarfile

DIR = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, DIR)
import door  # noqa: E402
import parsecap  # noqa: E402

ADB = ["adb", "-s", "123456789ABCDEF"]
DEV = "/data/local/tmp/o4ntsc"
PART = "modem-sparrow-dsp"


def adb(args, inp=None, check=True):
    return subprocess.run(ADB + args, input=inp, capture_output=True, check=check)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--addr", type=lambda s: int(s, 0), required=True)
    ap.add_argument("--len", type=int, required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--ms", type=int, default=80)
    ap.add_argument("--name", default="dsp")
    ap.add_argument("--keep", action="store_true")
    a = ap.parse_args()

    nblk = (a.len + 31) // 32
    wd = os.path.join(DIR, "live", "dump")
    os.makedirs(wd, exist_ok=True)
    lines = []
    for k in range(nblk):
        addr = a.addr + 32 * k
        cnt = min(32, a.len - 32 * k)
        hs = door.hssig(cnt)
        rel0 = (addr - door.IMG_BASE - hs) & 0xFFFFFFFF
        chunks = [dict(rel=(rel0 + i) & 0xFFFFFFFF, len=1, addr=door.UART_THR) for i in range(cnt)]
        img = door.build(a.name, chunks, b"\x00" * door.align_up(cnt), entry=door.UART_THR)
        with open(f"{wd}/i{k}.img", "wb") as fh:
            fh.write(img)
        lines.append(f"fbcap {PART} {DEV}/dump/i{k}.img {DEV}/dump/c{k}.bin {a.ms}")
    with open(f"{wd}/s.txt", "w") as fh:
        fh.write("\n".join(lines) + "\n")
    with tarfile.open(f"{wd}/imgs.tar", "w") as tf:
        for k in range(nblk):
            tf.add(f"{wd}/i{k}.img", arcname=f"i{k}.img")
    adb(["shell", f"rm -rf {DEV}/dump && mkdir -p {DEV}/dump"])
    adb(["push", f"{wd}/imgs.tar", f"{DEV}/dump/imgs.tar"])
    adb(["push", f"{wd}/s.txt", f"{DEV}/dump/s.txt"])
    print(f"images: {nblk} ({a.len} B); running s2ctl ...", flush=True)
    r = subprocess.run(ADB + ["shell",
                              f"cd {DEV}/dump && tar xf imgs.tar && "
                              f"timeout {max(600, nblk // 2)} {DEV}/s2ctl < s.txt > run.out 2>&1; echo rc=$?; "
                              f"tar cf caps.tar c*.bin 2>/dev/null; ls c*.bin | wc -l"],
                       capture_output=True)
    so = r.stdout.decode("utf-8", "replace").strip().splitlines()
    print("shell tail:", so[-3:] if so else "")
    adb(["pull", f"{DEV}/dump/caps.tar", f"{wd}/caps.tar"])
    adb(["pull", f"{DEV}/dump/run.out", f"{wd}/run.out"], check=False)
    out = bytearray()
    missing = 0
    with tarfile.open(f"{wd}/caps.tar") as tf:
        for k in range(nblk):
            try:
                m = tf.extractfile(f"c{k}.bin")
                cap = m.read() if m else b""
            except KeyError:
                cap = b""
                missing += 1
            data, _ = parsecap.extract(cap)
            want = min(32, a.len - 32 * k)
            if len(data) != want:
                missing += 1
                print(f"block {k}: got {len(data)} want {want}")
            out += data[:want]
    with open(a.out, "wb") as fh:
        fh.write(bytes(out))
    ok = sum(1 for k in range(nblk) if True)  # summary only
    print(f"wrote {a.out}: {len(out)} B, blocks={nblk}, bad={missing}")


if __name__ == "__main__":
    main()
