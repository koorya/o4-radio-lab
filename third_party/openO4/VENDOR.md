# openO4 — вендоренный снимок

- **Оригинал:** https://github.com/oxyp1e/openO4
- **Коммит:** `46f10acababfeb35eab064341739d5dd57b83692` (2026-12-16)
- **Лицензия:** MIT (`LICENSE`).
- **Снимок:** рабочее дерево коммита без `.git`, `.venv`, `__pycache__`, `*.egg-info`.
- **Локальный вариант (не входит в коммит апстрима):** `ram-root-new.sh`, `ram-root-off.sh`,
  `ram-root.sh` — добавлены для юнита `O4-9BTKMB2001015A`: root-ADB в RAM через DUML-shell, без
  записи в `/vendor` (переименование/маскировка сервиса `dji-goggles@<юнит>`, отключение гейта
  `detect`). Остальные файлы соответствуют коммиту (рабочее дерево апстрима не изменено).

## Зачем нужен методике

- `ram-root-new.sh` / `ram-root-off.sh` — поднять и снять временный root-ADB.
- `openo4 shell` (DUML-транспорт по USB) — арбитр DUML: через него включается радио
  (`sysmode_client`) и выполняются команды на модуле.
- `openo4.duml` импортируют `scripts/tools/o4freq.py` и `scripts/tools/o4shell.py`.

Инструмент постоянной установки в `/vendor` (`openo4 install`) в методике **не используется**:
всё живёт в RAM и снимается перезагрузкой.

## Окружение (офлайн)

Вендоренный `pyusb` лежит в `../pyusb` (зависимость openO4). Без сети окружение собирается так
(проверено на Python 3.13):

```
cd third_party/openO4
python3 -m venv .venv
SP=$(ls -d .venv/lib/python*/site-packages)
printf '%s\n%s\n' "$PWD" "$PWD/../pyusb" > "$SP/o4_vendor.pth"
printf '#!/bin/sh\n"$(dirname "$0")/python" -c "import sys; from openo4.cli import main; sys.exit(main())"\n' > .venv/bin/openo4
chmod +x .venv/bin/openo4
.venv/bin/python -c "import openo4.duml, usb; print('ok')"
```

(.pth-файл добавляет `openO4` и `pyusb` в `sys.path`; обёртка `.venv/bin/openo4` заменяет
консольный скрипт из `pyproject.toml`. Venv машинно-зависим — в комплект не кладётся, создаётся на
хосте.)
