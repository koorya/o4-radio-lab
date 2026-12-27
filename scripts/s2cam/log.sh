#!/bin/bash
# log.sh NAME MS [GREP] : ttyS5 log of the AP hook -> out/cap_NAME.bin, out/cap_NAME.txt (O4* lines)
W=$(cd "$(dirname "$0")" && pwd); O=$W/out; mkdir -p "$O"
A="adb -s 123456789ABCDEF"; T=/data/local/tmp/o4ntsc/cap_t.bin
date '+%T.%N start'; (cd "$W/../s2door" && python3 -I doordrv.py raw "cap $2 $T" >/dev/null); $A pull $T $O/cap_$1.bin >/dev/null
strings -n 6 $O/cap_$1.bin | grep -a 'O4' > $O/cap_$1.txt
grep -aE "${3:-O4}" $O/cap_$1.txt; echo "radio $($A shell cat /sys/bus/usb/devices/2-1/idProduct)"
