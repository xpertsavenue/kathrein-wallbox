#pragma once
#include <Arduino.h>
#include <math.h>

// Wallbox-Logik: fragt die Box zyklisch per Modbus TCP ab, veroeffentlicht die Werte per MQTT
// und fuehrt Befehle (aus MQTT oder RFID) seriell aus. Nur diese Schicht spricht Modbus.
namespace wallbox {

// Letzter bekannter Zustand, z. B. fuer das Webinterface.
struct Snapshot {
  bool valid = false;        // mindestens ein erfolgreicher Zyklus
  uint32_t updatedAt = 0;    // millis() des letzten erfolgreichen Zyklus

  int state = -1;            // 0x0060
  int cp = -1;               // 0x0063
  uint16_t error = 0;        // 0x0061
  uint16_t pp = 0;           // 0x0062
  uint16_t relais = 0;       // 0x0064
  uint16_t grantedMa = 0;    // 0x0065
  uint16_t grantedW = 0;     // 0x0066

  float powerW = NAN;
  float u[3] = {NAN, NAN, NAN};
  float i[3] = {NAN, NAN, NAN};
  float p[3] = {NAN, NAN, NAN};
  float energyKWh = NAN;
  float freqHz = NAN;

  uint32_t sessionS = 0;
  uint32_t sessionWh = 0;

  uint16_t emsControl = 0;
  uint16_t emsCurrentMa = 0;
  uint16_t emsTimeoutS = 0;

  String tagCurrent;         // aktueller Tag (ohne "RFID:"), nur bei Lade-Status 3..6
  String tagRaw;
  String tagHex;             // 0x0070 als Hex (Diagnose)
  String tagSource;          // "box" = aus 0x0070, "gateway" = vom Gateway freigegebener Tag,
                             // "gateway_unverified" = Tag aufgelegt, als die Box schon freigegeben war, leer = keiner
  String devType;
  String devSerial;

  uint32_t modbusDownS = 0;  // so lange (s) ist Modbus schon ausgefallen, 0 = in Ordnung
  uint32_t wdActions = 0;    // Anzahl Watchdog-Eingriffe seit dem Start
  String wdLast;             // letzte Watchdog-Aktion

  String lastCmdResult;
  String lastRfidResult;     // "accepted" / "denied"
  uint32_t lastRfidResultAt = 0;
};

void begin();
void loop();  // im Hauptloop aufrufen; fuehrt faellige Befehle und Abfragen aus

// Befehle werden nur in eine Warteschlange gelegt und in loop() abgearbeitet.
void cmdEnable(bool on);                  // Laden an/aus: EMS an + letzter Ladestrom bzw. 0 (wie offizieller evcc-Treiber)
void cmdPhases(uint8_t phases);           // 1 oder 3 Phasen (Relais-Matrix 0x00A1), mit kurzem Aus/Ein
void cmdEmsControl(bool on);              // 0x00A0 roh: EMS-Control (0x8000 = an)
void cmdCurrentMa(uint32_t ma);           // Sollstrom: EMS an, dann 0x00A2: 0 = Pause, 6000..32000 mA, 65535 = Abbrechen
void cmdRelais(uint16_t mask);            // 0x00A1: 1 = L1, 7 = alle drei
void cmdAuthorize(const char* tag, uint16_t action);  // 0x00B0/C0/C1: action 1 = Start, 2 = Stop

// Modbus-Verbindung zur Box sofort hart neu aufbauen (Socket schliessen, Backoff zuruecksetzen).
void reconnect(const char* why);

int chargingState();  // 0x0060 (0..7, 0xFFFF = Fehler), -1 = noch unbekannt
bool modbusOk();
const Snapshot& snapshot();

// Wie lange (ms) bis zum naechsten regulaeren Lesezyklus (POLL_FAST_MS-Takt); 0, wenn er ueberfaellig ist.
uint32_t msUntilNextPoll();

}  // namespace wallbox
