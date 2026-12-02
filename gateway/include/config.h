#pragma once
#include <Arduino.h>

// ---------------- Allgemein ----------------
#define DEVICE_NAME       "kathrein-gateway"

// ---------------- Wallbox (Modbus TCP) ----------------
#define WALLBOX_PORT      502
#define WALLBOX_UNIT_ID   0      // laut PDF wird die Unit-ID ignoriert, 0 empfohlen

// Die Box bedient nur EINE Modbus-Verbindung gleichzeitig. Deshalb standardmaessig:
// Verbindung pro Zyklus oeffnen und danach sofort wieder freigeben (0), damit eine
// haengende Verbindung den Platz nie dauerhaft blockiert. 1 = dauerhaft offen halten.
#define MODBUS_PERSISTENT        0
#define MODBUS_CONNECT_TIMEOUT_MS 2000
#define MODBUS_IO_TIMEOUT_MS      1500
#define MODBUS_MIN_GAP_MS          400   // Mindestabstand zwischen Schliessen und neuem Verbinden

// Diagnose: nach jeder Freigabe 7 s lang schnell alle Register lesen (Topic debug/burst).
// Haelt die einzige Modbus-Verbindung der Box dauerhaft belegt und sperrt damit andere Clients aus.
#define DIAG_BURST 0

// ---------------- Watchdog ----------------
// Faellt Modbus zur Box aus, stellt das Gateway die Verbindung stufenweise wieder her:
//  1) alle WD_RECONNECT_EVERY_S: Verbindung hart neu aufbauen (Socket schliessen, Backoff zuruecksetzen)
//  2) nach WD_WIFI_RESET_AFTER_S Ausfall: WLAN neu verbinden
//  3) nach WD_REBOOT_AFTER_S Ausfall: Gateway neu starten, aber nur wenn die Box im Netzwerk lebt (Webserver
//     auf WD_PROBE_PORT antwortet) und nur Modbus nicht (ist die Box aus oder nicht erreichbar, bringt ein Neustart nichts)
#define WD_ENABLED               1
#define WD_RECONNECT_EVERY_S    30
#define WD_WIFI_RESET_AFTER_S  300
#define WD_REBOOT_AFTER_S      900
#define WD_REBOOT_MIN_UPTIME_S 1800   // Schutz vor Neustartschleifen
#define WD_PROBE_PORT          443   // Webserver der Box: nimmt er Verbindungen an, lebt die Box im Netzwerk
#define TWDT_TIMEOUT_S          40   // Hardware-Watchdog: haengt die Hauptschleife so lange, startet der ESP32 neu

// ---------------- WLAN-Setup-Hotspot ----------------
// Verbindet sich das Gateway beim Start nicht innerhalb WIFI_BOOT_TIMEOUT_S mit dem WLAN, startet es einen
// eigenen AP (Setup-Seite: http://192.168.4.1/wifi). Im Hintergrund wird weiter versucht, das WLAN zu erreichen.
// Der Fallback greift nur beim Start, nicht bei einem Verbindungsabbruch im Betrieb.
#define WIFI_BOOT_TIMEOUT_S   30
#define WIFI_AP_SSID         "Kathrein-Setup"
#define WIFI_AP_RETRY_MS     60000   // so oft wird im Setup-Modus das WLAN neu versucht

// Abfrageintervalle
#define POLL_FAST_MS      2000    // Status, Leistung, Strom, Spannung
#define POLL_SLOW_MS     30000    // Energie, Frequenz, Session, EMS-Register
#define POLL_TAG_MS       3000    // Tag-Info (nur im Lade-Status 3..6)
#define AUTH_FAST_POLL_MS  400    // Status-Poll-Intervall, solange eine gerade gesendete Freigabe noch unbestaetigt ist (siehe auth.active)

// ---------------- MQTT ----------------
#define MQTT_BASE         "kathrein/wallbox"

// ---------------- RC522 (VSPI, ESP32 DevKit) ----------------
#define PIN_RC522_SCK     18
#define PIN_RC522_MISO    19
#define PIN_RC522_MOSI    23
#define PIN_RC522_SS      21      // SDA/CS
#define PIN_RC522_RST     22

// ---------------- RFID-Format ----------------
// Muss zum Format passen, das in der Wallbox als Karte angelegt ist.
#define TAG_PREFIX        ""      // z. B. "RFID:" falls die Box so gepairt ist
#define TAG_REVERSE_BYTES false   // true = UID-Byteorder umdrehen
#define RFID_DEBOUNCE_MS  3000    // gleicher Tag innerhalb dieser Zeit wird ignoriert
#define RFID_TOGGLE_STOP  1       // 1 = Tag waehrend Laden/Pause beendet die Ladung

// ---------------- Ereignis-Log ----------------
// Persistiert auf LittleFS (uebersteht einen Neustart). Zeitstempel sind erst nach erfolgreichem
// NTP-Sync (Uhrzeit, siehe sys::timeSynced()) ein echtes Datum, davor "uptime:<s>s" seit dem Boot.
#define LOG_PATH          "/events.csv"
#define LOG_MAX_BYTES     (150 * 1024)   // ab dieser Groesse wird die aeltere Haelfte verworfen (Kompaktierung)
#define LOG_RECENT_MAX    300            // Obergrenze fuer /api/log?limit=
#define NTP_TZ            "CET-1CEST,M3.5.0,M10.5.0/3"   // Mitteleuropa, inkl. Sommerzeit
#define NTP_SERVER1       "pool.ntp.org"
#define NTP_SERVER2       "time.google.com"
