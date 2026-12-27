#!/bin/bash
# common.sh : shared by flash_and_run.sh and stat.sh (sourced)
P6=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd); SCRIPTS=$(cd "$P6/.." && pwd); ROOT=$(cd "$SCRIPTS/.." && pwd); T=/data/local/tmp
OPENO4_DIR="${OPENO4_DIR:-$ROOT/third_party/openO4}"
adb_() { adb -s 123456789ABCDEF "$@"; }
die() { echo "STOP: $*" >&2; exit 1; }
md5() { md5sum < "$1" | cut -c1-32; }
need_dev() { [ "$(adb_ get-state 2>/dev/null)" = device ] || die "module 123456789ABCDEF is not visible in adb"; }
stop_push() { adb_ shell 'P=$(pidof s2bulk); [ -n "$P" ] && kill $P; n=0; while [ -n "$(pidof s2bulk)" ] && [ $n -lt 50 ]; do sleep 0.1; n=$((n+1)); done; [ -z "$(pidof s2bulk)" ]' || die "s2bulk does not stop"; }
push_x() { # FILE NAME : push to the module and check md5
  adb_ push "$1" $T/$2 > /dev/null && adb_ shell "chmod 755 $T/$2" || die "push $2"
  [ "$(adb_ shell "md5sum $T/$2" | cut -c1-32)" = "$(md5 "$1")" ] || die "$2 on the module: md5 mismatch"; }
install_hook() { # ABS_HOOK_IMG NAME EXPECTED_GREETING : stage hook.img at 0x58000, start AP, tune R5
  local img=$1 name=$2 hello=$3
  mkdir -p "$P6/out"
  (cd "$SCRIPTS/s2door" && python3 -I doordrv.py raw reset > /dev/null); sleep 1
  (cd "$SCRIPTS/s2hook/live" && HOOK_IMG="$img" python3 -I install_hook.py fresh routes hook ap stage_all) > "$P6/out/stage_$name.txt" 2>&1 \
    || { tail -5 "$P6/out/stage_$name.txt"; die "staging failed, log $P6/out/stage_$name.txt"; }
  echo "Verify OK: $(grep -c 'Verify OK' "$P6/out/stage_$name.txt")"
  (cd "$SCRIPTS/s2hook/live" && python3 -I install_hook.py armtrig) > "$P6/out/armtrig_$name.txt" 2>&1
  grep -ao 'O4HOOK.*' "$P6/out/armtrig_$name.txt" | head -3
  grep -aq "$hello" "$P6/out/armtrig_$name.txt" || die "no '$hello' in the start log: $P6/out/armtrig_$name.txt (hook did not start)"
  sleep 8.5
  [ "$(adb_ shell cat /sys/bus/usb/devices/2-1/idProduct | tr -d '\r\n')" = 1020 ] || die "radio is not 1020: wait 10 s and check idProduct, otherwise install again"
  (cd "$ROOT" && timeout 40 scripts/tools/o4freq R5 2>&1 | tail -3; exit ${PIPESTATUS[0]}) || die "o4freq R5"
}
ring_base() { # camera ring base (8 slots of 0x261000); empty if not found
  "$OPENO4_DIR/.venv/bin/python" "$SCRIPTS/tools/o4shell.py" 'cat /sys/kernel/debug/ion/stat' | python3 -I "$P6/ion_base.py"; }
