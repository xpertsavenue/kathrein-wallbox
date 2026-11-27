#include "MqttBus.h"

#include <PubSubClient.h>
#include <WiFi.h>

#include "HaDiscovery.h"
#include "Rfid.h"
#include "Settings.h"
#include "Sys.h"
#include "Wallbox.h"
#include "config.h"

namespace bus {
namespace {

WiFiClient net;
PubSubClient mqtt(net);
uint32_t lastTry = 0;
uint32_t lastInfo = 0;
uint32_t seenRev = 0;
bool haPending = false;
String serverCopy;  // PubSubClient merkt sich nur den Zeiger, deshalb eine eigene Kopie
const String base = MQTT_BASE;

String topic(const char* sub) { return base + "/" + sub; }

bool truthy(const String& s) { return s == "1" || s.equalsIgnoreCase("true") || s.equalsIgnoreCase("on"); }

void applyServer() {
  serverCopy = settings::mqttHost();
  mqtt.setServer(serverCopy.c_str(), settings::mqttPort());
}

// Wird aus mqtt.loop() aufgerufen: nur Befehle in die Warteschlange legen, nichts Blockierendes tun.
void onMessage(char* t, byte* payload, unsigned int len) {
  String tp(t);
  String pl;
  pl.reserve(len);
  for (unsigned int i = 0; i < len; i++) pl += (char)payload[i];
  pl.trim();

  // Home Assistant meldet sich nach einem Neustart: Discovery erneut senden
  if (tp == "homeassistant/status") {
    if (pl == "online") haPending = true;
    return;
  }

  const String prefix = base + "/cmd/";
  if (!tp.startsWith(prefix)) return;
  const String cmd = tp.substring(prefix.length());

  if (cmd == "enable") {
    wallbox::cmdEnable(truthy(pl));
  } else if (cmd == "phases") {
    wallbox::cmdPhases((uint8_t)pl.toInt());
  } else if (cmd == "ems_control") {
    wallbox::cmdEmsControl(truthy(pl));
  } else if (cmd == "current_ma") {
    wallbox::cmdCurrentMa((uint32_t)pl.toInt());
  } else if (cmd == "current_a") {
    wallbox::cmdCurrentMa((uint32_t)(pl.toFloat() * 1000.0f + 0.5f));
  } else if (cmd == "relais") {
    wallbox::cmdRelais((uint16_t)pl.toInt());
  } else if (cmd == "authorize") {
    wallbox::cmdAuthorize(pl.c_str(), 1);
  } else if (cmd == "stop") {
    wallbox::cmdAuthorize(pl.c_str(), 2);
  } else if (cmd == "reconnect") {
    if (pl == "PRESS" || pl == "1" || pl.equalsIgnoreCase("reconnect")) wallbox::reconnect("MQTT: Modbus-Verbindung neu aufgebaut");
  } else if (cmd == "reader_reset") {
    if (pl == "PRESS" || pl == "1") rfid::forceReset();
  } else if (cmd == "reboot") {
    // Die ersten Sekunden nach dem Start ignorieren (Schutz vor Neustartschleifen durch einen gespeicherten Befehl)
    if ((pl == "PRESS" || pl == "1" || pl.equalsIgnoreCase("reboot")) && millis() > 20000) sys::requestReboot("mqtt");
  }
}

void tryConnect() {
  const String cid = String(DEVICE_NAME) + "-" + String((uint32_t)ESP.getEfuseMac(), HEX);
  const String will = topic("status");
  const String user = settings::mqttUser();
  bool ok;
  if (user.length() > 0)
    ok = mqtt.connect(cid.c_str(), user.c_str(), settings::mqttPass().c_str(), will.c_str(), 1, true, "offline");
  else
    ok = mqtt.connect(cid.c_str(), nullptr, nullptr, will.c_str(), 1, true, "offline");

  if (ok) {
    Serial.println("MQTT verbunden");
    mqtt.publish(will.c_str(), "online", true);
    mqtt.subscribe((base + "/cmd/#").c_str());
    mqtt.subscribe("homeassistant/status");
    haPending = true;
  } else {
    Serial.printf("MQTT Verbindung fehlgeschlagen (rc=%d)\n", mqtt.state());
  }
}

}  // namespace

void begin() {
  applyServer();
  seenRev = settings::revision();
  mqtt.setCallback(onMessage);
  mqtt.setBufferSize(1280);  // Discovery-Nachrichten sind laenger als 512 Byte
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(3);
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) return;

  // Einstellungen wurden geaendert: neu verbinden
  if (seenRev != settings::revision()) {
    seenRev = settings::revision();
    if (mqtt.connected()) mqtt.disconnect();
    applyServer();
    lastTry = 0;
    haPending = true;
  }

  if (!mqtt.connected()) {
    uint32_t now = millis();
    if (now - lastTry > 5000) {
      lastTry = now;
      tryConnect();
    }
    return;
  }
  mqtt.loop();

  if (haPending) {
    haPending = false;
    ha::sync();
  }

  uint32_t now = millis();
  if (lastInfo == 0 || now - lastInfo > 30000) {
    lastInfo = now ? now : 1;
    pub("gateway/rssi", (long)WiFi.RSSI());
    pub("gateway/ip", WiFi.localIP().toString());
    pub("gateway/uptime_s", (long)(now / 1000));
  }
}

bool connected() { return mqtt.connected(); }

void shutdown() {
  if (!mqtt.connected()) return;
  mqtt.publish(topic("cmd/reboot").c_str(), "", true);  // gespeicherten Befehl loeschen, sonst Neustartschleife
  mqtt.publish(topic("status").c_str(), "offline", true);
  mqtt.loop();
  mqtt.disconnect();
}

void pub(const char* sub, const String& value, bool retain) {
  if (!mqtt.connected()) return;
  mqtt.publish(topic(sub).c_str(), value.c_str(), retain);
}

void pub(const char* sub, long value, bool retain) { pub(sub, String(value), retain); }

void pubf(const char* sub, float value, uint8_t decimals, bool retain) { pub(sub, String(value, (unsigned int)decimals), retain); }

bool pubRaw(const String& t, const String& payload, bool retain) {
  if (!mqtt.connected()) return false;
  bool ok = mqtt.publish(t.c_str(), payload.c_str(), retain);
  if (!ok) Serial.printf("MQTT publish fehlgeschlagen: %s (%u Byte)\n", t.c_str(), (unsigned)payload.length());
  return ok;
}

}  // namespace bus
