#!/system/bin/sh
# s2bulk_run.sh [BASE [S2BULK OPTIONS...]] : v6 pusher on air in the background, ON THE MODULE (adb shell, su:s0).
# Needs the v6 hook. Stop: kill $(pidof s2bulk)
# MODE=color (default) camera, color, O4S2 | gray camera, grayscale O4S1 | bars color bars without camera (LEVEL=75|100) | bench channel limit, 200 frames
# Variables: SAT=1.1  DEPTH=64  TGT, NEED  RT=30  SAVE=file (- = do not save)  LIM=1000000 (log bytes)  PER=60 (s between log checks)
# BASE is stored in s2bulk.base; without an argument it is taken from there. NOTE: after a module reboot the base changes; an old one puts garbage on air.
T=/data/local/tmp; L=$T/s2bulk.log; LIM=${LIM:-1000000}; PER=${PER:-60}; MODE=${MODE:-color}
[ -n "$(pidof s2bulk)" ] && { echo "s2bulk is already running: $(pidof s2bulk)"; exit 1; }
B=; case "$1" in -*|'') ;; *) B=$1; shift ;; esac
case $MODE in
color|gray)
  [ -z "$B" ] && B=$(cat $T/s2bulk.base 2>/dev/null)
  [ -z "$B" ] && { echo "no camera ring base: pass it as an argument"; exit 1; }
  echo $B > $T/s2bulk.base ;;
esac
# phase target 14500 instead of 14300 from the design: in the model (48 runs) at 14300 one row was not ready, at 14500 none; price 0.2 ms of latency
case $MODE in
color) M="stream --color --base $B --sat ${SAT:-1.1} --depth ${DEPTH:-64} --rt ${RT:-30} --prof 300 --target-us ${TGT:-14500} --need ${NEED:-28}" ;;
gray)  M="stream --base $B --depth ${DEPTH:-32} --rt ${RT:-30} --prof 300 --target-us ${TGT:-14000} --need ${NEED:-14}" ;;
bars)  M="bars --level ${LEVEL:-75} --depth ${DEPTH:-64} --rt ${RT:-30} --target-us ${TGT:-14500} --need ${NEED:-28}" ;;
bench) M="bench --color -n 200 --depth ${DEPTH:-64}" ;;
*) echo "MODE=$MODE: color, gray, bars, bench"; exit 1 ;;
esac
SAVE=${SAVE:-$T/s2bulk_last.pack}; [ "$SAVE" = - ] || M="$M --save $SAVE"
NX=$(tail -n 5 $L 2>/dev/null | grep '^NEXT ' | tail -n 1); NX=${NX#NEXT }; [ -z "$NX" ] && NX="--seq $(date +%s)"
if [ $MODE = bench ]; then $T/s2bulk $M $NX "$@" > $L 2>&1; R=$?; cat $L; exit $R; fi
: > $L
setsid nohup nice -n -20 $T/s2bulk $M $NX "$@" >> $L 2>&1 < /dev/null &
sleep 1
export P=$(pidof s2bulk) L LIM PER
[ -z "$P" ] && { echo "did not start:"; cat $L; exit 1; }
setsid nohup sh -c 'while kill -0 $P 2>/dev/null; do [ $(wc -c < $L) -gt $LIM ] && : > $L; sleep $PER; done' > /dev/null 2>&1 < /dev/null &
echo "pid $P: $M"
