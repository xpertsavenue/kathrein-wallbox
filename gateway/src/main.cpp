#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>
#include <esp_task_wdt.h>

#include "EventLog.h"
#include "MqttBus.h"
#include "Rfid.h"
#include "Settings.h"
#include "Sys.h"
#include "TagNames.h"
#include "Wallbox.h"
#include "Web.h"
#include "config.h"
#include "secrets.h"
#include "wifisetup.h"

static uint32_t lastWifiTry = 0;
static bool otaStarted = false;

static void startWifi() {
  WiFi.disconnect();
  WiFi.begin(settings::wifiSsid().c_str(), settings::wifiPass().c_str());
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nKathrein Gateway startet");

  // Hardware-Watchdog: haengt die Hauptschleife laenger als TWDT_TIMEOUT_S, startet der ESP32 neu
  esp_task_wdt_config_t twdt = {.timeout_ms = TWDT_TIMEOUT_S * 1000, .idle_core_mask = 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&twdt) != ESP_OK) esp_task_wdt_init(&twdt);
  esp_task_wdt_add(NULL);

  settings::begin();
  wifisetup::begin();  // blockiert hoechstens WIFI_BOOT_TIMEOUT_S, dann ggf. Setup-Hotspot
  eventlog::begin();
  tagnames::begin();
  bus::begin();
  wallbox::begin();
  rfid::begin();
  web::begin();
}

void loop() {
  esp_task_wdt_reset();
  uint32_t now = millis();

  wifisetup::loop();
  if (WiFi.status() != WL_CONNECTED) {
    if (wifisetup::apActive()) {  // Setup-Hotspot: nur die Setup-Seite bedienen
      web::loop();
      delay(20);
      return;
    }
    if (now - lastWifiTry > 15000) {
      lastWifiTry = now;
      Serial.println("WLAN getrennt, verbinde neu");
      startWifi();
    }
    delay(50);
    return;
  }

  if (!otaStarted) {
    Serial.printf("WLAN verbunden, IP %s\n", WiFi.localIP().toString().c_str());
    ArduinoOTA.setHostname(DEVICE_NAME);
    if (strlen(OTA_PASSWORD) > 0) ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.onStart([]() { esp_task_wdt_delete(NULL); });  // ein Update blockiert die Schleife laenger
    ArduinoOTA.begin();
    otaStarted = true;
    // Echte Zeitstempel fuers Ereignis-Log: NTP mit Mitteleuropa-Zeitzone (inkl. Sommerzeit).
    // configTzTime kehrt sofort zurueck, der Sync laeuft im Hintergrund; bis dahin loggt
    // eventlog mit "uptime:<s>s" statt eines Datums.
    configTzTime(NTP_TZ, NTP_SERVER1, NTP_SERVER2);
  }

  ArduinoOTA.handle();
  sys::loop();
  web::loop();
  bus::loop();
  rfid::loop();
  wallbox::loop();
  delay(2);
}
