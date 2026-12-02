#pragma once
#include <Arduino.h>

// Einstellungen, die zur Laufzeit ueber das Webinterface geaendert werden koennen.
// Sie liegen im Flash (NVS). Solange nichts gespeichert wurde, gelten die Werte aus secrets.h / config.h.
namespace settings {

void begin();

const String& mqttHost();
uint16_t mqttPort();
const String& mqttUser();
const String& mqttPass();
const String& wbHost();
uint16_t wbPort();
bool haDiscovery();  // Home-Assistant-Discovery senden
bool haControls();   // Schalter und Sollstrom in Home Assistant anbieten
bool rfidBlockWhenActive();  // keine neuen Tags senden, solange die Box schon freigegeben ist (Status 3)
bool rfidReaderEnabled();  // false = RC522 am Gateway ganz aus (z. B. wenn der interne Leser der Box wieder geht)
const String& adminPassword();  // Login der Weboberflaeche (Benutzer "admin"); Default siehe secrets.h
const String& wifiSsid();       // WLAN fuer die Verbindung; Default aus secrets.h
const String& wifiPass();

struct Update {
  bool rfidBlockWhenActive = true;
  bool rfidReaderEnabled = true;
  String mqttHost;
  uint16_t mqttPort = 1883;
  String mqttUser;
  bool setMqttPass = false;  // false = Passwort unveraendert lassen
  String mqttPass;
  String wbHost;
  uint16_t wbPort = 502;
  bool haDiscovery = true;
  bool haControls = false;
  bool setAdminPassword = false;  // false = Admin-Passwort unveraendert lassen
  String adminPassword;
};

bool save(const Update& u, String& error);  // prueft, speichert und erhoeht revision()
bool saveWifi(const String& ssid, const String& pass, String& error);  // WLAN speichern (leeres Passwort = offen)
void resetToDefaults();                     // loescht die gespeicherten Werte
uint32_t revision();                        // zaehlt bei jeder Aenderung hoch

}  // namespace settings
