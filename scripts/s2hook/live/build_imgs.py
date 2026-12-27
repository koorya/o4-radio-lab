#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""build_imgs.py -- assemble plaintext IM*H v2 stage images for the module via refs/door.py::build.
   Outputs into ./img/. Uses decrypted payloads from ../../s2decrypt/out/plain/."""
import os, sys, struct, json
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "refs"))
import door
P = os.path.abspath(os.path.join(HERE, "..", "..", "s2decrypt", "out", "plain"))
OUT = os.path.join(HERE, "img"); os.makedirs(OUT, exist_ok=True)

def payload(name): return bytearray(open(f"{P}/{name}_payload.bin", "rb").read())

imgs = {}

# hook: 0x58000
hook = open(f"{HERE}/hook_ntsc2.bin", "rb").read()
imgs["hook.img"] = door.build("dsp", [dict(tag=b"BLLK", rel=0, len=len(hook), addr=0x58000)], hook,
                              aux=b"TBLD", entry=0x58000)

# ap: patch init slot 0x898 -> 0x00058001 (payload offset 0x898-0x400)
ap = payload("ap")
assert ap[0x498:0x49c] == struct.pack("<I", 0xb075)
struct.pack_into("<I", ap, 0x498, 0x00058001)
imgs["ap.img"] = door.build("ap", [dict(tag=b"BLLK", rel=0, len=352380, addr=0x400)], ap,
                            aux=b"TBLD", entry=0x400)

# dsp
dsp = payload("dsp")
imgs["dsp.img"] = door.build("dsp", [dict(tag=b"BLLK", rel=0, len=255040, addr=0x73200000)], dsp,
                             aux=b"TBLD", entry=0x73200000)

# l1c with Band-4 patch baked in (G3 patches shifted +0x1d0)
l1c = payload("l1c")
B = 0x71000000
band_patches = [(0x71047248, 0x00000000), (0x71047254, 0x0ADF08EC), (0x71047258, 0x00537924),
                (0x71047260, 0x00000000), (0x710495C4, 0x00000888), (0x710495C8, 0x000008EC),
                (0x710495D8, 0x01F40000), (0x710495DC, 0x02270000)]
assert struct.unpack_from("<I", l1c, 0x71047254 - B)[0] == 0x0a8009eb
for va, v in band_patches:
    struct.pack_into("<I", l1c, va - B, v)
imgs["l1c.img"] = door.build("l1c", [dict(tag=b"BLLK", rel=0, len=314012, addr=0x71000000),
                                     dict(tag=b"L1C2", rel=0x4caa0, len=331516, addr=0x73018000)], l1c,
                             aux=b"TBLD", entry=0x71000000)

# cp
cp = payload("cp")
imgs["cp.img"] = door.build("cp", [dict(tag=b"BLLK", rel=0, len=451800, addr=0x70000000),
                                   dict(tag=b"CP2", rel=0x6e4e0, len=56808, addr=0x733ca000)], cp,
                            aux=b"TBLD", entry=0x70000000)

# scp
scp = payload("scp")
imgs["scp.img"] = door.build("scp", [dict(tag=b"BLM0", rel=0, len=38116, addr=0x62000000)], scp,
                             aux=b"TSCP", entry=0x62000000)

for k, v in imgs.items():
    open(os.path.join(OUT, k), "wb").write(v)
    print(f"{k}: {len(v)} B")
