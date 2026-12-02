#pragma once

// WLAN-Fallback: Verbindet sich das Gateway beim Start nicht mit dem WLAN, startet es einen Setup-Hotspot
// (AP). Die Konfiguration erfolgt dann auf http://192.168.4.1/wifi. Im Hintergrund wird weiter versucht,
// das WLAN zu erreichen; sobald das klappt, wird der Hotspot abgeschaltet.
namespace wifisetup {

void begin();        // nach settings::begin() aufrufen; wartet hoechstens WIFI_BOOT_TIMEOUT_S
void loop();         // in jeder Schleife aufrufen
bool apActive();     // true, solange der Setup-Modus laeuft
void requestRestart();  // nach dem Speichern: Gateway in 1,5 s neu starten

}  // namespace wifisetup
