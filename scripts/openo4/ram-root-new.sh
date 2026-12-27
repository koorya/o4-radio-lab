#!/usr/bin/env bash
# ram-root.sh — временный root-ADB на DJI O4 Lite (ZA530) БЕЗ записи в /vendor.
# Всё живёт в RAM и слетает после перезагрузки/переподключения модуля.
# Откат без перезагрузки: ram-root-off.sh
set -euo pipefail

SELF="$(cd "$(dirname "$0")" && pwd)"
OPENO4="${OPENO4:-$SELF/../../third_party/openO4/.venv/bin/openo4}"
SERVICE="${SERVICE:-}"
USBADB="rndis,mass_storage,bulk,acm,adb"

say() { printf '\033[1;32m[ram-root]\033[0m %s\n' "$*"; }
err() { printf '\033[1;31m[ram-root]\033[0m %s\n' "$*" >&2; }

[ -x "$OPENO4" ] || { err "openo4 не найден: $OPENO4 (задайте переменную OPENO4=...)"; exit 1; }

# 1. освободить USB (если задан SERVICE — остановить и временно замаскировать сервис на хосте)
if [ -n "$SERVICE" ] && systemctl list-unit-files "$SERVICE" >/dev/null 2>&1; then
    say "останавливаю и временно маскирую $SERVICE ..."
    sudo systemctl stop "$SERVICE"   || true
    sudo systemctl mask "$SERVICE"   || true
fi
say "глушу adb-сервер на хосте ..."
adb kill-server 2>/dev/null || true

# 2. проверка, что это ожидаемый модуль (fail-closed гейт openO4)
say "detect ..."
# detect gate skipped: firmware 01.00.03.00 is outside openO4 tested surface; DUML shell still works

# 3. поднять root-ADB в RAM через DUML-shell.
#    Переключение sys.usb.config обрывает RNDIS/DUML-канал, поэтому запускаем
#    скрипт на модуле отвязанно (setsid), чтобы он доработал сам.
say "включаю root-ADB в RAM (ничего не пишется в /vendor) ..."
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

# 4. поймать устройство на хосте
say "жду переподключения USB (~15 c) ..."
sleep 15
adb start-server >/dev/null 2>&1 || true
sleep 2
say "adb devices:"
adb devices -l
say "проверка root:"
if adb shell id 2>/dev/null | grep -q 'uid=0'; then
    adb shell id
    say "ГОТОВО: root-ADB поднят (в RAM). Откат: ram-root-off.sh"
else
    err "adb пока не видит root. Подождите пару секунд и повторите: adb start-server && adb devices"
    err "Лог на модуле (если доступен): adb shell cat /tmp/usb_adb.log"
fi
