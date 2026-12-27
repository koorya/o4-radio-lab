"""ion_base.py : /sys/kernel/debug/ion/stat from stdin -> camera ring base (8 slots of 0x261000 in a row) or empty.
The client is dji_camera3-dji_camera3-0; all 8 slots must be contiguous with step 0x261000."""
import re, sys
a = set(); on = False
for l in sys.stdin:
    if 'client name:' in l: on = re.search(r'client name:\s*dji_camera3-dji_camera3-0(?![\w])', l) is not None; continue
    if '=====' in l: on = False; continue
    m = re.match(r'\s*([0-9a-f]+)-\s*([0-9a-f]+)\s+([0-9a-f]+)', l)
    if on and m and int(m[3], 16) == 0x261000: a.add(int(m[1], 16))
a = sorted(a); print(hex(a[0]) if len(a) == 8 and all(y - x == 0x261000 for x, y in zip(a, a[1:])) else '')
