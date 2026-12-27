# -*- coding: utf-8 -*-
"""cam.py : reference for the pusher conversion: NV12 1440x1080 (stride 1536, UV at 0x195000) -> Y6 240x404 + UV 120x101x2 int8 (0.5 IRE)."""
import os
import numpy as np
from gen_fm_color import limit, quant, PEAK, FLOOR, CMAX
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SLOT, STR = 0x261000, 1536; UVOFF = 0x195000
KU, KV = .49211 * 1.772 * 100 / 255, .87728 * 1.402 * 100 / 255          # IRE per Cb, Cr code: 0.34197 and 0.48233

def load(n, path=ROOT + '/data/seq.raw'):
    b = np.memmap(path, np.uint8, 'r', n * SLOT, (SLOT,)); y = b[:STR * 1080].reshape(1080, STR)[:, :1440]
    uv = b[UVOFF:UVOFF + STR * 540].reshape(540, STR)[:, :1440].reshape(540, 720, 2); return np.array(y), np.array(uv)

def box(a, n):
    """average over columns w -> n, boundaries k*w//n, like x0[] in conv8"""
    w = a.shape[1]; e = np.arange(n + 1) * w // n; c = np.concatenate([np.zeros((a.shape[0], 1) + a.shape[2:]), np.cumsum(a.astype(float), 1)], 1)
    return (c[:, e[1:]] - c[:, e[:-1]]) / (e[1:] - e[:-1]).reshape((1, -1) + (1,) * (a.ndim - 2))

def levels(g):
    lo, hi = np.percentile(g[::4, ::4], [1, 99]); m = (lo + hi) / 2
    return (m - 24, m + 24) if hi - lo < 48 else (lo, hi)

NOTCH = (-1, 2, 6, 2, -1)            # /8, over the 404 pixels: 0.97 at 2 MHz, 0.32 at 3 MHz, 0.04 at 3.58 MHz
def convert(y, uv, gamma=.8, sat=1., gain='slope', uvrows=2, lim=True, gmax=1.5, cw=101, ch=120, peak=PEAK, lv=None, notch=NOTCH):
    """-> y6, uv8, dict. Same operations as src/conv_c6.h.
    gain: slope (derivative of the tone curve), lin (contrast only), ratio (T(Y)/Y)"""
    g = np.floor(box(y[np.arange(240) * 1080 // 240], 404) + .5); lo, hi = lv or levels(g); d = hi - lo
    T = lambda v: np.clip((v - lo) / d, 0, 1) ** gamma * 100
    f = g
    if notch:
        p = np.pad(g, ((0, 0), (2, 2)), 'edge'); f = np.clip(np.floor((sum(k * p[:, i:i + 404] for i, k in enumerate(notch)) + 4) / 8), 0, 255)
    Y = T(f); y6 = np.rint(Y * .63).astype(np.uint8)
    r0 = np.arange(ch) * 540 // ch; e = np.arange(cw + 1) * 720 // cw
    c = np.mean([box(uv[np.minimum(r0 + k * 2, 539)], cw) for k in range(uvrows)], 0) - 128
    q = g.reshape(ch, 240 // ch, 404)[:, :, :cw * (404 // cw)].reshape(ch, 240 // ch, cw, -1); m = np.floor(q.mean((1, 3)) + .5)     # cell gray before the filter
    x = np.clip((m - lo) / d, 1e-3, 1)
    k = sat * 255 / d * np.minimum({'slope': gamma * x ** (gamma - 1), 'lin': 1. + 0 * x, 'ratio': x ** (gamma - 1)}[gain], gmax)
    u, v = c[..., 0] * KU * k, c[..., 1] * KV * k; a0 = np.hypot(u, v)
    if lim: u, v = limit(T(m), u, v, peak)
    _, q = quant(0 * u, u, v)
    return y6, q, dict(lo=lo, hi=hi, limited=float((np.hypot(u, v) < a0 - .25).mean()), chroma_p99=float(np.percentile(a0, 99)), chroma_max=float(a0.max()), Y=Y)

def source_rgb(y, uv, lo, hi, gamma=.8):
    """reference 240x404 RGB 0..255: full BT.601 full range color, contrast and gamma per channel"""
    Y = box(y[np.arange(240) * 1080 // 240], 404); c = box(uv.reshape(540, 720, 2), 404)[np.arange(240) * 540 // 240] - 128.
    rgb = np.stack([Y + 1.402 * c[..., 1], Y - .344136 * c[..., 0] - .714136 * c[..., 1], Y + 1.772 * c[..., 0]], -1)
    return 255 * np.clip((rgb - lo) / (hi - lo), 0, 1) ** gamma

def ideal_rgb(y6, uv):
    """what an error-free receiver should show"""
    Y = y6 * (100 / 63.); c = uv.repeat(4, 1).repeat(2, 0) * .5
    return 2.55 * np.clip(np.stack([Y + 1.14 * c[..., 1], Y - .395 * c[..., 0] - .581 * c[..., 1], Y + 2.032 * c[..., 0]], -1), 0, 100)
