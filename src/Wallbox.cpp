#include "Wallbox.h"

#include <WiFiClient.h>

#include <algorithm>

#include "EventLog.h"
#include "ModbusTcp.h"
#include "MqttBus.h"
#include "Settings.h"
#include "Sys.h"
#include "config.h"
#include "secrets.h"

namespace wallbox {
namespace {

ModbusTcp mb(WALLBOX_HOST, WALLBOX_PORT, WALLBOX_UNIT_ID);

// ---------------------------------------------------------------------------
// Registerbloecke (ModBus-Server Mapping V1.5)
// Die Box lehnt Zugriffe ab, die mitten in ein Feld schneiden (z. B. 1 von 24 Registern
// des Tag-Info-Strings). Ein Block besteht deshalb aus ganzen, direkt aufeinander folgenden
// Feldern. Wird ein Sammel-Lesen mit Exception 2 abgelehnt, liest der Block feldweise.
// ---------------------------------------------------------------------------
struct Field {
  uint16_t addr;
  uint8_t regs;
};
struct Block {
  const Field* f;
  uint8_t n;
  uint16_t start;
  uint16_t total;
  bool split;
};

Block mk(const Field* f, uint8_t n) {
  Block b;
  b.f = f;
  b.n = n;
  b.start = f[0].addr;
  b.total = f[n - 1].addr + f[n - 1].regs - f[0].addr;
  b.split = false;
  return b;
}

const Field F_STATE[] = {{0x60, 1}, {0x61, 1}, {0x62, 1}, {0x63, 1}, {0x64, 1}, {0x65, 1}, {0x66, 1}};
const Field F_VOLT[] = {{0x30, 2}, {0x32, 2}, {0x34, 2}};
const Field F_CURR[] = {{0x36, 2}, {0x38, 2}, {0x3A, 2}};
const Field F_POW[] = {{0x3C, 2}, {0x3E, 2}, {0x40, 2}};
const Field F_PTOT[] = {{0x54, 2}};
const Field F_WTOT[] = {{0x5C, 2}};
const Field F_FREQ[] = {{0x5E, 2}};
const Field F_SESS[] = {{0x67, 2}, {0x69, 2}};
const Field F_EMS[] = {{0xA0, 1}, {0xA1, 1}, {0xA2, 1}, {0xA3, 1}, {0xA4, 1}, {0xA5, 1}};
const Field F_SETPT[] = {{0xA2, 1}};
const Field F_TAG[] = {{0x70, 24}};
const Field F_VER[] = {{0x00, 1}};
const Field F_TYPE[] = {{0x09, 8}};
const Field F_SERIAL[] = {{0x11, 8}};

Block B_STATE = mk(F_STATE, 7);
Block B_VOLT = mk(F_VOLT, 3);
Block B_CURR = mk(F_CURR, 3);
Block B_POW = mk(F_POW, 3);
Block B_PTOT = mk(F_PTOT, 1);
Block B_WTOT = mk(F_WTOT, 1);
Block B_FREQ = mk(F_FREQ, 1);
Block B_SESS = mk(F_SESS, 2);
Block B_EMS = mk(F_EMS, 6);
Block B_SETPT = mk(F_SETPT, 1);
Block B_TAG = mk(F_TAG, 1);
Block B_VER = mk(F_VER, 1);
Block B_TYPE = mk(F_TYPE, 1);
Block B_SERIAL = mk(F_SERIAL, 1);

// Zusaetzliche Bloecke nur fuer die Diagnose (Burst nach einer Freigabe), inkl. "reserviert"-Bereichen
const Field F_TARIFF[] = {{0x6B, 1}, {0x6C, 1}, {0x6D, 1}};
const Field F_RES2[] = {{0x6E, 2}};
const Field F_GUID[] = {{0x88, 18}};
const Field F_RES3[] = {{0x9A, 6}};
const Field F_TAGID[] = {{0xB0, 16}};
const Field F_ACT[] = {{0xC0, 1}, {0xC1, 1}};
Block B_TARIFF = mk(F_TARIFF, 3);
Block B_RES2 = mk(F_RES2, 1);
Block B_GUID = mk(F_GUID, 1);
Block B_RES3 = mk(F_RES3, 1);
Block B_TAGID = mk(F_TAGID, 1);
Block B_ACT = mk(F_ACT, 2);

bool readBlock(Block& b, uint16_t* out) {
  if (!b.split) {
    if (mb.readHolding(b.start, b.total, out)) return true;
    if (mb.exception() == 2 && b.n > 1) {
      b.split = true;
      Serial.printf("Block 0x%04X: Sammel-Lesen abgelehnt, lese ab jetzt feldweise\n", b.start);
    } else {
      return false;
    }
  }
  for (uint8_t i = 0; i < b.n; i++) {
    if (!mb.readHolding(b.f[i].addr, b.f[i].regs, out + (b.f[i].addr - b.start))) return false;
  }
  return true;
}

// ---------------------------------------------------------------------------
// Dekodierung
// ---------------------------------------------------------------------------
float f32(const uint16_t* r) {
  uint32_t u = ((uint32_t)r[0] << 16) | r[1];
  float f;
  memcpy(&f, &u, sizeof(f));
  return f;
}

uint32_t u32(const uint16_t* r) { return ((uint32_t)r[0] << 16) | r[1]; }

String str(const uint16_t* r, uint8_t regs) {
  String s;
  for (uint8_t i = 0; i < regs; i++) {
    char hi = (char)(r[i] >> 8);
    char lo = (char)(r[i] & 0xFF);
    if (hi == 0) break;
    s += hi;
    if (lo == 0) break;
    s += lo;
  }
  return s;
}

const char* stateText(uint16_t s) {
  switch (s) {
    case 0: return "idle";
    case 1: return "ev_connected";
    case 2: return "auth_waiting";
    case 3: return "auth_confirmed";
    case 4: return "charging";
    case 5: return "paused";
    case 6: return "completed";
    case 7: return "rfid_pairing";
    case 0xFFFF: return "error";
    default: return "unknown";
  }
}

// ---------------------------------------------------------------------------
// Zustand
// ---------------------------------------------------------------------------
Snapshot g_snap;
int g_state = -1;
bool g_connected = false;
uint8_t g_fails = 0;
uint32_t g_lastConnPub = 0;
uint32_t tFast = 0, tSlow = 0, tTag = 0;

// EMS-Sollstrom. Wie im offiziellen evcc-Treiber: "Laden aus" = EMS an + Sollstrom 0.
constexpr uint32_t SETPOINT_UNKNOWN = 0xFFFFFFFF;
uint32_t g_curr = 6000;                 // letzter Ladestrom (mA), mit dem "Laden an" wieder einschaltet
uint32_t g_setpoint = SETPOINT_UNKNOWN;  // zuletzt geschriebener/gelesener Sollstrom (mA)
uint16_t g_emsTimeout = 0;               // 0x00A3 in s, 0 = aus
uint32_t tHeartbeat = 0;

struct AuthTrack {
  bool active;
  uint32_t until;
  int before;  // Lade-Status direkt vor dem Senden der Freigabe
  String tag;  // gesendeter Tag (mit Prefix)
};
AuthTrack auth = {false, 0, -1, String()};

// Vom Gateway freigegebener und von der Box akzeptierter Tag. Gilt, bis die Freigabe endet.
// Ohne angestecktes Fahrzeug traegt die Box den Tag nicht in 0x0070 ein, das Gateway kennt ihn aber.
String g_authTag;
bool g_authTagVerified = false;  // false = Box war schon freigegeben, ob sie diesen Tag akzeptiert hat, ist unbekannt

String bareTag(const String& t) {
  String s = t;
  if (s.startsWith("RFID:")) s = s.substring(5);
  else if (strlen(TAG_PREFIX) > 0 && s.startsWith(TAG_PREFIX)) s = s.substring(strlen(TAG_PREFIX));
  return s;
}

void setConnected(bool c) {
  uint32_t now = millis();
  if (c != g_connected || now - g_lastConnPub > 30000) {
    g_connected = c;
    g_lastConnPub = now;
    bus::pub("modbus_connected", c ? 1 : 0);
  }
}

void forceFastPoll() { tFast = millis() - POLL_FAST_MS; }

// ---------------------------------------------------------------------------
// Watchdog: stellt eine ausgefallene Modbus-Verbindung stufenweise wieder her
// ---------------------------------------------------------------------------
bool g_down = false;
uint32_t g_downSince = 0;
uint32_t tWdReconnect = 0;
uint8_t g_wdStage = 0;  // 2 = WLAN zurueckgesetzt, 3 = Neustart angefordert
uint32_t g_wdActions = 0;
uint32_t tWdProbe = 0;

// Lebt die Box im Netzwerk? (Webserver nimmt eine TCP-Verbindung an, unabhaengig vom Modbus-Platz)
bool boxAlive() {
  WiFiClient c;
  const bool ok = c.connect(settings::wbHost().c_str(), WD_PROBE_PORT, 1500);
  c.stop();
  return ok;
}

void wdNote(const char* what) {
  g_wdActions++;
  g_snap.wdActions = g_wdActions;
  g_snap.wdLast = String(what) + " (nach " + String(millis() / 1000) + " s Laufzeit)";
  Serial.println(g_snap.wdLast);
  bus::pub("watchdog/last_action", g_snap.wdLast);
  bus::pub("watchdog/actions", (long)g_wdActions);
}

// Verbindung hart neu aufbauen: Socket schliessen, Backoff zuruecksetzen, sofort neu abfragen
void doReconnect(const char* why) {
  mb.setTarget(settings::wbHost(), settings::wbPort());
  g_fails = 0;
  forceFastPoll();
  wdNote(why);
}

void watchdog(uint32_t now) {
  if (g_connected) {
    g_down = false;
    g_wdStage = 0;
    g_snap.modbusDownS = 0;
    return;
  }
  if (!g_down) {
    g_down = true;
    g_downSince = now;
    tWdReconnect = now;
    return;
  }
  const uint32_t downS = (now - g_downSince) / 1000;
  g_snap.modbusDownS = downS;
  if (!WD_ENABLED) return;

  // Stufe 1: regelmaessig die Verbindung neu aufbauen
  if (now - tWdReconnect >= WD_RECONNECT_EVERY_S * 1000UL) {
    tWdReconnect = now;
    doReconnect("Watchdog: Modbus-Verbindung neu aufgebaut");
  }
  // Stufe 2: WLAN neu verbinden
  if (g_wdStage < 2 && downS >= WD_WIFI_RESET_AFTER_S) {
    g_wdStage = 2;
    wdNote("Watchdog: WLAN neu verbunden");
    sys::requestWifiReset("Watchdog");
  }
  // Stufe 3: Neustart, aber nur wenn die Box im Netzwerk lebt und nur Modbus nicht antwortet
  if (g_wdStage < 3 && downS >= WD_REBOOT_AFTER_S && now / 1000 >= WD_REBOOT_MIN_UPTIME_S &&
      now - tWdProbe >= WD_RECONNECT_EVERY_S * 1000UL) {
    tWdProbe = now;
    if (boxAlive()) {
      g_wdStage = 3;
      wdNote("Watchdog: Neustart (Box im Netzwerk erreichbar, antwortet aber nicht per Modbus)");
      sys::requestReboot("Watchdog");
    }
  }
}

// ---------------------------------------------------------------------------
// Befehlswarteschlange
// ---------------------------------------------------------------------------
enum : uint8_t { C_EMS = 1, C_CURRENT = 2, C_RELAIS = 3, C_AUTH = 4, C_ENABLE = 5, C_PHASES = 6 };
struct Cmd {
  uint8_t t;
  uint16_t v;
  char tag[33];
};
constexpr uint8_t QN = 8;
Cmd queue[QN];
uint8_t qHead = 0, qTail = 0;

bool push(const Cmd& c) {
  uint8_t next = (qHead + 1) % QN;
  if (next == qTail) return false;  // voll
  queue[qHead] = c;
  qHead = next;
  return true;
}

void result(const char* what, bool ok) {
  String s = String(what) + ": ";
  if (ok) {
    s += "ok";
  } else {
    s += "fehler (";
    s += mb.error();
    if (mb.exception()) s += " " + String(mb.exception());
    s += ")";
  }
  Serial.println(s);
  g_snap.lastCmdResult = s;
  bus::pub("cmd_result", s, false);
}

void burstStart(const char* why);  // Diagnose, weiter unten definiert

// EMS-Control muss vor dem ersten Schreiben des Sollstroms aktiv sein (0x8000).
bool setCurrent(uint32_t ma) {
  if (!mb.writeSingle(0xA0, 0x8000)) return false;
  if (!mb.writeSingle(0xA2, (uint16_t)ma)) return false;
  g_setpoint = ma;
  tHeartbeat = millis();
  return true;
}

bool doAuth(const char* tag, uint16_t action) {
  uint8_t buf[32] = {0};
  size_t n = strnlen(tag, 32);
  memcpy(buf, tag, n);
  uint16_t regs[16];
  for (uint8_t i = 0; i < 16; i++) regs[i] = ((uint16_t)buf[2 * i] << 8) | buf[2 * i + 1];
  if (!mb.writeMultiple(0xB0, regs, 16)) return false;  // Tag-ID (STRING 16 Register)
  if (!mb.writeSingle(0xC0, 0)) return false;           // Tag-Type 0 = RFID
  return mb.writeSingle(0xC1, action);                  // Tag-Action 1 = Start, 2 = Stop
}

void exec(const Cmd& c) {
  switch (c.t) {
    case C_EMS:
      result("ems_control", mb.writeSingle(0xA0, c.v ? 0x8000 : 0));
      break;
    case C_CURRENT: {
      uint32_t ma = (c.v == 0xFFFF) ? 0xFFFF : c.v;
      bool ok = setCurrent(ma);
      if (ok && ma >= 6000 && ma <= 32000) g_curr = ma;
      result("current_ma", ok);
      break;
    }
    case C_ENABLE:
      result("enable", setCurrent(c.v ? g_curr : 0));
      break;
    case C_PHASES: {
      // wie im offiziellen Treiber: Relais-Matrix setzen, Laden kurz aus und ggf. wieder an
      bool wasOn = g_setpoint != SETPOINT_UNKNOWN && g_setpoint != 0;
      bool ok = mb.writeSingle(0xA0, 0x8000) && mb.writeSingle(0xA1, c.v == 1 ? 0x0001 : 0x0007) && setCurrent(0);
      if (ok && wasOn) ok = setCurrent(g_curr);
      result("phases", ok);
      break;
    }
    case C_RELAIS:
      result("relais", mb.writeSingle(0xA1, c.v));
      break;
    case C_AUTH: {
      if (DIAG_BURST) burstStart(c.tag);
      bool ok = doAuth(c.tag, c.v);
      result(c.v == 1 ? "authorize" : "stop", ok);
      if (ok && c.v == 1) {
        auth.before = g_state;
        auth.tag = c.tag;
        auth.active = true;
        auth.until = millis() + 6000;
        forceFastPoll();  // Ergebnis moeglichst bald sehen
      }
      break;
    }
  }
}

// ---------------------------------------------------------------------------
// Abfragen
// ---------------------------------------------------------------------------
bool pollState() {
  uint16_t r[7];
  if (!readBlock(B_STATE, r)) return false;

  g_state = r[0];
  g_snap.state = r[0];
  g_snap.error = r[1];
  g_snap.pp = r[2];
  g_snap.cp = r[3];
  g_snap.relais = r[4];
  g_snap.grantedMa = r[5];
  g_snap.grantedW = r[6];
  bus::pub("state/charging_state", (long)r[0]);
  bus::pub("state/charging_state_text", String(stateText(r[0])));
  bus::pub("state/error", (long)r[1]);
  bus::pub("state/pp", (long)r[2]);
  bus::pub("state/cp_state", (long)r[3]);
  bus::pub("state/cp_letter", String(r[3] < 6 ? "ABCDEF"[r[3]] : '?'));
  bus::pub("state/relais", (long)r[4]);
  bus::pub("state/granted_current_ma", (long)r[5]);
  bus::pub("state/granted_power_w", (long)r[6]);

  if (auth.active) {
    if (g_state >= 3 && g_state <= 6) {
      // War die Box schon vorher freigegeben, sagt der Statuswechsel nichts ueber diesen Tag aus
      const bool wasActive = auth.before >= 3 && auth.before <= 6;
      const char* res = wasActive ? "already_active" : "accepted";
      // Der zuletzt aufgelegte Tag gilt als aktueller Tag. War die Box schon freigegeben, gibt sie keine
      // Rueckmeldung zu diesem Tag (ein abgelehnter Tag aendert den Status nicht), er gilt dann als unbestaetigt.
      // Tag nur uebernehmen und per MQTT melden, wenn die Box ihn selbst bestaetigt hat (Statuswechsel auf 3).
      // War sie schon freigegeben (z. B. Status 6), ist er unbestaetigt: mit der Option "nicht senden" wird er verworfen.
      if (!wasActive || !settings::rfidBlockWhenActive()) {
        g_authTag = bareTag(auth.tag);
        g_authTagVerified = !wasActive;
        tTag = millis() - POLL_TAG_MS;  // Tag sofort im naechsten Zyklus melden
      }
      g_snap.lastRfidResult = res;
      g_snap.lastRfidResultAt = millis();
      bus::pub("rfid/result", String(res), true);
      // "already_active" bedeutet: unklar, ob die Box GENAU diesen Tag akzeptiert hat (sie war schon
      // frei) - nur ein eindeutiges "accepted" wird als Tag-Ereignis geloggt.
      if (!wasActive) eventlog::log("Tag gescannt und akzeptiert", String("Tag=") + bareTag(auth.tag));
      auth.active = false;
    } else if ((int32_t)(millis() - auth.until) > 0) {
      g_snap.lastRfidResult = "denied";
      g_snap.lastRfidResultAt = millis();
      bus::pub("rfid/result", "denied", true);
      eventlog::log("Tag gescannt und abgelehnt", String("Tag=") + bareTag(auth.tag));
      auth.active = false;
    }
  }

  // Fahrzeug an-/abgesteckt (Status 0 "Bereit" <-> alles andere) und Ladung gestartet/gestoppt
  // (Status wechselt in/aus 4 "Laedt"), jeweils mit letztem Zaehlerstand und aktuellem Tag geloggt.
  static int lastLoggedState = -1;  // -1 = noch kein Zyklus geloggt (erster Aufruf nach dem Boot)
  if (lastLoggedState != -1 && lastLoggedState != g_state) {
    const bool wasNoCar = (lastLoggedState == 0), isNoCar = (g_state == 0);
    if (wasNoCar && !isNoCar) eventlog::log("Fahrzeug angesteckt");
    else if (!wasNoCar && isNoCar) eventlog::log("Fahrzeug abgesteckt");

    const bool wasCharging = (lastLoggedState == 4), isCharging = (g_state == 4);
    if (wasCharging != isCharging) {
      uint16_t wtot[2];
      float kwh = readBlock(B_WTOT, wtot) ? f32(wtot) / 1000.0f : g_snap.energyKWh;  // frischer Wert, falls erreichbar
      char d[80];
      snprintf(d, sizeof(d), "Tag=%s, Zaehlerstand=%.3f kWh", g_snap.tagCurrent.c_str(), kwh);
      eventlog::log(isCharging ? "Ladung gestartet" : "Ladung gestoppt", d);
    }
  }
  lastLoggedState = g_state;

  return true;
}

void pubFloat(const char* topic, float v, uint8_t dec) {
  if (!isnan(v) && !isinf(v)) bus::pubf(topic, v, dec);
}

void pollMeter3(Block& b, const char* t1, const char* t2, const char* t3, uint8_t dec, float* store) {
  uint16_t r[6];
  if (!readBlock(b, r)) return;
  for (uint8_t k = 0; k < 3; k++) store[k] = f32(r + 2 * k);
  pubFloat(t1, store[0], dec);
  pubFloat(t2, store[1], dec);
  pubFloat(t3, store[2], dec);
}

void pollTag() {
  static int lastRange = -1;
  bool inRange = g_state >= 3 && g_state <= 6;  // wie im offiziellen evcc-Kathrein-Charger
  if (!inRange) {
    // Auch ohne Tag regelmaessig (leer) veroeffentlichen: so erkennt evcc ueber sein MQTT-Timeout,
    // wenn das Gateway ausfaellt, und ein alter Tag bleibt nicht ewig gueltig.
    g_authTag = "";  // Freigabe beendet
    g_snap.tagCurrent = "";
    g_snap.tagRaw = "";
    g_snap.tagHex = "";
    g_snap.tagSource = "";
    bus::pub("tag/current", String(""));
    bus::pub("tag/raw", String(""));
    bus::pub("tag/source", String(""));
    lastRange = 0;
    return;
  }
  lastRange = 1;
  uint16_t r[24];
  if (!readBlock(B_TAG, r)) return;
  String raw = str(r, 24);
  String cur = raw.startsWith("RFID:") ? raw.substring(5) : raw;

  // Hat die Box (noch) keinen Tag eingetragen, aber wir haben ihn freigegeben, nehmen wir unseren
  const char* src = cur.length() ? "box" : "";
  if (cur.length() == 0 && g_authTag.length() > 0) {
    cur = g_authTag;
    src = g_authTagVerified ? "gateway" : "gateway_unverified";
  }
  g_snap.tagSource = src;
  bus::pub("tag/source", String(src));

  String hex;
  hex.reserve(96);
  for (uint8_t k = 0; k < 24; k++) {
    char b[5];
    snprintf(b, sizeof(b), "%04X", r[k]);
    hex += b;
  }
  g_snap.tagHex = hex;
  g_snap.tagRaw = raw;
  g_snap.tagCurrent = cur;
  bus::pub("tag/raw_hex", hex);
  bus::pub("tag/raw", raw);
  bus::pub("tag/current", cur);
}

bool pollFast() {
  if (!pollState()) return false;

  uint16_t r[2];
  if (readBlock(B_SETPT, r)) {
    if (g_setpoint == SETPOINT_UNKNOWN) g_setpoint = r[0];
    g_snap.emsCurrentMa = r[0];
    bus::pub("ems/current_ma", (long)r[0]);
    bus::pub("ems/charging_enabled", r[0] != 0 ? 1L : 0L);
  }
  if (readBlock(B_PTOT, r)) {
    g_snap.powerW = f32(r);
    pubFloat("meter/power_w", g_snap.powerW, 1);
  }

  pollMeter3(B_VOLT, "meter/voltage_l1", "meter/voltage_l2", "meter/voltage_l3", 1, g_snap.u);
  pollMeter3(B_CURR, "meter/current_l1", "meter/current_l2", "meter/current_l3", 2, g_snap.i);
  pollMeter3(B_POW, "meter/power_l1", "meter/power_l2", "meter/power_l3", 1, g_snap.p);

  uint32_t now = millis();
  if (now - tTag >= POLL_TAG_MS) {
    tTag = now;
    pollTag();
  }
  return true;
}

void pollSlow() {
  uint16_t r[24];
  if (readBlock(B_WTOT, r)) {
    g_snap.energyKWh = f32(r) / 1000.0f;
    pubFloat("meter/energy_kwh", g_snap.energyKWh, 3);
  }
  if (readBlock(B_FREQ, r)) {
    g_snap.freqHz = f32(r);
    pubFloat("meter/frequency_hz", g_snap.freqHz, 2);
  }

  if (readBlock(B_SESS, r)) {
    g_snap.sessionS = u32(r);
    g_snap.sessionWh = u32(r + 2);
    bus::pub("session/duration_s", (long)g_snap.sessionS);
    bus::pub("session/energy_wh", (long)g_snap.sessionWh);
  }

  if (readBlock(B_EMS, r)) {
    g_snap.emsControl = r[0];
    g_snap.emsTimeoutS = r[3];
    bus::pub("ems/control", (long)r[0]);
    bus::pub("ems/enabled", r[0] == 0x8000 ? 1L : 0L);
    bus::pub("ems/relais_matrix", (long)r[1]);
    g_emsTimeout = r[3];
    bus::pub("ems/timeout_s", (long)r[3]);
    bus::pub("ems/fallback_pattern", (long)r[4]);
    bus::pub("ems/fallback_current_ma", (long)r[5]);
  }

  if (readBlock(B_VER, r)) bus::pub("device/mapping_version", (long)r[0]);
  if (readBlock(B_TYPE, r)) {
    g_snap.devType = str(r, 8);
    bus::pub("device/type", g_snap.devType);
  }
  if (readBlock(B_SERIAL, r)) {
    g_snap.devSerial = str(r, 8);
    bus::pub("device/serial", g_snap.devSerial);
  }
}

// ---------------------------------------------------------------------------
// Diagnose: nach einer Freigabe 7 s lang schnell lesen und jede Registeraenderung melden
// (Topic debug/burst), um zu sehen, ob die Box das Urteil ueber einen Tag per Modbus zeigt.
// ---------------------------------------------------------------------------
struct Watch {
  Block* b;
  uint16_t last[24];
  bool have;
  bool failReported;
};
Watch watches[] = {
    {&B_STATE, {0}, false, false}, {&B_SESS, {0}, false, false},  {&B_TARIFF, {0}, false, false},
    {&B_RES2, {0}, false, false},  {&B_TAG, {0}, false, false},   {&B_GUID, {0}, false, false},
    {&B_RES3, {0}, false, false},  {&B_EMS, {0}, false, false},   {&B_TAGID, {0}, false, false},
    {&B_ACT, {0}, false, false},
};
uint32_t burstUntil = 0;
uint32_t burstT0 = 0;

void burstStart(const char* why) {
  burstT0 = millis();
  burstUntil = burstT0 + 7000;
  for (Watch& w : watches) {
    w.have = false;
    w.failReported = false;
  }
  bus::pub("debug/burst", String("start: ") + why, false);
}

void pollBurst() {
  for (Watch& w : watches) {
    uint16_t r[24];
    if (!readBlock(*w.b, r)) {
      if (!w.failReported) {
        w.failReported = true;
        bus::pub("debug/burst", String("0x") + String(w.b->start, HEX) + " nicht lesbar: " + mb.error() + " " + String(mb.exception()), false);
      }
      continue;
    }
    if (w.have) {
      String d;
      for (uint16_t i = 0; i < w.b->total; i++) {
        if (r[i] != w.last[i]) {
          char t[28];
          snprintf(t, sizeof(t), " %04X:%04X>%04X", w.b->start + i, w.last[i], r[i]);
          d += t;
        }
      }
      if (d.length()) {
        String m = "+" + String(millis() - burstT0) + "ms" + d.substring(0, 360);
        Serial.println(m);
        bus::pub("debug/burst", m, false);
      }
    }
    memcpy(w.last, r, w.b->total * sizeof(uint16_t));
    w.have = true;
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// oeffentliche API
// ---------------------------------------------------------------------------
void begin() {
  tSlow = millis() - POLL_SLOW_MS;  // langsame Werte (Zaehlerstand, Geraeteinfo) gleich beim ersten Zyklus holen
}

void cmdEmsControl(bool on) {
  Cmd c = {C_EMS, (uint16_t)(on ? 1 : 0), {0}};
  if (!push(c)) bus::pub("cmd_result", String("ems_control: Warteschlange voll"), false);
}

void cmdEnable(bool on) {
  Cmd c = {C_ENABLE, (uint16_t)(on ? 1 : 0), {0}};
  if (!push(c)) bus::pub("cmd_result", String("enable: Warteschlange voll"), false);
}

void cmdPhases(uint8_t phases) {
  if (phases != 1 && phases != 3) {
    bus::pub("cmd_result", String("phases: abgelehnt (erlaubt: 1 oder 3)"), false);
    return;
  }
  Cmd c = {C_PHASES, phases, {0}};
  if (!push(c)) bus::pub("cmd_result", String("phases: Warteschlange voll"), false);
}

void cmdCurrentMa(uint32_t ma) {
  if (!(ma == 0 || ma == 0xFFFF || (ma >= 6000 && ma <= 32000))) {
    bus::pub("cmd_result", String("current_ma: abgelehnt (erlaubt: 0, 6000..32000 oder 65535)"), false);
    return;
  }
  Cmd c = {C_CURRENT, (uint16_t)ma, {0}};
  if (!push(c)) bus::pub("cmd_result", String("current_ma: Warteschlange voll"), false);
}

void cmdRelais(uint16_t mask) {
  Cmd c = {C_RELAIS, mask, {0}};
  if (!push(c)) bus::pub("cmd_result", String("relais: Warteschlange voll"), false);
}

void cmdAuthorize(const char* tag, uint16_t action) {
  if (!tag || !*tag || strlen(tag) > 32) {
    bus::pub("cmd_result", String("authorize: Tag leer oder laenger als 32 Zeichen"), false);
    return;
  }
  Cmd c;
  c.t = C_AUTH;
  c.v = action;
  strncpy(c.tag, tag, sizeof(c.tag) - 1);
  c.tag[sizeof(c.tag) - 1] = 0;
  if (!push(c)) bus::pub("cmd_result", String("authorize: Warteschlange voll"), false);
}

int chargingState() { return g_state; }
bool modbusOk() { return g_connected; }
const Snapshot& snapshot() { return g_snap; }

uint32_t msUntilNextPoll() {
  uint32_t elapsed = millis() - tFast;
  return elapsed >= POLL_FAST_MS ? 0 : POLL_FAST_MS - elapsed;
}

void reconnect(const char* why) { doReconnect(why); }

void loop() {
  bool touched = false;

  // Zieladresse der Box wurde geaendert (oder erster Aufruf)
  static uint32_t seenRev = 0;
  if (seenRev != settings::revision()) {
    seenRev = settings::revision();
    mb.setTarget(settings::wbHost(), settings::wbPort());
    g_fails = 0;
    forceFastPoll();
    Serial.printf("Wallbox-Ziel: %s:%u\n", settings::wbHost().c_str(), settings::wbPort());
  }

  // Befehle haben Vorrang vor Abfragen
  while (qTail != qHead) {
    exec(queue[qTail]);
    qTail = (qTail + 1) % QN;
    touched = true;
  }

  const bool bursting = (int32_t)(burstUntil - millis()) > 0;
  if (bursting) {
    pollBurst();
    touched = true;
  }

  uint32_t now = millis();
  // Solange eine gerade gesendete Freigabe noch unbestaetigt ist (auth.active), schneller pollen:
  // das Ergebnis (Statuswechsel, Tag-Register 0x0070) soll binnen Zehntelsekunden statt erst nach bis zu 2 s sichtbar sein.
  const uint32_t fastMs = auth.active ? AUTH_FAST_POLL_MS : POLL_FAST_MS;
  if (now - tFast >= fastMs) {
    tFast = now;
    touched = true;
    if (pollFast()) {
      g_fails = 0;
      g_snap.valid = true;
      g_snap.updatedAt = millis();
      setConnected(true);
    } else {
      Serial.printf("Modbus-Zyklus fehlgeschlagen: %s %u\n", mb.error(), mb.exception());
      if (++g_fails >= 3) setConnected(false);
    }
  }

  if (now - tSlow >= POLL_SLOW_MS && g_connected) {
    tSlow = now;
    touched = true;
    pollSlow();
  }

  watchdog(millis());

  // Heartbeat: hat die Box einen EMS-Timeout, muss der Sollstrom regelmaessig neu geschrieben werden
  if (g_emsTimeout > 0 && g_setpoint != SETPOINT_UNKNOWN && now - tHeartbeat >= (uint32_t)g_emsTimeout * 500UL) {
    touched = true;
    if (!setCurrent(g_setpoint)) Serial.printf("Heartbeat fehlgeschlagen: %s\n", mb.error());
    tHeartbeat = now;
  }

  // Waehrend des schnellen Polls fuer eine unbestaetigte Freigabe die Verbindung offen halten,
  // statt sie alle 400 ms neu aufzubauen (wie beim Diagnose-Burst).
  if (touched && !MODBUS_PERSISTENT && !bursting && !auth.active) mb.release();  // Platz an der Box freigeben
}

}  // namespace wallbox
