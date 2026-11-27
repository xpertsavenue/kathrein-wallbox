#pragma once
#include <Arduino.h>

// RC522-Leser (SPI). Erkennt Tags und uebergibt sie als Freigabe-Befehl an wallbox::.
namespace rfid {
void begin();
void loop();

String lastTag();            // zuletzt aufgelegte UID (ohne Prefix), leer = noch keine
uint32_t lastTagAgeMs();     // Alter dieser UID
uint32_t tagCount();         // Anzahl erkannter Tags seit dem Start
bool readerHealthy();        // antwortet der RC522 auf SPI?
uint8_t readerVersion();     // Inhalt des Version-Registers
uint32_t readerResets();     // Wiederherstellungen seit Start
String readerLastError();    // letzter erkannter Fehler, leer = keiner
uint32_t readerFailStreak(); // aktuelle Fehlschlaege in Folge
void forceReset();           // Leser sofort hart zuruecksetzen
bool readerEnabled();        // false = per Einstellungen deaktiviert (z. B. interner Leser der Box geht wieder)
}  // namespace rfid
