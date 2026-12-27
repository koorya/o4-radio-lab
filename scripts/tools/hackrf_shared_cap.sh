#!/bin/bash
# hackrf_shared_cap.sh — захват HackRF «в паузе» живого водопада (tools/hackrf_waterfall.py).
#   usage: hackrf_shared_cap.sh <out.iq> [аргументы hackrf_transfer без -r <out.iq>]…
# Ставит паузу, ждёт, пока демон водопада отпустит HackRF, делает захват и снимает паузу
# (страница водопада остаётся открытой и сама продолжает).
set -u
out=$1; shift
PF=/tmp/hackrf_wf.pause; SF=/tmp/hackrf_wf.status
paused=0
if pgrep -f hackrf_waterfall.py >/dev/null; then
  touch "$PF"
  for i in $(seq 1 100); do
    st=$(cat "$SF" 2>/dev/null || true)
    if [ "$st" = "paused" ]; then paused=1; break; fi
    sleep 0.1
  done
  [ $paused = 1 ] || echo "warning: waterfall didn't pause in 10s" >&2
fi
timeout 60 hackrf_transfer -r "$out" "$@" 2>/dev/null
rc=$?
if [ $paused = 1 ]; then rm -f "$PF"; fi
exit $rc
