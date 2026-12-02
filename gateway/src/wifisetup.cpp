#include "wifisetup.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include "Settings.h"
#include "config.h"
#include "secrets.h"

namespace wifisetup {
namespace {

bool g_setup = false;     // Setup-Modus aktiv (Start ist gescheitert)
bool g_apUp = false;      // Hotspot tatsaechlich gestartet
uint32_t g_lastTry = 0;
uint32_t g_restartAt = 0;

void startAp() {
  // softAP lehnt Passwoerter unter 8 Zeichen ab; dann bleibt der Hotspot aus und wird neu versucht
  g_apUp = WiFi.softAP(WIFI_AP_SSID, WIFI_AP_PASS);
  if (g_apUp) Serial.printf("Setup-Hotspot %s aktiv: http://%s/wifi\n", WIFI_AP_SSID, WiFi.softAPIP().toString().c_str());
  else Serial.println("Setup-Hotspot konnte nicht gestartet werden (WIFI_AP_PASS zu kurz?)");
}

void connectSta() {
  WiFi.begin(settings::wifiSsid().c_str(), settings::wifiPass().c_str());
}

}  // namespace

void begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(DEVICE_NAME);
  WiFi.setAutoReconnect(true);
  connectSta();

  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < WIFI_BOOT_TIMEOUT_S * 1000UL) {
    esp_task_wdt_reset();
    delay(200);
  }
  if (WiFi.status() == WL_CONNECTED) return;

  Serial.println("WLAN nicht erreichbar, starte Setup-Modus");
  g_setup = true;
  WiFi.mode(WIFI_AP_STA);  // STA versucht weiter, AP stellt die Setup-Seite bereit
  startAp();
  g_lastTry = millis();
}

void loop() {
  if (!g_setup) return;

  if (g_restartAt && millis() >= g_restartAt) ESP.restart();

  if (WiFi.status() == WL_CONNECTED) {
    WiFi.softAPdisconnect(true);
    g_setup = false;
    g_apUp = false;
    Serial.println("WLAN verbunden, Setup-Hotspot beendet");
    return;
  }

  if (millis() - g_lastTry >= WIFI_AP_RETRY_MS) {
    g_lastTry = millis();
    if (!g_apUp) startAp();
    connectSta();
  }
}

bool apActive() { return g_setup; }

void requestRestart() { g_restartAt = millis() + 1500; }

}  // namespace wifisetup
