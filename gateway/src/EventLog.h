#pragma once
#include <Arduino.h>

// Persistentes Ereignis-Log (uebersteht einen Neustart, Speicherort LittleFS). Jede Zeile:
// "<Zeit>;<Ereignis>;<Detail>\n", Zeit ist nach NTP-Sync ein echtes Datum, sonst "uptime:<s>s".
// Das Ereignisfeld ist bewusst schon die deutsche Beschreibung (z. B. "Ladung gestartet") und nicht
// ein interner Code: so ist der Export 1:1 lesbar, ohne eine weitere Uebersetzungstabelle zu brauchen.
namespace eventlog {

void begin();  // mountet LittleFS, legt die Datei bei Bedarf an

// detail bleibt leer, wenn es nichts weiter zu sagen gibt (z. B. "Login").
void log(const char* event, const String& detail = String());

// Letzte 'limit' Zeilen (neueste zuerst) als JSON-Array [{"t":"...","e":"...","d":"..."}].
// eventPrefix (optional): nur Zeilen, deren Ereignisfeld damit beginnt (z. B. "Ladung " fuer Ladungen).
String recentJson(uint16_t limit, const char* eventPrefix = "");

// Aktuelle Dateigroesse in Byte (fuer die Statusseite/Diagnose).
size_t sizeBytes();

}  // namespace eventlog
