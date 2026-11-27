#pragma once
#include <Arduino.h>

// Duenne Schicht um PubSubClient. Alle Topics liegen unter MQTT_BASE.
namespace bus {
void begin();
void loop();
bool connected();

void pub(const char* sub, const String& value, bool retain = true);
void pub(const char* sub, long value, bool retain = true);
void pubf(const char* sub, float value, uint8_t decimals, bool retain = true);

// Meldet sich sauber ab (Status "offline") und loescht einen evtl. gespeicherten Neustart-Befehl
void shutdown();

// Veroeffentlicht auf einem absoluten Topic (z. B. fuer die Home-Assistant-Discovery)
bool pubRaw(const String& topic, const String& payload, bool retain);
}  // namespace bus
