#!/usr/bin/python3 -I
# -*- coding: utf-8 -*-
"""gen_fm.py : FM NTSC-M 525i reference with the "HELLO O4 ANALOG" test card + self-check with a blind FM decoder.

  gen_fm.py                       15.36 Msps, 5.04 MHz peak-to-peak, sync pulse at the bottom
  gen_fm.py --rate 7.68 --dev-pp 3.0 --video-bw 2.0     fallback option
  gen_fm.py --hook                integer model of the hook (bit-exact with fm_core.c)
Output: out/<name>.iq (int16 I, int16 Q, little-endian), _decoded.png, _raster.png, _metrics.json
"""
import argparse, json, os, re
import numpy as np
from scipy import signal as S
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
FULL = 1001 / 30000 / 525                    # line, s (63.5556 µs)
HL = 1050                                    # half-lines per frame
CARD_X0, CARD_W, ROWS = 73, 404, 240         # card.h geometry (samples at 7.68 Msps)
FIRST = (42, 568)                            # half-line where the first picture line starts: lines 22 and 285
SYNC, BLANK, WHITE = 2048, 1536, 256         # card_pal units: 12.8 per 1 IRE
US = dict(line=4.7, eq=2.3, broad=27.1)      # pulse widths, µs (SMPTE 170M)


def load_card(path):
    """card.h -> card_pal levels, 240 x 404 array (test card rows come in pairs, we take every second one)."""
    t = open(path).read()
    arr = lambda n: np.array([int(x) for x in re.search(n + r'\[[^]]*\]\s*=\s*\{([^}]*)\}', t).group(1).split(',')])
    pal, tab, rle = arr('card_pal'), arr('card_tab'), arr('card_rle')
    rows = []
    for r in range(ROWS):
        p, v = tab[22 + 2 * r], []
        assert tab[22 + 2 * r] == tab[23 + 2 * r]
        while len(v) < 489:
            c = rle[p]; p += 1; n = c & 15
            if not n: n = rle[p]; p += 1
            v += [pal[c >> 4]] * n
        rows.append(v[CARD_X0:CARD_X0 + CARD_W])
    return np.array(rows, float)


def pulse(h):
    """Which sync pulse starts at half-line h (0..1049)."""
    k = h % 525
    if k < 18: return 'broad' if 6 <= k < 12 else 'eq'
    return 'line' if h % 2 == 0 else None    # even half-lines are line starts in both fields


def rows_of_frame():
    """[(half-line where the line starts, test card row number)] : both halves of the frame show the same 240 rows."""
    return [(FIRST[f] + 2 * r, r) for f in (0, 1) for r in range(ROWS)]


def composite_float(card, fs, bw):
    """One frame in card_pal units, exact edge times, then a circular video low-pass filter."""
    n = round(525 * FULL * fs); over = 4; N = n * over; T = 525 * FULL
    v = np.full(N, float(BLANK)); at = lambda t: int(round(t / T * N))
    for h in range(HL):
        k = pulse(h)
        if k: v[at(h * FULL / 2):at(h * FULL / 2 + US[k] * 1e-6)] = SYNC
    dt = T / N
    for h, r in rows_of_frame():
        t0 = h * FULL / 2; a, b = at(t0 + CARD_X0 / 7.68e6), at(t0 + (CARD_X0 + CARD_W) / 7.68e6)
        x = ((np.arange(a, b) + .5) * dt - t0) * 7.68e6 - CARD_X0
        v[a:b] = card[r][np.clip(x.astype(int), 0, CARD_W - 1)]
    f = np.fft.rfftfreq(N, dt); H = 0.5 + 0.5 * np.cos(np.pi * np.clip((f - .85 * bw) / (.3 * bw), 0, 1))  # -6 dB at bw
    return np.fft.irfft(np.fft.rfft(v) * H, N)[::over]


def preemphasis(v, fs):
    """ITU-R F.405, 525 lines (for experiments only, off by default)."""
    jf = 1j * np.fft.rfftfreq(len(v), 1 / fs) / 1e6
    return BLANK + np.fft.irfft(np.fft.rfft(v - BLANK) * 10 ** -.5 * (1 + np.sqrt(28.58) * jf) / (1 + np.sqrt(1.306) * jf), len(v))


# ---------- integer model of the hook (15.36 Msps, 976-sample line) ----------
LUT_BITS = 10
def hook_tables(card_pal, fs, dev, off, pol, ampl):
    inc = [2 * int(round((pol * dev * ((SYNC + WHITE) / 2 - p) / (SYNC - WHITE) + off) / fs * 2 ** 31)) for p in card_pal]   # even, so the half-sum is exact
    a = 2 * np.pi * (np.arange(1 << LUT_BITS) + .5) / (1 << LUT_BITS)
    return np.array(inc, np.int64), np.rint(ampl * np.cos(a)).astype(np.int16), np.rint(ampl * np.sin(a)).astype(np.int16)

def hook_increments(card, pal, inc):
    """Phase increments for one frame: 525 lines x 976 samples, a half-line is exactly 488."""
    lv = {p: i for p, i in zip(pal, inc)}; g = np.full(525 * 976, lv[BLANK], np.int64)
    W = dict(line=72, eq=35, broad=416)
    for h in range(HL):
        k = pulse(h)
        if k: g[h * 488:h * 488 + W[k]] = lv[SYNC]
    for h, r in rows_of_frame():
        p = np.array([lv[x] for x in card[r]]); q = np.r_[p[1:], p[-1]]
        o = np.empty(808, np.int64); o[0::2] = p; o[1::2] = (p >> 1) + (q >> 1)
        g[h * 488 + 146:h * 488 + 954] = o
    return g

def emit_h(path, card_h, fs, dev, off, pol, ampl):
    pal = [int(x) for x in re.search(r'card_pal\[[^]]*\]\s*=\s*\{([^}]*)\}', open(card_h).read()).group(1).split(',')]
    inc, ci, cq = hook_tables(pal, fs, dev, off, pol, ampl)
    w = (ci.astype(np.int64) & 0xffff) | ((cq.astype(np.int64) & 0xffff) << 16)
    with open(path, 'w') as f:
        f.write(f'/* gen_fm.py --emit-h: fs={fs:.0f} dev_pp={dev:.0f} offset={off:.0f} pol={pol} ampl={ampl:g} */\n#define FM_LUT_BITS {LUT_BITS}\n')
        f.write('static const uint32_t fm_inc[16]={' + ','.join(f'0x{x & 0xffffffff:08x}u' for x in inc) + '};\n')
        f.write('static const uint32_t fm_lut[1u<<FM_LUT_BITS]={' + ','.join(f'0x{x:08x}u' for x in w) + '};\n')

def hook_iq(g, frames, ci, cq):
    ph = np.cumsum(np.tile(g, frames).astype(np.uint64)) & 0xffffffff
    i = (ph >> np.uint64(32 - LUT_BITS)).astype(int)
    return ci[i], cq[i]


# ---------- signal path and blind decoder ----------
def channel(z, fs, cfo, cnr, bwpass, delay, rng):
    """Transmitter interpolator (low-pass), carrier offset, noise, fractional delay: rate x2."""
    x = S.resample_poly(z, 2, 1, window=S.firwin(161, bwpass, width=.08)) if bwpass else S.resample_poly(z, 2, 1)
    f2 = 2 * fs; x = x[delay:] * np.exp(2j * np.pi * cfo / f2 * np.arange(len(x) - delay))
    if cnr is not None:                      # CNR in a 17 MHz bandwidth (as in fpv-fm-emulator)
        s = np.sqrt(np.mean(np.abs(x) ** 2) / 10 ** (cnr / 10) * f2 / 17e6 / 2)
        x = x + s * (rng.standard_normal(len(x)) + 1j * rng.standard_normal(len(x)))
    return x, f2

def fm_demod(x, fs, lpf):
    d = np.angle(x[1:] * np.conj(x[:-1])) * fs / 2 / np.pi          # Hz
    return S.filtfilt(S.firwin(65, lpf, fs=fs), 1, d) if lpf else d

def decode(d, fs, expect):
    """Uses only the signal itself: levels, pulse widths, fields, line grid. The reference is needed only for correlation."""
    y = S.filtfilt(S.firwin(97, 1.3e6, fs=fs), 1, d); lo, hi = np.percentile(y, [2, 98]); thr = lo + (hi - lo) * .15
    e = np.flatnonzero((y[:-1] >= thr) & (y[1:] < thr)); u = np.flatnonzero((y[:-1] < thr) & (y[1:] >= thr))
    u = u[u > e[0]]; m = min(len(e), len(u)); e, u = e[:m], u[:m]
    fr = lambda i: i + (y[i] - thr) / (y[i] - y[i + 1]); t = fr(e) / fs; w = (fr(u) / fs - t) * 1e6
    kind = np.where(w > 15, 'b', np.where(w > 3.4, 'l', 'e'))
    L = np.median(np.diff(t[kind == 'l'])); tl = t[kind == 'l']; L = np.polyfit(np.round((tl - tl[0]) / L * 2) / 2, tl, 1)[0]; M = dict(line_us=L * 1e6, line_hz=1 / L)
    for k, n in (('l', 'hsync_us'), ('e', 'equalizing_us'), ('b', 'broad_us')): M[n] = float(np.median(w[kind == k]))
    s = ''.join(kind); starts = [i for i in range(1, len(s)) if s[i] == 'b' and s[i - 1] != 'b']
    M['vsync_pattern_ok'] = all(s[i - 6:i + 12] == 'eeeeeebbbbbbeeeeee' for i in starts if i >= 6 and i + 12 <= len(s))
    fields = []
    for i in starts:
        prev = [j for j in range(i) if s[j] == 'l']
        if not prev: continue
        dl = (t[i] - t[prev[-1]]) / L                       # field 1: integer+0 lines since the last line; field 2: +0.5
        fields.append((1 if abs(dl - round(dl)) < .25 else 2, i))
    M['fields'] = [f for f, _ in fields]; tv = [t[i] for _, i in fields]
    if len(tv) > 1: M['field_hz'] = float(1 / np.mean(np.diff(tv))); M['field_lines'] = [round(float(x / L), 3) for x in np.diff(tv)]
    lv = lambda a, b, tt: np.array([y[int((q + a * 1e-6) * fs):int((q + b * 1e-6) * fs)].mean() for q in tt])
    tl = t[kind == 'l'][5:-5]; tip = float(np.median(lv(1.3, 3.6, tl))); bl = float(np.median(lv(5.9, 8.5, tl)))
    pics = []
    for (f, i) in fields:
        h0 = (FIRST[0] - 6) if f == 1 else (FIRST[1] - 531); t0 = t[i] + h0 * L / 2
        if t0 + 241 * L > len(d) / fs: continue
        ln = t[(kind == 'l') & (t > t0 - 3 * L) & (t < t0 + 243 * L)]                # field grid: least-squares fit over the line sync pulses
        k = np.round((ln - t0) / L); b, a = np.polyfit(k, ln, 1); jit = float((ln - a - b * k).std() * 1e9)
        q = a + b * np.arange(ROWS)[:, None] + (CARD_X0 + .5 + np.arange(CARD_W)) / 7.68e6
        pics.append((f, np.interp(q, np.arange(len(d)) / fs, d), jit))
    M['line_jitter_ns_rms'] = max(p[2] for p in pics)
    F = [next(p for f, p, _ in pics if f == n) for n in (1, 2)]
    fr2 = np.empty((480, CARD_W)); fr2[0::2], fr2[1::2] = F
    ex = np.repeat((SYNC - expect) / (SYNC - WHITE), 2, 0); A = np.polyfit(ex.ravel(), fr2.ravel(), 1)
    cc = lambda a, b: float(np.corrcoef(a.ravel(), b.ravel())[0, 1])
    txt = np.s_[204:276, 20:384]
    M.update(corr_frame=cc(fr2, ex), corr_field1=cc(F[0], ex[::2]), corr_field2=cc(F[1], ex[::2]), corr_text=cc(fr2[txt], ex[txt]),
             sync_tip_mhz=tip / 1e6, blank_mhz=bl / 1e6, sync_depth_mhz=(bl - tip) / 1e6, white_mhz=float(np.polyval(A, 1) / 1e6),
             dev_pp_tip_white_mhz=float((np.polyval(A, 1) - tip) / 1e6))
    res = fr2 - np.polyval(A, ex); flat = np.abs(np.diff(ex, axis=1, prepend=0)) < 1e-9
    M['snr_db_flat'] = float(20 * np.log10(abs(A[0]) * 100 / 140 / res[flat].std()))
    img = (fr2 - bl) / (bl - tip) * 40                      # IRE from the signal's own sync/blanking levels
    return M, img, t, L

def save(img, path, size=(640, 480)):
    Image.fromarray(((img - 7.5) / 92.5 * 255).clip(0, 255).astype(np.uint8)).resize(size, Image.BICUBIC).save(path)

def obw(z, fs, share):
    f, p = S.welch(z, fs, nperseg=4096, return_onesided=False); o = np.argsort(f); c = np.cumsum(p[o]) / p.sum()
    return float((np.interp((1 + share) / 2, c, f[o]) - np.interp((1 - share) / 2, c, f[o])) / 1e6)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('--rate', type=float, default=15.36, help='Msps: 15.36 or 7.68')
    a.add_argument('--dev-pp', type=float, default=5.04, help='peak-to-peak deviation from sync pulse to white, MHz')
    a.add_argument('--polarity', type=int, choices=(1, -1), default=1, help='+1: white is higher in frequency, sync at the bottom')
    a.add_argument('--offset', type=float, default=0.0, help='offset of the middle of the deviation range, MHz (-0.5 moves 5806.5 back to 5806.0)')
    a.add_argument('--video-bw', type=float, default=4.2, help='video bandwidth, MHz (-6 dB)')
    a.add_argument('--preemph', action='store_true', help='F.405 pre-emphasis (usually not needed)')
    a.add_argument('--ampl', type=float, default=900); a.add_argument('--frames', type=int, default=2)
    a.add_argument('--hook', action='store_true', help='integer model of the hook')
    a.add_argument('--emit-h', help='write the fm_inc/fm_lut tables for fm_core.c')
    a.add_argument('--card', default=os.path.join(HERE, 'refs/card.h')); a.add_argument('--name')
    a.add_argument('--rx-lpf', type=float, default=4.2, help='video low-pass filter in the decoder, MHz')
    a.add_argument('--tx-pass', type=float, default=0.42, help='interpolator passband edge as a fraction of fs, 0 = ideal')
    a.add_argument('--cfo', type=float, default=0.137, help='carrier frequency error during the check, MHz')
    a.add_argument('--cnr', type=float, default=30, help='CNR in 17 MHz during the check, dB')
    o = a.parse_args(); fs = o.rate * 1e6; dev = o.dev_pp * 1e6; name = o.name or f'fm_{o.rate:g}{"_hook" if o.hook else ""}'
    card = load_card(o.card); out = os.path.join(HERE, 'out', name); os.makedirs(os.path.dirname(out), exist_ok=True)
    if o.hook:
        assert o.rate == 15.36
        if o.emit_h: emit_h(o.emit_h, o.card, fs, dev, o.offset * 1e6, o.polarity, o.ampl)
        pal = sorted(set([SYNC, BLANK]) | set(card.ravel().astype(int)), reverse=True)
        inc, ci, cq = hook_tables(pal, fs, dev, o.offset * 1e6, o.polarity, o.ampl)
        i, q = hook_iq(hook_increments(card, pal, inc), o.frames, ci, cq); per = len(i) // o.frames
    else:
        v = composite_float(card, fs, o.video_bw * 1e6); per = len(v)
        if o.preemph: v = preemphasis(v, fs)
        f = o.polarity * dev * ((SYNC + WHITE) / 2 - v) / (SYNC - WHITE) + o.offset * 1e6
        c = f.sum() / fs; nudge = (round(c) - c) * fs / per; f = f + nudge   # integer number of turns per frame: no phase jump at the seam
        ph = 2 * np.pi * np.cumsum(np.tile(f / fs, o.frames))
        i, q = (np.rint(o.ampl * g(ph)).astype(np.int16) for g in (np.cos, np.sin))
    iq = np.stack([i, q], 1).astype('<i2'); iq.tofile(out + '.iq'); z = i.astype(float) + 1j * q
    M = dict(rate_msps=o.rate, dev_pp_set_mhz=o.dev_pp, polarity=o.polarity, offset_mhz=o.offset, video_bw_mhz=o.video_bw, samples_per_frame=per,
             samples_per_line=per / 525, frames=o.frames, iq_bytes=iq.nbytes, max_abs_i=int(abs(i).max()), max_abs_q=int(abs(q).max()),
             env_min=float(abs(z).min()), env_max=float(abs(z).max()), interp_peak=float(abs(S.resample_poly(z[:400000], 8, 1))[4000:-4000].max()),
             carson_mhz=2 * (o.dev_pp / 2 + min(o.video_bw, fs / 2e6)), obw90_mhz=obw(z, fs, .9), obw99_mhz=obw(z, fs, .99))
    d = np.angle(z[1:] * np.conj(z[:-1])) * fs / 2 / np.pi / 1e6
    M['inst_freq_mhz_min_max'] = [float(d.min()), float(d.max())]
    seam = np.angle(z[per] * np.conj(z[per - 1])) * fs / 2 / np.pi / 1e6 if o.frames > 1 else None; M['seam_freq_mhz'] = seam
    x, f2 = channel(np.r_[z, z[:per // 2]] if not o.hook else z, fs, o.cfo * 1e6, o.cnr, o.tx_pass, 2 * 31234, np.random.default_rng(1))
    dm = fm_demod(x, f2, o.rx_lpf * 1e6); dm = dm if o.polarity > 0 else -dm
    R, img, t, L = decode(dm, f2, card); M['check'] = dict(cfo_mhz=o.cfo, cnr_db_17mhz=o.cnr, tx_pass=o.tx_pass, rx_lpf_mhz=o.rx_lpf, **R)
    save(img, out + '_decoded.png')
    k0 = np.interp(np.arange(525)[:, None] * L + np.arange(0, L, 1 / 7.68e6) + t[3], np.arange(len(dm)) / f2, dm)
    Image.fromarray(((k0 / 1e6 - R['sync_tip_mhz']) / R['dev_pp_tip_white_mhz'] * 255).clip(0, 255).astype(np.uint8)).save(out + '_raster.png')
    save(np.repeat((BLANK - card) / 12.8, 2, 0), os.path.join(HERE, 'out', 'expected.png'))
    json.dump(M, open(out + '_metrics.json', 'w'), indent=1, ensure_ascii=False, default=float); print(name, json.dumps(M, indent=1, default=float))


if __name__ == '__main__':
    main()
