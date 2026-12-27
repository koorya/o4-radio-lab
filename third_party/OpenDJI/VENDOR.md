# OpenDJI — вендоренный снимок

- **Оригинал:** https://github.com/LAP87/OpenDJI
- **Коммит:** `8ea7f4bda79d442f406f549ee07e018b128dc46a` (2026-12-24)
- **Лицензия:** MIT (`LICENSE`).
- **Снимок:** рабочее дерево коммита без `.git`, `__pycache__` и `findings/reversing/`
  (исключён: ~200 МБ бинарных дампов реверса, методике не нужны). Остальное дерево — как в коммите.

Ссылки внутри документации OpenDJI на `../reversing/...` в этом снимке не разрешаются — это следствие
исключения; на методику не влияет.

## Зачем нужен методике

Справочник и образцы, на которых построены форматы и процедуры методики (наши скрипты —
собственные реализации, код OpenDJI не импортируется):

- `findings/sdr/sparrow2-container-encryption.md` — формат контейнера IM*H и схема шифрования
  TBIE/TKIE/FCIE (→ `reference/06-firmware.md`, `scripts/s2decrypt/unwrap.py`);
- `findings/sdr/sparrow2-firmware-map.md`, `findings/sdr/tx-path.md` — карта прошивки Sparrow2 и
  TX-тракт (→ `reference/01-platform.md`, `03-registers.md`);
- `findings/o4/` — устройство O4 Air Unit;
- `sdr/s2_ap_bringup.py`, `sdr/s2_ap_hook.c` — паттерн AP-хука и Band-4 патчей на G3
  (→ `scripts/s2hook/live/build_imgs.py`, `reference/06-firmware.md`);
- `sdr/sparrow2_lk_dump.py` — снятие plaintext-образов через LK-консоль G3;
- `findings/dsp/` — CEVA-X ISA.
