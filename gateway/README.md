# Kathrein Gateway (ESP32)

Eigene Firmware: spricht **Modbus TCP** mit der Kathrein-Wallbox (KWB-AC40), liest Tags mit einem
**RC522** und meldet alles per **MQTT**. evcc redet nur noch per MQTT mit dem ESP32.

Warum ein Gateway? Die Box bedient nur **eine** Modbus-Verbindung gleichzeitig. Der ESP32 ist der
einzige Modbus-Client und bündelt alle Zugriffe. Standardmäßig öffnet er die Verbindung nur pro
Zyklus (`MODBUS_PERSISTENT 0`), damit eine hängende Verbindung den Platz nie dauerhaft blockiert.

Status: baut fehlerfrei. **Noch nicht auf echter Hardware getestet.**

## Einrichten

1. `include/secrets.h` bearbeiten (WLAN, MQTT-Broker, Wallbox-IP, `WEB_ADMIN_PASSWORD`). Die Datei steht in `.gitignore`.
   MQTT-Broker und Wallbox-Adresse lassen sich danach auch im Webinterface ändern (siehe unten).
2. `include/config.h` prüfen: Pins, `TAG_PREFIX`, `TAG_REVERSE_BYTES` (müssen zur Karte in der Box passen).
3. In VS Code mit PlatformIO: Upload (USB). Später per OTA (`ArduinoOTA`, Hostname `kathrein-gateway`).
4. **Alle anderen Modbus-Clients ausschalten** (evcc-Charger, App-Status-Aktualisierung), sonst blockieren sie sich.

## RC522 an ESP32 (3,3 V!)

| RC522 | ESP32 |
|-------|-------|
| SDA/SS | GPIO 21 |
| SCK | GPIO 18 |
| MOSI | GPIO 23 |
| MISO | GPIO 19 |
| RST | GPIO 22 |
| 3.3V / GND | 3V3 / GND |

Ausführliches Pinlayout mit Diagramm: [`docs/pinout.md`](docs/pinout.md). Der Leser lässt sich auch
komplett per Software abschalten (Einstellungen → RFID-Leser), z. B. wenn der interne Leser der Box
wieder funktioniert.

## Webinterface

`http://<IP des ESP32>/` zeigt Status der Box (Lade-Status, Leistung, Phasen, Zähler, EMS), den **zuletzt
aufgelegten RFID-Code** mit Kopieren-Button, das Ergebnis der letzten Freigabe und den Zustand von Box,
MQTT, WLAN und RC522. Die Seite aktualisiert sich alle 2 s. Die JSON-Daten gibt es unter `/api/status`.
Das Interface ist **schreibgeschützt** und hat keine Anmeldung; es kann nichts schalten.

### Einstellungen im Webinterface

`http://<IP>/settings`, geschützt per HTTP Basic (Benutzer `admin`). Anfangs-Passwort ist `WEB_ADMIN_PASSWORD` aus
`secrets.h` (Default `W@llbox`); ist es leer, bleibt die Seite gesperrt. Unter "Zugang" lässt sich in den Einstellungen
ein eigenes Passwort setzen (im NVS gespeichert, mindestens 4 Zeichen) - danach hat `secrets.h` keinen Einfluss mehr,
außer bei "Auf Werte aus secrets.h zurücksetzen". Nach 8 Fehlversuchen gibt es eine Minute Sperre.
Die Übertragung im WLAN ist unverschlüsselt.

- **MQTT:** Server, Port, Benutzer, Passwort. Ein leeres Passwortfeld lässt das gespeicherte Passwort unverändert,
  ohne Benutzer wird das Passwort gelöscht. Das Passwort wird nie angezeigt.
- **Zugang:** Admin-Passwort der Weboberfläche ändern (leer lassen = unverändert).
- **Wallbox:** Adresse und Port für Modbus TCP.
- **Home Assistant:** Discovery an/aus, Steuer-Entitäten an/aus.

Unten auf der Seite gibt es **Gateway neu starten** (nur der ESP32, nicht die Wallbox; ohne Anmeldung nicht möglich).

Änderungen gelten sofort (MQTT und Modbus verbinden neu), ein Neustart ist nicht nötig. Sie liegen im Flash und haben
Vorrang vor `secrets.h`. "Zurücksetzen" löscht sie wieder.

## Home Assistant

Das Gerät **Kathrein Wallbox** erscheint automatisch (MQTT-Discovery, braucht die MQTT-Integration und denselben
Broker). Entitäten: Leistung, Zählerstand, Spannung/Strom/Leistung je Phase, Frequenz, Lade-Status, CP-Zustand,
Fahrzeug verbunden, Lädt, Ladedauer, Session-Energie, freigegebener Strom, aktueller Tag, letzte UID,
RFID-Ergebnis sowie Diagnose (Box erreichbar, RFID-Leser, Fehlercode, Seriennummer, WLAN, IP, Laufzeit).
Sie sind "nicht verfügbar", wenn das Gateway offline ist oder die Box nicht per Modbus antwortet.
Dazu kommt der Knopf **Gateway neu starten** (Konfiguration, immer vorhanden). Er startet nur den ESP32 neu, nicht die Wallbox.
Optional (Einstellung "Steuerung anbieten"): Schalter *Laden freigegeben* und Zahl *Sollstrom*. Das kann mit evcc
kollidieren, wenn beide steuern. Meldet sich Home Assistant nach einem Neustart (`homeassistant/status`),
sendet das Gateway die Discovery erneut.

### Box neu verbinden und Watchdog

Auf der Statusseite im Block *Gerät* gibt es **Box neu verbinden** (braucht die Anmeldung wie die Einstellungen).
Das schließt die Modbus-Verbindung, setzt den Backoff zurück und fragt sofort neu ab. Dasselbe gibt es als
MQTT-Befehl `cmd/reconnect` (`PRESS`) und als Knopf *Box neu verbinden* in Home Assistant.

Der **Watchdog** greift ein, wenn Modbus zur Box ausfällt (Zeiten in `config.h`):

| Stufe | Wann | Aktion |
|-------|------|--------|
| 1 | alle 30 s Ausfall | Verbindung hart neu aufbauen |
| 2 | nach 5 min | WLAN neu verbinden |
| 3 | nach 15 min | Gateway neu starten, **nur** wenn der Webserver der Box (Port 443) antwortet, die Box also im Netzwerk lebt und nur Modbus nicht. Frühestens 30 min nach dem Start |

Zusätzlich überwacht ein Hardware-Watchdog die Hauptschleife (40 s). Den Stand zeigen die Statusseite sowie `watchdog/actions`
und `watchdog/last_action` (in Home Assistant als Diagnose-Sensoren). Getestet mit einem simulierten Hänger (Modbus-Platz der Box
von einem anderen Client belegt) mit verkürzten Zeiten: Stufe 1 bis 3 lösten aus, nach Freigabe war Modbus sofort wieder da.
Ist die Box ausgeschaltet oder nicht erreichbar, startet das Gateway **nicht** neu.

### Verhalten bei bereits freigegebener Box

Option unter Einstellungen, Bereich „RFID-Leser", standardmäßig an (gelten nur für Tags vom RC522, nicht für MQTT-Befehle), wirksam im Status 3
(Freigabe bestätigt, 60-s-Fenster, LEDs weiß):

- **Keine neuen Tags senden:** nur die Box-bestätigte Freigabe zählt; ein neuer Tag wird nur gemeldet (`rfid/uid`), `rfid/result` zeigt `blocked_active`. In `tag/current` (evcc) landet ein Tag nur, wenn die Box nach dem Senden selbst auf Status 3 gewechselt ist.
- Ein Stop vor dem neuen Tag (`0x00C1 = 2`) bringt laut Test nichts und wurde wieder entfernt.

### Firmware-Update über das Netzwerk

Der erste Flash geht per USB (`pio run -t upload`). Danach gibt es drei Wege:

1. **Webseite:** Einstellungen, Bereich „Wartung", `firmware.bin` (aus `.pio/build/esp32dev/`) wählen und hochladen. Geschützt durch den
   Admin-Login (wie die Einstellungen), ohne Login wird nichts geschrieben. Danach startet der ESP32 neu.
2. **Skript:** `tools/ota_web.sh <IP>` baut und lädt per Web-Update hoch (Passwort aus `secrets.h`).
3. **PlatformIO/ArduinoOTA:** `pio run -e esp32dev_ota -t upload --upload-port <IP>`. Ohne `OTA_PASSWORD` in `secrets.h` ist dieser Weg
   ungeschützt, im Heimnetz meist ok, sonst Passwort setzen (und in `platformio.ini` `--auth=` ergänzen).

Ein fehlerhafte oder beschädigte Datei wird abgewiesen, das laufende Programm bleibt dann erhalten.

### RC522-Watchdog

Alle 3 s prüft das Gateway den Leser: SPI-Antwort (Version-Register), Antenne an und die Konfiguration aus der Initialisierung
(TxASK, Mode, TMode). Weicht etwas ab, greift es stufenweise ein:

| Fehlschlag in Folge | Maßnahme |
|---|---|
| 1 bis 2 | weich neu initialisieren (`PCD_Init`) |
| ab 3 | hart: SPI neu starten, RST-Pin pulsen, neu initialisieren |
| ab 20 (ca. 1 min) | Gateway neu starten (frühestens 10 min nach dem Start) |

Der Status geht alle 30 s und bei jeder Änderung per MQTT raus: `rfid/reader_ok`, `rfid/reader_version`, `rfid/reader_resets`,
`rfid/reader_last_error`. In Home Assistant gibt es dazu Diagnose-Sensoren und den Button „RFID-Leser zurücksetzen"
(`cmd/reader_reset`). Die Statusseite zeigt Resets und letzten Fehler. Getestet ist der manuelle Hard-Reset; ein echter Ausfall
ließ sich noch nicht nachstellen.

## MQTT-Topics (Basis `kathrein/wallbox`)

Werte werden retained veröffentlicht. `status` ist der Last-Will (`online`/`offline`).

| Topic | Inhalt |
|-------|--------|
| `status` | `online` / `offline` (Gateway) |
| `modbus_connected` | `1` / `0` (Box per Modbus erreichbar) |
| `state/charging_state` (+ `_text`) | 0 idle, 1 EV verbunden, 2 wartet auf Auth, 3 Auth bestätigt, 4 lädt, 5 pausiert, 6 abgeschlossen, 7 RFID-Pairing |
| `state/cp_state`, `state/cp_letter` | 0..5 bzw. A..F |
| `state/error`, `state/pp`, `state/relais` | Rohwerte |
| `state/granted_current_ma`, `state/granted_power_w` | freigegebene Werte |
| `meter/power_w`, `meter/energy_kwh`, `meter/frequency_hz` | Gesamtwerte |
| `meter/voltage_l1..3`, `meter/current_l1..3`, `meter/power_l1..3` | je Phase |
| `session/duration_s`, `session/energy_wh` | aktuelle Session |
| `ems/charging_enabled` | `1` wenn Sollstrom ≠ 0 |
| `ems/current_ma`, `ems/enabled`, `ems/relais_matrix`, `ems/timeout_s`, `ems/fallback_*` | EMS-Register |
| `tag/current` | aktueller Tag **ohne** `RFID:`-Prefix, nur bei Lade-Status 3..6 (sonst leer). Trägt die Box den Tag (noch) nicht in `0x0070` ein, z. B. ohne angestecktes Fahrzeug, meldet das Gateway den Tag, den es selbst freigegeben hat |
| `tag/source` | `box` (aus `0x0070`), `gateway` (vom Gateway freigegebener Tag), `gateway_unverified` (Tag aufgelegt, als die Box schon freigegeben war: sie gibt dann keine Rückmeldung, ein abgelehnter Tag ändert den Status nicht) oder leer |
| `tag/raw`, `tag/raw_hex` | Inhalt von `0x0070` unverändert, als Text bzw. Hex (Diagnose) |
| `rfid/uid` | zuletzt aufgelegte UID (nicht retained) |
| `rfid/result` | `accepted` / `denied` nach einer Freigabe (nicht retained) |
| `rfid/reader_ok`, `rfid/reader_version` | Zustand des RC522 |
| `device/type`, `device/serial`, `device/mapping_version` | Geräteinfo |
| `cmd_result` | Antwort auf den letzten Befehl |

### Befehle (`kathrein/wallbox/cmd/...`)

| Topic | Payload | Wirkung |
|-------|---------|---------|
| `enable` | `1`/`0`/`true`/`false` | Laden an/aus (EMS an, Sollstrom = letzter Ladestrom bzw. 0) |
| `current_a` | Ampere, auch mit Dezimalstelle | Sollstrom setzen (6..32 A, `0` = Pause) |
| `current_ma` | Milliampere | wie `current_a` (`0`, `6000..32000`, `65535` = Abbrechen) |
| `phases` | `1` oder `3` | Phasen umschalten |
| `ems_control` | `1`/`0` | Rohzugriff auf `0x00A0` |
| `relais` | Maske, z. B. `1` / `7` | Rohzugriff auf `0x00A1` |
| `authorize` | Tag-String | Start-Freigabe (`0x00B0/C0/C1`), z. B. zum Testen ohne Leser |
| `stop` | Tag-String | Stop |
| `reconnect` | `PRESS` | Modbus-Verbindung zur Box neu aufbauen |
| `reboot` | `PRESS` | Gateway neu starten (in den ersten 20 s nach dem Start ignoriert; ein gespeicherter Befehl wird vor dem Neustart gelöscht) |

Ein Tag während des Ladens (Status 4/5) beendet die Ladung (`RFID_TOGGLE_STOP`).

## evcc

evcc-Charger auf MQTT umstellen (Broker wie in der evcc-Konfiguration). Plugin-Felder laut evcc-Quelltext:
`topic`, `payload` (nur Setter), `retained`, `scale`, `timeout`. Ohne `payload` sendet evcc den Wert direkt
(`true`/`false`, Zahlen).

```yaml
type: custom
status:
  source: mqtt
  topic: kathrein/wallbox/state/cp_letter
  timeout: 60s
enabled:
  source: mqtt
  topic: kathrein/wallbox/ems/charging_enabled
  timeout: 60s
enable:
  source: mqtt
  topic: kathrein/wallbox/cmd/enable
maxcurrent:
  source: mqtt
  topic: kathrein/wallbox/cmd/current_a
maxcurrentmillis:
  source: mqtt
  topic: kathrein/wallbox/cmd/current_a
phases1p3p:
  source: mqtt
  topic: kathrein/wallbox/cmd/phases
tos: true # evcc verlangt das bei phases1p3p; das Aus/Ein beim Umschalten erledigt das Gateway selbst
power:
  source: mqtt
  topic: kathrein/wallbox/meter/power_w
  timeout: 60s
energy:
  source: mqtt
  topic: kathrein/wallbox/meter/energy_kwh
  timeout: 60s
currents:
  - source: mqtt
    topic: kathrein/wallbox/meter/current_l1
  - source: mqtt
    topic: kathrein/wallbox/meter/current_l2
  - source: mqtt
    topic: kathrein/wallbox/meter/current_l3
voltages:
  - source: mqtt
    topic: kathrein/wallbox/meter/voltage_l1
  - source: mqtt
    topic: kathrein/wallbox/meter/voltage_l2
  - source: mqtt
    topic: kathrein/wallbox/meter/voltage_l3
identify:
  source: mqtt
  topic: kathrein/wallbox/tag/current
  timeout: 60s
```

Bei den Fahrzeugen trägst du unter `identifiers:` die UID **ohne** `RFID:`-Prefix ein (evcc vergleicht
ohne Beachtung der Groß-/Kleinschreibung und kennt `*` als Platzhalter).

**Warum `timeout: 60s` bei `identify`?** Das Gateway veröffentlicht `tag/current` alle 3 s, auch leer, wenn kein
Tag aktiv ist. evcc meldet bei jedem Abfragezyklus einen Fehler, sobald länger als `timeout` keine Nachricht kam,
und behält sonst den letzten Wert. Mit 24 h würde ein ausgefallenes Gateway einen alten Tag einen Tag lang
gültig lassen, und nach 24 h ohne Ladevorgang käme ein Dauerfehler. 60 s passt zu den anderen Werten.
Ein leerer Wert entfernt die Fahrzeug-Zuordnung wieder.

## Hinweise

- Die Box lehnt Zugriffe ab, die mitten in ein Feld schneiden (z. B. 1 von 24 Registern von `0x0070`).
  Die Firmware liest deshalb nur ganze Felder. Wird ein Sammel-Lesen mit Exception 2 abgelehnt,
  wechselt der Block automatisch auf feldweises Lesen.
- Empfehlung: in der Box einen **EMS-Timeout** (`0x00A3`) einstellen. Die Firmware schreibt den Sollstrom
  dann alle `Timeout/2` neu (Heartbeat). Fällt der ESP aus, geht die Box in den Fallback-Strom.
- Wenn die Box-Option "Freies Laden ohne Freigabe (RFID)" aktiv ist, wird jeder Tag akzeptiert.
- Offen/ungetestet: Verhalten bei sehr kurzen Modbus-Zyklen, RC522-Reichweite an der Box, Wiederverbindung
  nach WLAN-Ausfall im Dauerbetrieb.
