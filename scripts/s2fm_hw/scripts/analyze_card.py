"""analyze_card.py IQ OUT [WORKERS] : захват HackRF (int8 IQ, 20 Мвыб/с, LO 5808.5) -> слепой ЧМ-декод каждого поля.
Проход 1: импульсы, уровни, поля, картинки, сетка времени на весь захват (срыв/повтор слота = скачок 1 мс).
Проход 2: композит на сетке передатчика, средний кадр, остаток: свёртка по 1 мс (стыки слотов) и по 125 мкс (помеха 8 кГц)."""
import os, sys, json
for v in ('OPENBLAS_NUM_THREADS', 'OMP_NUM_THREADS', 'MKL_NUM_THREADS'): os.environ[v] = '1'
from multiprocessing import Pool
import numpy as np
from scipy import signal as S
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import gen_fm as G
P, OUT = sys.argv[1], sys.argv[2]; NW = int(sys.argv[3]) if len(sys.argv) > 3 else 8
FS, LO, FC = 20e6, 5808.5, -2.0e6; N = os.path.getsize(P) // 2
CH = 2_000_000; HEAD, TAIL = 40_000, 460_000                 # 100 мс + 2 мс до + 23 мс после
FR, SL = 525 * 976, 15360                                    # кадр и слот в отсчётах 15.36
CARD = G.load_card(os.path.join(HERE, 'refs/card.h')); EX = (G.SYNC - CARD) / (G.SYNC - G.WHITE)
WCH = S.firwin(97, 6.5e6, fs=FS).astype(np.float32); WV = S.firwin(65, 4.2e6, fs=FS)

def demod(a, b):
    a0, b0 = max(a, 0), min(b, N)
    r = np.fromfile(P, np.int8, count=2 * (b0 - a0), offset=2 * a0).astype(np.float32); z = r[::2] + 1j * r[1::2]
    clip = float((np.abs(r) >= 127).mean()); z -= z.mean()
    z = z * np.exp(-2j * np.pi * (FC / FS * np.arange(a0, b0) % 1)).astype(np.complex64)
    x = S.oaconvolve(z, WCH, 'same'); d = np.angle(x[1:] * np.conj(x[:-1])) * FS / 2 / np.pi
    return a0, S.filtfilt(WV, 1, d).astype(np.float32), clip, float(np.abs(x).mean()), float(np.abs(x).std() / np.abs(x).mean())

def pass1(c):
    a0, d, clip, amp, asd = demod(c * CH - HEAD, (c + 1) * CH + TAIL)
    y = S.filtfilt(S.firwin(97, 1.3e6, fs=FS), 1, d); lo, hi = np.percentile(y, [2, 98]); thr = lo + (hi - lo) * .15
    e = np.flatnonzero((y[:-1] >= thr) & (y[1:] < thr)); u = np.flatnonzero((y[:-1] < thr) & (y[1:] >= thr))
    u = u[u > e[0]]; m = min(len(e), len(u)); e, u = e[:m], u[:m]; fr = lambda i: i + (y[i] - thr) / (y[i] - y[i + 1])
    t = fr(e); w = (fr(u) - t) / FS * 1e6; k = w > 1.0; glitch = int((~k).sum()); t, w = t[k], w[k]
    kind = np.where(w > 15, 'b', np.where(w > 3.4, 'l', 'e')); s = ''.join(kind); L = FS * 976 / 15.36e6
    lv = lambda a, b, tt: np.array([y[int(q + a * 20):int(q + b * 20)].mean() for q in tt])
    tl = t[kind == 'l'][5:-5]; tip, bl = float(np.median(lv(1.3, 3.6, tl))), float(np.median(lv(5.9, 8.5, tl)))
    F = []; bad = 0; tb = t[kind == 'b']; ta = t[kind == 'l']
    for q0 in np.split(np.arange(len(tb)), np.flatnonzero(np.diff(tb) > 50 * L) + 1):        # группа широких импульсов
        if not len(q0) or not c * CH <= tb[q0[0]] + a0 < (c + 1) * CH: continue
        ref = tb[q0[0]]; near = ta[np.abs(ta - ref) < 60 * L]
        if len(near) < 20 or ref + 262 * L > len(d): bad += 1; continue
        ph = np.angle(np.exp(2j * np.pi * (near - ref) / L)); g0 = np.exp(1j * ph); z0 = g0[np.argmax([(np.abs(g0 - v) < .1).sum() for v in g0])]
        org = ref + np.angle(z0) / 2 / np.pi * L                                            # строчная сетка: чётные полустроки
        hb = np.round((tb[q0] - org) / L * 2).astype(int); first, last = hb.min(), hb.max()
        if last - first != 5: bad += 1; continue                                            # край группы разбит щелчком
        f = 1 if first % 2 == 0 else 2; t0 = org + (first + (36 if f == 1 else 37)) * L / 2 # первая строка картинки
        ln = ta[(ta > t0 - 3.5 * L) & (ta < t0 + 242.5 * L)]; q = np.round((ln - t0) / L); g = np.abs(ln - t0 - q * L) < .02 * L; ln, q = ln[g], q[g]
        b, a = np.polyfit(q, ln, 1); r = ln - a - b * q; g = np.abs(r) < 6; b, a = np.polyfit(q[g], ln[g], 1); jit = (ln[g] - a - b * q[g]).std() / FS * 1e9
        pat = len(q0) == 6
        im = np.interp((a + b * np.arange(240)[:, None] + (G.CARD_X0 + .5 + np.arange(G.CARD_W)) * FS / 7.68e6), np.arange(len(d)), d)
        A = np.polyfit(EX.ravel(), im.ravel(), 1); res = (im - np.polyval(A, EX)) / A[0]
        F.append(dict(f=f, t=a0 + a, L=b, jit=float(jit), lines=int(g.sum()), pat=pat, im=im.astype(np.float32),
                      corr=float(np.corrcoef(im.ravel(), EX.ravel())[0, 1]), white=float(np.polyval(A, 1)), rowrms=np.sqrt((res ** 2).mean(1)).astype(np.float32)))
    return dict(tip=tip, bl=bl, F=F, clip=clip, amp=amp, asd=asd, glitch=glitch, bad=bad, hs=float(np.median(w[kind == 'l'])), eq=float(np.median(w[kind == 'e'])), br=float(np.median(w[kind == 'b'])))

def frame(a): n, t0, k = a; x = t0[n] + np.arange(FR) * k; a0, d, *_ = demod(int(x[0]) - 200, int(x[-1]) + 200); return a0, x, d

def pass2a(a):
    s = 0
    for n in a[0]: a0, x, d = frame((n, a[1], a[2])); s = s + np.interp(x - a0, np.arange(len(d)), d)
    return s
def pass2b(a):
    ns, t0, k, M = a; s1 = np.zeros(SL); m1 = np.zeros(SL); R = []; ck = np.zeros(64); big = 0
    for n in ns:
        a0, x, d = frame((n, t0, k)); r = np.interp(x - a0, np.arange(len(d)), d) - M; i = (n * FR + np.arange(FR)) % SL
        r = r - S.oaconvolve(r, np.ones(4001) / 4001, 'same'); o = np.abs(r) > 1.0e6; big += int(o.sum()); np.add.at(ck, i[o] * 64 // SL, 1)
        s1 += np.bincount(i, np.minimum(np.abs(r), 2e6) ** 2, SL); m1 += np.bincount(i, r * ~o, SL)
        h = (x.astype(np.int64) % 2500) // 10; g = np.bincount(h, r * ~o, 250) / np.bincount(h, ~o, 250); R.append((float(r[~o].std()), g, n))
    return s1, m1, R, ck, big

if __name__ == '__main__':
    with Pool(NW) as pool:
        R = pool.map(pass1, range(N // CH), 1); F = [f for r in R for f in r['F']]; med = lambda k: float(np.median([r[k] for r in R]))
        per = FR * FS / 15.36e6; f2 = 526 * 488 * FS / 15.36e6                                 # начало картинки поля 2 = +526 полустрок
        T = np.array([f['t'] - f2 * (f['f'] == 2) for f in F]); n = np.round((T - T[0]) / per).astype(int); ppm = float(np.median([f['L'] for f in F]) / (976 * FS / 15.36e6) - 1)
        e = T - T[0] - n * per * (1 + ppm); de = np.diff(e); cut = np.flatnonzero(np.abs(de) > 6)  # скачок времени > 0.3 мкс
        jumps = [(round(float(T[i + 1] / FS), 3), round(float(de[i] / 20), 2), int(round(de[i]))) for i in cut]
        sg = np.cumsum(np.r_[0, np.abs(de) > 6]); slope = np.average([np.polyfit(n[sg == q], T[sg == q], 1)[0] for q in range(sg[-1] + 1) if np.ptp(n[sg == q]) > 9], weights=[(sg == q).sum() for q in range(sg[-1] + 1) if np.ptp(n[sg == q]) > 9])
        k = float(slope); e = np.concatenate([(lambda v: v - v.mean())(T[sg == q] - n[sg == q] * k) for q in range(sg[-1] + 1)])
        seq = [(int(a), f['f']) for a, f in zip(n, F)]; want = [(a, b) for a in range(seq[0][0], seq[-1][0] + 1) for b in (1, 2)]; miss = [w for w in want[(seq[0][1] == 2):len(want) - (seq[-1][1] == 1)] if w not in seq]
        tip, bl, wh = med('tip'), med('bl'), float(np.median([f['white'] for f in F])); c = np.array([f['corr'] for f in F]); rr = np.array([f['rowrms'] for f in F])
        ks = k / FR; st = {}                                                                  # кадр n берём, если скачка нет ни в нём, ни рядом
        for q in range(sg[-1] + 1):
            m = sg == q; o = float(np.mean(T[m] - n[m] * k))
            for a in range(n[m].min(), n[m].max() + 1):
                if (a, 1) in seq and (a, 2) in seq and all(sg[seq.index(z)] == q for z in ((a, 1), (a, 2))): st[a] = o + a * k - 21 * 976 * ks
        nn = [a for a in st if a + 1 in st and st[a] > 300 and st[a] + k < N - 300]; f0 = {a: st[a] for a in nn}
        ch = [nn[i::NW] for i in range(NW) if nn[i::NW]]; MF = sum(pool.map(pass2a, [(a, f0, ks) for a in ch])) / len(nn)
        X = pool.map(pass2b, [(a, f0, ks, MF) for a in ch])
    s1 = sum(x[0] for x in X); m1 = sum(x[1] for x in X); ck = sum(x[3] for x in X); RR = [y for x in X for y in x[2]]; cnt = len(nn) * FR / SL
    e64 = np.sqrt(s1.reshape(64, -1).mean(1) / cnt); m1 = m1 / cnt; ms = np.convolve(np.r_[m1[-8:], m1, m1[:8]], np.ones(16) / 16, 'same')[8:-8]
    inc = G.hook_increments(CARD, *(lambda pal: (pal, G.hook_tables(pal, 15.36e6, 5.04e6, 0, 1, 850)[0]))(sorted(set([G.SYNC, G.BLANK]) | set(CARD.ravel().astype(int)), reverse=True)))
    m0 = S.filtfilt(S.firwin(65, 4.2e6, fs=15.36e6), 1, inc * 15.36e6 / 2 ** 32); xc = np.fft.irfft(np.fft.rfft(MF - MF.mean()) * np.conj(np.fft.rfft(m0 - m0.mean())), FR); sh = int(np.argmax(xc)); sh -= FR * (sh > FR // 2)
    cc = lambda a, b: float(np.corrcoef(a.ravel(), b.ravel())[0, 1]); I1 = np.mean([f['im'] for f in F if f['f'] == 1], 0); I2 = np.mean([f['im'] for f in F if f['f'] == 2], 0)
    fr = lambda a, b: np.stack([a, b], 1).reshape(480, -1); E2 = np.repeat(EX, 2, 0); txt = np.s_[204:276, 20:384]
    pr = [(F[i], F[i + 1]) for i in range(len(F) - 1) if F[i]['f'] == 1 and F[i + 1]['f'] == 2]; fc = [cc(fr(a['im'], b['im']), E2) for a, b in pr]; tc = [cc(fr(a['im'], b['im'])[txt], E2[txt]) for a, b in pr]
    np.savez(OUT + '_p125.npz', n=[y[2] for y in RR], t=[f0[y[2]] for y in RR], g=[y[1] for y in RR]); pat = np.array([y[1] for y in RR]); lineHz = 15.36e6 / 976
    M = dict(file=P, seconds=N / FS, fields=len(F), fields_vsync_broken=sum(r['bad'] for r in R), missing_fields=miss, frames_scored=len(pr), corr_frame_median=float(np.median(fc)), corr_frame_min=min(fc), corr_text_median=float(np.median(tc)), corr_text_min=min(tc), corr_avg_frame=cc(fr(I1, I2), E2),
      corr_avg_field1=cc(I1, EX), corr_avg_field2=cc(I2, EX), corr_field_min=float(c.min()), corr_composite_vs_model=cc(MF, np.roll(m0, sh)),
      sync_tip_mhz=tip / 1e6, blank_mhz=bl / 1e6, white_mhz=wh / 1e6, dev_pp_mhz=(wh - tip) / 1e6, sync_depth_mhz=(bl - tip) / 1e6, carrier_mhz=5806.5 + (tip + wh) / 2e6,
      tx_vs_hackrf_ppm=float((k / per - 1) * 1e6), line_hz=float(FS / (k / 525)), field_hz=float(FS / k * 2), frame_hz=float(FS / k), line_hz_nominal=lineHz,
      time_jumps_s_us_samples=jumps, frames_pass2=len(nn), grid_err_us_rms=float(e.std() / 20), grid_err_us_max=float(np.abs(e).max() / 20), vsync_pattern_ok=f"{sum(f['pat'] for f in F)}/{len(F)}", line_jitter_ns=float(np.median([f['jit'] for f in F])),
      hsync_us=med('hs'), equalizing_us=med('eq'), broad_us=med('br'), rows_ok_per_field_min=int((rr < .2).sum(1).min()), row_rms_pct=[float(np.median(rr) * 100), float(rr.max() * 100)], rows_bad_total=int((rr >= .2).sum()), rows_total=int(rr.size),
      resid_rms_khz=float(np.median([y[0] for y in RR]) / 1e3), slotfold_rms_khz_minmax=[float(e64.min() / 1e3), float(np.median(e64) / 1e3), float(e64.max() / 1e3)], slotfold_mean_max_khz=float(np.abs(ms).max() / 1e3), slotfold_mean_std_khz=float(ms.std() / 1e3),
      clicks_gt1mhz_samples=int(sum(x[4] for x in X)), clicks_by_slot64=ck.astype(int).tolist(), p125_rms_khz=float(np.median(pat.std(1)) / 1e3), p125_peak_khz=float(np.median(np.abs(pat).max(1)) / 1e3), p125_floor_khz=float(np.median([y[0] for y in RR]) / 1e3 / np.sqrt(FR / 250)),
      amp=med('amp'), amp_rel_std=med('asd'), adc_clip=max(r['clip'] for r in R), short_glitches=sum(r['glitch'] for r in R))
    sv = lambda im, p: G.save((im - bl) / (bl - tip) * 40, p); a, b = pr[len(pr) // 2]; sv(fr(a['im'], b['im']), OUT + '_single.png'); sv(fr(I1, I2), OUT + '_avg.png')
    w = int(np.argmin(fc)); sv(fr(pr[w][0]['im'], pr[w][1]['im']), OUT + '_worst.png')
    Image.fromarray(((MF.reshape(525, 976) - tip) / (wh - tip) * 255).clip(0, 255).astype(np.uint8)).save(OUT + '_raster.png'); np.save(OUT + '_meanframe.npy', MF.astype(np.float32))
    json.dump(M, open(OUT + '_metrics.json', 'w'), indent=1); print(json.dumps(M, indent=1))
