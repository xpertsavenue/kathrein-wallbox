#pragma once
#include <Arduino.h>

// Persistente, vom Nutzer vergebene Namen fuer RFID-Tags (z. B. "Auto Christian" statt der UID).
// Rein kosmetisch fuer die Weboberflaeche (Ladungen-Seite) - hat keinen Einfluss auf Modbus/MQTT.
namespace tagnames {

void begin();  // mountet LittleFS (eventlog hat das meist schon getan, hier zur Sicherheit erneut)

String nameFor(const String& tag);         // "" = kein Name vergeben
void setName(const String& tag, const String& name);  // name="" loescht den Eintrag wieder

// [{"tag":"...","name":"..."}, ...]
String listJson();

}  // namespace tagnames
