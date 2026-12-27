#!/bin/bash
# cap.sh NAME : capture 3 s of the extension module log (ttyS5) after startup
A="adb -s 123456789ABCDEF"; W=$(cd "$(dirname "$0")/.." && pwd); O=$W/out; mkdir -p "$O"
(cd $W/../s2door; python3 -I doordrv.py raw "cap 3000 /data/local/tmp/o4ntsc/cap_t.bin" >/dev/null; $A pull /data/local/tmp/o4ntsc/cap_t.bin $O/cap_$1.bin >/dev/null)
date +%T
strings -n 6 $O/cap_$1.bin | grep -a 'O4FM' | tail -${LINES_N:-12}
echo "radio $($A shell cat /sys/bus/usb/devices/2-1/idProduct)"
