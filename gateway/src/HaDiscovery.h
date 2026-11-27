#pragma once

// Home Assistant MQTT-Discovery: legt das Geraet und seine Entitaeten automatisch an.
namespace ha {

// Veroeffentlicht (oder entfernt, wenn in den Einstellungen abgeschaltet) alle Discovery-Konfigurationen.
// Muss bei bestehender MQTT-Verbindung aufgerufen werden.
void sync();

}  // namespace ha
