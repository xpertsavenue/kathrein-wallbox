#pragma once

// Systemfunktionen des Gateways (nicht der Wallbox).
namespace sys {

// Startet den ESP32 nach kurzer Verzoegerung neu, damit der Aufrufer (Web, MQTT) noch antworten kann.
void requestReboot(const char* reason);

// Trennt das WLAN. Die Hauptschleife verbindet danach selbst neu.
void requestWifiReset(const char* reason);

void loop();  // im Hauptloop aufrufen

}  // namespace sys
