#pragma once
// Kopiere diese Datei nach include/secrets.h und trage deine Werte ein.
// secrets.h steht in .gitignore und wird nicht eingecheckt.

#define WIFI_SSID    "CHANGE_ME"
#define WIFI_PASS    "CHANGE_ME"
#define WIFI_AP_PASS "W@llbox!"       // Passwort des Setup-Hotspots, mindestens 8 Zeichen

#define MQTT_HOST    "CHANGE_ME"      // IP oder Hostname deines Brokers
#define MQTT_PORT    1883
#define MQTT_USER    ""               // leer = ohne Login
#define MQTT_PASS    ""

#define OTA_PASSWORD ""               // leer = OTA ohne Passwort (nicht empfohlen)

#define WALLBOX_HOST "192.168.188.178"

// Passwort fuer die Einstellungsseite des Webinterfaces (Benutzer: admin). Leer oder CHANGE_ME = Einstellungen gesperrt.
#define WEB_ADMIN_PASSWORD "CHANGE_ME"
