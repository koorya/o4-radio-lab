# Рабочий комплект скриптов `scripts/`

Самодостаточный набор для стенда: установка ЧМ-модуля расширения в радиомодуль DJI O4 Lite, выдача
синтетического NTSC-M в эфир и захват/анализ результата. Раскладка зеркалит рабочие папки
проекта. Все пути внутри комплекта — относительные (от расположения файла); референсные `KEK.bin` и
plain-пейлоады приложены (см. [Состав: что есть и чего нет](#состав-что-есть-и-чего-нет)).

## Каталоги

| Каталог | Назначение |
|---|---|
| `openo4/` | Временный root-ADB на модуле: `ram-root-new.sh` (поднять), `ram-root-off.sh` (откат). Всё в RAM, слетает после перезагрузки. |
| `s2ctl/` | Загрузчик Sparrow2: исходник `s2ctl.c` и готовый бинарь `s2ctl` (ARM aarch64, Android, NDK r27b). Пушится на модуль в `/data/local/tmp/o4ntsc`. |
| `s2ctl_scenarios/` | Сценарии для `s2ctl` (LK-дамп, UART/бод-скан, fbscan) и `run.sh SCRIPT [keep]` — прогон сценария с возвратом в сток. |
| `s2decrypt/` | Офлайн-расшифровка контейнеров IM\*H: `unwrap.py` (нужен `KEK.bin`, см. ниже). |
| `s2door/` | Хостовый драйвер сервисного тракта загрузки LK: `doordrv.py` (adb + `s2ctl fbcap`), генератор образов `door.py`, разбор IM\*H `imah.py`, парсер лога `parsecap.py`, дамп/скан LK (`lkdump.py`, `stage_read.py`, `blscan.py`) и утилиты (`dis.py`, `xref.py`). |
| `s2fm_hw/` | ЧМ-модуль расширения для железа: генератор таблиц `scripts/gen_fm.py`, сборка `scripts/mk_hook.sh`, захват/анализ (`cap.sh`, `level.sh`, `analyze_card.py`, `spectrum.py`, `events.py`, `times.py`, `p125.py`), оркестровка `scripts/run.sh`. Исходники модуля и `refs/`. |
| `s2hook/live/` | Установка на модуль: `install_hook.py` (стейджинг через сервисный тракт LK), `build_imgs.py` (сборка образов этапов), готовые образы `img/` (`ap/cp/dsp/l1c/scp.img`, `hook.img`). |
| `s2hook/refs/` | `door.py` — построение IM\*H-образов для `build_imgs.py` и `mk_hook.sh`. |
| `s2fm_spec/` | Численная и QEMU-модель ЧМ (офлайн): `gen_fm.py`, `fm_core/`, `emu/`, `tx_passband.py`, `extra.py`. |
| `tools/` | DUML через openO4 (вендоренный — в `../third_party/openO4`): обёртка `o4freq`/`o4freq.py` (несущая/частота), `o4shell.py` (команда на модуле), `tm.py`. HackRF: `hackrf_waterfall.py`, `hackrf_shared_cap.sh`, мониторы/генераторы `am_ntsc_monitor.py`, `ntsc_iq.py`. |

Ключевые управляющие файлы: `s2hook/live/install_hook.py`, `s2hook/live/build_imgs.py`,
`s2fm_hw/scripts/mk_hook.sh`, `s2fm_hw/scripts/run.sh`, `s2fm_hw/scripts/cap.sh`,
`s2fm_hw/scripts/analyze_card.py`, `s2door/doordrv.py`, `s2decrypt/unwrap.py`.

## Требования хоста

- `adb` (platform-tools); модуль доступен как `123456789ABCDEF`.
- `arm-none-eabi-gcc`, `-objcopy`, `-size`, `-nm` — для `mk_hook.sh`.
- `python3` + `numpy`, `scipy`, `Pillow` — для анализа захватов и моделей (`Pillow` — `analyze_card.py`, сохранение PNG).
- HackRF CLI: `hackrf_transfer` (захват), `hackrf_waterfall.py` (живой водопад).
- openO4 с venv (`pyusb`) — для DUML-транспорта `o4freq`/`o4shell`: исходник в `../third_party/openO4`,
  `pyusb` в `../third_party/pyusb`, сборка venv офлайн — `../third_party/README.md`.
- Сторонние модули (openO4, OpenDJI, fpv-fm-emulator, pyusb) и ссылки на их оригиналы на GitHub —
  `../third_party/README.md`.
- Собранный `s2ctl`, залитый на модуль в `/data/local/tmp/o4ntsc` (из `s2ctl/`).

## Порядок запуска

Команды — из `scripts/`.

**Короткий путь (юнит на build 29696, картинка и параметры не меняются).** Готовые образы и бинарь
модуля уже в комплекте: `s2hook/live/img/{ap,cp,dsp,l1c,scp}.img` + `img/hook.img` (ЧМ-модуль) и
`s2fm_hw/hook_fm_card.bin`. `run.sh` ничего не пересобирает. Шаги 2–4 (KEK, расшифровка, сборка
образов/модуля) можно пропустить и идти с шага 1 сразу к шагу 5 (`run.sh`).

1. **root-ADB.** `openo4/ram-root-new.sh` — временный root-ADB (без записи в `/vendor`).
   Откат — `openo4/ram-root-off.sh` (или перезагрузка модуля).
2. **KEK / расшифровка.** Положить `KEK.bin` (48 Б: TBIE+TKIE+FCIE) рядом и расшифровать стоковые
   образы в plain-пейлоады:
   `python3 -I s2decrypt/unwrap.py --kek-file KEK.bin --in <part>.img --outdir s2decrypt/out/plain/`.
   На выходе — `s2decrypt/out/plain/<part>_payload.bin`.
3. **build_imgs.py.** `cd s2hook/live && python3 -I build_imgs.py` — собирает `img/ap|cp|dsp|l1c|scp.img`
   из plain-пейлоадов и `img/hook.img` как AP-заглушку. Берёт пейлоады из `../../s2decrypt/out/plain/`.
   (В комплекте `img/` уже собраны ЧМ-модулем; шаг нужен при изменении пейлоадов/правок, и после него
   обязательно `mk_hook.sh`.)
4. **mk_hook.sh.** `cd s2fm_hw && scripts/mk_hook.sh [ключи gen_fm.py]` — пересобирает таблицы →
   `hook_fm_card.c` → `.elf`/`.bin` и **перезаписывает** `s2hook/live/img/hook.img` рабочим ЧМ-модулем.
   Порядок обязателен: сначала `build_imgs.py`, затем `mk_hook.sh` (иначе в `hook.img` останется AP-заглушка).
5. **run.sh.** `s2fm_hw/scripts/run.sh NAME SAMPLES` — reset, стейджинг готовых `img/*.img` через `install_hook.py`,
   старт AP с модулем расширения, настройка на R5 (`tools/o4freq`), затем захват (`cap.sh`).
6. **Захват/анализ.** `s2fm_hw/scripts/cap.sh NAME SAMPLES [LO_HZ]` — захват HackRF + лог модуля расширения;
   `s2fm_hw/scripts/level.sh` — уровень/шум по времени; `python3 -I s2fm_hw/scripts/analyze_card.py IQ OUT`
   — слепой ЧМ-декод захвата. Если рядом крутится `hackrf_waterfall.py`, скрипты сами приостанавливают
   его на время захвата (STOP/CONT).
7. **Возврат в сток.** `s2ctl_scenarios/run.sh <сценарий>` без `keep` возвращает штатное радио;
   `openo4/ram-root-off.sh` снимает root-ADB.

## Пути и переменные окружения

- Все внутренние связи — относительные от расположения файла (`HERE`/`$W`): `install_hook.py` →
  `../../s2door`, `build_imgs.py` → `../../s2decrypt/out/plain`, `run.sh` → `$W/../tools/o4freq`,
  `$W/../s2door`, `$W/../s2hook/live`, `mk_hook.sh` → `$W/../s2hook/live` и `../refs/door.py`,
  `gen_fm.py` → `refs/card.h`, `check.py` → каталог `s2fm_spec/`.
- `OPENO4_DIR` — каталог openO4 (по умолчанию `third_party/openO4` относительно файла):
  используется `tools/o4freq` (venv-python), `tools/o4freq.py`/`tools/o4shell.py` (`sys.path`) и
  `openo4/ram-root-*.sh` (`$OPENO4_DIR/.venv/bin/openo4`).
- `WF_PID` — pid внешнего `hackrf_waterfall.py` для `cap.sh`/`level.sh`; если не задан — автопоиск
  `pgrep -f hackrf_waterfall.py`; если демон не запущен, HackRF и так свободен.
- `LINES_N` — сколько строк лога `O4FM` показать в `cap.sh` (по умолчанию 12).
- Модуль: серийник `123456789ABCDEF`, рабочий каталог на устройстве `/data/local/tmp/o4ntsc`
  (`s2door/doordrv.py`). `s2door/live/` создаётся автоматически при импорте `doordrv`.

## Отличия от рабочих оригиналов

Таблица ниже — отличия рабочего комплекта от исходных рабочих папок проекта (`~/projects/...`).
Файлы этого репозитория побайтно совпадают с рабочим комплектом (кроме переписанных README).
Правки минимальные — только пути/зависимости/безопасность, алгоритмы не менялись.

| Файл | Что изменено |
|---|---|
| `s2hook/live/install_hook.py` | `DOOR` — `~/projects/.../s2door` → относительный `../../s2door`. |
| `s2hook/live/build_imgs.py` | `P` (plain-пейлоады) → `../../s2decrypt/out/plain`; поправлен docstring. |
| `s2fm_hw/scripts/run.sh` | запуск `o4freq` → `"$W/../tools/o4freq"` (вместо `cd ~/projects/o4-ntsc`). |
| `s2fm_hw/scripts/mk_hook.sh` | добавлен `mkdir -p out` (каталог модели создаётся сам). |
| `s2fm_hw/scripts/cap.sh` | жёсткий pid `3620559` → `WF_PID`/автопоиск с проверкой `kill -0`; `mkdir -p out`. |
| `s2fm_hw/scripts/level.sh` | то же безопасное обращение с pid водопада; `mkdir -p out`. |
| `tools/o4freq` | обёртка через `OPENO4_DIR` (default — `../../third_party/openO4`) и `o4freq.py` рядом. |
| `tools/o4freq.py`, `tools/o4shell.py` | `sys.path` → `OPENO4_DIR` (default — `../../third_party/openO4`). |
| `openo4/ram-root-new.sh`, `ram-root-off.sh` | `OPENO4` по умолчанию → `$SELF/../../third_party/openO4/.venv/bin/openo4`. |
| `s2fm_hw/hook_fm_card.bin` | возвращён в комплект готовый бинарь модуля (md5 `de10a8ff512afd09d0577823c2ded0f2`); `img/hook.img` — его образ. |
| `s2fm_spec/fm_core/check.py` | жёсткий путь `H=...` → каталог `s2fm_spec/` относительно файла. |
| `s2door/doordrv.py` | при импорте создаётся `s2door/live/` (`os.makedirs(..., exist_ok=True)`). |

## Проверено офлайн

- `py_compile` всех `.py` — rc=0.
- Selftest'ы: `s2decrypt/unwrap.py --selftest`, `s2door/imah.py selftest`,
  `s2door/parsecap.py --selftest` — все PASS (rc=0).
- `bash -n` на шелл-скриптах — ок.
- `mk_hook.sh` из нового места даёт бит-в-бит тот же модуль: `hook_fm_card.bin`
  (md5 `de10a8ff512afd09d0577823c2ded0f2`), `s2hook/live/img/hook.img`
  (md5 `60170a5228fe1a8a98253a23c783ee2a`); таблицы `fm_tab_850.h`
  и `hook_fm_card.c` совпадают с оригиналами.
- `build_imgs.py` воспроизводит `ap/cp/dsp/l1c/scp.img` бит-в-бит (проверено на временно
  подставленных пейлоадах; сами пейлоады и KEK в комплект не клались).
- Все шесть образов в `s2hook/live/img/` и `s2fm_hw/hook_fm_card.bin` совпадают с рабочими
  оригиналами. Контрольные суммы артефактов комплекта:

| Файл | md5 | SHA-256 |
|---|---|---|
| `s2fm_hw/hook_fm_card.bin` | `de10a8ff512afd09d0577823c2ded0f2` | `639b6f45108fd8bdc992ef38c549ca3213bf3c006bdf3aba90dda9759ca504d8` |
| `s2hook/live/img/ap.img` | `8c9526ef038b48519033890d7dc19b40` | `bc9ae6e9e8075770b3aee1fcd60777a96f6eede59beef243169a73ee0ebc23df` |
| `s2hook/live/img/cp.img` | `38236f6f8bbd487e319153dc1e6303ff` | `45d7ec49ba1f470e9e0fd9698fd86428efb9c3618f846942de2f26a2cfb5da79` |
| `s2hook/live/img/dsp.img` | `7e29a93dc7a8e29be2c71ca4fac46e74` | `90b751766644041d2ba4bb26832628b72b40563864db85b2261a43b93db9cc0e` |
| `s2hook/live/img/hook.img` | `60170a5228fe1a8a98253a23c783ee2a` | `f7621dae7f94dd901c9742c6e0083339835941d821152f72e06ed62138327f81` |
| `s2hook/live/img/l1c.img` | `bfc99820151c99a5ee2b6203343afeb6` | `fa0c0a1e34995f3a0c8b7cb39607e1731a61a15370353787be20e5cce8a65483` |
| `s2hook/live/img/scp.img` | `150899e097ca4baa25386174e758bea2` | `4d9a7cbd82bbeb63655af4655e10e47fd17d1603d60bd59902d5a87f8f282c5c` |
- Референсные `s2decrypt/out/plain/*_payload.bin` совпадают по SHA-256 с таблицей
  `reference/06-firmware.md` §3.4: ap `bd357a65…`, cp `da7c5bdb…`, dsp `cd901f94…`, l1c `f8a731dc…`,
  scp `05b28269…`; bootarea — `cd480e2ea18f4d57dd1c3870484d88dcb0b126b81dbea296318c2a61720f1323`.
- Вендоренный openO4 + pyusb: офлайн venv (Python 3.13, без сети) — `import openo4.duml, usb` ok,
  `openo4 --help` работает (см. `../third_party/README.md`).

## Требует железа

Стейджинг через сервисный тракт LK (`install_hook.py`, `run.sh`), настройка несущей
(`o4freq`/`o4shell`), захваты HackRF (`cap.sh`, `level.sh`, `analyze_card.py`), работа `s2ctl` на
модуле. Снятие KEK своего юнита (п. 4.1 README) нужно для другого юнита или другой сборки; с
референсным `KEK.bin` шаги 4.2–4.3 идут офлайн.

## Состав: что есть и чего нет

Приложены референсные `scripts/s2door/KEK.bin` (48 Б, KEK этого юнита) и plain-пейлоады
`scripts/s2decrypt/out/plain/*_payload.bin` (результат расшифровки; на другом юните KEK свой — его
снимают п. 4.1 README).

Намеренно отсутствуют: `__pycache__`/`*.pyc`, артефакты сборки (`*.elf`, build-мусор), venv openO4
(машинно-зависим — создаётся на хосте из `../third_party/openO4` + `../third_party/pyusb`).
Сами сторонние модули — в `../third_party/`.

## Источники

- `re/work/s2fm_hw/REPORT.md`, `re/work/s2hook/`, `re/work/s2door/`, `re/work/s2decrypt/`.
- `../third_party/README.md` — происхождение сторонних модулей.
