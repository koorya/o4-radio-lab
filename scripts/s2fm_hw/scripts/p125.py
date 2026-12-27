"""p125.py NPZ : фаза помехи 8 кГц в отсчётах HackRF по кадрам. До/после скачка сетки кадров"""
import sys, numpy as np
z=np.load(sys.argv[1]); o=np.argsort(z['t']); t=z['t'][o]/20e6; g=z['g'][o]; X=np.fft.rfft(g-g.mean(1,keepdims=True))[:,1:9]; print('гармоники 8 кГц, кГц:',(np.abs(X).mean(0)*2/250/1e3).round(1))
tj=float(sys.argv[2]) if len(sys.argv)>2 else None
for h in np.argsort(-np.abs(X).mean(0))[:3]:
    p=np.unwrap(np.angle(X[:,h])); per=2500/(h+1); a=t<tj-.05 if tj else t>0; k,b=np.polyfit(t[a],p[a],1); r=p-(k*t+b); print(f'гарм. {h+1}: уход {-k/2/np.pi/(8000*(h+1))*1e6:+.2f} ppm, разброс {r[a].std()/2/np.pi*per:.0f} отсч.')
    if tj:
        q=t>tj+.05; k2,b2=np.polyfit(t[q],p[q],1); d=((k2-k)*tj+(b2-b))/2/np.pi; print(f'   скачок фазы: {(-d%1)*per:.0f} отсч. по модулю {per:.0f} (наклон после {-k2/2/np.pi/(8000*(h+1))*1e6:+.2f} ppm); ожидается при потере 3087 в HackRF: {(-3087)%per:.0f} или {3087%per:.0f} (знак), при скачке только видео: 0')
