#!/bin/bash
# flash_and_run.sh [OPTIONS] [BASE] : v6 hook onto the bench, R5, pusher onto the module, stream on air.
# TOUCHES HARDWARE: run when the bench is free.
#   --mode color  camera, color O4S2 (default)     --mode bars   color bars 75 %, camera not needed
#   --mode gray   camera, grayscale O4S1           --mode none   hook only
#   --no-flash    do not stage the hook, change only the pusher and the mode
#   --noivopts    fallback hook build (fewer clocks, same on-air bits)
# BASE: camera ring base (0x...). Without it the base is looked up via o4shell; not found = stop.
# SAT, DEPTH, TGT, NEED, LEVEL from the environment are passed to s2bulk_run.sh.
set -o pipefail; . "$(dirname "$0")/common.sh"
MODE=color; FLASH=1; H=img/hook.img; B=
while [ $# -gt 0 ]; do case $1 in --mode) MODE=${2:-}; shift ;; --no-flash) FLASH=0 ;; --noivopts) H=img/hook_noivopts.img ;; 0x*) B=$1 ;; *) die "unknown argument $1" ;; esac; shift; done
case $MODE in color|bars|gray|none) ;; *) die "--mode $MODE: color, bars, gray, none" ;; esac
(cd "$P6" && md5sum -c --quiet MD5SUMS) || die "binaries do not match MD5SUMS"
need_dev
case $MODE in color|gray) [ -n "$B" ] || B=$(ring_base); [ -n "$B" ] || die "camera ring base not found (is the camera running?), pass it as an argument"; echo "base $B" ;; esac
stop_push
if [ $FLASH = 1 ]; then install_hook "$P6/$H" "V6$(date +%H%M%S)" 'fm bulk v6c'; echo "hook $H installed"; fi
[ $MODE = none ] && exit 0
push_x "$P6/s2bulk_v6" s2bulk; push_x "$P6/s2bulk_run.sh" s2bulk_run.sh; E=
for v in SAT DEPTH TGT NEED LEVEL; do [ -n "${!v}" ] && E="$E $v=${!v}"; done
adb_ shell "MODE=$MODE$E $T/s2bulk_run.sh $B" || die "pusher did not start"
[ "${NOSTAT:-0}" = 1 ] || { echo "counters in 5 s (soft start lasts 45 s):"; sleep 5; "$P6/stat.sh" START; }
