# Pinlayout: RC522 am ESP32

Die Pins sind in [`include/config.h`](../include/config.h) definiert und können dort bei Bedarf geändert
werden. Standardbelegung (ESP32 DevKit, VSPI):

| RC522-Pin | Funktion            | ESP32-GPIO | Hinweis |
|-----------|---------------------|------------|---------|
| **3.3V**  | Versorgung          | `3V3`      | **Nur 3,3 V!** Der RC522 verträgt kein 5 V/VIN. |
| **GND**   | Masse               | `GND`      | |
| **RST**   | Reset               | `GPIO22`   | |
| **MISO**  | SPI Data In         | `GPIO19`   | |
| **MOSI**  | SPI Data Out        | `GPIO23`   | |
| **SCK**   | SPI Clock           | `GPIO18`   | |
| **SDA**   | Chip Select (SPI CS)| `GPIO21`   | Auf manchen Modulen auch "SS" beschriftet |
| **IRQ**   | –                   | nicht verbunden | wird von der Firmware nicht genutzt |

![Verkabelung RC522 an ESP32](pinout.svg)

## Kurzfassung als Steckliste

```
RC522    ESP32 DevKit
-----    ------------
3.3V  -> 3V3
RST   -> GPIO22
GND   -> GND
IRQ   -> (frei)
MISO  -> GPIO19
MOSI  -> GPIO23
SCK   -> GPIO18
SDA   -> GPIO21
```

## Hinweise

- Der RC522 ist ein 3,3-V-Modul. Eine Versorgung mit 5 V (z. B. versehentlich am `VIN`-Pin) kann ihn
  beschädigen.
- Kurze, saubere SPI-Leitungen (SCK/MOSI/MISO/SDA) helfen gegen Aussetzer, besonders wenn der Leser
  etwas weiter vom ESP32 entfernt sitzt (z. B. im eigenen Gehäuse, siehe [`../Case/`](../Case/)).
- Reicht die Antenne durch das Gehäuse/eine Blende nicht, hilft meist nur ein stärkerer Leser
  (PN5180) oder weniger Material zwischen Tag und Antenne – siehe Diskussion dazu in den
  Projekt-Notizen.
- Der Leser lässt sich jetzt auch rein per Software abschalten (Einstellungen → RFID-Leser → „Leser am
  Gateway aktiv"), falls z. B. der interne Leser der Wallbox wieder funktioniert.
