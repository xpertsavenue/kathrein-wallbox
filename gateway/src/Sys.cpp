#include "Sys.h"

#include <Arduino.h>
#include <WiFi.h>

#include "MqttBus.h"

namespace sys {
namespace {
bool pending = false;
uint32_t rebootAt = 0;
}  // namespace

void requestReboot(const char* reason) {
  if (pending) return;
  pending = true;
  rebootAt = millis() + 600;
  Serial.printf("Neustart angefordert (%s)\n", reason);
}

void requestWifiReset(const char* reason) {
  Serial.printf("WLAN-Reset (%s)\n", reason);
  WiFi.disconnect();
}

void loop() {
  if (!pending || (int32_t)(millis() - rebootAt) < 0) return;
  bus::shutdown();  // sauber abmelden und einen evtl. gespeicherten Neustart-Befehl loeschen
  Serial.println("Starte neu");
  delay(100);
  ESP.restart();
}

}  // namespace sys
