#!/usr/bin/env bash
# ram-root-off.sh — roll back ram-root.sh without rebooting the module:
# restore the stock USB composition (without adb) and start the service on the host (if SERVICE is set).
# (Rebooting/reconnecting the module does the same by itself.)
set -euo pipefail

SELF="$(cd "$(dirname "$0")" && pwd)"
OPENO4="${OPENO4:-$SELF/../../third_party/openO4/.venv/bin/openo4}"
SERVICE="${SERVICE:-}"
USBNOADB="rndis,mass_storage,bulk,acm"

say() { printf '\033[1;34m[ram-root-off]\033[0m %s\n' "$*"; }
err() { printf '\033[1;31m[ram-root-off]\033[0m %s\n' "$*" >&2; }

# 1. restore the stock composition (while the module is still on the adb composition and DUML is reachable)
if [ -x "$OPENO4" ]; then
    say "restoring the stock USB composition ($USBNOADB) ..."
    "$OPENO4" shell -- 'setsid sh -c "
setprop service.adb.root 0
setprop sys.usb.config none
sleep 2
setprop sys.usb.config '"$USBNOADB"'
" </dev/null >/dev/null 2>&1 &' || err "could not reach the module over DUML — just reconnect it"
else
    err "openo4 not found ($OPENO4) — skipping the composition change, reconnect the module"
fi

# 2. kill the host adb so that it does not hold the device
adb kill-server 2>/dev/null || true

# 3. if SERVICE is set, unmask and start it
if [ -n "$SERVICE" ] && systemctl list-unit-files "$SERVICE" >/dev/null 2>&1; then
    say "unmasking and starting $SERVICE ..."
    sudo systemctl unmask "$SERVICE" || true
    sleep 3   # let the module reconnect
    sudo systemctl start  "$SERVICE" || true
    say "status:"; systemctl is-active "$SERVICE" || true
fi
say "DONE. If the video did not come up, reconnect the module over USB."
