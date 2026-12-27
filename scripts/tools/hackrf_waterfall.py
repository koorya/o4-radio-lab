#!/usr/bin/env python3
"""hackrf_waterfall.py — живой водопад с HackRF One для стенда O4-Lite (локальная веб-страница).

Крутит hackrf_transfer короткими отрезками, считает Welch PSD и отдаёт прокручивающийся водопад
на http://127.0.0.1:8765/ (страница тянет /rows). Демон и страница живут постоянно.

Совместное пользование HackRF с другими захватами: пока существует файл паузы
(/tmp/hackrf_wf.pause), демон НЕ трогает HackRF (страница остаётся открытой, показывает PAUSED).
Удобная обёртка для захвата: tools/hackrf_shared_cap.sh <out.iq> <аргументы hackrf_transfer…> —
она ставит паузу, ждёт, пока демон отпустит устройство, делает захват и снимает паузу.

Настройки по умолчанию — как в стендовых захватах: центр 5798 МГц, 8 Мвыб/с, LNA 24, VGA 40, AMP on.
"""
import argparse
import base64
import json
import os
import subprocess
import threading
import time
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import numpy as np

WFFT = 1024
NCOLS = 512
LO_DB, HI_DB = 40.0, 120.0          # шкала для режима tune (PSD Welch)
SW_LO_DB, SW_HI_DB = -85.0, -5.0    # шкала для режима sweep (dB hackrf_sweep)

RACEBAND = [(5658, "R1"), (5695, "R2"), (5732, "R3"), (5769, "R4"),
            (5806, "R5"), (5843, "R6"), (5880, "R7"), (5917, "R8")]

HTML = r"""<!doctype html><html><head><meta charset="utf-8"><title>HackRF waterfall — O4-Lite</title>
<style>
 body{background:#0b0e14;color:#cfd6e4;font:13px/1.4 monospace;margin:12px}
 h1{font-size:15px;margin:0 0 6px;font-weight:600}
 #st{color:#7ee08a} #st.paused{color:#e0b000} #st.err{color:#e05a5a}
 .wrap{display:inline-block;border:1px solid #223;padding:4px;background:#000}
 canvas{display:block;width:1024px;height:500px;image-rendering:pixelated}
 .ax{display:flex;justify-content:space-between;width:1024px;color:#7b8496;font-size:11px;margin-top:2px}
 .rb{position:relative;width:1024px;height:26px;margin-top:1px;font-size:11px}
 .rb span{position:absolute;top:0;transform:translateX(-50%);white-space:nowrap}
 .hint{color:#667;margin-top:6px;font-size:11px}
</style></head><body>
<h1>O4 Lite / HackRF — водопад <span id="st">…</span></h1>
<div class="wrap"><canvas id="c" width="512" height="500"></canvas>
<div class="ax"><span id="f0"></span><span id="f1"></span><span id="f2"></span><span id="f3"></span><span id="f4"></span></div>
<div class="rb" id="rb"></div></div>
<div class="hint" id="hint">пауза = HackRF занят ведущей сессией, страница сама продолжит</div>
<script>
const cv=document.getElementById('c'), cx=cv.getContext('2d');
const W=cv.width,H=cv.height; cx.imageSmoothingEnabled=false;
const lut=new Uint8Array(256*3);
(function(){ // 0..255 -> dark blue -> cyan -> yellow -> red -> white
 const stops=[[0,[6,8,30]],[64,[0,110,200]],[128,[0,220,190]],[176,[240,230,60]],[224,[240,60,30]],[255,[255,255,255]]];
 for(let i=0;i<256;i++){let a=stops[0],b=stops[stops.length-1];
  for(let k=0;k+1<stops.length;k++){if(i>=stops[k][0]&&i<=stops[k+1][0]){a=stops[k];b=stops[k+1];break}}
  const t=(i-a[0])/(b[0]-a[0]||1); for(let j=0;j<3;j++) lut[i*3+j]=a[1][j]+(b[1][j]-a[1][j])*t;}
})();
let seq=0, meta=null;
function shift(n){ if(n<=0) return; if(n>H) n=H; cx.drawImage(cv,0,-n); cx.fillStyle='#000'; cx.fillRect(0,H-n,W,n);}
function setStatus(s){const el=document.getElementById('st'); el.textContent=(s||'').toUpperCase(); el.className=(s==='paused')?'paused':((s||'').startsWith('ERR'))?'err':'';}
function rowToImage(bytes,y){
 const y0=Math.max(0,y), h=Math.min(1,H-y0); if(h<=0) return;
 const id=cx.createImageData(W,h); for(let x=0;x<W;x++){const v=bytes[x]; const o=x*4;
  id.data[o]=lut[v*3]; id.data[o+1]=lut[v*3+1]; id.data[o+2]=lut[v*3+2]; id.data[o+3]=255;}
 cx.putImageData(id,0,y0);
}
async function poll(){
 try{
  const r=await fetch('/rows?since='+seq); const j=await r.json();
  meta=j;
  const span=j.f_hi-j.f_lo;
  document.getElementById('f0').textContent=(j.f_lo/1e6).toFixed(0);
  document.getElementById('f1').textContent=((j.f_lo+span/4)/1e6).toFixed(0);
  document.getElementById('f2').textContent=((j.f_lo+span/2)/1e6).toFixed(0)+' МГц';
  document.getElementById('f3').textContent=((j.f_hi-span/4)/1e6).toFixed(0);
  document.getElementById('f4').textContent=(j.f_hi/1e6).toFixed(0);
  setStatus(j.status);
  const mkKey=j.markers.map(m=>m.label+Math.round(m.f)).join(',');
  if(window.__mkKey!==mkKey){
    window.__mkKey=mkKey;
    const rb=document.getElementById('rb'); rb.innerHTML='';
    let lx=-999, lrow=0;
    for(const mk of j.markers){
      const sp=document.createElement('span');
      const ff=mk.f/1e6; const ftxt=(Math.abs(ff-Math.round(ff))<0.05)?ff.toFixed(0):ff.toFixed(1);
      sp.textContent=mk.label+' '+ftxt;
      const xpx=(mk.f-j.f_lo)/(j.f_hi-j.f_lo)*1024;
      const row=(xpx-lx<46)?(1-lrow):0; lx=xpx; lrow=row;
      sp.style.left=xpx.toFixed(1)+'px'; sp.style.top=(row*12)+'px';
      sp.style.color=(mk.label==='AMT')?'#ff8080':'#8fc7e8';
      rb.appendChild(sp);
    }
  }
  const raw=Uint8Array.from(atob(j.rows),c=>c.charCodeAt(0));
  const n=j.n; if(n>0){ shift(n); for(let i=0;i<n;i++){ rowToImage(raw.subarray(i*512,(i+1)*512), H-n+i); } }
  seq=j.seq;
 }catch(e){ setStatus('ERR '+e); }
 setTimeout(poll, 150);
}
poll();

const VER='__VER__';
setInterval(async()=>{try{const r=await fetch('/ver'); const t=(await r.text()).trim(); if(t!==VER) location.reload();}catch(e){}},2000);
</script></body></html>
"""


import hashlib
VER = hashlib.sha1(HTML.encode()).hexdigest()[:10]


def capture_row(args, path):
    n = max(2048, int(args.rate * args.dwell))
    subprocess.run(
        ["hackrf_transfer", "-r", path, "-f", str(args.center), "-s", str(args.rate),
         "-n", str(n), "-l", str(args.lna), "-g", str(args.vga), "-a", str(args.amp)],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=30)
    d = np.fromfile(path, dtype=np.int8)
    iq = d[0::2].astype(np.float32) + 1j * d[1::2].astype(np.float32)
    k = len(iq) // WFFT
    if k < 1:
        return None
    seg = iq[: k * WFFT].reshape(k, WFFT) * np.hanning(WFFT).astype(np.float32)
    p = (np.abs(np.fft.fft(seg, axis=1)) ** 2).mean(0)
    p = np.fft.fftshift(p)
    db = 10 * np.log10(p + 1e-9)
    # 1024 -> 512 колонок (среднее по парам), нормировка в 0..255
    db = db.reshape(NCOLS, 2).mean(1)
    v = np.clip((db - LO_DB) / (HI_DB - LO_DB) * 255.0, 0, 255).astype(np.uint8)
    return v.tobytes()


def sweep_row(args):
    """Один проход hackrf_sweep по [sweep_start, sweep_end]; вернуть строку NCOLS байт (0..255)."""
    cmd = ["hackrf_sweep", "-f", f"{args.sweep_start/1e6:g}:{args.sweep_end/1e6:g}",
           "-w", str(args.sweep_bin), "-l", str(args.lna), "-g", str(args.vga), "-a", str(args.amp), "-1"]
    out = subprocess.run(cmd, capture_output=True, text=True, timeout=30).stdout
    bins = {}
    for line in out.splitlines():
        f = [x.strip() for x in line.split(",")]
        if len(f) < 7:
            continue
        try:
            lo = int(f[2]); w = float(f[4]); vals = [float(x) for x in f[6:] if x]
        except ValueError:
            continue
        for i, v in enumerate(vals):
            bins[lo + i * w] = v
    if not bins:
        return None
    f0, f1 = args.sweep_start, args.sweep_end
    col = np.full(NCOLS, -999.0, dtype=np.float32)
    for fr, v in bins.items():
        c = int((fr - f0) / (f1 - f0) * NCOLS)
        if 0 <= c < NCOLS and v > col[c]:
            col[c] = v
    good = col > -900
    if not good.any():
        return None
    if not good.all():  # дырки — заплата соседями
        idx = np.where(good)[0]
        col = np.interp(np.arange(NCOLS), idx, col[idx])
    v = np.clip((col - SW_LO_DB) / (SW_HI_DB - SW_LO_DB) * 255.0, 0, 255).astype(np.uint8)
    return v.tobytes()


class State:
    def __init__(self):
        self.lock = threading.Lock()
        self.rows = deque(maxlen=1000)
        self.seq = 0
        self.status = "starting"


def make_handler(state, args):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, ctype):
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.path == "/" or self.path.startswith("/index"):
                self._send(200, HTML.replace("__VER__", VER).encode(), "text/html; charset=utf-8")
                return
            if self.path == "/ver":
                self._send(200, VER.encode(), "text/plain")
                return
            if self.path.startswith("/rows"):
                since = 0
                q = self.path.split("?", 1)[1] if "?" in self.path else ""
                for part in q.split("&"):
                    if part.startswith("since="):
                        try:
                            since = int(part[6:])
                        except ValueError:
                            pass
                with state.lock:
                    seq = state.seq
                    rows = list(state.rows)
                    status = state.status
                base = seq - len(rows)
                if since < base or since > seq:
                    since = base
                new = rows[since - base:]
                if args.mode == "sweep":
                    f_lo, f_hi = args.sweep_start, args.sweep_end
                    markers = [{"f": f * 1e6, "label": lab, "color": "rgba(90,200,255,0.45)"} for f, lab in RACEBAND]
                    markers.append({"f": args.marker, "label": "AMT", "color": "rgba(255,40,40,0.55)"})
                else:
                    f_lo = args.center - args.rate / 2
                    f_hi = args.center + args.rate / 2
                    markers = [{"f": args.marker, "label": "AMT", "color": "rgba(255,40,40,0.55)"}]
                body = json.dumps({
                    "seq": seq, "n": len(new),
                    "rows": base64.b64encode(b"".join(new)).decode(),
                    "status": status, "mode": args.mode,
                    "center": args.center, "rate": args.rate,
                    "f_lo": f_lo, "f_hi": f_hi, "markers": markers,
                }).encode()
                self._send(200, body, "application/json")
                return
            self._send(404, b"not found", "text/plain")

    return H


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mode", choices=("tune", "sweep"), default="tune")
    ap.add_argument("--sweep-start", type=float, default=5640e6, help="начало свипа, Гц (режим sweep)")
    ap.add_argument("--sweep-end", type=float, default=5940e6, help="конец свипа, Гц (режим sweep)")
    ap.add_argument("--sweep-bin", type=float, default=100000, help="биновая ширина hackrf_sweep, Гц")
    ap.add_argument("--sweep-pause", type=float, default=0.03, help="пауза между проходами свипа, с")
    ap.add_argument("--center", type=float, default=5798e6)
    ap.add_argument("--rate", type=float, default=8e6)
    ap.add_argument("--lna", type=int, default=24)
    ap.add_argument("--vga", type=int, default=40)
    ap.add_argument("--amp", type=int, default=1)
    ap.add_argument("--dwell", type=float, default=0.12, help="длина одного захвата, с")
    ap.add_argument("--marker", type=float, default=5800.5e6, help="частота маркера, Гц")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--pause-file", default="/tmp/hackrf_wf.pause")
    ap.add_argument("--status-file", default="/tmp/hackrf_wf.status")
    ap.add_argument("--iq-tmp", default="/dev/shm/hackrf_wf.iq")
    args = ap.parse_args()

    state = State()

    def set_status(s):
        state.status = s
        try:
            with open(args.status_file, "w") as f:
                f.write(s)
        except OSError:
            pass

    srv = ThreadingHTTPServer(("127.0.0.1", args.port), make_handler(state, args))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    if args.mode == "sweep":
        print(f"waterfall(sweep): http://127.0.0.1:{args.port}/ {args.sweep_start/1e6:g}..{args.sweep_end/1e6:g} MHz", flush=True)
    else:
        print(f"waterfall: http://127.0.0.1:{args.port}/ center={args.center/1e6:g} MHz rate={args.rate/1e6:g} MS/s", flush=True)

    set_status("running")
    seen_pause = False
    while True:
        if os.path.exists(args.pause_file):
            if not seen_pause:
                seen_pause = True
            set_status("paused")
            time.sleep(0.1)
            continue
        seen_pause = False
        set_status("capture")
        try:
            if args.mode == "sweep":
                row = sweep_row(args)
                time.sleep(args.sweep_pause)
            else:
                row = capture_row(args, args.iq_tmp)
        except Exception as e:  # HackRF занят/ошибка — подождём и повторим
            set_status(f"ERR {e}")
            time.sleep(0.4)
            continue
        if row is not None:
            with state.lock:
                state.rows.append(row)
                state.seq += 1
        set_status("running")


if __name__ == "__main__":
    main()
