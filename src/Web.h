#pragma once

// Schreibgeschuetztes Webinterface (Port 80): Status der Wallbox und letzter RFID-Code.
// Es gibt keine Anmeldung. Das Interface kann nichts schalten, nur anzeigen.
namespace web {
void begin();
void loop();
}  // namespace web
