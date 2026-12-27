#!/usr/bin/python3 -I
"""tx_passband.py CAP.iq REF.npy : АЧХ тракта (модуль + HackRF) по АМ-захвату R5a: отношение спектров мощности принято/задано."""
import sys, numpy as np
from scipy import signal as S
cap, refp = sys.argv[1:3]; fs = 20e6; n = 12_000_000
r = np.fromfile(cap, np.int8, offset=4_000_000, count=2 * n).astype(np.float32); z = r[0::2] + 1j * r[1::2]
f, p = S.welch(z, fs, nperseg=1 << 15, return_onesided=False); m = np.abs(f + 2e6) < 1e5; fc = f[m][np.argmax(p[m])]
z = z * np.exp(-2j * np.pi * fc / fs * np.arange(n)).astype(np.complex64)
fy, Y = S.welch(z, fs, nperseg=1 << 12, return_onesided=False)
ref = np.load(refp).astype(float); x = np.zeros(4 * ref.size, np.float32); x[::2] = np.tile(ref, 2)     # вставка нулей: спектр повторяется, видны образы
fx, X = S.welch(x, 15.36e6, nperseg=3146, return_onesided=False)
noise = Y[(np.abs(fy) > 6.5e6) & (np.abs(fy) < 7.4e6)].mean()
B = lambda F, P, a, b: P[(F >= a) & (F < b)].mean()
g0 = np.mean([(B(fy, Y, a, a + .5e6) - noise) / B(fx, X, a, a + .5e6) for a in (.5e6, 1e6, -1e6, -1.5e6)])
print(f'несущая {fc/1e6:+.4f} МГц; центр полосы, МГц: АЧХ, дБ (запас над шумом, дБ)')
for a in np.arange(-6e6, 6e6, .5e6):
    y = B(fy, Y, a, a + .5e6); print(f'{(a+.25e6)/1e6:+.2f}: {10*np.log10(max(y-noise,1e-12)/B(fx,X,a,a+.5e6)/g0):6.1f} ({10*np.log10(y/noise):5.1f})')
