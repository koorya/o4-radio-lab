# O4 Lite: синтетический ЧМ NTSC-M 525i в эфире (стендовая доработка)

Открытая методика сообщества для радиомодуля DJI O4 Lite (Sparrow2, прошивка 01.00.04.00 / build
29696): на время стендового сеанса модуль переводится в штатные сервисные режимы производителя,
ключи шифрования берутся из его же RAM, из стоковых образов собирается тестовая сборка с модулем
расширения, и модуль выдаёт в эфир ЧМ NTSC-M 525i с испытательной таблицей (см. «Картинка») на
канале R5.

Подход известен в сообществе FPV/DJI-моддинга и опирается на публичные проекты (MIT):
[openO4](https://github.com/oxyp1e/openO4) — временный root-ADB в RAM и DUML-транспорт,
[OpenDJI](https://github.com/LAP87/OpenDJI) — формат IM\*H, карта прошивки и AP-модуль расширения
для Goggles 3, [fpv-fm-emulator](https://github.com/Zapadenec1982/fpv-fm-emulator) — числа стандарта
ЧМ-видео 5,8 ГГц; в [reference/04-descriptors-txdfe.md](reference/04-descriptors-txdfe.md) упомянут
также ранний диалект дескриптора TXDFE из `earlynerd/tinkerglass-mod-fpvos`. Для O4 Lite (build
29696) применяются те же штатные сервисные пути Sparrow2, что уже описаны сообществом для Goggles 3:
заводской тест-режим AMT, сервисный fastboot загрузчика LK, отладочный вызов L1C и слот таблицы
инициализаторов AP. Во флеш ничего не пишется.

Всё, что делается на модуле, живёт только в RAM радио: перезагрузка или снятие питания возвращают
сток. Детали (карты памяти, регистры, формат дескриптора TXDFE и IM\*H, стандарт ЧМ) не повторяются
здесь — ссылки на [reference/](reference/). Команды пишутся от корня комплекта; раскладка папок там
зеркалит рабочие (`s2fm_hw/`, `s2hook/live/`, `s2door/`, `s2decrypt/`, `tools/`, …), поэтому
относительные пути внутри `run.sh`/`install_hook.py` совпадают. Пути внутри комплекта относительные;
абсолютные пути хоста (`~/projects/...`) встречаются только в разделах «Источники». Переменные
окружения и отличия рабочего комплекта от исходных проектов — в [scripts/README.md](scripts/README.md).
Скрипты — из рабочего комплекта проекта. Контрольные суммы ключевых артефактов — в
[scripts/README.md](scripts/README.md).

## Картинка

![Испытательная таблица «HELLO O4 ANALOG»](reference/hello-o4-analog.png)

В этой версии передаётся **неподвижная** (статическая) испытательная таблица: один и тот же
чёрно-белый кадр 525 строк (в ЧМ-варианте — чересстрочные поля 525i, 240 строк картинки)
повторяется непрерывно; видео/камеры нет.

Как картинка попадает в радиотракт:

1. `scripts/s2fm_hw/card.h` — сама таблица: 240 строк по 489 отсчётов, сжатые RLE (`card_rle`),
   уровни в `card_pal` (sync, гашение, 14 градаций серого).
2. `gen_fm.py` разворачивает таблицу в кадр 525×976 и считает целочисленные таблицы ЧМ:
   `fm_inc[16]` (приращение фазы на градацию) и `fm_lut[1024]` (готовые слова I/Q) → `fm_tab_850.h`.
3. Модуль расширения (`hook_fm_card.c`, `fm_core.c`, AP-задача) каждый тик 1 мс пишет в кольцо
   в SHARERAM `0x73100000` слот I/Q: 976 отсчётов на строку, 15 360 на слот (15,36 Мвыб/с),
   амплитуда 850; фаза ЧМ сквозная (`g_ph`).
4. Стаб L1C (флаг `0x731C0637 = 1`) на каждый дескриптор TXDFE порта 0 переводит его в
   SHARERAM-DMA из банка `0x73100000` — дескриптор берёт сэмплы из кольца.
5. TXDFE → AFE TX (ЦАП) → RFIC0 (PLL, микшер, PA) → антенна; несущая — R5, 5806,5 МГц.

Подробно: [reference/07-ntsc.md](reference/07-ntsc.md) (§3–6), дескриптор и кольцо —
[reference/04-descriptors-txdfe.md](reference/04-descriptors-txdfe.md).

## 1. Что получается и критерий

В эфире на R5 (**5806,5 МГц**) — ЧМ NTSC-M 525i: синхроимпульс внизу по частоте, белое вверху, размах
sync→белое 5,0 МГц, без предыскажения и без цветовой поднесущей (картинка ч/б). На экране —
испытательная таблица с рисунка выше.

Критерий: аналоговый приёмник (телевизор) показывает эту таблицу — картинка есть
`[проверено]`. Параметры сигнала (размах, частоты, тайминги) — в [reference/07-ntsc.md](reference/07-ntsc.md).

Очки Goggles 3 в методике не используются. Всё volatile (модуль расширения и раскладка — в RAM радио).

## 2. Стенд и требования

**Модуль:** DJI O4 Lite, `ro.product.device=e3t_za530`, внешняя версия 01.00.04.00
(`ro.dji.build.version=10.00.17.07`, build 29696). USB-гаджет модуля `2ca3:0020`; радио поднимается на
внутренней шине модуля как `2ca3:1020` (снаружи `lsusb` его не видит). Подробности — [01-platform.md](reference/01-platform.md).

**Хост:** `adb`, `arm-none-eabi-gcc` (+`objcopy`, `size`, `nm`), `python3` (+`numpy`, `scipy`, `Pillow`),
venv openO4 (создаётся из `third_party/openO4` + `pyusb`, см.
[third_party/README.md](third_party/README.md); скрипты ищут его в `third_party/openO4`, путь
переопределяется `OPENO4_DIR`).

**Сторонние модули** — вендоренные снимки в `third_party/` (исходники и лицензии рядом):
- [openO4](https://github.com/oxyp1e/openO4) (`46f10ac`, MIT) — root-ADB в RAM и DUML-транспорт;
- [OpenDJI](https://github.com/LAP87/OpenDJI) (`8ea7f4b`, MIT) — справочник по формату IM\*H и
  шифрованию, загрузке образов LK, карте прошивки, шаблону AP-модуля расширения;
- [fpv-fm-emulator](https://github.com/Zapadenec1982/fpv-fm-emulator) (`19652c3`, MIT) — эмпирические
  числа ЧМ-видео 5,8 ГГц (записи реального передатчика, не норматив);
- [pyusb](https://github.com/pyusb/pyusb) (1.3.1, BSD-3-Clause) — зависимость openO4.

Это конкретные варианты, на которых методика собрана и проверена, пока они были доступны в интернете;
подробности и офлайн-сборка окружения — [third_party/README.md](third_party/README.md).

**Перед работой:**
- Следить за `/blackbox` на модуле: при переполнении (~99 %, ENOSPC) радио уходит с шины. Чистить
  только с ведома владельца стенда.
- Радио пишет калибровки во флеш через TM 0x503 **file 0/1 — туда НЕ писать**; разрешено только file 2
  (RAM-окно `im`) и только с данными (см. п. 10).

## 3. Стендовый доступ: root-ADB в RAM

Порядок строгий: **ребут → root-ADB → радио** (смена `sys.usb.config` после включения радио его гасит).

1. Поднять временный root-ADB в RAM (RAM-only, `/vendor` не меняется):
   ```
   scripts/openo4/ram-root-new.sh
   ```
   Проверка: `adb -s 123456789ABCDEF shell id` → `uid=0`.
2. Включить радио из DUML-shell (контекст `dji_services`; из adb su:s0 `sysmode_client` не работает):
   ```
   third_party/openO4/.venv/bin/python scripts/tools/o4shell.py \
       'sysmode_client -e usb_disconnect --event; sleep 8; lsusb | grep 2ca3'
   ```
   Проверка радио (на хосте `lsusb` его нет — читать на модуле):
   `adb -s 123456789ABCDEF shell cat /sys/bus/usb/devices/2-1/idProduct` → `1020`.
3. Положить управляющую утилиту `s2ctl` на модуль:
   ```
   adb -s 123456789ABCDEF push scripts/s2ctl/s2ctl /data/local/tmp/o4ntsc/s2ctl
   adb -s 123456789ABCDEF shell chmod 755 /data/local/tmp/o4ntsc/s2ctl
   ```
   `s2ctl` открывает `/dev/ttyS5` радио и шлёт fastboot-команды (`agent`, `reset`, `brload`, `fb`,
   `fbcap`, `cap`, `fbcmd`), см. [05-interfaces.md](reference/05-interfaces.md).

## 4. Подготовка образов

Образы строятся из **расшифрованных стоковых разделов своего юнита**. Нужен его KEK.

> **Короткий путь (юнит на build 29696, картинка и параметры не меняются).** Готовые образы уже
> лежат в комплекте: `scripts/s2hook/live/img/{ap,cp,dsp,l1c,scp}.img` и `img/hook.img` (ЧМ-модуль
> расширения `hook_fm_card`), `scripts/s2fm_hw/hook_fm_card.bin`. `run.sh` ничего не пересобирает — только
> раскладывает эти файлы. Поэтому шаги 4–5 можно пропустить и идти сразу к шагу 6. Шаги 4–5 нужны,
> если юнит другой сборки, картинку/параметры меняют (`mk_hook.sh`) или образы пересобираются из
> своих KEK/payload'ов.
>
> **Длинный путь (шаги 4–5) — в репозитории.** Референсные `scripts/s2door/KEK.bin` (KEK этого юнита,
> 48 Б) и расшифрованные payload'ы `scripts/s2decrypt/out/plain/*_payload.bin` приложены: шаги 4.2–4.3
> воспроизводятся офлайн, без железа, и служат сверкой. Для другого юнита KEK свой — его получают п. 4.1.

**4.1. Получить KEK своего юнита.** KEK (3×16 Б: TBIE/TKIE/FCIE) появляется в RAM LK после
`flash modem-pub_key` (mode 2) по адресам `0x611149a8` / `0x611149c0` / `0x611149d8`. Чтение —
стендовая 32-чанковая проба через сервисный тракт LK в mode 2 (`stage_read.py`, рецепт — `s2kek/REPORT.md`):
```
cd scripts/s2door
python3 -I stage_read.py 0x611149a8 48 KEK.bin      # 48 Б = 3 ключа
```
`stage_read.py` сам переводит LK в fastboot (`reset; brload; fb`); если радио ещё под агентом —
предварительно `s2ctl` с `agent 0` (как в `install_hook.py fresh`).
`KEK.bin` держать `0600`; байты ключей в текстовые документы не вносить. Референсная копия KEK этого
юнита — `scripts/s2door/KEK.bin` (на другом юните KEK свой). Формат и схема —
[06-firmware.md](reference/06-firmware.md).

**4.2. Расшифровать стоковые образы.** Снять `ap/cp/dsp/l1c/scp/bootarea` из
`/vendor/modem_firmware/sparrow2/` и расшифровать (`content_key = AES-128-ECB-Decrypt(K_TBIE, hdr+0x30)`,
payload AES-128-CTR):
```
cd scripts/s2decrypt
mkdir -p bin out/plain
adb -s 123456789ABCDEF pull /vendor/modem_firmware/sparrow2/ap.img bin/ap.img   # и cp,dsp,l1c,scp,bootarea
for f in ap cp dsp l1c scp bootarea; do
  python3 -I unwrap.py --kek-file ../s2door/KEK.bin --in bin/$f.img --outdir out/plain/ --json out/plain/${f}_summary.json
done
```
Контроль: у всех совпадает `plain_cksum` (ap `0x46cf91a5`, cp `0x8240e8bd`, dsp `0x5d266452`,
l1c `0x3a0fea61`, scp `0x4c8a41ac`, bootarea `0x3e86cba7`). Payload'ы — в `out/plain/*_payload.bin`
(референсные лежат в `scripts/s2decrypt/out/plain/`; SHA-256 — [06-firmware.md](reference/06-firmware.md), §3.4).

**4.3. Собрать stage-образы:**
```
cd scripts/s2hook/live
python3 -I build_imgs.py        # -> img/{ap,cp,dsp,l1c,scp,hook}.img
```
Что делает: заменяет указатель слота AP `0x898` (стоковое `0x0000b075` → `0x00058001`, точка входа
модуля расширения), встраивает расширение Band-4 в L1C (расширение частотной таблицы, проверка
`*(0x71047254)==0x0a8009eb`), пересобирает каждый раздел в plaintext-контейнер IM\*H v2. Детали адресов —
[06-firmware.md](reference/06-firmware.md), Band-4 — [03-registers.md](reference/03-registers.md).

> `build_imgs.py` берёт payload'ы из `scripts/s2decrypt/out/plain/` (результат п. 4.2).

## 5. Сборка модуля расширения

`build_imgs.py` кладёт в `img/hook.img` АМ-модуль (`hook_ntsc2.bin`). Поэтому **сначала `build_imgs.py`,
потом `mk_hook.sh`** — последний перезаписывает `hook.img` ЧМ-модулем:
```
cd scripts/s2fm_hw
scripts/mk_hook.sh
```
Цепочка: `gen_fm.py --hook --ampl 850 --emit-h fm_tab_850.h` (таблицы фаз/LUT) → `mk_c.py`
(собирает `hook_fm_card.c` из каркаса `refs/hook_fm15.c` + `fm_core.c` + `fm_tab_850.h` + `card.h`) →
`arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -O2 … -T refs/hook.ld` → `hook_fm_card.bin` → `door.build`
в `../s2hook/live/img/hook.img` (чанк BLLK → `0x58000`). Размер `.bin` ≤ 0x8000.

Проверка: в выводе — строка `fm_tab_850.h`, размер elf (`arm-none-eabi-size`), `o4hook_entry`,
финальный `md5sum` для `hook_fm_card.bin` и `hook.img`. Устройство модуля — [07-ntsc.md](reference/07-ntsc.md).

## 6. Установка и запуск

Одной командой — сборка раскладки, старт AP с модулем расширения, настройка R5 и лог модуля:
```
cd scripts/s2fm_hw
scripts/run.sh ИМЯ
```
`run.sh` делает по шагам:

1. `doordrv.py raw reset` — сброс радио.
2. `install_hook.py fresh routes hook ap stage_all`:
   - **fresh** — `s2ctl agent 0; reset; brload /vendor/.../bootarea.img; fb` — ввести LK в
     сервисный fastboot (`18d1:d00d`);
   - **routes** — `[0x6110bca4] ← 21 57 57 57`: route-байт AP `0x6110bca5` = `0x57`, чтобы раскладка
     AP не переходила сразу в AP;
   - **hook** — записать `img/hook.img` по `0x58000`;
   - **ap** — разложить `img/ap.img` (слот `0x898` уже заменён на `0x58001`);
   - **stage_all** — разложить остальные образы и сырые разделы: `scp.img`, затем сырьё из
     `/vendor/modem_firmware/sparrow2/` (`share_info.bin`, `amt.bin`, `pwr.bin`, `cp_nvram.bin`,
     `rf_nvram.bin`, `ipc.bin`), затем `dsp.img`, `l1c.img`, `cp.img`, `ap.img`.
3. `install_hook.py armtrig` — запись route-байта dsp `[0x6110bcac] ← 0x06` и тем же `flash:modem-sparrow-dsp`
   запускает `arch_chain_load(0x400)` → старт AP; `do_system_init` вызывает модуль расширения по `0x58000`.
4. пауза ~8,5 с (радио поднимается до `1020`).
5. `o4freq R5` — AMT-несущая 5806,5 МГц (R5 5806 → NF+0,5). Модуль расширения на 14-й секунде своей
   работы ставит стаб (`0x7313E000`) и CTL (`0x732F0000`, `mode=2, period=61440`) и переводит посылку
   AMT на кольцо DMA 4×0xF000 Б (`0x73100000`, LEAD 2, 15,36 Мвыб/с). Раскладка памяти —
   [02-memory.md](reference/02-memory.md), регистры — [03-registers.md](reference/03-registers.md),
   дескриптор — [04-descriptors-txdfe.md](reference/04-descriptors-txdfe.md).
6. `cap.sh ИМЯ` — снять 3 с лога модуля расширения (`out/cap_ИМЯ.bin`).

**Признаки успеха:** `Verify OK` по всем образам (в `out/stage_ИМЯ.txt`), строки `[O4HOOK]`/`O4FM` в
`ttyS5`, радио `1020`, в логе модуля `L0` и счётчик слотов с шагом 1.

## 7. Проверка

Приёмник: аналоговый телевизор, канал R5 (5806,5 МГц). На экране — испытательная таблица с
рисунка выше (картинка есть) `[проверено]`.

Лог модуля (`out/cap_ИМЯ.bin`, строки `O4FM`): `L0` (нет лагов), счётчик слотов с шагом 1, ~107 тыс.
тактов на слот (из 624 тыс.), очередь порта 2 дескриптора.

Параметры сигнала и численная модель — в [reference/07-ntsc.md](reference/07-ntsc.md).

## 8. Если на приёмнике нет картинки

Менять по одному параметру, в таком порядке; после каждого — `scripts/run.sh ИМЯ`:

| Симптом | Команда |
|---|---|
| Негатив или срыв синхронизации | `scripts/mk_hook.sh --polarity -1` |
| Бледно, слабая синхронизация | `scripts/mk_hook.sh --dev-pp 6.5` (пробовать 6–7) |
| Приёмник стоит на 5806,0 и шумит | `scripts/mk_hook.sh --offset -0.5` |

Обычный вариант возвращает `scripts/mk_hook.sh` без ключей. Все три проверены только в численной
модели (см. [reference/07-ntsc.md](reference/07-ntsc.md), §1 и §4.1), в эфире — нет. Надпись
«5806.5» в таблице от `--offset` не меняется.

## 9. Выключение и возврат в сток

```
cd scripts/s2door
python3 -I doordrv.py raw 'agent 1;reset;up'
```
Передача прекратится, радио вернётся в сток (`1020`). Модуль расширения жил только в RAM. Для полной
гарантии стока — перезагрузить модуль.

## 10. Ограничения и известные проблемы

- Перед `reset; brload` обязателен `s2ctl agent 0` (это делает `install_hook.py fresh`); иначе
  сервисный тракт LK не откроется.
- Из модуля расширения **не читать неизвестные регистры AP** — чтение `0x500130d8/dc`, `0x52000828`
  роняет AP.
- Следить за `/blackbox`: переполнение (ENOSPC) снимает радио с шины.
- `dji_mb_ctrl` вызывать только с таймаутом ответа `-o <мкс>` (иначе ответ не ждётся); `o4freq`/`o4shell`
  это делают сами.
- TM 0x503: писать **только file 2** (RAM-окно `im`) и **только с данными** — header-only портит
  целевой буфер, а file 0/1 — это флеш с калибровками (порча `amt.bin`/`nvram`).
- Радио на внутренней шине — в `lsusb` хоста его нет; жив/нет проверять через
  `cat /sys/bus/usb/devices/2-1/idProduct`. Номера USB-устройств на шине модуля сдвигаются при каждом
  перезапуске радио.

## Источники

Ссылки вида `re/work/...` — внутренние рабочие отчёты стенда (в комплект не входят); `notes/...` —
заметки проекта.

- `re/work/s2fm_hw/REPORT.md` — ЧМ-модуль 525i, эфир R5, числа приёмки.
- `re/work/s2fm_prep/REPORT.md` — DMA TXDFE 15,36 Мвыб/с, кольцо/стаб/CTL, рецепт.
- `re/work/s2fm_spec/REPORT.md` — стандарт ЧМ, генератор, дескриптор.
- `re/work/s2hook/REPORT.md` — точки входа AP, route-таблица LK, рецепт установки через сервисный тракт LK.
- `re/work/s2kek/REPORT.md`, `re/work/s2decrypt/REPORT.md`, `re/work/s2door/REPORT.md` — KEK,
  расшифровка, офлайн-утилиты IM\*H.
- `re/work/s2ram/REPORT.md`, `re/work/newmod/REPORT.md`, `re/work/s2ntsc_live/REPORT.md` — сервисный
  тракт LK, юнит, устойчивость/заворот ±1024.
- `notes/openo4-root.md`, `notes/adb.md`, `notes/AGENTS.md` — root-ADB, DUML, грабли.
- `third_party/` — вендоренные openO4, OpenDJI, fpv-fm-emulator, pyusb; оригиналы на GitHub и
  офлайн-сборка окружения — [third_party/README.md](third_party/README.md).

## Что не проверено

- Варианты `mk_hook.sh` из п. 8 — только в модели.
- Хвост DMA-посылки: за прогон она не заканчивается.
- Полоса передатчика дальше ±3,5 МГц от несущей; точка заворота ±1024 относительно интерполятора.

## Лицензия

Собственные материалы (документация и скрипты) — MIT, см. [LICENSE](LICENSE). Сторонние модули в
`third_party/` — под их лицензиями (`LICENSE` в каждой папке). Образы в `scripts/s2hook/live/img/`
собраны из стоковых образов своего юнита (build 29696).
