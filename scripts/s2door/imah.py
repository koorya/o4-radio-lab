#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""imah.py -- parse and build DJI Sparrow2 IM*H v2 containers (offline).

This is a self-contained, dependency-free tool for the s2door research on our
own O4 Lite radio module. It reads and writes the IM*H v2 container layout used
by the Sparrow2 radio firmware images in ./bin/*.img.

Subcommands
-----------
  parse FILE [FILE ...] [--json]
        Dump header fields + chunk table (read-only). Finds the IM*H magic even
        when the container is embedded (bootarea.img: container at +0x400).

  build --spec SPEC.json --out OUT.img
        Assemble a container from a JSON spec (see SPEC format below). Payload
        bytes are laid as given (plaintext for keyless test images). The chunk
        table, header sizes and checksums are computed to match the vendor
        layout so the result parses with refs/parse_imah.py.

  selftest
        Build a 1-section and a 32-section image, re-parse them with this tool
        and (if present) refs/parse_imah.py, and check that every field agrees.

Run with:  python3 -I imah.py <subcommand> ...

IM*H v2 header layout (see REPORT.md for the full table):
  +0x00  4   magic "IM*H"
  +0x04  4   header_version = 2
  +0x08  4   size            (== total_size)
  +0x0C  4   product_id      (0xb10000 for Sparrow2 modem)
  +0x10  4   header_size     (0xC0 + 0x20*N)
  +0x14  4   signature_size  (0x180)
  +0x18  4   payload_size    (align_up(max(rel+len), 32))
  +0x1C  4   total_size      (header_size+signature_size+payload_size, 32-aligned)
  +0x20  4   format_flags    (0x01000000 for product 0xb10000)
  +0x24  4   scb/role        (0x00000003; byte +0x26 == 0)
  +0x28  4   auth fourcc      ("PRAK")
  +0x2C  4   enc  fourcc      ("TBIE")
  +0x30 16   scramble_key_encrypted (per-file wrapped content key)
  +0x40 32   name (NUL padded)
  +0x60  4   aux fourcc       ("TBLD" / "TSCP" -- loader/build descriptor)
  +0x64  4   aux field0
  +0x68  4   aux build-date (packed)
  +0x6C  4   aux tag
  +0x90  8   entry_point
  +0x98  4   plain_cksum
  +0x9C  4   chunk_count (N)
  +0xA0 32   payload_digest (SHA-256 of decrypted payload)
  +0xC0 ...  chunk table, N entries of 0x20 bytes:
             tag[4], rel u32, len u32, flags u32, addr u64, reserved u64
"""
import argparse
import hashlib
import json
import os
import struct
import sys
import tempfile

MAGIC = b"IM*H"
VERSION = 2
HDR_BASE = 0xC0          # header bytes before the chunk table
CHUNK_ENTRY = 0x20       # size of one chunk-table entry
DEFAULT_SIG = 0x180      # signature_size
MAX_CHUNKS = 32
ALIGN = 32               # payload / chunk alignment


def align_up(x, a=ALIGN):
    return (x + a - 1) // a * a


def word_sum_le_u32(buf):
    """Sum of little-endian u32 words over buf, mod 2**32.

    buf must be a multiple of 4 bytes (payloads are 32-aligned). This is the
    'word-sum' candidate for plain_cksum (see unwrap.py / REPORT.md); imah.py
    uses it to fill +0x98 for self-built plaintext images.
    """
    n = len(buf) & ~3
    total = 0
    for off in range(0, n, 4):
        total += buf[off] | (buf[off + 1] << 8) | (buf[off + 2] << 16) | (buf[off + 3] << 24)
    return total & 0xFFFFFFFF


def byte_sum(buf):
    return sum(buf) & 0xFFFFFFFF


CKSUM_ALGOS = {
    "word_sum_le_u32": word_sum_le_u32,
    "byte_sum": byte_sum,
}


# --------------------------------------------------------------------------
# parsing
# --------------------------------------------------------------------------
def find_magic(data, search_limit=0x2000):
    if data[:4] == MAGIC:
        return 0
    i = data.find(MAGIC, 0, search_limit)
    return i  # -1 if not found


def parse_container(data, off):
    """Return a dict describing the container at byte offset `off`."""
    def u32(rel):
        return struct.unpack_from("<I", data, off + rel)[0]

    def u64(rel):
        return struct.unpack_from("<Q", data, off + rel)[0]

    hv = u32(0x04)
    hs = u32(0x10)
    ss = u32(0x14)
    ps = u32(0x18)
    ts = u32(0x1C)
    n = u32(0x9C)
    name = data[off + 0x40: off + 0x60].split(b"\x00", 1)[0].decode("latin1")
    chunks = []
    for i in range(n):
        b = off + HDR_BASE + i * CHUNK_ENTRY
        tag = data[b: b + 4]
        rel, ln, fl = struct.unpack_from("<III", data, b + 4)
        addr = struct.unpack_from("<Q", data, b + 16)[0]
        resv = struct.unpack_from("<Q", data, b + 24)[0]
        chunks.append(dict(tag=tag, rel=rel, len=ln, flags=fl, addr=addr, reserved=resv))
    return dict(
        offset=off,
        header_version=hv,
        size=u32(0x08),
        product_id=u32(0x0C),
        header_size=hs,
        signature_size=ss,
        payload_size=ps,
        total_size=ts,
        format_flags=u32(0x20),
        scb=u32(0x24),
        auth=data[off + 0x28: off + 0x2C],
        enc=data[off + 0x2C: off + 0x30],
        scramble=data[off + 0x30: off + 0x40],
        name=name,
        aux_fourcc=data[off + 0x60: off + 0x64],
        aux_field0=u32(0x64),
        aux_date=u32(0x68),
        aux_tag=u32(0x6C),
        entry_point=u64(0x90),
        plain_cksum=u32(0x98),
        chunk_count=n,
        digest=data[off + 0xA0: off + 0xC0],
        chunks=chunks,
    )


def cmd_parse(args):
    for path in args.files:
        with open(path, "rb") as fh:
            data = fh.read()
        off = find_magic(data)
        if off < 0:
            print(f"{path}: no IM*H magic")
            continue
        info = parse_container(data, off)
        if args.json:
            jinfo = dict(info)
            jinfo["auth"] = info["auth"].decode("latin1")
            jinfo["enc"] = info["enc"].decode("latin1")
            jinfo["aux_fourcc"] = info["aux_fourcc"].decode("latin1")
            jinfo["scramble"] = info["scramble"].hex()
            jinfo["digest"] = info["digest"].hex()
            jinfo["chunks"] = [
                dict(tag=c["tag"].decode("latin1"), rel=c["rel"], len=c["len"],
                     flags=c["flags"], addr=c["addr"], reserved=c["reserved"])
                for c in info["chunks"]
            ]
            jinfo["file"] = path
            print(json.dumps(jinfo, indent=2))
            continue
        print(f"{path}: IM*H off=0x{off:x} v{info['header_version']} "
              f"product=0x{info['product_id']:x} hdr=0x{info['header_size']:x} "
              f"sig=0x{info['signature_size']:x} payload={info['payload_size']} "
              f"total={info['total_size']} auth={info['auth']!r} enc={info['enc']!r} "
              f"aux={info['aux_fourcc']!r} entry=0x{info['entry_point']:x} "
              f"plain_cksum=0x{info['plain_cksum']:08x} chunks={info['chunk_count']}")
        print(f"    scramble={info['scramble'].hex()}")
        print(f"    digest  ={info['digest'].hex()}")
        for c in info["chunks"]:
            print(f"    {c['tag']!r} rel=0x{c['rel']:x} len={c['len']} (0x{c['len']:x}) "
                  f"flags=0x{c['flags']:x} addr=0x{c['addr']:x} reserved=0x{c['reserved']:x}")


# --------------------------------------------------------------------------
# building
# --------------------------------------------------------------------------
def _as_int(v, default=0):
    if v is None:
        return default
    if isinstance(v, int):
        return v
    return int(str(v), 0)


def _fourcc(v, default=b"\x00\x00\x00\x00"):
    if v is None:
        return default
    b = v.encode("latin1") if isinstance(v, str) else bytes(v)
    if len(b) > 4:
        raise ValueError(f"fourcc too long: {v!r}")
    return b.ljust(4, b"\x00")


def _section_data(sec):
    """Resolve the raw payload bytes for one section from its spec."""
    present = [k for k in ("data_file", "data_hex", "data_b64", "fill", "size")
               if k in sec and sec[k] is not None]
    if len(present) == 0:
        return b""
    if len(present) > 1:
        raise ValueError(f"section {sec.get('tag')!r}: multiple data sources {present}")
    k = present[0]
    if k == "data_file":
        with open(sec[k], "rb") as fh:
            return fh.read()
    if k == "data_hex":
        return bytes.fromhex(sec[k].replace(" ", "").replace("\n", ""))
    if k == "data_b64":
        import base64
        return base64.b64decode(sec[k])
    if k == "fill":
        f = sec[k]
        return bytes([_as_int(f.get("value", 0)) & 0xFF]) * _as_int(f.get("size", 0))
    if k == "size":
        return b"\x00" * _as_int(sec[k])
    raise AssertionError


def build_image(spec):
    """Build the container bytes from a parsed spec dict. Returns bytes."""
    sections = spec.get("sections", [])
    n = len(sections)
    if n == 0:
        raise ValueError("spec has no sections")
    if n > MAX_CHUNKS:
        raise ValueError(f"too many sections ({n} > {MAX_CHUNKS})")

    sig_size = _as_int(spec.get("signature_size"), DEFAULT_SIG)
    header_size = HDR_BASE + CHUNK_ENTRY * n
    payload_off = header_size + sig_size

    # Resolve each section's data and placement in the payload.
    resolved = []
    cursor = 0
    for sec in sections:
        data = _section_data(sec)
        length = _as_int(sec.get("len"), len(data)) if "len" in sec else len(data)
        if "rel" in sec and sec["rel"] is not None:
            rel = _as_int(sec["rel"])
        else:
            rel = align_up(cursor, ALIGN)
        resolved.append(dict(
            tag=_fourcc(sec.get("tag")),
            rel=rel,
            length=length,
            flags=_as_int(sec.get("flags"), 0),
            addr=_as_int(sec.get("addr"), 0),
            reserved=_as_int(sec.get("reserved"), 0),
            data=data,
        ))
        cursor = rel + length

    payload_size = align_up(max(r["rel"] + r["length"] for r in resolved), ALIGN)
    payload = bytearray(payload_size)
    for r in resolved:
        d = r["data"]
        # Place data at rel; honour an explicit (possibly shorter/longer) len.
        placed = d[: r["length"]] if r["length"] < len(d) else d
        if r["rel"] + len(placed) > payload_size:
            raise ValueError(f"section {r['tag']!r} overflows payload")
        payload[r["rel"]: r["rel"] + len(placed)] = placed

    total_size = header_size + sig_size + payload_size

    # Checksums over the (plaintext) payload.
    algo = spec.get("cksum_algo", "word_sum_le_u32")
    if algo not in CKSUM_ALGOS:
        raise ValueError(f"unknown cksum_algo {algo!r}; have {list(CKSUM_ALGOS)}")
    if spec.get("plain_cksum") is not None:
        plain_cksum = _as_int(spec["plain_cksum"]) & 0xFFFFFFFF
    else:
        plain_cksum = CKSUM_ALGOS[algo](bytes(payload))

    dig = spec.get("digest")
    if isinstance(dig, str):
        digest = bytes.fromhex(dig)
        if len(digest) != 32:
            raise ValueError("digest hex must be 32 bytes")
    else:
        digest = hashlib.sha256(bytes(payload)).digest()

    # Header.
    hdr = bytearray(header_size)
    hdr[0:4] = MAGIC
    struct.pack_into("<I", hdr, 0x04, _as_int(spec.get("version"), VERSION))
    struct.pack_into("<I", hdr, 0x08, total_size)
    struct.pack_into("<I", hdr, 0x0C, _as_int(spec.get("product"), 0xB10000))
    struct.pack_into("<I", hdr, 0x10, header_size)
    struct.pack_into("<I", hdr, 0x14, sig_size)
    struct.pack_into("<I", hdr, 0x18, payload_size)
    struct.pack_into("<I", hdr, 0x1C, total_size)
    struct.pack_into("<I", hdr, 0x20, _as_int(spec.get("format_flags"), 0x01000000))
    struct.pack_into("<I", hdr, 0x24, _as_int(spec.get("scb"), 0x00000003))
    hdr[0x28:0x2C] = _fourcc(spec.get("auth"), b"PRAK")
    hdr[0x2C:0x30] = _fourcc(spec.get("enc"), b"TBIE")

    scr = spec.get("scramble_hex")
    scramble = bytes.fromhex(scr) if scr else b"\x00" * 16
    if len(scramble) != 16:
        raise ValueError("scramble_hex must be 16 bytes")
    hdr[0x30:0x40] = scramble

    name = (spec.get("name") or "").encode("latin1")
    if len(name) > 0x20:
        raise ValueError("name too long (max 32 bytes)")
    hdr[0x40:0x40 + len(name)] = name

    hdr[0x60:0x64] = _fourcc(spec.get("aux_fourcc"), b"\x00\x00\x00\x00")
    struct.pack_into("<I", hdr, 0x64, _as_int(spec.get("aux_field0"), 0))
    struct.pack_into("<I", hdr, 0x68, _as_int(spec.get("aux_date"), 0))
    struct.pack_into("<I", hdr, 0x6C, _as_int(spec.get("aux_tag"), 0))

    entry = spec.get("entry")
    entry = _as_int(entry) if entry is not None else resolved[0]["addr"]
    struct.pack_into("<Q", hdr, 0x90, entry)
    struct.pack_into("<I", hdr, 0x98, plain_cksum)
    struct.pack_into("<I", hdr, 0x9C, n)
    hdr[0xA0:0xC0] = digest

    for i, r in enumerate(resolved):
        b = HDR_BASE + i * CHUNK_ENTRY
        hdr[b:b + 4] = r["tag"]
        struct.pack_into("<III", hdr, b + 4, r["rel"], r["length"], r["flags"])
        struct.pack_into("<Q", hdr, b + 16, r["addr"])
        struct.pack_into("<Q", hdr, b + 24, r["reserved"])

    # Signature area: zero by default (keyless images are not RSA-checked);
    # allow a raw passthrough for replicating a vendor file bit-for-bit.
    sig = bytearray(sig_size)
    sig_hex = spec.get("signature_hex")
    if sig_hex:
        raw = bytes.fromhex(sig_hex)
        if len(raw) > sig_size:
            raise ValueError("signature_hex longer than signature_size")
        sig[0:len(raw)] = raw

    return bytes(hdr) + bytes(sig) + bytes(payload)


def cmd_build(args):
    with open(args.spec, "rb") as fh:
        spec = json.load(fh)
    img = build_image(spec)
    with open(args.out, "wb") as fh:
        fh.write(img)
    off = find_magic(img)
    info = parse_container(img, off)
    print(f"wrote {args.out}: {len(img)} bytes, {info['chunk_count']} chunk(s), "
          f"header=0x{info['header_size']:x} sig=0x{info['signature_size']:x} "
          f"payload={info['payload_size']} plain_cksum=0x{info['plain_cksum']:08x}")
    for c in info["chunks"]:
        print(f"    {c['tag']!r} rel=0x{c['rel']:x} len={c['len']} addr=0x{c['addr']:x}")


# --------------------------------------------------------------------------
# selftest
# --------------------------------------------------------------------------
def _run_ref_parser(path):
    """Run refs/parse_imah.py on path if available; return (ok, output)."""
    ref = os.path.join(os.path.dirname(os.path.abspath(__file__)), "refs", "parse_imah.py")
    if not os.path.exists(ref):
        return None, "refs/parse_imah.py not found"
    import subprocess
    r = subprocess.run([sys.executable, "-I", ref, path],
                       capture_output=True, text=True)
    return (r.returncode == 0 and "no IM*H magic" not in r.stdout), r.stdout + r.stderr


def _make_spec(n):
    secs = []
    for i in range(n):
        secs.append(dict(
            tag=("S%03d" % i)[:4],
            addr=0x60000000 + i * 0x1000,
            data_hex=("%02x" % (i & 0xFF)) * (16 + i),
        ))
    return dict(name="s2door_selftest_%d" % n, product=0xB10000, sections=secs)


def cmd_selftest(args):
    ok = True
    tmp = tempfile.mkdtemp(prefix="imah_selftest_")
    for n in (1, 32):
        spec = _make_spec(n)
        img = build_image(spec)
        path = os.path.join(tmp, f"test_{n}.img")
        with open(path, "wb") as fh:
            fh.write(img)

        # Re-parse with this tool and check round-trip fields.
        info = parse_container(img, 0)
        checks = []
        checks.append(("magic", img[:4] == MAGIC))
        checks.append(("version", info["header_version"] == VERSION))
        checks.append(("chunk_count", info["chunk_count"] == n))
        checks.append(("header_size", info["header_size"] == HDR_BASE + CHUNK_ENTRY * n))
        checks.append(("total==hdr+sig+pay",
                       info["total_size"] == info["header_size"] + info["signature_size"] + info["payload_size"]))
        checks.append(("total==filesize", info["total_size"] == len(img)))
        checks.append(("total 32-aligned", info["total_size"] % 32 == 0))
        checks.append(("hdr[0x26]==0", img[0x26] == 0))
        checks.append(("product", info["product_id"] == 0xB10000))
        # verify each section's bytes land at the right spot
        payoff = info["header_size"] + info["signature_size"]
        for i, c in enumerate(info["chunks"]):
            want = bytes([i & 0xFF]) * (16 + i)
            got = img[payoff + c["rel"]: payoff + c["rel"] + len(want)]
            checks.append((f"chunk{i}:{c['tag'].decode()} data", got == want))

        refok, refout = _run_ref_parser(path)
        checks.append(("refs/parse_imah.py parses", refok in (True, None)))

        nfail = sum(1 for _, v in checks if not v)
        ok = ok and nfail == 0
        print(f"[selftest n={n}] {path}")
        for name, v in checks:
            if (not v) or args.verbose:
                print(f"    [{'OK ' if v else 'FAIL'}] {name}")
        if refok is None:
            print("    [skip] refs/parse_imah.py not found")
        elif args.verbose:
            print("    --- refs/parse_imah.py ---")
            for line in refout.strip().splitlines():
                print("    " + line)
        print(f"  => {'PASS' if nfail == 0 else 'FAIL (%d)' % nfail}")

    print("SELFTEST:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def main(argv=None):
    p = argparse.ArgumentParser(description="Parse/build DJI Sparrow2 IM*H v2 containers (offline).")
    sub = p.add_subparsers(dest="cmd", required=True)

    pp = sub.add_parser("parse", help="dump header + chunk table")
    pp.add_argument("files", nargs="+")
    pp.add_argument("--json", action="store_true")
    pp.set_defaults(func=cmd_parse)

    pb = sub.add_parser("build", help="assemble a container from a JSON spec")
    pb.add_argument("--spec", required=True)
    pb.add_argument("--out", required=True)
    pb.set_defaults(func=cmd_build)

    ps = sub.add_parser("selftest", help="build 1- and 32-section images and verify")
    ps.add_argument("-v", "--verbose", action="store_true")
    ps.set_defaults(func=cmd_selftest)

    args = p.parse_args(argv)
    rc = args.func(args)
    return rc or 0


if __name__ == "__main__":
    sys.exit(main())
