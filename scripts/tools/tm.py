#!/usr/bin/env python3
"""tm.py - build/send TM messages to the O4 radio over DUML cmd 0x2c (dji_mb_ctrl).

Known O4 module (e3t_za530, fw 01.00.04.00) radio TM ids, empirically mapped 2026-12-25:
  0x1905  hw version          -> 0x51a "Sparrow" + be05xxxx hw id
  0x602   AMT enter/leave     -> 0x652 status 01   (payload: type2/cfg4 9 enter, zeros leave)
  0x603   AMT tune (carrier)  -> 0x653             (see o4-beacon/o4beacon.py)
  0x503   AMT nvram WRITE     -> 0x504 ack         (see below; id shifted +2 vs G3 1300/1600)
  0x507   ?                   -> 0x508 01 00 00 00
  0x509   ?                   -> 0x50a "0000"
  0x50f   ?                   -> 0x510 00 00 00 00
  0x511   ?                   -> 0x512 01 00 00 00
  0x517   ?                   -> 0x518 31 12 3c 5f 00 00 01 01 (version-ish)
  Silent: 0x500-0x502, 0x504-0x506, 0x508, 0x50a-0x50e, 0x510, 0x512-0x516, 0x518, 0x51a-0x52f.

0x503 nvram write, CONFIRMED LIVE on module 2026-12-25 (format from G3 S2 ap_bllk
disasm: dispatcher 0x42ec, write handler 0x4518, read handler 0x432c, session state
0x20001aaa {cur_sn u8, total u8}):
  Request TM payload = {file u8, dir u8(=0), sn u16, total u16, off u32, len u32,
  data[len]} -- data rides in the SAME TM message, 14-byte header + chunk.
  sn=1 opens a session; next packets must have sn==cur_sn+1 && sn<=total.
  Ack 0x504 payload = {file, 01, state.cur_sn, state.total, req.off, req.len}
  (22-byte TM, NO data): sn/total are the SESSION STATE, not the echo -- a rejected
  packet (wrong sn) answers with the current state, so ack.sn != req.sn => rejected.
  state.total seems to be max(state.total, req.total), never shrinks.
  file 0=amt.bin 1=rf_nvram (FLASH! backups in backup/cali) 2='im' (RAM window
  0x73200000..0x73340000 on G3, +off). Write path does NOT chunk-limit len32
  (976 = 0x3d0 is the READ side chunk size); keep len <= actual attached data.
  A header-only request with len>0 makes radio write len bytes of heap garbage
  past the message -- the earlier "stuck session" repro.
  READ: not exposed on module. Probed 0x4f8..0x537 with valid 14-byte headers --
  all silent except 0x503; dir=1 rejected. G3 dispatcher's read branch fires on
  id==0x501 only, but the service is registered at 0x503 on the module ->
  read unreachable by construction (id set shifted, branch constant didn't).
  Stock agent never sends 0x503: its nvram sync is fastboot "flash:modem-sparrow-amt"
  at radio boot (SDRUART-0098-23/24 logs); sa_nvram.c does file copy + crc32(0x3692).
G3 reference (re/sr, ap_bllk VA): read=0x501/write=0x502, resp 0x504, wrapper 0x42ec,
  tables 0x493f8/0x49410, callbacks read_im 0x311d0 / write_im 0x31294 (window
  0x73200000 bound 0x73340000, MPU toggle 0x2dc28), names at 0x4d498-0x4d4a8.
"""
import struct, subprocess, sys

O4 = '123456789ABCDEF'
DUML = 'dji_mb_ctrl -S test -R diag -g 9 -t 0 -s 9 -c 0x2c -o 3000000 '

def msg(i, p):
    return ('544D' + struct.pack('<HI', i, len(p)).hex() + p.hex()).upper()

def nvram_write(file_, sn, total, off, data):
    return msg(0x503, bytes([file_, 0]) + struct.pack('<HH', sn, total)
               + struct.pack('<II', off, len(data)) + data)

def send(serial, hexstr, timeout=8):
    r = subprocess.run(['adb', '-s', serial, 'shell',
                        'timeout %d %s %s' % (timeout, DUML, hexstr)],
                       capture_output=True, text=True)
    out = r.stdout
    return out[out.find('Resp message'):] if 'Resp message' in out else out.strip()[-200:] or '(no response)'

if __name__ == '__main__':
    print('helper module; use from python. Example:')
    print(send(O4, msg(0x1905, b'')))
