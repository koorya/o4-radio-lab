"""times.py IQ [WORKERS]: ход начала полей относительно номинальной сетки (мкс) и наклон внутри поля: скачки = потеря/вставка отсчётов"""
import sys, os; HERE=os.path.dirname(os.path.abspath(__file__)); src=open(HERE+'/analyze_card.py').read().split("if __name__ ==")[0]
NWX=int(sys.argv[2]) if len(sys.argv)>2 else 8; sys.argv=['x',sys.argv[1],'/dev/null']; __file__=HERE+'/analyze_card.py'; exec(src)
if __name__=='__main__':
    with Pool(NWX) as p: R=p.map(pass1,range(N//CH),1)
    F=[f for r in R for f in r['F']]; per=FR*FS/15.36e6; f2=526*488*FS/15.36e6; T=np.array([f['t']-(f['f']==2)*f2 for f in F]); n=np.round((T-T[0])/per).astype(int); e=(T-T[0]-n*per)/20
    print('поля',len(F),'f:',''.join(str(f['f']) for f in F)[:60]); print('e, мкс (каждое 6-е):',e[::6].round(2).tolist())
    st=np.diff(e); j=np.flatnonzero(np.abs(st)>.15); print('скачки >0.15 мкс:',len(j),[(int(n[i]),F[i]['f'],round(float(st[i]),2),round(float(st[i]*20),1)) for i in j[:60]])
    print('наклон ppm медиана', np.median([(f['L']/(FS*976/15.36e6)-1)*1e6 for f in F]).round(2), 'амплитуда по 100 мс', [round(r['amp'],1) for r in R])
    c=np.array([f['corr'] for f in F]); print('corr<0.9:',[(int(n[i]),F[i]['f'],round(float(c[i]),2)) for i in np.flatnonzero(c<.9)][:40]); print('corr pct 1/5/50', np.percentile(c,[1,5,50]).round(3))
