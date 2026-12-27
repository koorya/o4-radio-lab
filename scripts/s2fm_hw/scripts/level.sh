#!/bin/bash
# level.sh NAME COUNT PAUSE : короткие захваты (0.1 с), уровень канала R5 и шум по времени
W=$(cd "$(dirname "$0")/.." && pwd); mkdir -p "$W/out"
# см. cap.sh: приостанавливаем внешний hackrf_waterfall.py на время захватов.
WF_PID="${WF_PID:-$(pgrep -f hackrf_waterfall.py | head -n1)}"
wf() { [ -n "$WF_PID" ] && kill -0 "$WF_PID" 2>/dev/null && kill -"$1" "$WF_PID" 2>/dev/null; }
trap 'wf CONT' EXIT; wf STOP; sleep 0.3
for i in $(seq $2); do
  timeout 10 hackrf_transfer -r /tmp/fmc_lvl.iq -f 5808500000 -s 20e6 -l 24 -g 30 -a 1 -n 3000000 >/dev/null 2>&1
  /usr/bin/python3 -I - "$(date +%T)" <<'P'
import sys,numpy as np
from scipy import signal as S
r=np.fromfile('/tmp/fmc_lvl.iq',np.int8,offset=2_000_000).astype(np.float32); z=r[::2]+1j*r[1::2]; z-=z.mean(); f,p=S.welch(z,20e6,nperseg=1024,return_onesided=False); f=f/1e6+8.5
s=p[(abs(f-6.5)<3)].sum(); n=np.median(p[(f>13)&(f<16)]); print(sys.argv[1],'канал ±3 МГц %.1f дБ, шум %.1f дБ/бин, пик |z| %.0f'%(10*np.log10(s*19531),10*np.log10(n*19531),abs(z).max()),flush=True)
P
  sleep $3
done | tee $W/out/level_$1.txt
rm -f /tmp/fmc_lvl.iq
