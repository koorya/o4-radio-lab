#!/usr/bin/python3 -I
# -*- coding: utf-8 -*-
"""gen_fm_color.py : integer model of color NTSC-M FM (core v6), bit for bit with src/fm_core_live.c.

Input: Y6 (240x404, 0..63 = 0..100 IRE), UV (120x101x2, int8, 0.5 IRE per code). Output: I/Q int16, 15.36 Msps.
  gen_fm_color.py --selftest     comparison with the C prototype (random frame, bars, packet sizes)
  gen_fm_color.py --bars 75 --frames 4 --out x.iq
"""
import argparse, os, re, subprocess, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE)
M32 = 0xffffffff
SC_STEP, SC_K, SC_SH, Y6_HALF = 1000913455, 185, 5, 7989150
BURST_AT, BURST_N, BURST_U = 82, 39, -40
FS = 15.36e6; FRAME = 512512; PIC1, PIC2 = 22, 285

def tables(path=os.path.join(ROOT, 'src', 'fm_tab_850.h')):
    t = open(path).read()
    g = lambda n: np.array([int(x, 16) for x in re.search(n + r'\[[^]]*\]\s*=\s*\{([^}]*)\}', t).group(1).replace('u', '').split(',')], np.int64)
    inc, lut = g('fm_inc'), g('fm_lut')
    s16 = lambda v: ((v & 0xffff) ^ 0x8000) - 0x8000
    return inc, s16(lut), s16(lut >> 16)
INC, LUT_I, LUT_Q = tables()
SYNC, BLANK = int(INC[0]), int(INC[1])

def line_lens(frac=112):
    acc, out = 262, []
    for _ in range(525):
        out.append(976 + (acc + frac >= 525)); acc = (acc + frac) % 525
    return np.array(out)

def sc(uv, th):
    """C = U cos - V sin in phase increment units; uv: (U, -V) * SC_K"""
    i = (th & M32) >> 22
    return (uv[0] * LUT_I[i] + uv[1] * LUT_Q[i]) << SC_SH

def has_burst(li):
    k = (2 * li) % 525 if 2 * li >= 525 else 2 * li          # half-line within the field
    return k >= 18

def frame_inc(y6, uv, th0=0, frac=112, burst=True, chroma=True):
    """Phase increments for one frame; returns (inc, subcarrier phase at the end). y6=None: blanking instead of the picture."""
    n = line_lens(frac); st = np.r_[0, np.cumsum(n)]; g = np.full(st[-1], BLANK, np.int64)
    th = (th0 + np.arange(st[-1], dtype=np.int64) * SC_STEP) & M32
    for li in range(525):
        for j in (0, 1):
            h = 2 * li + j; k = h - 525 if h >= 525 else h
            w = (416 if 6 <= k < 12 else 35) if k < 18 else (0 if h & 1 else 72)
            a = st[li] + 488 * j; g[a:a + w] = SYNC
        if burst and has_burst(li):
            a = st[li] + BURST_AT; g[a:a + BURST_N] += sc((BURST_U * SC_K, 0), th[a:a + BURST_N])
        r = li - PIC2 if li >= PIC2 else li - PIC1
        if y6 is None or not 0 <= r < 240: continue
        a = st[li] + 146; y = y6[r].astype(np.int64); q = np.r_[y[1:], y[-1]]
        o = np.empty(808, np.int64); o[0::2] = 2 * y * Y6_HALF; o[1::2] = (y + q) * Y6_HALF
        if chroma:
            c = uv[r >> 1].astype(np.int64) * np.array([SC_K, -SC_K]); p = np.r_[c[:1], c[:-1]]; x = np.r_[c[1:], c[-1:]]
            m = np.stack([(c + ((c + p) >> 1)) >> 1, (c + ((c + x) >> 1)) >> 1], 1).reshape(202, 2).repeat(4, 0)
            o += sc((m[:, 0], m[:, 1]), th[a:a + 808])
        g[a:a + 808] = BLANK + o
    return g & M32, int((th0 + st[-1] * SC_STEP) & M32)

def stream(frames, frac=112, **kw):
    """frames: list of (y6, uv); -> I, Q int16"""
    th, incs = 0, []
    for y6, uv in frames:
        g, th = frame_inc(y6, uv, th, frac, **kw); incs.append(g)
    i = (np.cumsum(np.concatenate(incs).astype(np.uint64)) & np.uint64(M32)) >> np.uint64(22)
    i = i.astype(np.int64); return LUT_I[i].astype(np.int16), LUT_Q[i].astype(np.int16), np.concatenate(incs)

def pack(y6, uv):
    """frame in the buffer layout and O4S2 payload: 60 groups of 1624 B"""
    out = bytearray()
    for g in range(60):
        for r in range(4 * g, 4 * g + 4):
            v = y6[r].reshape(-1, 4).astype(np.uint32); w = v[:, 0] | v[:, 1] << 6 | v[:, 2] << 12 | v[:, 3] << 18
            out += np.stack([w & 255, w >> 8 & 255, w >> 16 & 255], 1).astype(np.uint8).tobytes() + b'\0'
        for c in (2 * g, 2 * g + 1): out += uv[c].astype(np.int8).tobytes() + b'\0\0'
    return bytes(out)

def rgb2yuv_ire(rgb):
    """R'G'B' 0..1 -> Y, U, V in IRE (NTSC: U = 0.492 (B-Y), V = 0.877 (R-Y))"""
    rgb = np.asarray(rgb, float); y = rgb @ [.299, .587, .114]
    return 100 * y, 49.211 * (rgb[..., 2] - y), 87.728 * (rgb[..., 0] - y)

BARS = np.array([[1, 1, 1], [1, 1, 0], [0, 1, 1], [0, 1, 0], [1, 0, 1], [1, 0, 0], [0, 0, 1], [0, 0, 0]], float)
PEAK, FLOOR, CMAX = 120., -33., 63.5                   # composite limits, IRE (reference/08-camera.md §2.2)
def limit(y, u, v, peak=PEAK, floor=FLOOR, cmax=CMAX):
    a = np.hypot(u, v); m = np.minimum(np.minimum(peak - y, y - floor), cmax); k = np.minimum(1, m / np.maximum(a, 1e-9))
    return u * k, v * k
def quant(y, u, v):
    return np.clip(np.rint(y * .63), 0, 63).astype(np.uint8), np.clip(np.rint(np.stack([u, v], -1) * 2), -127, 127).astype(np.int8)
def bars(level=.75, lim=True):
    """8 bars; returns y6, uv, reference RGB 0..1 (8x3)"""
    rgb = BARS * level; rgb[0] = level if level < 1 else 1
    y, u, v = rgb2yuv_ire(rgb)
    if lim: u, v = limit(y, u, v)
    b4 = np.minimum(np.arange(404) * 8 // 404, 7); b1 = np.minimum((np.arange(101) * 4 + 2) * 8 // 404, 7)
    y6, _ = quant(y, u, v); _, c = quant(y, u, v)
    return np.tile(y6[b4], (240, 1)), np.tile(c[b1], (120, 1, 1)), rgb

def selftest():
    rng = np.random.default_rng(5); y6 = rng.integers(0, 64, (240, 404)).astype(np.uint8); uv = rng.integers(-127, 128, (120, 101, 2)).astype(np.int8)
    P = os.path.join(ROOT, 'proto'); O = os.path.join(ROOT, 'out'); bad = 0
    for name, (a, b) in dict(random=(y6, uv), bars75=bars()[:2]).items():
        fb = pack(a, b); assert len(fb) == 97440; open(O + '/st.fb', 'wb').write(fb)
        subprocess.run([os.environ.get('CORE', P + '/core_color'), O + '/st.iq', '3', 'c6', O + '/st.fb'], check=True, stderr=subprocess.DEVNULL)
        c = np.fromfile(O + '/st.iq', '<i2').reshape(-1, 2); i, q, _ = stream([(a, b)] * 3)
        d = int((c[:, 0] != i).sum() + (c[:, 1] != q).sum()); bad += d
        print(f'{name}: {len(i)} samples, differences {d}')
    for f in ('/st.fb', '/st.iq'): os.remove(O + f)
    return bad

if __name__ == '__main__':
    a = argparse.ArgumentParser(); a.add_argument('--selftest', action='store_true'); a.add_argument('--bars', type=int, default=75)
    a.add_argument('--frames', type=int, default=4); a.add_argument('--out'); o = a.parse_args()
    if o.selftest: sys.exit(selftest() != 0)
    y6, uv, _ = bars(o.bars / 100); i, q, _ = stream([(y6, uv)] * o.frames)
    if o.out: np.stack([i, q], 1).astype('<i2').tofile(o.out); print(o.out, len(i))
