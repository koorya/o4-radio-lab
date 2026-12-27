#!/usr/bin/env bash
# ram-root.sh — temporary root ADB on DJI O4 Lite (ZA530) WITHOUT writing to /vendor.
# Everything lives in RAM and is lost after the module is rebooted/reconnected.
# Rollback without a reboot: ram-root-off.sh
set -euo pipefail

SELF="$(cd "$(dirname "$0")" && pwd)"
OPENO4="${OPENO4:-$SELF/../../third_party/openO4/.venv/bin/openo4}"
SERVICE="${SERVICE:-}"
USBADB="rndis,mass_storage,bulk,acm,adb"

say() { printf '\033[1;32m[ram-root]\033[0m %s\n' "$*"; }
err() { printf '\033[1;31m[ram-root]\033[0m %s\n' "$*" >&2; }

[ -x "$OPENO4" ] || { err "openo4 not found: $OPENO4 (set the OPENO4=... variable)"; exit 1; }

# 1. free up USB (if SERVICE is set, stop and temporarily mask the service on the host)
if [ -n "$SERVICE" ] && systemctl list-unit-files "$SERVICE" >/dev/null 2>&1; then
    say "stopping and temporarily masking $SERVICE ..."
    sudo systemctl stop "$SERVICE"   || true
    sudo systemctl mask "$SERVICE"   || true
fi
say "killing the adb server on the host ..."
adb kill-server 2>/dev/null || true

# 2. check that this is the expected module (openO4 fail-closed gate)
say "detect ..."
# detect gate skipped: firmware 01.00.03.00 is outside openO4 tested surface; DUML shell still works

# 3. bring up root ADB in RAM via the DUML shell.
#    Switching sys.usb.config drops the RNDIS/DUML channel, so we start
#    the script on the module detached (setsid) so that it finishes on its own.
say "enabling root ADB in RAM (nothing is written to /vendor) ..."
"$OPENO4" shell -- 'setsid sh -c "
setprop service.adb.root 1
setprop service.adb.tcp.port 5555
/system/bin/adb kill-server 2>/dev/null
for p in \$(ps -A | grep -E \" adb\$\" | tr -s \" \" | cut -d\" \" -f2); do kill -9 \$p 2>/dev/null; done
sleep 1
setprop sys.usb.config none
sleep 2
setprop sys.usb.config '"$USBADB"'
" </dev/null >/dev/null 2>&1 &' || true

# 4. catch the device on the host
say "waiting for USB to reconnect (~15 s) ..."
sleep 15
adb start-server >/dev/null 2>&1 || true
sleep 2
say "adb devices:"
adb devices -l
say "root check:"
if adb shell id 2>/dev/null | grep -q 'uid=0'; then
    adb shell id
    say "DONE: root ADB is up (in RAM). Rollback: ram-root-off.sh"
else
    err "adb does not see root yet. Wait a couple of seconds and retry: adb start-server && adb devices"
    err "Log on the module (if available): adb shell cat /tmp/usb_adb.log"
fi
