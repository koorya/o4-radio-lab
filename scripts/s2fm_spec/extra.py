#!/usr/bin/python3 -I
"""extra.py : таблица полустрок (out/halflines.csv), мощность ЧМ против АМ, приём с деэмфазисом F.405 без предыскажения."""
import sys; sys.path.insert(0, sys.path[0] or '.')
import os, numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_fm as G
W = {'line': (72, 36), 'eq': (35, 18), 'broad': (416, 208), None: (0, 0)}
act = {h: r for h, r in G.rows_of_frame()}
with open('out/halflines.csv', 'w') as f:
    f.write('halfline,field,line,half,pulse,start_15.36,width_15.36,start_7.68,width_7.68,start_hook976,card_row\n')
    for h in range(1050):
        k = G.pulse(h); f.write(f'{h},{1 if h<525 else 2},{h//2+1},{h%2+1},{k or "-"},{round(h*36608/75)},{W[k][0]},{round(h*18304/75)},{W[k][1]},{h*488},{act.get(h,"")}\n')
s = np.diff([round(2*i*36608/75) for i in range(526)]); print('строк 976/977:', (s==976).sum(), (s==977).sum(), 'сумма', s.sum())
s = np.diff([round(2*i*18304/75) for i in range(526)]); print('строк 488/489:', (s==488).sum(), (s==489).sum(), 'сумма', s.sum())
r = np.load('../s2r5/out/ref_frame.npy') * 900 / 2048; print('средняя мощность ЧМ 900 против АМ с пиком 900: %+.2f дБ' % (10*np.log10(900**2/np.mean(r**2))))
card = G.load_card('refs/card.h'); fs = 15.36e6
q = np.fromfile('out/fm_15.36.iq', '<i2').astype(float); z = q[0::2] + 1j*q[1::2]
x, f2 = G.channel(np.r_[z, z[:256256]], fs, 1e5, 30, .42, 62468, np.random.default_rng(1)); d = G.fm_demod(x, f2, 4.2e6)
jf = 1j*np.fft.rfftfreq(len(d), 1/f2)/1e6; d2 = np.fft.irfft(np.fft.rfft(d)*10**.5*(1+np.sqrt(1.306)*jf)/(1+np.sqrt(28.58)*jf), len(d))
M, img, _, _ = G.decode(d2, f2, card); G.save(img, 'out/deemph_mismatch.png'); print('деэмфазис без предыскажения:', {k: M[k] for k in ('corr_frame','corr_text','sync_depth_mhz','vsync_pattern_ok','fields')})
