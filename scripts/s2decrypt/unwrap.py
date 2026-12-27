#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""unwrap.py -- offline decryption of Sparrow2 IM*H TBIE containers.

Our own O4 Lite radio module (build 29696). All of this is offline: the KEK is
read from a file we captured from our own module on the bench; this tool never
touches the device or the network.

Scheme (refs/sparrow2-container-encryption.md):
  1. content_key = AES-128-ECB-Decrypt(K_fourcc, header[+0x30 .. +0x40])
     K_fourcc is picked by the enc fourcc at header+0x2C (TBIE/TKIE/FCIE).
  2. payload lives at  header_size + signature_size,  payload_size bytes.
     Decrypt with AES-128-CTR: 12 zero bytes of nonce + 32-bit big-endian
     counter starting at 0, a single cipher stream over the whole payload.
  3. Verify: plain_cksum (header+0x98) and SHA-256 payload_digest (header+0xA0)
     over the decrypted payload.

Usage:
  python3 -I unwrap.py --kek-file KEK.bin --in X.img --outdir plain/ [--json summary.json]
                       [--offset 0x400] [--key-index N]
  python3 -I unwrap.py --selftest        # NIST AES vectors + CTR coverage + round-trip
  python3 -I unwrap.py --struct bin/*.img # structural dump, no key

KEK.bin is 48 bytes = 3 x 16 bytes: TBIE, TKIE, FCIE in that order (TBIE first).
"""
import argparse
import hashlib
import json
import os
import struct
import sys
import zlib

# ==========================================================================
# AES-128 backend.  A correct, dependency-free pure-Python implementation is
# always available; if a fast C library is importable we use it for speed.
# Either way the active backend is checked against NIST vectors by --selftest.
# ==========================================================================

_SBOX = bytes.fromhex(
    "637c777bf26b6fc53001672bfed7ab76ca82c97dfa5947f0add4a2af9ca472c0"
    "b7fd9326363ff7cc34a5e5f171d8311504c723c31896059a071280e2eb27b275"
    "09832c1a1b6e5aa0523bd6b329e32f8453d100ed20fcb15b6acbbe394a4c58cf"
    "d0efaafb434d338545f9027f503c9fa851a3408f929d38f5bcb6da2110fff3d2"
    "cd0c13ec5f974417c4a77e3d645d197360814fdc222a908846eeb814de5e0bdb"
    "e0323a0a4906245cc2d3ac629195e479e7c8376d8dd54ea96c56f4ea657aae08"
    "ba78252e1ca6b4c6e8dd741f4bbd8b8a703eb5664803f60e613557b986c11d9e"
    "e1f8981169d98e949b1e87e9ce5528df8ca1890dbfe6426841992d0fb054bb16"
)
_INV_SBOX = bytearray(256)
for _i, _v in enumerate(_SBOX):
    _INV_SBOX[_v] = _i
_INV_SBOX = bytes(_INV_SBOX)

_RCON = [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1B, 0x36]


def _xtime(a):
    a <<= 1
    if a & 0x100:
        a ^= 0x11B
    return a & 0xFF


def _mul(a, b):
    r = 0
    for _ in range(8):
        if b & 1:
            r ^= a
        b >>= 1
        a = _xtime(a)
    return r


class _AES128Py:
    def __init__(self, key):
        if len(key) != 16:
            raise ValueError("AES-128 key must be 16 bytes")
        self.rk = self._expand(key)

    @staticmethod
    def _expand(key):
        w = [list(key[i:i + 4]) for i in range(0, 16, 4)]
        for i in range(4, 44):
            t = list(w[i - 1])
            if i % 4 == 0:
                t = t[1:] + t[:1]                     # RotWord
                t = [_SBOX[b] for b in t]             # SubWord
                t[0] ^= _RCON[i // 4 - 1]
            w.append([w[i - 4][j] ^ t[j] for j in range(4)])
        # Round keys as 16-byte blocks (column-major state layout).
        rk = []
        for r in range(11):
            blk = []
            for c in range(4):
                blk.extend(w[r * 4 + c])
            rk.append(blk)
        return rk

    @staticmethod
    def _add_rk(s, rk):
        for i in range(16):
            s[i] ^= rk[i]

    def encrypt_block(self, block):
        s = list(block)
        self._add_rk(s, self.rk[0])
        for rnd in range(1, 10):
            s = [_SBOX[b] for b in s]
            s = self._shift_rows(s)
            s = self._mix_columns(s)
            self._add_rk(s, self.rk[rnd])
        s = [_SBOX[b] for b in s]
        s = self._shift_rows(s)
        self._add_rk(s, self.rk[10])
        return bytes(s)

    def decrypt_block(self, block):
        s = list(block)
        self._add_rk(s, self.rk[10])
        for rnd in range(9, 0, -1):
            s = self._inv_shift_rows(s)
            s = [_INV_SBOX[b] for b in s]
            self._add_rk(s, self.rk[rnd])
            s = self._inv_mix_columns(s)
        s = self._inv_shift_rows(s)
        s = [_INV_SBOX[b] for b in s]
        self._add_rk(s, self.rk[0])
        return bytes(s)

    # State is column-major: byte index = col*4 + row.
    @staticmethod
    def _shift_rows(s):
        o = [0] * 16
        for r in range(4):
            for c in range(4):
                o[c * 4 + r] = s[((c + r) % 4) * 4 + r]
        return o

    @staticmethod
    def _inv_shift_rows(s):
        o = [0] * 16
        for r in range(4):
            for c in range(4):
                o[c * 4 + r] = s[((c - r) % 4) * 4 + r]
        return o

    @staticmethod
    def _mix_columns(s):
        o = [0] * 16
        for c in range(4):
            col = s[c * 4:c * 4 + 4]
            o[c * 4 + 0] = _mul(col[0], 2) ^ _mul(col[1], 3) ^ col[2] ^ col[3]
            o[c * 4 + 1] = col[0] ^ _mul(col[1], 2) ^ _mul(col[2], 3) ^ col[3]
            o[c * 4 + 2] = col[0] ^ col[1] ^ _mul(col[2], 2) ^ _mul(col[3], 3)
            o[c * 4 + 3] = _mul(col[0], 3) ^ col[1] ^ col[2] ^ _mul(col[3], 2)
        return o

    @staticmethod
    def _inv_mix_columns(s):
        o = [0] * 16
        for c in range(4):
            col = s[c * 4:c * 4 + 4]
            o[c * 4 + 0] = _mul(col[0], 14) ^ _mul(col[1], 11) ^ _mul(col[2], 13) ^ _mul(col[3], 9)
            o[c * 4 + 1] = _mul(col[0], 9) ^ _mul(col[1], 14) ^ _mul(col[2], 11) ^ _mul(col[3], 13)
            o[c * 4 + 2] = _mul(col[0], 13) ^ _mul(col[1], 9) ^ _mul(col[2], 14) ^ _mul(col[3], 11)
            o[c * 4 + 3] = _mul(col[0], 11) ^ _mul(col[1], 13) ^ _mul(col[2], 9) ^ _mul(col[3], 14)
        return o


# Optional fast backends (used only if importable; checked by selftest).
def _make_backend():
    try:
        from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

        class _Fast:
            name = "cryptography"

            def __init__(self, key):
                self._alg = algorithms.AES(key)

            def encrypt_block(self, b):
                e = Cipher(self._alg, modes.ECB()).encryptor()
                return e.update(bytes(b)) + e.finalize()

            def decrypt_block(self, b):
                d = Cipher(self._alg, modes.ECB()).decryptor()
                return d.update(bytes(b)) + d.finalize()

            def ecb_encrypt(self, data):
                e = Cipher(self._alg, modes.ECB()).encryptor()
                return e.update(bytes(data)) + e.finalize()

        return _Fast
    except Exception:
        pass
    try:
        from Cryptodome.Cipher import AES as _CDAES

        class _Fast:
            name = "Cryptodome"

            def __init__(self, key):
                self._key = bytes(key)

            def encrypt_block(self, b):
                return _CDAES.new(self._key, _CDAES.MODE_ECB).encrypt(bytes(b))

            def decrypt_block(self, b):
                return _CDAES.new(self._key, _CDAES.MODE_ECB).decrypt(bytes(b))

            def ecb_encrypt(self, data):
                return _CDAES.new(self._key, _CDAES.MODE_ECB).encrypt(bytes(data))

        return _Fast
    except Exception:
        pass
    return None


_FAST = _make_backend()


class AES128:
    """Uniform AES-128 ECB interface over the active backend."""

    backend = _FAST.name if _FAST is not None else "pure-python"

    def __init__(self, key):
        if _FAST is not None:
            self._impl = _FAST(key)
            AES128.backend = _FAST.name
        else:
            self._impl = _AES128Py(key)
            AES128.backend = "pure-python"

    def encrypt_block(self, block):
        return self._impl.encrypt_block(block)

    def decrypt_block(self, block):
        return self._impl.decrypt_block(block)

    def ecb_encrypt(self, data):
        if hasattr(self._impl, "ecb_encrypt"):
            return self._impl.ecb_encrypt(data)
        return b"".join(self.encrypt_block(data[i:i + 16]) for i in range(0, len(data), 16))


def ctr_keystream(cipher, nbytes):
    """Keystream for 12-byte zero nonce + 32-bit BE counter starting at 0.

    Returns at least nbytes bytes. A single counter stream is generated; the
    counter covers blocks 0..ceil(nbytes/16)-1, i.e. the whole payload.
    """
    nblocks = (nbytes + 15) // 16
    nonce = b"\x00" * 12
    ks = bytearray()
    for ctr in range(nblocks):
        ks += cipher.encrypt_block(nonce + struct.pack(">I", ctr))
    return bytes(ks)


def ctr_decrypt(cipher, data):
    ks = ctr_keystream(cipher, len(data))
    return bytes(a ^ b for a, b in zip(data, ks))


# ==========================================================================
# container handling
# ==========================================================================
MAGIC = b"IM*H"
FOURCC_INDEX = {b"TBIE": 0, b"TKIE": 1, b"FCIE": 2}


def find_magic(data, limit=0x2000):
    if data[:4] == MAGIC:
        return 0
    return data.find(MAGIC, 0, limit)


def parse_header(data, off):
    u32 = lambda r: struct.unpack_from("<I", data, off + r)[0]
    u64 = lambda r: struct.unpack_from("<Q", data, off + r)[0]
    n = u32(0x9C)
    chunks = []
    for i in range(n):
        b = off + 0xC0 + i * 0x20
        chunks.append(dict(
            tag=data[b:b + 4],
            rel=struct.unpack_from("<I", data, b + 4)[0],
            len=struct.unpack_from("<I", data, b + 8)[0],
            flags=struct.unpack_from("<I", data, b + 12)[0],
            addr=struct.unpack_from("<Q", data, b + 16)[0],
        ))
    return dict(
        offset=off,
        header_size=u32(0x10),
        signature_size=u32(0x14),
        payload_size=u32(0x18),
        total_size=u32(0x1C),
        product_id=u32(0x0C),
        auth=data[off + 0x28:off + 0x2C],
        enc=data[off + 0x2C:off + 0x30],
        scramble=data[off + 0x30:off + 0x40],
        name=data[off + 0x40:off + 0x60].split(b"\x00", 1)[0].decode("latin1"),
        aux_fourcc=data[off + 0x60:off + 0x64],
        entry=u64(0x90),
        plain_cksum=u32(0x98),
        chunk_count=n,
        digest=data[off + 0xA0:off + 0xC0],
        chunks=chunks,
    )


def cksum_candidates(payload, chunks):
    """Return {name: value} for the plain_cksum algorithms we test."""
    n4 = len(payload) & ~3
    le = 0
    be = 0
    for o in range(0, n4, 4):
        le = (le + struct.unpack_from("<I", payload, o)[0]) & 0xFFFFFFFF
        be = (be + struct.unpack_from(">I", payload, o)[0]) & 0xFFFFFFFF
    cat = b"".join(payload[c["rel"]:c["rel"] + c["len"]] for c in chunks)
    nc4 = len(cat) & ~3
    cle = 0
    for o in range(0, nc4, 4):
        cle = (cle + struct.unpack_from("<I", cat, o)[0]) & 0xFFFFFFFF
    return {
        "word_sum_le_u32(payload)": le,
        "word_sum_be_u32(payload)": be,
        "byte_sum(payload)": sum(payload) & 0xFFFFFFFF,
        "crc32(payload)": zlib.crc32(payload) & 0xFFFFFFFF,
        "word_sum_le_u32(chunks)": cle,
    }


def digest_candidates(payload, chunks):
    last = max((c["rel"] + c["len"] for c in chunks), default=0)
    cat = b"".join(payload[c["rel"]:c["rel"] + c["len"]] for c in chunks)
    return {
        "sha256(payload)": hashlib.sha256(payload).digest(),
        "sha256(payload[:last_chunk_end])": hashlib.sha256(payload[:last]).digest(),
        "sha256(concat_chunks)": hashlib.sha256(cat).digest(),
    }


def load_kek(path):
    with open(path, "rb") as fh:
        kek = fh.read()
    if len(kek) != 48:
        raise SystemExit(f"KEK file must be 48 bytes (3x16: TBIE,TKIE,FCIE); got {len(kek)}")
    return [kek[0:16], kek[16:32], kek[32:48]]


def unwrap_container(data, off, keys, key_index=None):
    """Decrypt one container. Returns (header_info, plaintext_payload, result)."""
    h = parse_header(data, off)
    if key_index is None:
        key_index = FOURCC_INDEX.get(h["enc"], 0)
    K = keys[key_index]

    cipher_kek = AES128(K)
    content_key = cipher_kek.decrypt_block(h["scramble"])
    cipher = AES128(content_key)

    pstart = off + h["header_size"] + h["signature_size"]
    enc_payload = data[pstart:pstart + h["payload_size"]]
    if len(enc_payload) != h["payload_size"]:
        raise SystemExit(f"payload truncated: have {len(enc_payload)}, need {h['payload_size']}")
    plain = ctr_decrypt(cipher, enc_payload)

    cks = cksum_candidates(plain, h["chunks"])
    cks_match = [name for name, v in cks.items() if v == h["plain_cksum"]]
    digs = digest_candidates(plain, h["chunks"])
    dig_match = [name for name, v in digs.items() if v == h["digest"]]

    result = dict(
        enc=h["enc"].decode("latin1"),
        key_index=key_index,
        content_key=content_key.hex(),
        stored_plain_cksum="0x%08x" % h["plain_cksum"],
        plain_cksum_candidates={k: "0x%08x" % v for k, v in cks.items()},
        plain_cksum_match=cks_match,
        stored_digest=h["digest"].hex(),
        digest_candidates={k: v.hex() for k, v in digs.items()},
        digest_match=dig_match,
        verified=bool(cks_match) and bool(dig_match),
    )
    return h, plain, result


def cmd_unwrap(args):
    with open(args.infile, "rb") as fh:
        data = fh.read()
    off = args.offset if args.offset is not None else find_magic(data)
    if off < 0:
        raise SystemExit(f"{args.infile}: no IM*H magic found")
    if data[off:off + 4] != MAGIC:
        raise SystemExit(f"{args.infile}: no IM*H magic at offset 0x{off:x}")

    keys = load_kek(args.kek_file)
    h, plain, result = unwrap_container(data, off, keys, args.key_index)

    os.makedirs(args.outdir, exist_ok=True)
    stem = h["name"] or os.path.splitext(os.path.basename(args.infile))[0]
    chunk_files = []
    for c in h["chunks"]:
        tag = c["tag"].rstrip(b"\x00").decode("latin1") or "CHUNK"
        fn = os.path.join(args.outdir, f"{stem}_{tag}.bin")
        with open(fn, "wb") as fh:
            fh.write(plain[c["rel"]:c["rel"] + c["len"]])
        chunk_files.append(dict(tag=tag, file=fn, len=c["len"], addr="0x%x" % c["addr"]))
    # Also drop the whole decrypted payload for convenience.
    payload_file = os.path.join(args.outdir, f"{stem}_payload.bin")
    with open(payload_file, "wb") as fh:
        fh.write(plain)

    summary = dict(
        input=args.infile,
        container_offset="0x%x" % off,
        aes_backend=AES128.backend,
        name=h["name"],
        enc=result["enc"],
        key_index=result["key_index"],
        header_size="0x%x" % h["header_size"],
        signature_size="0x%x" % h["signature_size"],
        payload_size=h["payload_size"],
        chunk_count=h["chunk_count"],
        chunks=chunk_files,
        payload_file=payload_file,
        plain_cksum=result["stored_plain_cksum"],
        plain_cksum_match=result["plain_cksum_match"],
        plain_cksum_candidates=result["plain_cksum_candidates"],
        digest=result["stored_digest"],
        digest_match=result["digest_match"],
        verified=result["verified"],
    )
    print(json.dumps(summary, indent=2))
    if args.json:
        with open(args.json, "w") as fh:
            json.dump(summary, fh, indent=2)
        print(f"[+] wrote {args.json}")
    if result["verified"]:
        print(f"[+] VERIFIED: plain_cksum via {result['plain_cksum_match']}, "
              f"digest via {result['digest_match']}")
    else:
        print("[!] NOT verified with this KEK (wrong key, wrong offset, or "
              "cksum/digest algorithm not among candidates). See candidates above.")
    return 0


def cmd_struct(args):
    """Structural dump of containers without a key."""
    rows = []
    for path in args.files:
        with open(path, "rb") as fh:
            data = fh.read()
        off = find_magic(data)
        if off < 0:
            print(f"{path}: no IM*H magic")
            continue
        h = parse_header(data, off)
        print(f"{path}: off=0x{off:x} product=0x{h['product_id']:x} enc={h['enc']!r} "
              f"aux={h['aux_fourcc']!r} hdr=0x{h['header_size']:x} sig=0x{h['signature_size']:x} "
              f"payload={h['payload_size']} total={h['total_size']} "
              f"plain_cksum=0x{h['plain_cksum']:08x} digest={h['digest'][:8].hex()}.. "
              f"chunks={h['chunk_count']}")
        for c in h["chunks"]:
            tag = c["tag"].rstrip(b"\x00").decode("latin1")
            print(f"    {tag:5s} rel=0x{c['rel']:<7x} len={c['len']:>8} (0x{c['len']:x}) addr=0x{c['addr']:x}")
            rows.append((os.path.basename(path), tag, c["rel"], c["len"], c["addr"]))
    return 0


# ==========================================================================
# selftest -- NIST vectors, CTR coverage, and an end-to-end round-trip.
# ==========================================================================
def cmd_selftest(args):
    ok = True

    def check(name, cond):
        nonlocal ok
        ok = ok and cond
        print(f"  [{'OK ' if cond else 'FAIL'}] {name}")

    print(f"AES backend in use: {AES128.backend}")

    # --- FIPS-197 single-block AES-128 (Appendix C.1) ---
    k = bytes.fromhex("000102030405060708090a0b0c0d0e0f")
    pt = bytes.fromhex("00112233445566778899aabbccddeeff")
    ct = bytes.fromhex("69c4e0d86a7b0430d8cdb78070b4c55a")
    a = AES128(k)
    check("FIPS-197 ECB encrypt block", a.encrypt_block(pt) == ct)
    check("FIPS-197 ECB decrypt block", a.decrypt_block(ct) == pt)

    # --- NIST SP800-38A F.1 ECB-AES128 (first block) ---
    k2 = bytes.fromhex("2b7e151628aed2a6abf7158809cf4f3c")
    p2 = bytes.fromhex("6bc1bee22e409f96e93d7e117393172a")
    c2 = bytes.fromhex("3ad77bb40d7a3660a89ecaf32466ef97")
    a2 = AES128(k2)
    check("SP800-38A ECB encrypt", a2.encrypt_block(p2) == c2)
    check("SP800-38A ECB decrypt", a2.decrypt_block(c2) == p2)

    # --- NIST SP800-38A F.5 CTR-AES128 (counter f0f1..ff) ---
    # Our device uses a zero-nonce counter, but the keystream math is the same
    # cipher primitive; verify the primitive with NIST's counter values.
    ctr_blocks = [
        ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", "6bc1bee22e409f96e93d7e117393172a", "874d6191b620e3261bef6864990db6ce"),
        ("f0f1f2f3f4f5f6f7f8f9fafbfcfdff00", "ae2d8a571e03ac9c9eb76fac45af8e51", "9806f66b7970fdff8617187bb9fffdff"),
        ("f0f1f2f3f4f5f6f7f8f9fafbfcfdff01", "30c81c46a35ce411e5fbc1191a0a52ef", "5ae4df3edbd5d35e5b4f09020db03eab"),
        ("f0f1f2f3f4f5f6f7f8f9fafbfcfdff02", "f69f2445df4f9b17ad2b417be66c3710", "1e031dda2fbe03d1792170a0f3009cee"),
    ]
    all_ctr = True
    for ctrblk, ptb, ctb in ctr_blocks:
        ks = a2.encrypt_block(bytes.fromhex(ctrblk))
        got = bytes(x ^ y for x, y in zip(ks, bytes.fromhex(ptb)))
        all_ctr = all_ctr and (got == bytes.fromhex(ctb))
    check("SP800-38A CTR-AES128 (4 blocks)", all_ctr)

    # --- device CTR convention: zero nonce + BE counter from 0 ---
    cipher = AES128(k2)
    ks0 = cipher.encrypt_block(b"\x00" * 12 + struct.pack(">I", 0))
    ks1 = cipher.encrypt_block(b"\x00" * 12 + struct.pack(">I", 1))
    stream = ctr_keystream(cipher, 20)
    check("CTR zero-nonce block0 matches", stream[0:16] == ks0)
    check("CTR zero-nonce block1 matches", stream[16:32][: len(stream) - 16] == ks1[: len(stream) - 16])

    # --- CTR stream coverage: whole payload is covered, correct #blocks ---
    for ps in (1, 15, 16, 17, 255, 256, 352384, 645536):
        ks = ctr_keystream(cipher, ps)
        cov = len(ks) >= ps and len(ks) == ((ps + 15) // 16) * 16
        if not cov:
            check(f"CTR coverage payload_size={ps}", False)
            break
    else:
        check("CTR coverage (payload fully covered for all sizes)", True)

    # --- end-to-end round-trip through the real unwrap path ---
    # Build a synthetic TBIE container: pick a content key, encrypt a plaintext
    # payload with our CTR convention, wrap the content key with a KEK via
    # AES-128-ECB-ENCRYPT (so ECB-DECRYPT in unwrap recovers it), fill the
    # header, then run unwrap_container and confirm both checks pass.
    kek_tbie = bytes.fromhex("00112233445566778899aabbccddeeff")
    content_key = bytes.fromhex("0f0e0d0c0b0a09080706050403020100")
    scramble = AES128(kek_tbie).encrypt_block(content_key)  # ECB-Enc so Dec recovers key

    import random
    rnd = random.Random(29696)
    chunks = [("BLLK", 0x0, 400), ("CP2\x00", 0x1a0, 120)]  # rel, len
    payload_size = (((0x1a0 + 120) + 31) // 32) * 32
    plain = bytearray(payload_size)
    for _tag, rel, ln in chunks:
        plain[rel:rel + ln] = bytes(rnd.randrange(256) for _ in range(ln))
    plain = bytes(plain)

    # checksums over plaintext payload (word-sum LE u32 + SHA-256 full payload)
    le = 0
    for o in range(0, len(plain) & ~3, 4):
        le = (le + struct.unpack_from("<I", plain, o)[0]) & 0xFFFFFFFF
    dig = hashlib.sha256(plain).digest()

    enc_payload = ctr_decrypt(AES128(content_key), plain)  # CTR is its own inverse
    hdr_n = len(chunks)
    header_size = 0xC0 + 0x20 * hdr_n
    sig_size = 0x180
    hdr = bytearray(header_size)
    hdr[0:4] = MAGIC
    struct.pack_into("<I", hdr, 0x04, 2)
    total = header_size + sig_size + payload_size
    struct.pack_into("<I", hdr, 0x08, total)
    struct.pack_into("<I", hdr, 0x0C, 0xB10000)
    struct.pack_into("<I", hdr, 0x10, header_size)
    struct.pack_into("<I", hdr, 0x14, sig_size)
    struct.pack_into("<I", hdr, 0x18, payload_size)
    struct.pack_into("<I", hdr, 0x1C, total)
    hdr[0x28:0x2C] = b"PRAK"
    hdr[0x2C:0x30] = b"TBIE"
    hdr[0x30:0x40] = scramble
    hdr[0x40:0x42] = b"rt"
    struct.pack_into("<I", hdr, 0x98, le)
    struct.pack_into("<I", hdr, 0x9C, hdr_n)
    hdr[0xA0:0xC0] = dig
    for i, (tag, rel, ln) in enumerate(chunks):
        b = 0xC0 + i * 0x20
        hdr[b:b + 4] = tag.encode("latin1").ljust(4, b"\x00")
        struct.pack_into("<III", hdr, b + 4, rel, ln, 0)
        struct.pack_into("<Q", hdr, b + 16, 0x60000000 + i * 0x1000)
    container = bytes(hdr) + b"\x00" * sig_size + enc_payload

    keys = [kek_tbie, b"\x11" * 16, b"\x22" * 16]
    h, got_plain, res = unwrap_container(container, 0, keys)
    check("round-trip: content_key recovered", res["content_key"] == content_key.hex())
    check("round-trip: payload decrypts", got_plain == plain)
    check("round-trip: plain_cksum verifies (word_sum_le_u32)",
          "word_sum_le_u32(payload)" in res["plain_cksum_match"])
    check("round-trip: SHA-256 digest verifies (payload)",
          "sha256(payload)" in res["digest_match"])
    check("round-trip: overall verified flag", res["verified"])

    print("SELFTEST:", "PASS" if ok else "FAIL")
    return 0 if ok else 1


def main(argv=None):
    p = argparse.ArgumentParser(description="Offline decryption of Sparrow2 IM*H TBIE containers.")
    p.add_argument("--kek-file", help="48-byte KEK file (TBIE,TKIE,FCIE)")
    p.add_argument("--in", dest="infile", help="input .img container")
    p.add_argument("--outdir", help="output directory for decrypted chunks")
    p.add_argument("--json", help="also write the summary JSON here")
    p.add_argument("--offset", type=lambda s: int(s, 0), default=None,
                   help="container offset (e.g. 0x400 for bootarea.img); default auto")
    p.add_argument("--key-index", type=int, default=None,
                   help="override key slot 0=TBIE 1=TKIE 2=FCIE (default: by enc fourcc)")
    p.add_argument("--selftest", action="store_true", help="run AES/CTR vectors + round-trip")
    p.add_argument("--struct", nargs="+", metavar="IMG", help="structural dump (no key)")
    args = p.parse_args(argv)

    if args.selftest:
        return cmd_selftest(args)
    if args.struct:
        args.files = args.struct
        return cmd_struct(args)
    if not (args.kek_file and args.infile and args.outdir):
        p.error("need --kek-file, --in and --outdir (or --selftest / --struct)")
    return cmd_unwrap(args)


if __name__ == "__main__":
    sys.exit(main())
