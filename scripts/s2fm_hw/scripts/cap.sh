#!/bin/bash
# cap.sh NAME SAMPLES [LO_HZ]: захват HackRF + 3 с лога хука (0 отсчётов = только лог)
A="adb -s 123456789ABCDEF"; W=$(cd "$(dirname "$0")/.." && pwd); O=$W/out; F=${3:-5808500000}; mkdir -p "$O"
# Внешний hackrf_waterfall.py держит HackRF; на время захвата его приостанавливаем (STOP/CONT).
# WF_PID — pid демона; если не задан, ищем сами; если демон не запущен, HackRF и так свободен.
WF_PID="${WF_PID:-$(pgrep -f hackrf_waterfall.py | head -n1)}"
wf() { [ -n "$WF_PID" ] && kill -0 "$WF_PID" 2>/dev/null && kill -"$1" "$WF_PID" 2>/dev/null; }
trap 'wf CONT' EXIT
(cd $W/../s2door; python3 -I doordrv.py raw "cap 3000 /data/local/tmp/o4ntsc/cap_t.bin" >/dev/null; $A pull /data/local/tmp/o4ntsc/cap_t.bin $O/cap_$1.bin >/dev/null) & P=$!
if [ "$2" != 0 ]; then
  wf STOP; sleep 0.3
  timeout 40 hackrf_transfer -r /tmp/fmc_$1.iq -f $F -s 20e6 -l 24 -g 30 -a 1 -n $2 > $O/hackrf_$1.txt 2>&1; echo "hackrf rc=$?"
  wf CONT; ls -l /tmp/fmc_$1.iq
fi
wait $P; date +%T; strings -n 6 $O/cap_$1.bin | grep -a 'O4FM' | tail -${LINES_N:-12}; echo "radio $($A shell cat /sys/bus/usb/devices/2-1/idProduct)"
