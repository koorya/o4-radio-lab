"""stat.py cap_*.txt ... : [O4LV]/[O4ST]/[O4RX] lines of the v5/v6 hook -> summary and verdict.
Increments are measured from the first line of the first file to the last line of the last file.
Exit code: 0 within limits, 1 there are remarks, 2 not enough data."""
import re, sys
s = '\n'.join(open(p, errors='replace').read() for p in sys.argv[1:]); I = lambda r: [tuple(map(int, m)) for m in re.findall(r, s)]
lv = I(r'\[O4LV\] t(\d+) c\d+ n\d+ L(\d+) tight(\d+)'); cy = I(r'cy avg(\d+) max(\d+) all(\d+)'); rx = I(r'\[O4RX\] t(\d+) ok\d+ hdr\d+ bad(\d+) .*?fix(\d+) emp\d+ err(\d+)')
st = I(r'\[O4ST\] t(\d+) pkt(\d+) bad(\d+) fr(\d+) skip(\d+) late(\d+) hole(\d+)'); ph = I(r'\[O4ST\] d(\d+)/(-?\d+)/(-?\d+) n(\d+) ef(-?\d+) fr977=(\d+) gmin(\d+) smin(-?\d+)'); f = re.findall(r'rep\d+ fmt(\d) ng(\d+)', s); bad = 0
def ck(t, c, e):
    global bad; bad += not c; print(('ok       ' if c else 'WARNING  ') + f'{t}: {e}')
if len(lv) < 2 or not cy: print('too few [O4LV] lines: log is empty or the hook is not running'); sys.exit(2)
d = lambda a, k: a[-1][k] - a[0][k]
ck('slot gaps L / tight, increment', d(lv, 1) == 0 and d(lv, 2) == 0, f'{d(lv, 1)} / {d(lv, 2)} over {d(lv, 0) / 1e3:.1f} s')
ck('clocks per slot: average / window max / max since install (limit 600k, budget 624)', max(c[1] for c in cy) < 600000, f'{max(c[0] for c in cy) / 1e3:.0f} / {max(c[1] for c in cy) / 1e3:.0f} / {cy[-1][2] / 1e3:.0f} k')
if rx: ck('[O4RX] bad / fix / err, increment', len(rx) < 2 or not any(d(rx, k) for k in (1, 2, 3)), '%d / %d / %d' % tuple(d(rx, k) for k in (1, 2, 3)))
if len(st) < 2: print('WARNING no O4S1/O4S2 stream: fewer than two [O4ST] lines'); sys.exit(2)
T = d(st, 0) / 1e3; ck('frames/s (29.97)', abs(d(st, 3) / T - 29.97) < .5, f'{d(st, 3) / T:.2f}, packets/s {d(st, 1) / T:.0f} (color 1798, gray 899), format ' + (f'{f[-1][0]}, groups {f[-1][1]}' if f else 'no field: v5 hook'))
ck('bad packets / skip / hole, increment', not any(d(st, k) for k in (2, 4, 6)), '%d / %d / %d' % tuple(d(st, k) for k in (2, 4, 6)))
ck('not-ready rows late, increment (<= 1 per 1000 frames)', d(st, 5) <= max(1, d(st, 3) / 1000), d(st, 5))
q = [p for p in ph if p[3] > 0]
if q: print(f'         field phase {q[-1][0]} us (min {min(p[1] for p in q)}, max {max(p[2] for p in q)}), fr977={q[-1][5]} (112 = nominal), gmin {min(p[6] for p in q)}, smallest row margin smin {min(p[7] for p in q)} us')
print('TOTAL:', 'within limits' if not bad else f'{bad} remark(s)'); sys.exit(bad != 0)
