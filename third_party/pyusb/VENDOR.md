# pyusb — вендоренный пакет

- **Оригинал:** https://github.com/pyusb/pyusb (PyPI `pyusb` 1.3.1)
- **Лицензия:** BSD-3-Clause (`LICENSE`).
- **Снимок:** пакет `usb/` (чистый Python, libusb-1.0 через ctypes) из окружения, на котором
  работал openO4; файл лицензии из `pyusb-1.3.1.dist-info`.

## Зачем нужен методике

Единственная зависимость `openO4` (`pyproject.toml`: `pyusb>=1.2`): USB-доступ к DUML-интерфейсу
модуля. Кладётся в `PYTHONPATH`/`site-packages` venv openO4 (см. `../openO4/VENDOR.md`).
