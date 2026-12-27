# 06. Прошивка, образы и статика (build 29696)

Раскладка прошивки радио `/vendor/modem_firmware/sparrow2/`, формат контейнера IM\*H v2, шифрование
TBIE/TKIE/FCIE и статика расшифрованных образов build 29696 (AP, LK, L1C/L1C2, CP, SCP, DSP), а также
процедура получения своих plaintext-образов. Карта памяти, куда образы ложатся, — в
[02-memory.md](02-memory.md); карты регистров — в [03-registers.md](03-registers.md); интерфейс
загрузчика/верификатора LK и сервисный тракт загрузки — в [05-interfaces.md](05-interfaces.md); дескриптор
и банк DMA — в [04-descriptors-txdfe.md](04-descriptors-txdfe.md).

Статусные пометки: `[проверено]` — на модуле/в эфире; `[по коду]` — статический разбор образов/кода;
`[модель]` — QEMU/численная модель; `[гипотеза]` — не подтверждено. Легенда — в [README.md](README.md).
**Байты ключей/KEK в документацию не включаются** — только адреса, имена, формат и порядок получения.

Build модуля — **29696** (`SPARROW2_ZA530_TEST`, LK `P4DKF_LOCAL`, AP собран позже G3-варианта
`za530_lite`). Контейнеры `ap/cp/dsp/l1c/scp` по SHA-256 совпадают с эталоном O4 Air Unit build 29696.

---

## 1. Раскладка `/vendor/modem_firmware/sparrow2/`

При старте радио хост шлёт по USB-fastboot 12 образов (`modem-pub_key`, `scp`, `info`, `amt`, `pwr`,
`cpnvram`, `rfnvram`, `ipc`, `dsp`, `l1c`, `cp`, `ap`); LK верифицирует и раскладывает их по чанк-таблицам
(IM\*H) или по cmd-адресам (сырые SDRH). Образы свежие на каждый старт. [проверено]

### 1.1. Файлы и разделы

| Файл | Тип | id раздела (`flash:modem-sparrow-*`) | Содержимое |
|---|---|---|---|
| `ap.img` | IM\*H | `ap` (0xB) | AP (Cortex-M7), VA `0x400` |
| `cp.img` | IM\*H | `cp` (0xA) | CP (BLLK `0x70000000` + CP2) |
| `l1c.img` | IM\*H | `l1c` (0x11) | L1C (BLLK `0x71000000` + L1C2 overlay) |
| `dsp.img` | IM\*H | `dsp` (0x12) | DSP (CEVA-X), load `0x73200000` |
| `scp.img` | IM\*H | `scp` (0x14) | SCP, load `0x62000000` |
| `bootarea.img` | IM\*H (@`0x400`) | `pub_key` | LK-стадия (`0x61100000`) + BLFA (`0x57000`) |
| `share_info.bin` | SDRH | `info` (0x13) | общая информация |
| `amt.bin`, `pwr.bin`, `cp_nvram.bin`, `rf_nvram.bin`, `ipc.bin` | SDRH | `amt`/`pwr`/`cpnvram`/`rfnvram`/`ipc` | калибровки/nvram/IPC |

`bootarea.img` предварён `0x400` Б `ImgRSAPublicKey96`; сам контейнер — с `+0x400`. file 0/1 в TM `0x503`
(`amt.bin`/`rf_nvram`) — флеш с калибровками, восстанавливаются из `backup/cali/`. [по коду]/[проверено]

### 1.2. Куда LK раскладывает сырые SDRH (cmd-адреса)

| Раздел | Адрес | Примечание |
|---|---|---|
| `amt` | `0x73005000` | len `0x68800` |
| `pwr` | `0x73000000` | 15 × `0x2000` |
| `rfnvram` | `0x73002800` | |
| `cpnvram` | `0x61000800` | |
| `ipc` | `0x61000000` | |

IM\*H-образы (`scp/l1c/cp/dsp/ap`) раскладываются по чанк-таблице (§4) с «kick off …» для scp/l1c/cp
(dsp без «kick off»). [проверено]

---

## 2. Контейнер IM\*H v2

Единый формат `ap/cp/dsp/l1c/scp/bootarea`: `magic IM*H` + заголовок + область подписи (`0x180`) +
payload. Разбор/сборка — `imah.py`/`door.py`; офлайн-дешифровка — `unwrap.py` (§3).

### 2.1. Таблица полей заголовка

Смещения от начала контейнера (`bootarea` — `+0x400`). «Вендорское» — то, что стоит в образах модуля.

| Смещение | Разм. | Поле | Вендорское значение | Тестовый образ (mode 0) |
|---|---|---|---|---|
| `+0x00` | 4 | magic | `IM*H` (`0x482a4d49`) | `IM*H` |
| `+0x04` | 4 | header_version | `2` | `2` |
| `+0x08` | 4 | size | = total_size (= `+0x1C`) | считается |
| `+0x0C` | 4 | product_id | `0x00b10000` (модем Sparrow2) | `0xb10000` |
| `+0x10` | 4 | header_size | `0xC0 + 0x20·N` (`0xE0` при 1, `0x100` при 2 чанках) | считается |
| `+0x14` | 4 | signature_size | `0x180` | `0x180` |
| `+0x18` | 4 | payload_size | `align_up(max(rel+len), 32)` | считается |
| `+0x1C` | 4 | total_size | `header_size+signature_size+payload_size` (кратно 32) | считается |
| `+0x20` | 4 | format_flags | `0x01000000` | `0x01000000` |
| `+0x24` | 4 | scb/role | `0x00000003` (⇒ `hdr[0x26]==0`) | `03 00 00 00` |
| `+0x28` | 4 | **auth** | `PRAK` (RSA-3072) | `PRAK` (в mode 0 RSA не проверяется) |
| `+0x2C` | 4 | **enc** | `TBIE` (у всех 6 образов) | `TBIE` |
| `+0x30` | 16 | scramble_key_encrypted | обёрнутый content key (уникален на файл) | нули |
| `+0x40` | 32 | name | `ap`/`cp`/`dsp`/`l1c`/`scp`/`bootloader` | имя раздела ≤ 32 Б |
| `+0x60` | 4 | aux fourcc | `TBLD` (у `scp` — `TSCP`) | 0 |
| `+0x64` | 4 | aux field0 | `0` (у `scp` `0x02030000`) | 0 |
| `+0x68` | 4 | aux build-date | упакованная дата сборки | 0 |
| `+0x6C` | 4 | **encr_cksum** | `−(sum32(hdr)+sum32(payload))` (word-sum; проверяется всегда) | считается |
| `+0x90` | 8 | entry_point | addr первого чанка; `bootarea` `0x61100de5` | addr первой секции |
| `+0x98` | 4 | **plain_cksum** | word-sum LE u32 по plaintext payload | считается |
| `+0x9C` | 4 | chunk_count (N) | 1 или 2 (≤ 32) | N секций |
| `+0xA0` | 32 | **payload_digest** | SHA-256 **шифрованного** payload | считается |
| `+0xC0` | `0x20·N` | таблица чанков | см. §2.2 | строится |

> `bootarea`: поле шифрования (`+0x2C`) = `TBIE` (не `TBLD`; `TBLD` — fourcc aux-дескриптора в `+0x60`).
> Расшифровывается тем же ключом TBIE (слот 0). [по коду]

### 2.2. Чанки и таблица (`rel`)

Запись чанка (`0x20` Б, с `+0xC0`): `tag[4]`, `rel u32` (смещение в payload), `len u32`, `flags u32` (0),
`addr u64` (адрес загрузки), `reserved u64` (0). Данные ложатся по `rel` (выровнен на 32),
`payload_size = align_up(max(rel+len), 32)`. Чанки вендорских образов:

| Файл | чанк | rel | len (Б) | addr загрузки |
|---|---|---|---:|---|
| `ap` | `BLLK` | `0x0` | 352 380 | `0x400` |
| `cp` | `BLLK` / `CP2` | `0x0` / `0x6e4e0` | 451 800 / 56 808 | `0x70000000` / `0x733ca000` |
| `dsp` | `BLLK` | `0x0` | 255 040 | `0x73200000` |
| `l1c` | `BLLK` / `L1C2` | `0x0` / `0x4caa0` | 314 012 / 331 516 | `0x71000000` / `0x73018000` (конец `0x73068EFC`) |
| `scp` | `BLM0` | `0x0` | 38 116 | `0x62000000` |
| `bootarea` | `BLLK` / `BLFA` | `0x0` / `0x15040` | 86 064 / 128 | `0x61100000` / `0x57000` |

### 2.3. Правила сборки тестового контейнера (mode 0)

Для сервисного пути LK (mode 0, `door.build`): `magic IM*H`, `product 0xb10000`, `header_size = 0xC0+0x20·N`,
`signature_size 0x180`, `hdr[0x24..0x27]=03 00 00 00` (`hdr[0x26]==0`), `auth PRAK`, `enc TBIE`.
Обязателен корректный **`encr_cksum` (+0x6C)** (§2.1, иначе `checksum verify failed`). Имя (`+0x40`)
должно совпадать с именем раздела в `flash:` (суффикс `_NNNN` LK обрезает). Payload — plaintext.
`plain_cksum/digest` заполняются для совместимости (в mode 0 их проверка шунтируется). Загрузчик пишет по
`chunk.addr`; `src = payload_base + rel` (см. [05-interfaces.md](05-interfaces.md), §3). Имя пула для
записи RAM — `dsp` (route-байт dsp держать `0x57` до триггера). `imah.py` и `door.py` проходят самотест
(1 и 32 секции; `off=0x400` для bootarea находится по magic). [по коду]/[проверено]

---

## 3. Шифрование образов (TBIE/TKIE/FCIE)

Корневой ключ — в eFuse радиочипа (чтение закрыто битом 25 `0x4804003c`, не достать). Производные
per-unit KEK появляются в RAM LK (таблица `0x611149a8`, см. [05-interfaces.md](05-interfaces.md), §3.4)
после `flash modem-pub_key`.

### 3.1. Схема

1. **content_key = AES-128-ECB-Decrypt(K_fourcc, hdr[+0x30:+0x40])** — `K_fourcc` выбирается по fourcc
   в `+0x2C`: `TBIE`→слот 0, `TKIE`→1, `FCIE`→2 (у всех 6 образов — `TBIE`, слот 0).
2. **payload** с файл-смещения `header_size + signature_size`, длиной `payload_size`, расшифровывается
   **AES-128-CTR** единым потоком: counter-блок = `12 нулевых Б nonce ‖ BE32(counter)`, `counter` с 0,
   +1 на каждые 16 Б.
3. Контроль: `plain_cksum (+0x98)` — word-sum LE u32 по **plaintext** payload; `digest (+0xA0)` — SHA-256
   **шифрованного** payload (не plaintext).

[по коду]/[проверено]

### 3.2. KEK

Файл KEK — 48 Б = 3 × 16 Б в порядке **TBIE, TKIE, FCIE** (`unwrap.py --kek-file`). Берётся из таблицы
`0x611149a8` (3 записи × `0x18`: 16-Б ключ + fourcc-id `+0x10`). Байты в текстовые документы не
вносятся; референсная копия этого юнита — `scripts/s2door/KEK.bin`. [проверено]

### 3.3. `unwrap.py` и известные ложные «NOT verified»

- Запуск: `python3 -I unwrap.py --kek-file KEK.bin --in X.img --outdir plain/`; `--selftest` (NIST
  AES-128 ECB/CTR + покрытие потока + round-trip, PASS); `--struct` (разбор без ключа).
- `unwrap.py` по всем 6 контейнерам печатает «NOT verified», **хотя расшифровка корректна**: он сверяет
  `digest (+0xA0)` только с plaintext-кандидатами, а в образах digest = SHA-256 **ciphertext**. При этом
  `plain_cksum (+0x98)` сходится (word-sum LE по plaintext) и SHA-256 расшифрованного payload совпадает с
  эталонной таблицей — обе контрольные суммы на самом деле верны. [проверено]

### 3.4. SHA-256 расшифрованных payload (build 29696)

| Образ | payload, Б | plain_cksum (+0x98) | SHA-256 расшифрованного payload |
|---|---:|---|---|
| ap | 352 384 | `0x46cf91a5` | `bd357a65ceca0ce6a396ea4a1026114674fc01379f728440c89d4ca9925aa116` |
| cp | 508 640 | `0x8240e8bd` | `da7c5bdb4572c2064f66591360421310e2aa8d1c23f7d87261f025c821d8454b` |
| dsp | 255 040 | `0x5d266452` | `cd901f94be3dd2507cbd55da973b9f0d295e3bc9449b12e3dc91081d4325f0a5` |
| l1c | 645 536 | `0x3a0fea61` | `f8a731dcc0aca38e66a9feb8093deffdaa35b5e0ea2212cdad89271ca6a7532f` |
| scp | 38 144 | `0x4c8a41ac` | `05b28269bbe4f279be717c80fbac310db71e8b9c09fa206136d8c86825433e9a` |
| bootarea | 86 208 | `0x3e86cba7` | (эталона нет; `BLLK` = живой LK-дамп на 85 940/86 064 Б) |

Все `plain_cksum` совпали с полем заголовка; `bootarea_BLLK` отличается от живого LK-дампа только в
124 Б (рантайм-заполняемые указатели, в образе нули). [проверено]

Референсные файлы `scripts/s2decrypt/out/plain/*_payload.bin` приложены (SHA-256 совпадают с
таблицей; `bootarea_payload.bin` — `cd480e2ea18f4d57dd1c3870484d88dcb0b126b81dbea296318c2a61720f1323`).

---

## 4. Статика образов 29696

Расшифрованные payload в `out/plain/`. VA: AP = off+`0x400`; LK = off+`0x61100000`; L1C = off+`0x71000000`;
L1C2 = off+`0x73018000`.

### 4.1. AP (`ap_BLLK.bin`, VA `0x400`, 352 380 Б, конец `0x5647C`)

- **`do_system_init` `0x0000f8e8`** — цикл по таблице инициализаторов `0x81c..0x8a4` (17 пар
  `{name_ptr, func_ptr}`, шаг 8 Б). Слот `0x898` — func-ptr записи `bsp_version_init` (стоковое
  `0x0000b075`); `0x8a0` — `omc_init` (`0x00024e7d`). Замена `[0x898]=X|1` ставит точку входа модуля
  расширения. [по коду]
- **Опорные символы:** `AP_LOG 0x00006a99`, `KAL_TASK_CREATE 0x00020355`, `VTASK_DELAY 0x00035cc1`,
  `XTASK_GET_TICK 0x00039d29`, `DEV_FIND_NAME 0x0000ee11`, `DEV_OPEN_ID 0x0000ee6d`, `DEV_READ 0x0000ee99`,
  `DEV_WRITE 0x0000ef25`. Вектор AP `0x400` (SP `0x2006e500`, entry `0x37ad`). [по коду]
- **MPU:** R0 `0x0..0xFFFFF` RX (ITCM), R4 `0x61000000..0x61200000` RW/XN (`.bss` модуля расширения — `0x61180000`),
  R1 DTCM `0x20000000`, Ra SHARERAM `0x73000000`. Свободный исполняемый ITCM — `0x58000..0x5FFFF`. [по коду]

### 4.2. LK (`bootarea_BLLK.bin`, VA `0x61100000`, 86 064 Б)

| Объект | Адрес |
|---|---|
| вектор / буфер download | `0x61100000` / `0x61128000` |
| диспетчер flash | `0x61103916` |
| таблица имён разделов | `0x61107c04` |
| route `tbb` / таблица байтов | `0x6110bca0` / `0x6110bca4` |
| путь загрузки AP / `arch_chain_load` | `0x6110bcb0` / `0x61100bbc` |
| верификатор IM\*H / загрузчик чанков | `0x6110b050` / `0x6110ad80` |
| `memcpy` / `boot_verify_init` | `0x6110877a` / `0x61103734` |
| таблица KEK / count | `0x611149a8` / `0x611149f0` |

Маршруты, ветвление верификатора по keyid и сервисный тракт LK — в [05-interfaces.md](05-interfaces.md), §3. [по коду]

### 4.3. L1C / L1C2

L1C = `l1c_BLLK.bin` (VA `0x71000000`, 314 012 Б); L1C2 overlay = `l1c_L1C2.bin` (VA `0x73018000`,
331 516 Б, конец `0x73068EFC`). TXDFE-кластер в bllk байт-идентичен G3, сдвиг **+0x270** (данные/строки
+0x1d0, банк-билдер +0x158, txdump +0x130). Диспетчеризация bllk↔seg1 — через veneer-трамплины, не
vtable; хвост L1C2 `0x73060100..0x73068EFC` — seg1→bllk таблица veneer'ов (`0x73061640..0x73062e78`,
621 трамплин) + логгеры/геттеры. [по коду]

| роль | 29696 | G3 |
|---|---|---|
| сборщик дескриптора 144 Б (`descbuilder`) | `0x18508` | `0x18298` |
| TX-DMA триггер / doorbell (`+0x64`) | `0x18d64` | `0x18af4` |
| ISR `txdfe_int0` / ISR-таблица | `0x19040` / `0x47f18` | `0x18dd0` / `0x47d48` |
| TOP-writer / TOP-селектор / counter | `0x19130` / `0x190c0` / `0x190e4` | `0x18ec0` / `0x18e50` / `0x18e74` |
| slot-builder (банк) / qword-смещение / лит. банка | `0x3ff58` / `0x40350` / `0x40414` | `0x3fe00` / `0x401f8` / `0x402bc` |
| txdump-arm | `0x39838` | `0x39708` |
| селектор DMA-источника (seg1) | `0x7305381c` | `0x730531d0` |
| теневой DMA-блок (DTCM) | `0x2007a900` | `0x2007b010` |
| слот-планировщик / диспетч / коллектор | `0x730498de` / `0x73049bc2` / `0x730545a8` | `0x73049292` / `0x73049576` / `0x73053f54` |
| конфигуратор (пишет cfg) / cfg-блок | `0x730336ac` / `0x731c05d8` | `0x73033790` / `0x731c05d8` |
| таблица SPI-баз RFIC (DTCM) | `0x2000284c` | `0x2000284c` |
| IqCali / sample-DMA / bringup / init-FSM / submit | `0x7301d020` / `0x73018a7c` / `0x73037bf0` / `0x7304a1aa` / `0x7302526c` | `0x7301d0ec` / `0x73018b60` / `0x730375e4` / `0x73049b5e` / — |

- **Селектор `0x7305381c`** выбирает источник DMA по `r0/r1` и байту `[0x731c06e9]` (= `cfg+0x111`):
  r0==1 & byte≠0 & r1≠8 → банк `0x73100000`; byte==0 → `im 0x73200000`/`0x73280000`; r1==8 → `0x73180000`.
  Вызывается диспетчером `0x43518` на каждом тике через veneer `0x4d22`. [по коду]
- **Планировщик:** `role==1 && link_mode∈{2,3}` → коллектор AMT-UAV слотов. Сборщик дескриптора + триггер
  статически достижимы только из IQ-cal/bringup (loopback); штатного «хост → произвольный I/Q в TXDFE»
  нет (AMT/слоты управляют только селектором и скалярами DSP). [по коду]
- **TXBRP0 `0x52092000`** — канальный кодер («обычный» режим TXDFE): кольца заданий A/B в DTCM
  (`0x2000de80` 12×56 Б, `0x2000cf80` 34×56 Б), поток данные→TXBRP→модулятор `0x52090000`→TXDFE; свои I/Q
  туда не подставить. Единственный вход для своих сэмплов — DMA (`w9` бит 15, банк `0x73100000`), см.
  [04-descriptors-txdfe.md](04-descriptors-txdfe.md). [по коду]

### 4.4. L1C-таблица Band-4 и правки

Таблица частот (запись 12 Б: `{nf_pack u16×2, base_khz u32, count u32}`) по `0x71047224…`. Стоковая
покрывает узкий диапазон (Band-4 старт 5725,5 МГц). Проверка перед правкой: `*(0x71047254)==0x0a8009eb`.
Правки расширения (те же, что у G3, +0x1d0), вшиваются в `l1c.img`: [по коду]/[проверено]

| назначение | 29696 VA | значение |
|---|---|---|
| disable uncal entry[3] | `0x71047248` | `0x00000000` |
| entry[4] nf 2284..2783 (check) | `0x71047254` | `0x0ADF08EC` |
| base_khz = 5470500 | `0x71047258` | `0x00537924` |
| disable uncal entry[5] | `0x71047260` | `0x00000000` |
| band[2/3].start=0 | `0x710495C4` | `0x00000888` |
| band[4/5].start=0 | `0x710495C8` | `0x000008EC` |
| band[3].count=0, band[4].count=500 | `0x710495D8` | `0x01F40000` |
| band[5].count=0, band[6].count | `0x710495DC` | `0x02270000` |

### 4.5. CP / SCP / DSP (кратко)

- **CP** (`0x70000000` + CP2 `0x733ca000`): разбирает TM, форвардит AMT в L1C (cmd `0x1d`→`0x12`),
  строит ack `0x653` из `0x510` L1C; дескриптор-билдеры банка `0x73100000` (`0x1f850`), стоковые дефолты
  скан-записи `0x6ad5c..0x6ad6c` (`bw0=4/nf0=0x0a00`, `bw1=5/nf1=0x0856`). [по коду]
- **SCP** (`BLM0`, `0x62000000`, 38 116 Б) — найдено имя/размещение; детально не разбирался. [по коду]
- **DSP** (`BLLK`, `0x73200000`, 255 040 Б) — CEVA-X-код, как ARM не дизассемблируется; стартует
  L1C-загрузчиком (boot-stub `0x73340000`, вне host-окна). Генерация волны AMT (несущая/шум/подрежимы)
  и mailbox `0x64f6/0xc455` — в DSP, вне ARM-статики. [по коду]/[гипотеза]

### 4.6. Отличия от G3/za530_lite и build 2025-05

- **G3-набор `za530_lite` (сборка Apr 1) — другой размерности:** AP
  316 716 vs **352 380**; L1C2 295 168 (`..0x73060100`) vs **331 516** (`..0x73068EFC`); CP2 32 768
  @`0x73078000` vs **56 808 @`0x733ca000`**. Адреса TXDFE-кластера сдвинуты равномерно (§4.3); выводы по
  `cp_seg1` на другой адрес CP2 переносить нельзя. [по коду]
- **Build 2025-05** (радио новый юнит до перепрошивки, LK `May 28 2025`) — старше 29696, статика
  `za530_lite 2026-04` не совпадает; после перепрошивки на 04.00 размеры `/vendor/.../sparrow2/` совпали
  с 29696 (nvram цел). [проверено]
- **У O4 Lite один RFIC (RFIC0)** — G3-расклад «RFIC1/AFE ch2/port2/FEM `0x14`» неприменим (см.
  [03-registers.md](03-registers.md)). DTCM path/FEM-таблицы модуля разложены иначе, чем у G3
  (линии FEM `0x0d..0x1d` вместо `0x10..0x15`), и заполняются на boot — в статических образах их нет. [по коду]/[проверено]

---

## 5. Процедура получения своих plaintext-образов

Всё офлайн по локальным файлам; стенд/сеть не трогать, где не указано иначе.

1. **Получение KEK своего юнита** (одна LK-сессия, mode 0 → mode 2): `stage_read.py T LEN OUT` готовит
   probe (чтение по адресу `T` из таблицы KEK `0x611149a8`, rel от базы `X=0x61150000`), размещает его в
   `X` загрузчиком чанков, на время сессии выставляет три слова в LK (`0x611039fc`←X, `0x611039ae`←`ldr r7`,
   `0x611039b4`←keyid `0x614`), делает `flash modem-pub_key bootarea.img` (mode 2), запускает probe — байты
   выходят в `ttyS5`, вырезаются `parsecap.py`. Получаются 3×16 Б (TBIE/TKIE/FCIE) → файл KEK (48 Б, `0600`;
   референсная копия — `scripts/s2door/KEK.bin`). Детали mode 2 — в [05-interfaces.md](05-interfaces.md), §3. [проверено]
2. **Расшифровка:** `unwrap.py --kek-file KEK.bin --in <part>.img --outdir plain/` для всех 6
   контейнеров; сверка `plain_cksum` и SHA-256 расшифрованного payload с таблицей §3.4. Чанки — в
   `out/plain/<name>_<tag>.bin`, payload — `<name>_payload.bin`. [проверено]
3. **Сборка своих образов `build_imgs.py`** (plaintext IM\*H через `door.build`, стоковые чанк-таблицы +
   расшифрованные payload): [проверено]
   - **`ap.img`:** в payload по офсету `0x498` (VA `0x898`) слот ← `0x00058001` (точка входа модуля
     расширения); чанк `BLLK` len 352 380 @`0x400`.
   - **`hook.img`:** 1 чанк `BLLK` @`0x58000`, имя `dsp` (route dsp держать `0x57` до триггера).
   - **`l1c.img`:** правки band §4.4 вшиты в payload (проверка `*(0x71047254)==0x0a8009eb`); чанки
     `BLLK` len 314 012 @`0x71000000`, `L1C2` rel `0x4caa0` len 331 516 @`0x73018000`.
   - **`dsp.img`/`cp.img`/`scp.img`:** стоковые чанк-таблицы (§2.2) + свои payload.
4. **Раскладка через сервисный тракт LK** (`install_hook.py`): `[0x6110bca5]=0x57` (стоп авто-перехода ap) →
   раскладка всех разделов (IM\*H + сырые SDRH §1.2) → `[0x6110bcac]=0x06` (route dsp = путь загрузки AP) →
   `flash:modem-sparrow-dsp` → `arch_chain_load(0x400)`; в `ttyS5` — `[O4HOOK]` и `do_system_init done`.
   Откат: `[0x6110bca5]=0x06`, `[0x6110bcac]=0x57`, `[0x898]=0x0000b075`. Всё в RAM. [проверено]

---

## Источники

- `re/work/s2door/REPORT.md` — IM\*H v2 (таблица полей, чанки, `encr_cksum`), `imah.py`/`unwrap.py`/`parsecap.py`.
- `re/work/s2decrypt/REPORT.md` — расшифровка 6 контейнеров, `plain_cksum`, SHA-256 payload (таблица §3.4),
  ложные «NOT verified», сверка bootarea с LK-дампом.
- `re/work/s2kek/REPORT.md` — KEK (таблица `0x611149a8`), mode 2, `stage_read.py`, сверка с эталоном 29696.
- `re/work/s2ram/REPORT.md` — раскладка `/vendor/.../sparrow2/`, сервисный тракт LK, чанки, отличия от G3-набора.
- `re/work/s2hook/REPORT.md`, `re/work/s2hook/REPORT_LIVE.md` — AP/LK/L1C-статика, маршруты, слот `0x898`,
  раскладка сырых SDRH (`amt→0x73005000` и др.), порядок раскладки через сервисный тракт LK.
- `re/work/s2tx/REPORT.md` — статика TXDFE-кластера L1C/L1C2 29696↔G3, селектор, планировщик, veneer'ы.
- `re/work/txpath29696/REPORT.md` — один RFIC, DTCM path/FEM-таблицы, отличия от G3.
- `re/work/s2tbrp/REPORT.md` — TXBRP0, «обычный» режим vs DMA.
- `re/work/newmod/REPORT.md`, `re/work/hackrf/REPORT.md` — build 29696, раскладка при старте радио,
  отличие build 2025-05.
- `re/work/s2mode2/REPORT.md` — верификатор `0x6110b050`, таблица KEK, eFuse bit25.
- Код: `imah.py`, `unwrap.py`, `door.py`, `stage_read.py`, `build_imgs.py`, `install_hook.py`, `s2ctl.c`.

Смежные разделы: [01-platform.md](01-platform.md), [02-memory.md](02-memory.md),
[03-registers.md](03-registers.md), [04-descriptors-txdfe.md](04-descriptors-txdfe.md),
[05-interfaces.md](05-interfaces.md), [07-ntsc.md](07-ntsc.md).
