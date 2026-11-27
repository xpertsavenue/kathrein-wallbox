#include "HaDiscovery.h"

#include <WiFi.h>

#include "MqttBus.h"
#include "Settings.h"
#include "config.h"

namespace ha {
namespace {

enum : uint8_t {
  F_DIAG = 1,  // Diagnose-Entitaet
  F_BOX = 2,   // nur verfuegbar, wenn die Box per Modbus erreichbar ist
  F_CTL = 4,   // Steuerung (nur wenn in den Einstellungen aktiviert)
  F_CFG = 8,   // Konfigurations-Entitaet (z. B. Neustart-Knopf)
};

struct Ent {
  const char* comp;    // sensor, binary_sensor, switch, number
  const char* key;
  const char* name;
  const char* stat;    // Unterthema des Zustands, relativ zu MQTT_BASE
  const char* unit;
  const char* devCla;
  const char* stCla;
  const char* tpl;     // value_template
  const char* icon;
  uint8_t flags;
};

const char* const STATE_TPL =
    "{{ {'idle':'Bereit','ev_connected':'Fahrzeug verbunden','auth_waiting':'Wartet auf Freigabe',"
    "'auth_confirmed':'Freigabe bestätigt','charging':'Lädt','paused':'Pausiert','completed':'Abgeschlossen',"
    "'rfid_pairing':'RFID-Anlernen','error':'Fehler'}.get(value, value) }}";

const Ent ENTS[] = {
    // Messwerte
    {"sensor", "power", "Leistung", "meter/power_w", "W", "power", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "energy", "Zählerstand", "meter/energy_kwh", "kWh", "energy", "total_increasing", nullptr, nullptr, F_BOX},
    {"sensor", "u1", "Spannung L1", "meter/voltage_l1", "V", "voltage", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "u2", "Spannung L2", "meter/voltage_l2", "V", "voltage", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "u3", "Spannung L3", "meter/voltage_l3", "V", "voltage", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "i1", "Strom L1", "meter/current_l1", "A", "current", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "i2", "Strom L2", "meter/current_l2", "A", "current", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "i3", "Strom L3", "meter/current_l3", "A", "current", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "p1", "Leistung L1", "meter/power_l1", "W", "power", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "p2", "Leistung L2", "meter/power_l2", "W", "power", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "p3", "Leistung L3", "meter/power_l3", "W", "power", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "freq", "Netzfrequenz", "meter/frequency_hz", "Hz", "frequency", "measurement", nullptr, nullptr, F_BOX},

    // Ladevorgang
    {"sensor", "state", "Lade-Status", "state/charging_state_text", nullptr, nullptr, nullptr, STATE_TPL, "mdi:ev-station", F_BOX},
    {"sensor", "cp", "CP-Zustand", "state/cp_letter", nullptr, nullptr, nullptr, nullptr, "mdi:car-connected", F_BOX},
    {"sensor", "session_s", "Ladedauer", "session/duration_s", "s", "duration", "measurement", nullptr, nullptr, F_BOX},
    {"sensor", "session_e", "Energie Ladevorgang", "session/energy_wh", "Wh", "energy", "total_increasing", nullptr, nullptr, F_BOX},
    {"sensor", "granted", "Freigegebener Strom", "state/granted_current_ma", "A", "current", "measurement",
     "{{ (value | float(0) / 1000) | round(1) }}", nullptr, F_BOX},
    {"binary_sensor", "plugged", "Fahrzeug verbunden", "state/cp_state", nullptr, "plug", nullptr,
     "{{ 'ON' if 1 <= (value | int(0)) <= 3 else 'OFF' }}", nullptr, F_BOX},
    {"binary_sensor", "charging", "Lädt", "state/charging_state", nullptr, "battery_charging", nullptr,
     "{{ 'ON' if (value | int(0)) == 4 else 'OFF' }}", nullptr, F_BOX},

    // RFID
    {"sensor", "tag", "Aktueller Tag", "tag/current", nullptr, nullptr, nullptr, nullptr, "mdi:card-account-details", F_BOX},
    {"sensor", "last_uid", "Letzte UID", "rfid/uid", nullptr, nullptr, nullptr, nullptr, "mdi:nfc-variant", 0},
    {"sensor", "rfid_result", "RFID-Ergebnis", "rfid/result", nullptr, nullptr, nullptr, nullptr, "mdi:shield-check", 0},
    {"binary_sensor", "reader", "RFID-Leser", "rfid/reader_ok", nullptr, "connectivity", nullptr, nullptr, nullptr, F_DIAG},

    // Diagnose
    {"binary_sensor", "modbus", "Wallbox erreichbar", "modbus_connected", nullptr, "connectivity", nullptr, nullptr, nullptr, F_DIAG},
    {"sensor", "error", "Fehlercode", "state/error", nullptr, nullptr, nullptr, nullptr, "mdi:alert-circle-outline", F_DIAG | F_BOX},
    {"sensor", "serial", "Seriennummer", "device/serial", nullptr, nullptr, nullptr, nullptr, "mdi:identifier", F_DIAG | F_BOX},
    {"sensor", "rssi", "WLAN-Signal", "gateway/rssi", "dBm", "signal_strength", "measurement", nullptr, nullptr, F_DIAG},
    {"sensor", "ip", "IP-Adresse", "gateway/ip", nullptr, nullptr, nullptr, nullptr, "mdi:ip-network", F_DIAG},
    {"sensor", "uptime", "Laufzeit", "gateway/uptime_s", "s", "duration", "total_increasing", nullptr, nullptr, F_DIAG},

    // Wartung (immer vorhanden, wenn Discovery aktiv ist): startet nur das Gateway neu, nicht die Wallbox
    {"button", "reboot", "Gateway neu starten", "cmd/reboot", nullptr, "restart", nullptr, nullptr, nullptr, F_CFG},
    {"button", "reconnect", "Box neu verbinden", "cmd/reconnect", nullptr, nullptr, nullptr, nullptr, "mdi:lan-connect", F_CFG},
    {"button", "reader_reset", "RFID-Leser zurücksetzen", "cmd/reader_reset", nullptr, nullptr, nullptr, nullptr, "mdi:nfc-search-variant", F_CFG},
    {"sensor", "reader_resets", "RFID-Leser Resets", "rfid/reader_resets", nullptr, nullptr, "total_increasing", nullptr, "mdi:restart-alert", F_DIAG},
    {"sensor", "reader_err", "RFID-Leser letzter Fehler", "rfid/reader_last_error", nullptr, nullptr, nullptr, nullptr, "mdi:alert-outline", F_DIAG},
    {"sensor", "wd_actions", "Watchdog-Eingriffe", "watchdog/actions", nullptr, nullptr, "total_increasing", nullptr, "mdi:dog-service", F_DIAG},
    {"sensor", "wd_last", "Letzte Watchdog-Aktion", "watchdog/last_action", nullptr, nullptr, nullptr, nullptr, "mdi:dog-side", F_DIAG},

    // Steuerung (nur auf Wunsch)
    {"switch", "enable", "Laden freigegeben", "ems/charging_enabled", nullptr, nullptr, nullptr, nullptr, "mdi:ev-plug-type2", F_BOX | F_CTL},
    {"number", "current", "Sollstrom", "ems/current_ma", "A", "current", nullptr,
     "{{ (value | float(0) / 1000) | round(0) | int }}", nullptr, F_BOX | F_CTL},
};

String nodeId() {
  String m = WiFi.macAddress();
  m.replace(":", "");
  m.toLowerCase();
  return "kathrein_" + m.substring(6);
}

String configJson(const Ent& e, const String& id, const String& dev) {
  const String base = MQTT_BASE;
  const bool isSwitch = !strcmp(e.comp, "switch");
  const bool isNumber = !strcmp(e.comp, "number");
  const bool isBinary = !strcmp(e.comp, "binary_sensor");
  const bool isButton = !strcmp(e.comp, "button");

  String j;
  j.reserve(900);
  j += "{\"name\":\"";
  j += e.name;
  j += "\",\"unique_id\":\"" + id + "_" + e.key + "\",\"has_entity_name\":true";
  if (!isButton) j += ",\"state_topic\":\"" + base + "/" + e.stat + "\"";  // Buttons haben keinen Zustand

  // Verfuegbarkeit: Gateway online (und bei Bedarf die Box per Modbus erreichbar)
  j += ",\"availability\":[{\"topic\":\"" + base + "/status\"}";
  if (e.flags & F_BOX) j += ",{\"topic\":\"" + base + "/modbus_connected\",\"payload_available\":\"1\",\"payload_not_available\":\"0\"}";
  j += "],\"availability_mode\":\"all\"";

  if (e.unit) j += String(",\"unit_of_measurement\":\"") + e.unit + "\"";
  if (e.devCla) j += String(",\"device_class\":\"") + e.devCla + "\"";
  if (e.stCla) j += String(",\"state_class\":\"") + e.stCla + "\"";
  if (e.tpl) j += String(",\"value_template\":\"") + e.tpl + "\"";
  if (e.icon) j += String(",\"icon\":\"") + e.icon + "\"";
  if (e.flags & F_DIAG) j += ",\"entity_category\":\"diagnostic\"";
  if (e.flags & F_CFG) j += ",\"entity_category\":\"config\"";
  if (isButton) j += ",\"command_topic\":\"" + base + "/" + e.stat + "\",\"payload_press\":\"PRESS\"";

  if (isBinary && !e.tpl) j += ",\"payload_on\":\"1\",\"payload_off\":\"0\"";
  if (isSwitch) {
    j += ",\"command_topic\":\"" + base + "/cmd/enable\",\"payload_on\":\"1\",\"payload_off\":\"0\",\"state_on\":\"1\",\"state_off\":\"0\"";
  }
  if (isNumber) {
    j += ",\"command_topic\":\"" + base + "/cmd/current_a\",\"min\":6,\"max\":32,\"step\":1,\"mode\":\"slider\"";
  }

  j += ",\"device\":" + dev + "}";
  return j;
}

}  // namespace

void sync() {
  if (!bus::connected()) return;

  const String id = nodeId();
  const bool on = settings::haDiscovery();
  const bool ctl = settings::haControls();

  const String dev = "{\"identifiers\":[\"" + id + "\"],\"name\":\"Kathrein Wallbox\",\"manufacturer\":\"Kathrein\","
                     "\"model\":\"KWB-AC40 mit ESP32-Gateway\",\"configuration_url\":\"http://" + WiFi.localIP().toString() + "/\"}";

  for (const Ent& e : ENTS) {
    const String topic = String("homeassistant/") + e.comp + "/" + id + "/" + e.key + "/config";
    const bool want = on && (!(e.flags & F_CTL) || ctl);
    // Leere Nachricht entfernt die Entitaet wieder aus Home Assistant
    bus::pubRaw(topic, want ? configJson(e, id, dev) : String(""), true);
  }
}

}  // namespace ha
