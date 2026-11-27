# ESP32-Firmware zum Flashen

Fertig gebaute Binaries für einen **ESP32 DevKit** (4 MB Flash), Stand siehe Commit-Historie. Für
spätere Updates reicht danach das Web-Update unter `http://<Gateway-IP>/settings` (nur `firmware.bin`
hochladen) oder `tools/ota_web.sh` – das hier ist nur für den **ersten** Flash über USB nötig.

## Voraussetzungen

- ESP32 per USB angeschlossen (COM-Port unter Windows, `/dev/ttyUSB0`/`/dev/ttyACM0` unter Linux/Mac).
- [`esptool.py`](https://github.com/espressif/esptool) installiert (`pip install esptool`), oder das
  `esptool.py` aus einer PlatformIO-Installation (`~/.platformio/packages/tool-esptoolpy/esptool.py`).
- **Vor dem ersten Start** `secrets.h` im Quellcode anpassen und selbst neu bauen (WLAN, MQTT, Wallbox-IP
  sind nicht Teil dieser Binaries) – siehe [`../../gateway/README.md`](../../gateway/README.md). Diese
  Binaries sind daher eher zum schnellen Wiederherstellen/Testen gedacht als für den produktiven
  Ersteinsatz mit eigenen Zugangsdaten.

## Flash-Befehl

```sh
esptool.py --chip esp32 --port COM3 --baud 921600 write_flash -z \
  0x1000  bootloader.bin \
  0x8000  partitions.bin \
  0xe000  boot_app0.bin \
  0x10000 firmware.bin
```

`COM3` durch den tatsächlichen Port ersetzen. Nach dem Flashen einmal den ESP32 per Reset-Taster oder
Trennen/Verbinden neu starten.

## Dateien

| Datei | Offset | Inhalt |
|---|---|---|
| `bootloader.bin` | `0x1000` | Zweitstufiger Bootloader |
| `partitions.bin` | `0x8000` | Partitionstabelle (App + OTA + LittleFS) |
| `boot_app0.bin` | `0xe000` | OTA-Auswahl (welche App-Partition aktiv ist) |
| `firmware.bin` | `0x10000` | Die eigentliche Gateway-Firmware |
