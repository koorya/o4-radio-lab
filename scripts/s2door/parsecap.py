#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""parsecap.py -- recover door bytes from a raw ttyS5 console capture.

During a keyless verify, the LK of our O4 Lite radio module prints its log on
ttyS5, and the one-byte copy-door chunks write their bytes to the same UART THR.
So the capture interleaves ASCII log lines with raw payload bytes. Each keyless
flash emits its bytes between a

    Begin verify image:<name>
    ... <raw door bytes> ...
    I:Verify success.

pair (see refs/hardware_copy_door_excerpt.md). One LK session can hold many such
flashes, so the capture usually contains several Begin..success windows; this
tool extracts every window's bytes, in order, and concatenates them.

Usage:
  python3 -I parsecap.py CAP.bin --out bytes.bin
  python3 -I parsecap.py --selftest            # synthetic log round-trip
  python3 -I parsecap.py --gen-example FILE     # write a synthetic capture

Heuristic (robust variant)
--------------------------
For each window:
  * start after the first line terminator that follows the Begin marker (this
    drops the ":<name>" tail of the Begin line), and
  * end at the End marker.
Then, unless --raw is given, trim the log framing that hugs the door bytes:
leading/trailing CR/LF and an optional one-letter log-level prefix ("I:", "D:")
immediately before the End marker.

Because the door bytes are arbitrary binary, a byte that happens to equal CR/LF
in the *middle* of a window is preserved -- only the outermost framing is
trimmed. Markers and the trim are configurable so you can adapt to a different
LK build.
"""
import argparse
import re
import sys

DEFAULT_BEGIN = b"Begin verify image"
DEFAULT_END = b"Verify success"

# Trailing log framing right before the End marker: optional CR/LF, an optional
# one-letter level prefix like "I:" / "D:" / "E:", and optional CR/LF.
_TAIL_RE = re.compile(rb"[\r\n]*(?:[A-Za-z]:)?[\r\n]*\Z")
_HEAD_RE = re.compile(rb"\A[\r\n]+")


def extract(cap, begin=DEFAULT_BEGIN, end=DEFAULT_END, raw=False):
    """Return (payload_bytes, regions) extracted from capture `cap`.

    regions is a list of (begin_off, data_start, end_off, nbytes) for reporting.
    """
    out = bytearray()
    regions = []
    pos = 0
    n = len(cap)
    while True:
        b = cap.find(begin, pos)
        if b < 0:
            break
        after = b + len(begin)
        # Skip the rest of the Begin line (":<name>\r\n"); data starts after \n.
        nl = cap.find(b"\n", after)
        if nl < 0:
            # No newline after Begin marker: fall back to just after the marker.
            data_start = after
        else:
            data_start = nl + 1
        e = cap.find(end, data_start)
        if e < 0:
            # Unterminated window: stop (incomplete capture).
            regions.append((b, data_start, -1, 0))
            break
        region = cap[data_start:e]
        if not raw:
            region = _HEAD_RE.sub(b"", region)
            region = _TAIL_RE.sub(b"", region)
        out += region
        regions.append((b, data_start, e, len(region)))
        pos = e + len(end)
    return bytes(out), regions


def cmd_extract(args):
    with open(args.cap, "rb") as fh:
        cap = fh.read()
    begin = args.begin.encode("latin1") if args.begin else DEFAULT_BEGIN
    end = args.end.encode("latin1") if args.end else DEFAULT_END
    payload, regions = extract(cap, begin, end, raw=args.raw)
    complete = [r for r in regions if r[2] >= 0]
    print(f"[parsecap] capture={len(cap)} B, windows found={len(regions)} "
          f"(complete={len(complete)}), extracted={len(payload)} B")
    for i, (b, ds, e, nb) in enumerate(regions):
        if e < 0:
            print(f"  window {i}: begin@0x{b:x} data@0x{ds:x} -> UNTERMINATED (no end marker)")
        else:
            print(f"  window {i}: begin@0x{b:x} data@0x{ds:x} end@0x{e:x} -> {nb} B")
    with open(args.out, "wb") as fh:
        fh.write(payload)
    print(f"[+] wrote {args.out} ({len(payload)} B)")
    return 0


def _build_synthetic(batches, name_seq=None):
    """Build a synthetic ttyS5 capture that frames each batch like the LK does."""
    if name_seq is None:
        name_seq = ["scp", "info", "dsp", "l1c", "cp", "ap"]
    parts = [b"LK P4DKF_LOCAL boot\r\nfastboot: download ok\r\n"]
    for i, batch in enumerate(batches):
        nm = name_seq[i % len(name_seq)]
        parts.append(b"I:verify secure image\r\n")
        parts.append(b"Begin verify image:" + nm.encode() + b"\r\n")
        parts.append(batch)                       # raw door bytes (no framing)
        parts.append(b"\r\nI:Verify success.\r\n")
        parts.append(b"USB d00d, ready\r\n")
    return b"".join(parts)


def cmd_gen_example(args):
    import random
    rnd = random.Random(29696)
    batches = [bytes(rnd.randrange(256) for _ in range(32)) for _ in range(3)]
    # Make one batch contain embedded CR/LF bytes to show mid-window robustness.
    batches.append(b"\x41\x0d\x0a\x42\x0a\x0a\x43" + bytes(range(25)))
    cap = _build_synthetic(batches)
    with open(args.gen_example, "wb") as fh:
        fh.write(cap)
    expected = b"".join(batches)
    print(f"[+] wrote synthetic capture {args.gen_example} ({len(cap)} B); "
          f"embeds {len(batches)} door batches totalling {len(expected)} B")
    return 0


def cmd_selftest(args):
    ok = True

    def check(name, cond):
        nonlocal ok
        ok = ok and cond
        print(f"  [{'OK ' if cond else 'FAIL'}] {name}")

    import random
    rnd = random.Random(1)
    batches = [bytes(rnd.randrange(256) for _ in range(32)) for _ in range(3)]
    # A batch whose bytes include CR, LF and even a stray 'I:' in the middle.
    tricky = b"\x00\x01I:\x0d\x0a\xffmiddle\x0a\x0d" + bytes(range(16))
    batches.append(tricky)
    expected = b"".join(batches)

    cap = _build_synthetic(batches)
    payload, regions = extract(cap)
    check("all windows found", len([r for r in regions if r[2] >= 0]) == len(batches))
    check("concatenated door bytes match", payload == expected)

    # Robustness: leading junk and a trailing unterminated window.
    cap2 = b"garbage\x00\x00" + cap + b"Begin verify image:tail\r\n\x99\x98"
    payload2, regions2 = extract(cap2)
    check("extra leading junk ignored", payload2 == expected)
    check("unterminated trailing window reported",
          any(r[2] < 0 for r in regions2))

    # --raw keeps the inner framing that trimming would remove.
    one = _build_synthetic([b"ABCD"])
    raw_payload, _ = extract(one, raw=True)
    trim_payload, _ = extract(one, raw=False)
    check("raw mode keeps CR/LF+prefix framing", raw_payload == b"ABCD\r\nI:")
    check("trim mode strips framing", trim_payload == b"ABCD")

    print("SELFTEST:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def main(argv=None):
    p = argparse.ArgumentParser(description="Recover door bytes from a ttyS5 console capture.")
    p.add_argument("cap", nargs="?", help="raw capture file")
    p.add_argument("--out", help="output file for extracted bytes")
    p.add_argument("--begin", default=None, help=f"begin marker (default {DEFAULT_BEGIN!r})")
    p.add_argument("--end", default=None, help=f"end marker (default {DEFAULT_END!r})")
    p.add_argument("--raw", action="store_true", help="do not trim framing between markers")
    p.add_argument("--selftest", action="store_true")
    p.add_argument("--gen-example", metavar="FILE", help="write a synthetic capture and exit")
    args = p.parse_args(argv)

    if args.selftest:
        return cmd_selftest(args)
    if args.gen_example:
        return cmd_gen_example(args)
    if not args.cap or not args.out:
        p.error("need CAP and --out (or --selftest / --gen-example FILE)")
    return cmd_extract(args)


if __name__ == "__main__":
    sys.exit(main())
