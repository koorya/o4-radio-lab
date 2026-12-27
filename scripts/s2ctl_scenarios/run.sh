#!/bin/bash
# run.sh SCRIPT [keep] - feed a s2ctl script to the O4; unless "keep", always put the stock radio back afterwards
O=123456789ABCDEF; D=/data/local/tmp/o4ntsc
adb -s $O shell "$D/s2ctl" < "$1"; r=$?
if [ "$2" != keep ]; then printf 'reset\nagent 1\nup\n' | adb -s $O shell "$D/s2ctl"; fi
exit $r
