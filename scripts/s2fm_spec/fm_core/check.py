import os
import numpy as np
H=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))+'/'
w=np.fromfile(H+'out/fm_15.36_hook.iq','<u4'); L=open(H+'fm_core/qemu.out.txt').read().split('\n'); ok=0
for s in range(66):
    h=2166136261
    for x in w[s*15360:(s+1)*15360].tolist(): h=((h^x)*16777619)&0xffffffff
    ok+= f'{h:08x}'==L[s]
print('слотов совпало',ok,'из 66; отсчётов',66*15360)
