"""events.py IQ T0 T1 PNG : строчные импульсы в окне, где рвётся сетка; амплитуда; позиция разрыва в буферах HackRF. events.py IQ clicks : щелчки по модулю 8192 и 1 мс"""
import sys, os; HERE=os.path.dirname(os.path.abspath(__file__)); A=sys.argv[:]; src=open(HERE+'/analyze_card.py').read().split("if __name__ ==")[0]
sys.argv=['x',A[1],'/dev/null']; __file__=HERE+'/analyze_card.py'; exec(src); K=1+1.18e-6
def raw(a,b): r=np.fromfile(P,np.int8,count=2*(b-a),offset=2*a).astype(np.float32); return r[::2]+1j*r[1::2]
if A[2]=='clicks':
    z=raw(20_000_000,40_000_000); z-=z.mean(); n=np.arange(len(z)); q=np.abs(S.oaconvolve(z*np.exp(-2j*np.pi*(6.5e6/FS*n%1)),S.firwin(41,2.5e6,fs=FS),'same')); i=np.flatnonzero(q>6*np.median(q)); g=i[np.diff(i,prepend=-999)>50]+20_000_000
    print('щелчков на мс',len(g)/1000,'\nmod 8192:',np.histogram(g%8192,16,(0,8192))[0],'\nmod 1 мс передатчика:',np.histogram((g/K)%20000,16,(0,20000))[0]); sys.exit()
i0,i1=int(float(A[2])*FS),int(float(A[3])*FS); a0,d,*_=demod(i0,i1); y=S.filtfilt(S.firwin(97,1.3e6,fs=FS),1,d); L=FS*976/15.36e6*K
e=np.flatnonzero((y[:-1]>=-1.8e6)&(y[1:]<-1.8e6)); u=np.flatnonzero((y[:-1]<-1.8e6)&(y[1:]>=-1.8e6)); u=u[u>e[0]]; m=min(len(e),len(u)); w=(u[:m]-e[:m])/20; e=e[:m][(w>4)&(w<5.5)]
ph=((e-e[0]+L/2)%L)-L/2; print('строк',len(e)); bad=np.flatnonzero(np.abs(np.diff(ph))>8); print('скачков фазы строк',len(bad))
for b in bad[:12]: print('  между',a0+e[b],'и',a0+e[b+1],'фаза',round(ph[b],1),'->',round(ph[b+1],1),'| разрыв от',e[b+1]-e[b],'отсч.; начало/8192 =',round((a0+e[b])/8192,3),'/131072 =',round((a0+e[b])/131072,3))
z=raw(i0,i1); am=np.abs(z)[:len(z)//200*200].reshape(-1,200).mean(1); t=(i0+np.arange(len(am))*200)/FS*1e3
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
f,x=plt.subplots(3,1,figsize=(15,11)); x[0].plot(t,am,lw=.6); x[0].set_ylabel('|z|, 10 us'); x[1].plot((a0+e)/FS*1e3,ph/20,'.',ms=3); x[1].set_ylabel('line phase, us'); x[2].specgram(z,1024,FS,Fc=5808.5e6,noverlap=0); plt.savefig(A[4],dpi=60); print('амплитуда медиана/макс',np.median(am),am.max(),'участки > 1.6 медианы, мс:',np.round(t[am>1.6*np.median(am)][:20],2))
