"""spectrum.py IQ OUT : спектр захвата против модели хука (полоса тракта), против шума (/tmp/fm_OFF.iq); полоса и побочные"""
import sys, os, numpy as np
from scipy import signal as S
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
HERE = os.path.dirname(os.path.abspath(__file__)); P, OUT = sys.argv[1:3]
def psd(p, n=40_000_000, off=2_000_000):
    r = np.fromfile(p, np.int8, count=2 * n, offset=2 * off).astype(np.float32); z = r[::2] + 1j * r[1::2]; z -= z.mean()
    f, q = S.welch(z, 20e6, nperseg=2048, return_onesided=False); o = np.argsort(f); return f[o] / 1e6 + 5808.5, q[o]
f, a = psd(P); _, z = psd('/tmp/fm_OFF.iq', 18_000_000)
m = np.fromfile(HERE + '/out/model850.iq', '<i2').astype(np.float32); m = m[::2] + 1j * m[1::2]; x = S.resample_poly(m, 125, 96); g, b = S.welch(x, 20e6, nperseg=2048, return_onesided=False); o = np.argsort(g); b = np.interp(f - 5806.5, g[o] / 1e6, b[o])
s = np.clip(a - z, 1e-9, None); r = 10 * np.log10(s / b); c = np.abs(f - 5806.5) < 1.5; r -= np.median(r[c]); ok = (a > 2 * z) & (np.abs(f - 5808.5) > .05)
print('отношение захват/модель, дБ (медиана по 0.5 МГц; доля точек выше шума):')
for q in np.arange(-6.5, 7, .5):
    i = np.abs(f - 5806.5 - q) < .25; j = i & ok
    if i.sum(): print(f'{q:+.1f} МГц: ' + (f'{np.median(r[j]):+.1f}' if j.sum() > 3 else '  нет') + f'  ({j.sum()}/{i.sum()})  сигнал {10*np.log10(np.median(a[i])/a[c].max()):.0f} дБ')
C = np.cumsum(s * (np.abs(f - 5806.5) < 6)); C /= C[-1]; print('полоса 99 %%: %.2f МГц (%.2f..%.2f)' % (np.interp(.995, C, f) - np.interp(.005, C, f), np.interp(.005, C, f), np.interp(.995, C, f)))
pk = S.find_peaks(10 * np.log10(a / z), prominence=6)[0]; print('палки вне ±4 МГц:', [(round(float(f[i]), 3), round(float(10 * np.log10(a[i] / z[i])), 1)) for i in pk if abs(f[i] - 5806.5) > 4])
d = 10 * np.log10(a[c].max()); fig, ax = plt.subplots(2, 1, figsize=(13, 9)); ax[0].plot(f, 10 * np.log10(a) - d, lw=.7, label='эфир'); ax[0].plot(f, 10 * np.log10(z) - d, lw=.7, label='передача выключена'); ax[0].plot(f, 10 * np.log10(b / b[c].max() + 1e-9), lw=.7, label='модель'); ax[0].legend(); ax[0].grid(); ax[1].plot(f[ok], r[ok], '.', ms=2); ax[1].set_ylim(-15, 15); ax[1].grid(); plt.savefig(OUT + '_spectrum.png', dpi=60)
