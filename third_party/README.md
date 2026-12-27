# Сторонние модули, на которые опирается методика

Здесь лежат снимки внешних репозиториев с GitHub, без которых методика не работает или на
материалах которых она построена. Каждый модуль — в своей папке со своим `VENDOR.md` и лицензией.

| Модуль | Оригинал | Коммит / версия, дата | Лицензия | Зачем нужен | Где используется |
|---|---|---|---|---|---|
| `openO4/` | https://github.com/oxyp1e/openO4 | `46f10ac` (2026-12-16) + локальные `ram-root-*.sh` | MIT | root-ADB в RAM (`openo4 shell` по DUML) и DUML-транспорт | `scripts/openo4/ram-root-*.sh`, `scripts/tools/o4freq.py`, `o4shell.py` (импорт `openo4.duml`) |
| `OpenDJI/` | https://github.com/LAP87/OpenDJI | `8ea7f4b` (2026-12-24) | MIT | справочник/образцы: контейнер IM*H и шифрование, загрузка образов LK, карта прошивки, шаблон AP-модуля расширения и Band-4 (G3) | `reference/01-platform.md`, `03-registers.md`, `06-firmware.md`; реализация — `scripts/s2door/`, `s2decrypt/`, `s2hook/live/build_imgs.py` |
| `fpv-fm-emulator/` | https://github.com/Zapadenec1982/fpv-fm-emulator | `19652c3` (2026-12-22) | MIT | эмпирические числа ЧМ-видео 5,8 ГГц (записи реального передатчика: 5,04/1,44 МГц, полярность, без предыскажения; не норматив) | `reference/07-ntsc.md`, параметры `scripts/s2fm_hw/scripts/gen_fm.py` |
| `pyusb/` | https://github.com/pyusb/pyusb (PyPI 1.3.1) | 1.3.1 | BSD-3-Clause | зависимость openO4 (USB-доступ) | `PYTHONPATH`/`site-packages` venv openO4 |

Снимки сохранены без `.git`, `.venv`, `__pycache__`; у `OpenDJI` исключён `findings/reversing/`
(~200 МБ бинарных дампов, не нужны). Подробности и локальные отличия — в `VENDOR.md` каждой папки.

## История и происхождение

Методика собрана, проверена и задокументирована на **этих конкретных вариантах** внешних
репозиториев — тех, что были доступны в интернете на момент работы стенда (декабрь 2026):
openO4 `46f10ac`, OpenDJI `8ea7f4b`, fpv-fm-emulator `19652c3`, pyusb 1.3.1. Оригиналы могут
измениться, потерять нужные ветки или исчезнуть; поэтому рабочие копии хранятся рядом, в
`third_party/`, и являются опорными. Ссылки на GitHub выше — для сверки, обновления и
указания авторства.

- **openO4** — в апстриме инструмент постоянной установки в `/vendor`; методика использует только
  его DUML-транспорт (`openo4 shell`, `openo4.duml`), а root-ADB поднимает RAM-only локальным
  вариантом `ram-root-new.sh` (добавлен к снимку, в апстрим-коммит не входит).
- **OpenDJI** — использован как справочник и образцы; собственные скрипты комплекта
  (`s2door/door.py`, `imah.py`, `s2decrypt/unwrap.py`, `stage_read.py`) код OpenDJI не импортируют.
- **fpv-fm-emulator** — прочитан как источник эмпирических параметров; его код не запускается.
- **pyusb** — взята версия из рабочего окружения openO4 (1.3.1).

Справочный источник без локальной копии: `earlynerd/tinkerglass-mod-fpvos` (и его форк
`bkleiner/tinkerglass-mod-fpvos`) — упомянут в `reference/04-descriptors-txdfe.md` как
ранний диалект дескриптора TXDFE; на момент работы репозитория локально не было, код комплекта
на него не ссылается.

## Окружение openO4 офлайн

Проверено на Python 3.13 без сети:

```
cd third_party/openO4
python3 -m venv .venv
SP=$(ls -d .venv/lib/python*/site-packages)
printf '%s\n%s\n' "$PWD" "$PWD/../pyusb" > "$SP/o4_vendor.pth"
printf '#!/bin/sh\n"$(dirname "$0")/python" -c "import sys; from openo4.cli import main; sys.exit(main())"\n' > .venv/bin/openo4
chmod +x .venv/bin/openo4
.venv/bin/python -c "import openo4.duml, usb; print('ok')"
```

`scripts/tools/o4freq`, `o4freq.py`, `o4shell.py` и `scripts/openo4/ram-root-*.sh` по умолчанию
ищут openO4 именно здесь (`third_party/openO4`); путь переопределяется переменной `OPENO4_DIR`.
Venv машинно-зависим и в комплект не входит — создаётся на хосте.

## Источники

- `~/projects/openO4` (клон, коммит `46f10ac`, + локальные `ram-root-*.sh`).
- `~/projects/o4-ntsc/re/od` (клон OpenDJI, коммит `8ea7f4b`).
- `~/projects/o4-ntsc/re/work/s2fm_spec/refs/fpv-fm-emulator` (клон, коммит `19652c3`).
- `~/projects/openO4/.venv/.../site-packages/usb` (pyusb 1.3.1).
