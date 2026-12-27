#!/usr/bin/env bash
# ram-root-off.sh — откат ram-root.sh без перезагрузки модуля:
# вернуть штатную USB-композицию (без adb) и поднять сервис на хосте (если задан SERVICE).
# (Перезагрузка/переподключение модуля делает то же само собой.)
set -euo pipefail

SELF="$(cd "$(dirname "$0")" && pwd)"
OPENO4="${OPENO4:-$SELF/../../third_party/openO4/.venv/bin/openo4}"
SERVICE="${SERVICE:-}"
USBNOADB="rndis,mass_storage,bulk,acm"

say() { printf '\033[1;34m[ram-root-off]\033[0m %s\n' "$*"; }
err() { printf '\033[1;31m[ram-root-off]\033[0m %s\n' "$*" >&2; }

# 1. вернуть штатную композицию (пока модуль ещё на adb-композиции и DUML доступен)
if [ -x "$OPENO4" ]; then
    say "возвращаю штатную USB-композицию ($USBNOADB) ..."
    "$OPENO4" shell -- 'setsid sh -c "
setprop service.adb.root 0
setprop sys.usb.config none
sleep 2
setprop sys.usb.config '"$USBNOADB"'
" </dev/null >/dev/null 2>&1 &' || err "не достучался по DUML — просто переподключите модуль"
else
    err "openo4 не найден ($OPENO4) — пропускаю смену композиции, переподключите модуль"
fi

# 2. глушим хостовый adb, чтобы не держал устройство
adb kill-server 2>/dev/null || true

# 3. если задан SERVICE — размаскировать и запустить
if [ -n "$SERVICE" ] && systemctl list-unit-files "$SERVICE" >/dev/null 2>&1; then
    say "размаскирую и запускаю $SERVICE ..."
    sudo systemctl unmask "$SERVICE" || true
    sleep 3   # дать модулю переподключиться
    sudo systemctl start  "$SERVICE" || true
    say "статус:"; systemctl is-active "$SERVICE" || true
fi
say "ГОТОВО. Если видео не поднялось — переподключите модуль по USB."
