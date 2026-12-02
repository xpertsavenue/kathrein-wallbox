#include "Web.h"

#include <LittleFS.h>
#include <Update.h>
#include <WebServer.h>
#include <esp_task_wdt.h>
#include <WiFi.h>

#include "EventLog.h"
#include "MqttBus.h"
#include "Rfid.h"
#include "Settings.h"
#include "Sys.h"
#include "TagNames.h"
#include "Wallbox.h"
#include "config.h"
#include "secrets.h"
#include "wifisetup.h"

namespace web {
namespace {

WebServer server(80);

// ---------------------------------------------------------------------------
// JSON-Helfer
// ---------------------------------------------------------------------------
String esc(const String& s) {
  String o;
  o.reserve(s.length() + 4);
  for (size_t k = 0; k < s.length(); k++) {
    char c = s[k];
    if (c == '"' || c == '\\') {
      o += '\\';
      o += c;
    } else if ((uint8_t)c < 0x20) {
      o += ' ';
    } else {
      o += c;
    }
  }
  return o;
}

void addStr(String& j, const char* key, const String& v) {
  j += '"';
  j += key;
  j += "\":\"";
  j += esc(v);
  j += "\",";
}

void addNum(String& j, const char* key, float v, uint8_t dec) {
  j += '"';
  j += key;
  j += "\":";
  if (isnan(v) || isinf(v)) j += "null";
  else j += String(v, (unsigned int)dec);
  j += ',';
}

void addInt(String& j, const char* key, long v) {
  j += '"';
  j += key;
  j += "\":";
  j += String(v);
  j += ',';
}

void addBool(String& j, const char* key, bool v) {
  j += '"';
  j += key;
  j += "\":";
  j += v ? "true" : "false";
  j += ',';
}

void closeObj(String& j) {
  if (j.endsWith(",")) j.remove(j.length() - 1);
  j += '}';
}

String statusJson() {
  const wallbox::Snapshot& s = wallbox::snapshot();
  const uint32_t now = millis();
  String j;
  j.reserve(1800);
  j += '{';

  // Gateway
  addInt(j, "uptime_s", now / 1000);
  addInt(j, "wifi_rssi", WiFi.RSSI());
  addStr(j, "ip", WiFi.localIP().toString());
  addStr(j, "wb_host", settings::wbHost());
  addBool(j, "mqtt", bus::connected());
  addBool(j, "modbus", wallbox::modbusOk());
  addInt(j, "data_age_s", s.valid ? (long)((now - s.updatedAt) / 1000) : -1);
  addNum(j, "next_poll_s", wallbox::msUntilNextPoll() / 1000.0f, 1);

  // Wallbox
  addInt(j, "state", s.state);
  addInt(j, "cp", s.cp);
  addInt(j, "error", s.error);
  addInt(j, "relais", s.relais);
  addInt(j, "granted_ma", s.grantedMa);
  addInt(j, "granted_w", s.grantedW);
  addNum(j, "power_w", s.powerW, 0);
  addNum(j, "u1", s.u[0], 1);
  addNum(j, "u2", s.u[1], 1);
  addNum(j, "u3", s.u[2], 1);
  addNum(j, "i1", s.i[0], 2);
  addNum(j, "i2", s.i[1], 2);
  addNum(j, "i3", s.i[2], 2);
  addNum(j, "p1", s.p[0], 0);
  addNum(j, "p2", s.p[1], 0);
  addNum(j, "p3", s.p[2], 0);
  addNum(j, "energy_kwh", s.energyKWh, 3);
  addNum(j, "freq_hz", s.freqHz, 2);
  addInt(j, "session_s", s.sessionS);
  addInt(j, "session_wh", s.sessionWh);
  addInt(j, "ems_control", s.emsControl);
  addInt(j, "ems_current_ma", s.emsCurrentMa);
  addInt(j, "ems_timeout_s", s.emsTimeoutS);
  addStr(j, "dev_type", s.devType);
  addStr(j, "dev_serial", s.devSerial);
  addStr(j, "last_cmd", s.lastCmdResult);
  addInt(j, "modbus_down_s", s.modbusDownS);
  addInt(j, "wd_actions", s.wdActions);
  addStr(j, "wd_last", s.wdLast);

  // RFID
  addStr(j, "tag_current", s.tagCurrent);
  addStr(j, "tag_raw", s.tagRaw);
  addStr(j, "tag_hex", s.tagHex);
  addStr(j, "tag_source", s.tagSource);
  addStr(j, "last_uid", rfid::lastTag());
  addInt(j, "last_uid_age_s", rfid::lastTag().length() ? (long)(rfid::lastTagAgeMs() / 1000) : -1);
  addInt(j, "tag_count", rfid::tagCount());
  addStr(j, "rfid_result", s.lastRfidResult);
  addInt(j, "rfid_result_age_s", s.lastRfidResult.length() ? (long)((now - s.lastRfidResultAt) / 1000) : -1);
  addBool(j, "reader_enabled", rfid::readerEnabled());
  addBool(j, "reader_ok", rfid::readerHealthy());
  addInt(j, "reader_version", rfid::readerVersion());
  addInt(j, "reader_resets", rfid::readerResets());
  addStr(j, "reader_error", rfid::readerLastError());

  closeObj(j);
  return j;
}

// ---------------------------------------------------------------------------
// Anmeldung fuer die Einstellungen (HTTP Basic, Benutzer "admin")
// ---------------------------------------------------------------------------
uint8_t authFails = 0;
uint32_t lockUntil = 0;

bool authOk() {
  const String pw = settings::adminPassword();  // per Weboberflaeche aenderbar, siehe /settings; Default aus secrets.h
  if (pw.length() == 0) {
    server.send(403, "text/plain; charset=utf-8", "Einstellungen gesperrt: WEB_ADMIN_PASSWORD in secrets.h setzen und neu flashen.");
    return false;
  }
  const uint32_t now = millis();
  if ((int32_t)(lockUntil - now) > 0) {
    server.send(429, "text/plain; charset=utf-8", "Zu viele Fehlversuche. Bitte in einer Minute erneut versuchen.");
    return false;
  }
  if (!server.authenticate("admin", pw.c_str())) {
    if (++authFails >= 8) {
      lockUntil = now + 60000;
      authFails = 0;
    }
    server.requestAuthentication(BASIC_AUTH, "Kathrein Gateway");
    return false;
  }
  authFails = 0;
  return true;
}

void handleConfigGet() {
  if (!authOk()) return;
  String j;
  j.reserve(400);
  j += '{';
  addStr(j, "mqtt_host", settings::mqttHost());
  addInt(j, "mqtt_port", settings::mqttPort());
  addStr(j, "mqtt_user", settings::mqttUser());
  addBool(j, "mqtt_pass_set", settings::mqttPass().length() > 0);  // das Passwort selbst wird nie ausgegeben
  addStr(j, "wb_host", settings::wbHost());
  addInt(j, "wb_port", settings::wbPort());
  addBool(j, "ha_discovery", settings::haDiscovery());
  addBool(j, "ha_controls", settings::haControls());
  addBool(j, "rfid_block", settings::rfidBlockWhenActive());
  addBool(j, "rfid_enabled", settings::rfidReaderEnabled());
  addBool(j, "admin_pw_is_default", settings::adminPassword() == WEB_ADMIN_PASSWORD);
  closeObj(j);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

void handleConfigPost() {
  if (!authOk()) return;
  settings::Update u;
  u.mqttHost = server.arg("mqtt_host");
  u.mqttHost.trim();
  u.mqttPort = (uint16_t)server.arg("mqtt_port").toInt();
  u.mqttUser = server.arg("mqtt_user");
  u.mqttUser.trim();
  u.mqttPass = server.arg("mqtt_pass");
  u.setMqttPass = u.mqttPass.length() > 0;  // leer = unveraendert lassen
  u.wbHost = server.arg("wb_host");
  u.wbHost.trim();
  u.wbPort = (uint16_t)server.arg("wb_port").toInt();
  u.haDiscovery = server.arg("ha_discovery") == "1";
  u.haControls = server.arg("ha_controls") == "1";
  u.rfidBlockWhenActive = server.arg("rfid_block") == "1";
  u.rfidReaderEnabled = server.arg("rfid_enabled") == "1";
  u.adminPassword = server.arg("admin_pw");
  u.setAdminPassword = u.adminPassword.length() > 0;  // leer = unveraendert lassen

  String err;
  if (settings::save(u, err)) {
    server.send(200, "application/json", "{\"ok\":true}");
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"" + esc(err) + "\"}");
  }
}

void handleReconnect() {
  if (!authOk()) return;
  wallbox::reconnect("Webinterface: Modbus-Verbindung neu aufgebaut");
  server.send(200, "application/json", "{\"ok\":true}");
}

// ---------------------------------------------------------------------------
// Ereignis-Log: letzte Eintraege fuer die Statusseite + Export (CSV/TXT, optional nur Ladungen)
// ---------------------------------------------------------------------------
void handleLogRecent() {
  uint16_t limit = (uint16_t)server.arg("limit").toInt();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", eventlog::recentJson(limit));
}

// Nur die "Ladung gestartet"/"Ladung gestoppt"-Zeilen, fuer die Ladungen-Seite (Sitzungen werden dort
// im Browser aus den Start/Stopp-Paaren gebaut).
void handleChargesRecent() {
  uint16_t limit = (uint16_t)server.arg("limit").toInt();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", eventlog::recentJson(limit, "Ladung "));
}

void handleTagNamesGet() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", tagnames::listJson());
}

// Das Benennen selbst ist eine eigene, angemeldete Aktion (siehe /tags) - nur das Lesen der bereits
// vergebenen Namen (handleTagNamesGet) ist frei, damit die Ladungen-Seite sie anzeigen kann.
void handleTagNamePost() {
  if (!authOk()) return;
  String tag = server.arg("tag");
  tag.trim();
  String name = server.arg("name");
  name.trim();
  if (tag.isEmpty()) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"tag fehlt\"}");
    return;
  }
  tagnames::setName(tag, name);
  server.send(200, "application/json", "{\"ok\":true}");
}

// Liest LOG_PATH zeilenweise und streamt sie (ggf. gefiltert) als Datei-Download - ohne die
// Datei komplett in den RAM zu laden, damit auch ein groesseres Log kein Problem ist.
void handleLogExport() {
  if (!authOk()) return;  // Tag-IDs im Log sind sensibler als der aktuelle Stand auf /api/status
  bool txt = server.arg("format") == "txt";
  bool onlyCharges = server.arg("only") == "charges";

  File f = LittleFS.open(LOG_PATH, "r");
  const char* name = onlyCharges ? (txt ? "ladungen.txt" : "ladungen.csv") : (txt ? "log.txt" : "log.csv");
  server.sendHeader("Content-Disposition", String("attachment; filename=\"") + name + "\"");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, txt ? "text/plain; charset=utf-8" : "text/csv; charset=utf-8", "");
  server.sendContent(txt ? "Zeit\tEreignis\tDetail\r\n" : "Zeit;Ereignis;Detail\r\n");
  if (!f) {
    server.sendContent("");  // Chunked-Antwort sauber beenden
    return;
  }
  while (f.available()) {
    String line = f.readStringUntil('\n');
    if (!line.length()) continue;
    if (onlyCharges && !line.startsWith("Ladung ", line.indexOf(';') + 1)) continue;
    if (txt) line.replace(";", "\t");
    server.sendContent(line + "\r\n");
  }
  f.close();
  server.sendContent("");
}

void handleReboot() {
  if (!authOk()) return;
  server.send(200, "application/json", "{\"ok\":true}");
  sys::requestReboot("web");  // startet kurz nach der Antwort neu
}

// ---------------------------------------------------------------------------
// Firmware-Update per Upload (POST /api/update, multipart, Feld "firmware", Datei = firmware.bin)
// Die Anmeldung wird schon beim ersten Datenblock geprueft: ohne Login wird nichts geschrieben.
// ---------------------------------------------------------------------------
bool updDenied = false;
String updError;

void handleUpdateUpload() {
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    updError = "";
    const String pw = WEB_ADMIN_PASSWORD;
    updDenied = pw.length() == 0 || pw == "CHANGE_ME" || (int32_t)(lockUntil - millis()) > 0 || !server.authenticate("admin", pw.c_str());
    if (updDenied) return;
    Serial.printf("Web-Update: %s\n", up.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) updError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    esp_task_wdt_reset();  // der Upload blockiert die Hauptschleife
    if (!updDenied && updError.length() == 0 && Update.write(up.buf, up.currentSize) != up.currentSize) updError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_END) {
    if (!updDenied && updError.length() == 0 && !Update.end(true)) updError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (!updDenied) Update.abort();
  }
}

void handleUpdateDone() {
  if (!authOk()) return;  // ohne gueltigen Login war nichts geschrieben worden
  if (updError.length() > 0 || Update.hasError()) {
    String e = updError.length() ? updError : String(Update.errorString());
    Serial.printf("Web-Update fehlgeschlagen: %s\n", e.c_str());
    e.replace("\"", "'");
    server.send(500, "application/json", "{\"ok\":false,\"error\":\"" + e + "\"}");
    return;
  }
  Serial.println("Web-Update ok, starte neu");
  server.send(200, "application/json", "{\"ok\":true}");
  sys::requestReboot("Web-Update");
}

void handleConfigReset() {
  if (!authOk()) return;
  settings::resetToDefaults();
  server.send(200, "application/json", "{\"ok\":true}");
}

// ---------------------------------------------------------------------------
// Seiten
// ---------------------------------------------------------------------------
const char CSS[] PROGMEM = R"CSS(
:root{--bg:#f4f5f7;--card:#fff;--fg:#1c1f24;--mute:#6b7280;--line:#e5e7eb;--ok:#15803d;--bad:#b91c1c;--warn:#b45309;--acc:#0f766e}
@media (prefers-color-scheme:dark){:root{--bg:#0f1115;--card:#181b21;--fg:#e8eaed;--mute:#9aa3af;--line:#2a2f38;--ok:#4ade80;--bad:#f87171;--warn:#fbbf24;--acc:#2dd4bf}}
/* Erzwungenes Design (Menue-Umschalter), unabhaengig vom System-Dunkelmodus: hoehere Spezifitaet
   durch das Attribut gewinnt gegen die media-query oben. */
:root[data-theme="light"]{--bg:#f4f5f7;--card:#fff;--fg:#1c1f24;--mute:#6b7280;--line:#e5e7eb;--ok:#15803d;--bad:#b91c1c;--warn:#b45309;--acc:#0f766e}
:root[data-theme="dark"]{--bg:#0f1115;--card:#181b21;--fg:#e8eaed;--mute:#9aa3af;--line:#2a2f38;--ok:#4ade80;--bad:#f87171;--warn:#fbbf24;--acc:#2dd4bf}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.4 system-ui,sans-serif}
main{max-width:760px;margin:0 auto;padding:16px}
h1{font-size:1.2rem;margin:0 0 12px}h2{font-size:.8rem;text-transform:uppercase;letter-spacing:.06em;color:var(--mute);margin:0 0 10px}
.chips{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px}
.chip{padding:4px 10px;border-radius:999px;background:var(--card);border:1px solid var(--line);font-size:.85rem}
.chip.ok{color:var(--ok)}.chip.bad{color:var(--bad)}.chip.warn{color:var(--warn)}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:14px;margin-bottom:12px}
.big{font-size:2.6rem;font-weight:700;line-height:1.1}.state{font-size:1.2rem;font-weight:600;color:var(--acc)}
.grid{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;text-align:center}.grid b{display:block;font-size:1.1rem}
.kv{display:flex;justify-content:space-between;gap:12px;padding:5px 0;border-bottom:1px solid var(--line)}.kv:last-child{border:0}.kv span:first-child{color:var(--mute)}
.mono{font-family:ui-monospace,Consolas,monospace;word-break:break-all}
button{background:var(--acc);color:#fff;border:0;border-radius:8px;padding:8px 14px;font:inherit;cursor:pointer}
button.sec{background:transparent;color:var(--fg);border:1px solid var(--line)}
.row{display:flex;align-items:center;justify-content:space-between;gap:10px}
.uid{font-size:1.4rem;font-weight:700}
small{color:var(--mute)}a{color:var(--acc)}
label{display:block;margin:0 0 10px;font-size:.9rem;color:var(--mute)}
input[type=text],input[type=number],input[type=password]{display:block;width:100%;margin-top:4px;padding:8px 10px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--fg);font:inherit}
label.chk{display:flex;gap:8px;align-items:flex-start;color:var(--fg)}label.chk input{margin-top:4px}
.two{display:grid;grid-template-columns:2fr 1fr;gap:10px}
#msg{min-height:1.4em}#msg.ok{color:var(--ok)}#msg.bad{color:var(--bad)}
.logRow{padding:6px 0;border-bottom:1px solid var(--line);font-size:.92rem}.logRow:last-child{border:0}
.logRow .t{color:var(--mute);font-size:.8rem}.logRow .e{font-weight:600}.logRow .d{color:var(--mute);font-size:.85rem}
.tblwrap{overflow-x:auto;-webkit-overflow-scrolling:touch;margin:0 -14px;padding:0 14px}
table{width:100%;border-collapse:collapse;font-size:.87rem}
th,td{padding:7px 10px;text-align:left;border-bottom:1px solid var(--line);white-space:nowrap}
th{color:var(--mute);font-weight:600;font-size:.75rem;text-transform:uppercase;letter-spacing:.03em}
select{padding:7px 10px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--fg);font:inherit}
.toolbar{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-bottom:12px}
.topbar{display:flex;align-items:center;justify-content:space-between;margin-bottom:14px;gap:10px}
.topbar h1{margin:0}
.menuWrap{position:relative;flex:0 0 auto}
.menuBtn{background:var(--card);border:1px solid var(--line);color:var(--fg);border-radius:8px;padding:8px 14px;font:inherit;cursor:pointer}
.menu{position:absolute;right:0;top:calc(100% + 6px);background:var(--card);border:1px solid var(--line);border-radius:12px;
  box-shadow:0 10px 30px rgba(0,0,0,.18);min-width:220px;padding:6px;display:none;z-index:50}
.menu.open{display:block}
.menu a{display:block;padding:10px 12px;border-radius:8px;color:var(--fg);text-decoration:none;font-size:.95rem}
.menu a:hover{background:var(--bg)}
.menu a.on{color:var(--acc);font-weight:600}
.menu hr{border:0;border-top:1px solid var(--line);margin:6px 2px}
)CSS";

const char PAGE_HEAD[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Kathrein Gateway</title><style>)HTML";

const char PAGE_BODY[] PROGMEM = R"HTML(</style></head><body><main>
<div class="topbar"><h1>Kathrein Gateway</h1>
<div class="menuWrap"><button id="menuBtn" class="menuBtn" type="button">☰ Menü</button>
<nav id="menu" class="menu">
<a href="/" class="on">Status</a>
<a href="/charges">Ladungen</a>
<a href="/log">Log</a>
<a href="/help">Hilfe</a>
<hr>
<a href="/settings">Einstellungen</a>
<a href="/tags">Tags benennen</a>
<a id="wbLink" href="#" target="_blank" rel="noopener">Wallbox-Webseite ↗</a>
<hr>
<a href="#" id="themeToggle">🖥 Design</a>
</nav></div></div>
<div class="chips"><span class="chip" id="cBox">Box</span><span class="chip" id="cMqtt">MQTT</span><span class="chip" id="cWifi">WLAN</span><span class="chip" id="cRdr">RC522</span><span class="chip" id="cAge"></span></div>

<div class="card"><h2>Laden</h2>
<div class="state" id="state">-</div><div class="big" id="power">-</div>
<small id="granted"></small></div>

<div class="card"><h2>RFID</h2>
<div class="row"><div><small>Zuletzt aufgelegt</small><div class="uid mono" id="uid">-</div><small id="uidAge"></small></div>
<button id="copy">Kopieren</button></div>
<div class="kv" style="margin-top:10px"><span>Ergebnis</span><span id="result">-</span></div>
<div class="kv"><span>Aktueller Tag der Box</span><span class="mono" id="tag">-</span></div>
<div class="kv"><span>Erkannte Tags seit Start</span><span id="tcount">-</span></div></div>

<div class="card"><h2>Phasen</h2><div class="grid">
<div><small>L1</small><b id="u1">-</b><span id="i1"></span><br><span id="p1"></span></div>
<div><small>L2</small><b id="u2">-</b><span id="i2"></span><br><span id="p2"></span></div>
<div><small>L3</small><b id="u3">-</b><span id="i3"></span><br><span id="p3"></span></div></div></div>

<div class="card"><h2>Ladevorgang und Zähler</h2>
<div class="kv"><span>Dauer</span><span id="dur">-</span></div>
<div class="kv"><span>Energie (Session)</span><span id="senergy">-</span></div>
<div class="kv"><span>Zählerstand</span><span id="energy">-</span></div>
<div class="kv"><span>Netzfrequenz</span><span id="freq">-</span></div>
<div class="kv"><span>Sollstrom (EMS)</span><span id="ems">-</span></div>
<div class="kv"><span>CP / Relais / Fehler</span><span id="misc">-</span></div>
<div class="kv"><span>Tag-Register (0x0070)</span><span class="mono" id="tagReg">-</span></div>
<div class="kv"><span>Modbus-Abfrage</span><span id="pollTiming">-</span></div></div>

<div class="card"><h2>Gerät</h2>
<div class="kv"><span>Wallbox</span><span id="dev">-</span></div>
<div class="kv"><span>Letzter Befehl</span><span id="cmd">-</span></div>
<div class="kv"><span>Watchdog</span><span id="wd">-</span></div>
<div class="row" style="margin-top:10px"><small>Verbindung zur Box hängt?</small><button id="reconnect" class="sec">Box neu verbinden</button></div>
<div class="kv"><span>Gateway</span><span id="gw">-</span></div></div>
</main>
<script>
const $=id=>document.getElementById(id);
$('menuBtn').onclick=()=>$('menu').classList.toggle('open');
document.addEventListener('click',e=>{if(!e.target.closest('.menuWrap'))$('menu').classList.remove('open')});
const THEMES=['','light','dark'],THEME_LBL={'':'🖥 Design: System','light':'☀ Design: Hell','dark':'🌙 Design: Dunkel'};
function applyTheme(t){if(t)document.documentElement.setAttribute('data-theme',t);else document.documentElement.removeAttribute('data-theme');$('themeToggle').textContent=THEME_LBL[t]}
let theme=localStorage.getItem('theme')||'';applyTheme(theme);
$('themeToggle').onclick=e=>{e.preventDefault();theme=THEMES[(THEMES.indexOf(theme)+1)%3];localStorage.setItem('theme',theme);applyTheme(theme)};
const ST={0:'Bereit',1:'Fahrzeug verbunden',2:'Wartet auf Freigabe',3:'Freigabe bestätigt',4:'Lädt',5:'Pausiert',6:'Abgeschlossen',7:'RFID-Anlernen',65535:'Fehler'};
const n=(v,d,u)=>v===null||v===undefined?'-':Number(v).toFixed(d)+(u?' '+u:'');
const t=s=>{s=Math.round(s);const h=Math.floor(s/3600),m=Math.floor(s%3600/60);return (h?h+' h ':'')+m+' min '+(s%60)+' s'};
const age=s=>s<0?'':'vor '+(s<120?s+' s':Math.round(s/60)+' min');
function chip(id,txt,cls){const e=$(id);e.textContent=txt;e.className='chip '+cls}
async function tick(){
 try{
  const r=await fetch('/api/status',{cache:'no-store'});const d=await r.json();
  chip('cBox',d.modbus?'Box verbunden':'Box getrennt',d.modbus?'ok':'bad');
  chip('cMqtt',d.mqtt?'MQTT verbunden':'MQTT getrennt',d.mqtt?'ok':'bad');
  chip('cWifi','WLAN '+d.wifi_rssi+' dBm',d.wifi_rssi>-75?'ok':'warn');
  chip('cRdr',!d.reader_enabled?'RC522 deaktiviert':d.reader_ok?('RC522 ok'+(d.reader_resets?' ('+d.reader_resets+' Resets)':'')):('RC522 Fehler: '+(d.reader_error||'?')),!d.reader_enabled?'warn':d.reader_ok?'ok':'bad');
  {const fresh=d.data_age_s>=0&&d.data_age_s<5;chip('cAge','● '+(d.data_age_s<0?'keine Daten von der Box':fresh?'Daten aktuell (<5 s)':'Daten veraltet ('+age(d.data_age_s)+')'),fresh?'ok':'bad')}
  $('state').textContent=ST[d.state]||(d.state<0?'-':'Status '+d.state);
  $('power').textContent=d.power_w===null?'-':(Math.abs(d.power_w)>=1000?(d.power_w/1000).toFixed(2)+' kW':Math.round(d.power_w)+' W');
  $('granted').textContent=d.granted_ma?('freigegeben: '+(d.granted_ma/1000).toFixed(0)+' A / '+d.granted_w+' W'):'';
  $('uid').textContent=d.last_uid||'-';$('uidAge').textContent=d.last_uid?age(d.last_uid_age_s):'noch kein Tag erkannt';
  $('result').textContent=d.rfid_result?({accepted:'akzeptiert',denied:'abgelehnt',already_active:'Box war schon freigegeben (nicht eindeutig)'}[d.rfid_result]||d.rfid_result)+' ('+age(d.rfid_result_age_s)+')':'-';
  $('tag').textContent=d.tag_current?d.tag_current+({gateway:' (vom Gateway, Box hat noch keinen Eintrag)',gateway_unverified:' (zuletzt aufgelegt, Box war schon freigegeben: nicht bestätigt)'}[d.tag_source]||''):'-';$('tcount').textContent=d.tag_count;
  for(const k of ['1','2','3']){$('u'+k).textContent=n(d['u'+k],0,'V');$('i'+k).textContent=n(d['i'+k],1,'A');$('p'+k).textContent=n(d['p'+k],0,'W')}
  $('dur').textContent=t(d.session_s);$('senergy').textContent=n(d.session_wh/1000,2,'kWh');
  $('energy').textContent=n(d.energy_kwh,1,'kWh');$('freq').textContent=n(d.freq_hz,2,'Hz');
  $('ems').textContent=(d.ems_control===32768?'EMS an, ':'EMS aus, ')+(d.ems_current_ma/1000).toFixed(1)+' A';
  $('misc').textContent='CP '+('ABCDEF'[d.cp]||'?')+' / 0x'+d.relais.toString(16)+' / 0x'+d.error.toString(16);
  $('tagReg').textContent=d.tag_raw?(d.tag_raw+' (aus 0x0070)'):(d.tag_current?(d.tag_current+(d.tag_source==='gateway'?' (0x0070 noch leer, vom Gateway freigegeben)':' (0x0070 noch leer, aufgelegt, nicht bestätigt)')):'- (0x0070 leer)');
  $('pollTiming').textContent=(d.data_age_s<0?'noch keine Daten':'zuletzt '+age(d.data_age_s))+' · nächster Versuch in '+d.next_poll_s.toFixed(1)+' s';
  $('dev').textContent=(d.dev_type||'-')+' '+(d.dev_serial||'');$('cmd').textContent=d.last_cmd||'-';
  $('wd').textContent=d.wd_actions?d.wd_actions+' Eingriff(e), zuletzt: '+d.wd_last:(d.modbus_down_s>0?'Modbus seit '+d.modbus_down_s+' s aus':'keine Eingriffe');
  $('gw').textContent=d.ip+', läuft '+t(d.uptime_s);
  $('wbLink').href='https://'+d.wb_host;$('wbLink').title='https://'+d.wb_host;
 }catch(e){chip('cBox','Gateway nicht erreichbar','bad')}
}
$('copy').onclick=()=>{const v=$('uid').textContent;if(v==='-')return;
 if(navigator.clipboard&&window.isSecureContext)navigator.clipboard.writeText(v);
 else{const a=document.createElement('textarea');a.value=v;document.body.appendChild(a);a.select();document.execCommand('copy');a.remove()}
 $('copy').textContent='Kopiert';setTimeout(()=>$('copy').textContent='Kopieren',1200)};
$('reconnect').onclick=async()=>{
 const b=$('reconnect');b.disabled=true;b.textContent='Verbinde ...';
 try{
  const r=await fetch('/api/reconnect',{method:'POST'});if(!r.ok)throw new Error('HTTP '+r.status);
  b.textContent='Warte auf Box ...';
  for(let i=0;i<10;i++){await new Promise(x=>setTimeout(x,1500));const d=await(await fetch('/api/status',{cache:'no-store'})).json();if(d.modbus){b.textContent='Box verbunden';break}}
 }catch(e){b.textContent='Fehlgeschlagen ('+e.message+')'}
 setTimeout(()=>{b.textContent='Box neu verbinden';b.disabled=false},2500)};
tick();setInterval(tick,2000);
</script></body></html>)HTML";

// ---------------------------------------------------------------------------
// Seite "Log": alle Ereignisse, mit Typ-/Textfilter und Export der aktuell sichtbaren Zeilen
// ---------------------------------------------------------------------------
const char LOG_HEAD[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Log - Kathrein Gateway</title><style>)HTML";

const char LOG_BODY[] PROGMEM = R"HTML(</style></head><body><main>
<div class="topbar"><h1>Log</h1>
<div class="menuWrap"><button id="menuBtn" class="menuBtn" type="button">☰ Menü</button>
<nav id="menu" class="menu">
<a href="/">Status</a>
<a href="/charges">Ladungen</a>
<a href="/log" class="on">Log</a>
<a href="/help">Hilfe</a>
<hr>
<a href="/settings">Einstellungen</a>
<a href="/tags">Tags benennen</a>
<a id="wbLink" href="#" target="_blank" rel="noopener">Wallbox-Webseite ↗</a>
<hr>
<a href="#" id="themeToggle">🖥 Design</a>
</nav></div></div>

<div class="card">
<div class="toolbar">
<select id="fType"><option value="">Alle Ereignisse</option></select>
<input type="text" id="fSearch" placeholder="Suche im Detail ..." style="display:inline-block;width:auto;flex:1;min-width:140px">
<button id="refresh" class="sec">Aktualisieren</button>
</div>
<div class="tblwrap"><table><thead><tr><th>Zeit</th><th>Ereignis</th><th>Detail</th></tr></thead><tbody id="rows"></tbody></table></div>
<p id="empty"><small>Lade ...</small></p>
<div class="toolbar" style="margin-top:12px">
<button id="exportCsv" class="sec">Aktuelle Ansicht als CSV</button>
<a href="/api/log/export?format=csv">Gesamtes Log als CSV (Login nötig)</a>
</div>
</div>
</main>
<script>
const $=id=>document.getElementById(id);
$('menuBtn').onclick=()=>$('menu').classList.toggle('open');
document.addEventListener('click',e=>{if(!e.target.closest('.menuWrap'))$('menu').classList.remove('open')});
const THEMES=['','light','dark'],THEME_LBL={'':'🖥 Design: System','light':'☀ Design: Hell','dark':'🌙 Design: Dunkel'};
function applyTheme(t){if(t)document.documentElement.setAttribute('data-theme',t);else document.documentElement.removeAttribute('data-theme');$('themeToggle').textContent=THEME_LBL[t]}
let theme=localStorage.getItem('theme')||'';applyTheme(theme);
$('themeToggle').onclick=e=>{e.preventDefault();theme=THEMES[(THEMES.indexOf(theme)+1)%3];localStorage.setItem('theme',theme);applyTheme(theme)};
fetch('/api/status',{cache:'no-store'}).then(r=>r.json()).then(d=>{const w=$('wbLink');w.href='https://'+d.wb_host;w.title=w.href}).catch(()=>{});
const esc=s=>String(s).replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]));
const csvCell=s=>{s=String(s==null?'':s);return /[;"\n]/.test(s)?'"'+s.replace(/"/g,'""')+'"':s};
let all=[];
function render(){
 const t=$('fType').value, q=$('fSearch').value.trim().toLowerCase();
 const rows=all.filter(r=>(!t||r.e===t)&&(!q||r.d.toLowerCase().includes(q)||r.e.toLowerCase().includes(q)));
 $('rows').innerHTML=rows.map(r=>'<tr><td>'+esc(r.t)+'</td><td>'+esc(r.e)+'</td><td>'+esc(r.d)+'</td></tr>').join('');
 $('empty').style.display=rows.length?'none':'block';
 return rows;
}
async function load(){
 $('empty').textContent='Lade ...';$('empty').style.display='block';
 try{
  all=await(await fetch('/api/log?limit=300',{cache:'no-store'})).json();
  const types=[...new Set(all.map(r=>r.e))];
  $('fType').innerHTML='<option value="">Alle Ereignisse</option>'+types.map(t=>'<option value="'+esc(t)+'">'+esc(t)+'</option>').join('');
  const rows=render();
  if(!rows.length)$('empty').textContent='Noch keine Einträge.';
 }catch(e){$('empty').textContent='Log nicht ladbar: '+e.message;$('empty').style.display='block'}
}
$('fType').onchange=render;$('fSearch').oninput=render;$('refresh').onclick=load;
$('exportCsv').onclick=()=>{
 const rows=render();
 let csv='Zeit;Ereignis;Detail\r\n'+rows.map(r=>[csvCell(r.t),csvCell(r.e),csvCell(r.d)].join(';')).join('\r\n');
 const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='log.csv';a.click();
};
load();
</script></body></html>)HTML";

// ---------------------------------------------------------------------------
// Seite "Ladungen": Start/Stopp-Ereignisse zu Sitzungen gepaart, Tag-Filter, Tags benennen, Export
// ---------------------------------------------------------------------------
const char CHG_HEAD[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Ladungen - Kathrein Gateway</title><style>)HTML";

const char CHG_BODY[] PROGMEM = R"HTML(</style></head><body><main>
<div class="topbar"><h1>Ladungen</h1>
<div class="menuWrap"><button id="menuBtn" class="menuBtn" type="button">☰ Menü</button>
<nav id="menu" class="menu">
<a href="/">Status</a>
<a href="/charges" class="on">Ladungen</a>
<a href="/log">Log</a>
<a href="/help">Hilfe</a>
<hr>
<a href="/settings">Einstellungen</a>
<a href="/tags">Tags benennen</a>
<a id="wbLink" href="#" target="_blank" rel="noopener">Wallbox-Webseite ↗</a>
<hr>
<a href="#" id="themeToggle">🖥 Design</a>
</nav></div></div>

<div class="card">
<div class="toolbar">
<select id="fTag"><option value="">Alle Tags</option></select>
<button id="refresh" class="sec">Aktualisieren</button>
</div>
<div class="tblwrap"><table><thead><tr><th>Tag</th><th>Start</th><th>Stopp</th><th>Dauer</th><th>Zähler Start</th><th>Zähler Stopp</th><th>Verbrauch</th></tr></thead><tbody id="rows"></tbody></table></div>
<p id="empty"><small>Lade ...</small></p>
<div class="toolbar" style="margin-top:12px">
<button id="exportCsv" class="sec">Aktuelle Ansicht als CSV</button>
<a href="/api/log/export?format=csv&amp;only=charges">Rohes Ladungs-Log als CSV (Login nötig)</a>
<a href="/tags">Tags benennen →</a>
</div>
</div>
</main>
<script>
const $=id=>document.getElementById(id);
$('menuBtn').onclick=()=>$('menu').classList.toggle('open');
document.addEventListener('click',e=>{if(!e.target.closest('.menuWrap'))$('menu').classList.remove('open')});
const THEMES=['','light','dark'],THEME_LBL={'':'🖥 Design: System','light':'☀ Design: Hell','dark':'🌙 Design: Dunkel'};
function applyTheme(t){if(t)document.documentElement.setAttribute('data-theme',t);else document.documentElement.removeAttribute('data-theme');$('themeToggle').textContent=THEME_LBL[t]}
let theme=localStorage.getItem('theme')||'';applyTheme(theme);
$('themeToggle').onclick=e=>{e.preventDefault();theme=THEMES[(THEMES.indexOf(theme)+1)%3];localStorage.setItem('theme',theme);applyTheme(theme)};
fetch('/api/status',{cache:'no-store'}).then(r=>r.json()).then(d=>{const w=$('wbLink');w.href='https://'+d.wb_host;w.title=w.href}).catch(()=>{});
const esc=s=>String(s).replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]));
const csvCell=s=>{s=String(s==null?'':s);return /[;"\n]/.test(s)?'"'+s.replace(/"/g,'""')+'"':s};
let names={}, sessions=[];
function parseDetail(d){
 const m={};(d||'').split(',').forEach(p=>{p=p.trim();const i=p.indexOf('=');if(i>0)m[p.slice(0,i)]=p.slice(i+1)});
 return m;
}
function fmtDur(startT,stopT){
 if(startT==='uptime'||stopT==='uptime')return '–';
 const s=(new Date(stopT.replace(' ','T'))-new Date(startT.replace(' ','T')))/1000;
 if(!(s>=0))return '–';
 const h=Math.floor(s/3600),mi=Math.floor((s%3600)/60);
 return (h?h+' h ':'')+mi+' min';
}
function tagLabel(tag){ return names[tag]?names[tag]+' ('+tag+')':tag; }
// Die rohen "Ladung gestartet"/"Ladung gestoppt"-Zeilen (neueste zuerst) zu Sitzungen paaren:
// in dieser Reihenfolge kommt ein "gestoppt" immer vor dem dazugehoerigen (aelteren) "gestartet".
function buildSessions(raw){
 const out=[];let pendingStop=null;
 for(const r of raw){
  if(r.e==='Ladung gestoppt'){ pendingStop=r; }
  else if(r.e==='Ladung gestartet'){
   const ds=parseDetail(r.d), de=pendingStop?parseDetail(pendingStop.d):null;
   out.push({
    tag:ds.Tag||'?',
    start:r.t, stop:pendingStop?pendingStop.t:null,
    kwhStart:parseFloat(ds.Zaehlerstand), kwhStop:de?parseFloat(de.Zaehlerstand):null,
   });
   pendingStop=null;
  }
 }
 return out;
}
function render(){
 const tag=$('fTag').value;
 const rows=sessions.filter(s=>!tag||s.tag===tag);
 $('rows').innerHTML=rows.map(s=>{
  const used=(s.kwhStop!=null&&!isNaN(s.kwhStop)&&!isNaN(s.kwhStart))?(s.kwhStop-s.kwhStart).toFixed(2)+' kWh':'–';
  return '<tr><td>'+esc(tagLabel(s.tag))+'</td>'+
   '<td>'+esc(s.start)+'</td><td>'+esc(s.stop||'läuft noch')+'</td>'+
   '<td>'+esc(s.stop?fmtDur(s.start,s.stop):'–')+'</td>'+
   '<td>'+(isNaN(s.kwhStart)?'–':s.kwhStart.toFixed(2)+' kWh')+'</td>'+
   '<td>'+(s.kwhStop==null||isNaN(s.kwhStop)?'–':s.kwhStop.toFixed(2)+' kWh')+'</td>'+
   '<td>'+used+'</td></tr>';
 }).join('');
 $('empty').style.display=rows.length?'none':'block';
 return rows;
}
function fillTagFilter(){
 const tags=[...new Set(sessions.map(s=>s.tag))];
 const prev=$('fTag').value;
 $('fTag').innerHTML='<option value="">Alle Tags</option>'+tags.map(t=>'<option value="'+esc(t)+'">'+esc(tagLabel(t))+'</option>').join('');
 $('fTag').value=prev;
}
async function load(){
 $('empty').textContent='Lade ...';$('empty').style.display='block';
 try{
  const [raw,nameList]=await Promise.all([
   fetch('/api/charges?limit=300',{cache:'no-store'}).then(r=>r.json()),
   fetch('/api/tagnames',{cache:'no-store'}).then(r=>r.json()),
  ]);
  names={};for(const n of nameList)names[n.tag]=n.name;
  sessions=buildSessions(raw);
  fillTagFilter();
  const rows=render();
  if(!rows.length)$('empty').textContent='Noch keine Ladungen aufgezeichnet.';
 }catch(e){$('empty').textContent='Ladungen nicht ladbar: '+e.message;$('empty').style.display='block'}
}
$('fTag').onchange=render;$('refresh').onclick=load;
$('exportCsv').onclick=()=>{
 const tag=$('fTag').value;
 const rows=sessions.filter(s=>!tag||s.tag===tag);
 let csv='Tag;Start;Stopp;Dauer;Zaehlerstand Start (kWh);Zaehlerstand Stopp (kWh);Verbrauch (kWh)\r\n';
 csv+=rows.map(s=>{
  const used=(s.kwhStop!=null&&!isNaN(s.kwhStop)&&!isNaN(s.kwhStart))?(s.kwhStop-s.kwhStart).toFixed(3):'';
  return [csvCell(tagLabel(s.tag)),csvCell(s.start),csvCell(s.stop||'laeuft noch'),csvCell(s.stop?fmtDur(s.start,s.stop):''),
   csvCell(isNaN(s.kwhStart)?'':s.kwhStart.toFixed(3)),csvCell(s.kwhStop==null||isNaN(s.kwhStop)?'':s.kwhStop.toFixed(3)),csvCell(used)].join(';');
 }).join('\r\n');
 const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([csv],{type:'text/csv'}));a.download='ladungen.csv';a.click();
};
load();
</script></body></html>)HTML";

// ---------------------------------------------------------------------------
// Seite "Tags benennen": angemeldet (wie /settings). Zeigt alle bereits vergebenen Namen sowie
// alle aus den Ladungen bekannten, noch unbenannten Tags, plus manuelles Eintragen neuer Tag-IDs.
// ---------------------------------------------------------------------------
const char TAG_HEAD[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Tags benennen - Kathrein Gateway</title><style>)HTML";

const char TAG_BODY[] PROGMEM = R"HTML(</style></head><body><main>
<div class="topbar"><h1>Tags benennen</h1>
<div class="menuWrap"><button id="menuBtn" class="menuBtn" type="button">☰ Menü</button>
<nav id="menu" class="menu">
<a href="/">Status</a>
<a href="/charges">Ladungen</a>
<a href="/log">Log</a>
<a href="/help">Hilfe</a>
<hr>
<a href="/settings">Einstellungen</a>
<a href="/tags" class="on">Tags benennen</a>
<a id="wbLink" href="#" target="_blank" rel="noopener">Wallbox-Webseite ↗</a>
<hr>
<a href="#" id="themeToggle">🖥 Design</a>
</nav></div></div>

<div class="card">
<small>Vergib lesbare Namen für RFID-Tags (z. B. „Auto Christian"). Wirkt nur auf die Anzeige in der App/Weboberfläche, nicht auf Modbus oder MQTT. Umbenennen: Namen ändern und speichern. Löschen entfernt den Namen; Tags aus dem Ladungs-Log bleiben dann unbenannt in der Liste.</small>
<div class="tblwrap" style="margin-top:10px"><table><thead><tr><th>Tag</th><th>Name</th><th></th></tr></thead><tbody id="rows"></tbody></table></div>
<p id="empty"><small>Lade ...</small></p>
</div>

<div class="card"><h2>Neuen Tag manuell eintragen</h2>
<div class="toolbar">
<input type="text" id="newTag" placeholder="Tag-ID" style="display:inline-block;width:auto;flex:1;min-width:120px">
<input type="text" id="newName" placeholder="Name" style="display:inline-block;width:auto;flex:1;min-width:120px">
<button id="addBtn">Hinzufügen</button>
</div>
<div id="msg"></div>
</div>
</main>
<script>
const $=id=>document.getElementById(id);
$('menuBtn').onclick=()=>$('menu').classList.toggle('open');
document.addEventListener('click',e=>{if(!e.target.closest('.menuWrap'))$('menu').classList.remove('open')});
const THEMES=['','light','dark'],THEME_LBL={'':'🖥 Design: System','light':'☀ Design: Hell','dark':'🌙 Design: Dunkel'};
function applyTheme(t){if(t)document.documentElement.setAttribute('data-theme',t);else document.documentElement.removeAttribute('data-theme');$('themeToggle').textContent=THEME_LBL[t]}
let theme=localStorage.getItem('theme')||'';applyTheme(theme);
$('themeToggle').onclick=e=>{e.preventDefault();theme=THEMES[(THEMES.indexOf(theme)+1)%3];localStorage.setItem('theme',theme);applyTheme(theme)};
fetch('/api/status',{cache:'no-store'}).then(r=>r.json()).then(d=>{const w=$('wbLink');w.href='https://'+d.wb_host;w.title=w.href}).catch(()=>{});
const esc=s=>String(s).replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]));
function parseDetail(d){
 const m={};(d||'').split(',').forEach(p=>{p=p.trim();const i=p.indexOf('=');if(i>0)m[p.slice(0,i)]=p.slice(i+1)});
 return m;
}
async function save(tag,val,btn){
 btn.disabled=true;btn.textContent='...';
 try{
  const r=await fetch('/api/tagname',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},
   body:'tag='+encodeURIComponent(tag)+'&name='+encodeURIComponent(val.trim())});
  if(!r.ok)throw new Error('HTTP '+r.status);
  btn.textContent='Gespeichert';setTimeout(load,1200);
 }catch(e){btn.textContent='Fehler';setTimeout(()=>{btn.textContent='Speichern';btn.disabled=false},1500)}
}
async function load(){
 $('empty').textContent='Lade ...';$('empty').style.display='block';
 try{
  const [charges,nameList]=await Promise.all([
   fetch('/api/charges?limit=300',{cache:'no-store'}).then(r=>r.json()),
   fetch('/api/tagnames',{cache:'no-store'}).then(r=>r.json()),
  ]);
  const names={};for(const n of nameList)names[n.tag]=n.name;
  const tags=new Set(Object.keys(names));
  for(const c of charges){const t=parseDetail(c.d).Tag;if(t)tags.add(t)}
  const list=[...tags].sort();
  $('rows').innerHTML=list.map(t=>'<tr><td class="mono">'+esc(t)+'</td>'+
   '<td><input type="text" style="display:inline-block;width:auto" data-tag="'+esc(t)+'" value="'+esc(names[t]||'')+'" placeholder="noch kein Name"></td>'+
   '<td><button class="sec" data-tag="'+esc(t)+'">Speichern</button>'+
   (names[t]?' <button class="sec del" data-tag="'+esc(t)+'">Löschen</button>':'')+'</td></tr>').join('');
  $('empty').style.display=list.length?'none':'block';
  if(!list.length)$('empty').textContent='Noch keine Tags bekannt (erst nach dem ersten Scan/Ladevorgang).';
  for(const btn of $('rows').querySelectorAll('button.del')){
   // Name leer speichern = Eintrag loeschen (tagnames::setName); Tags aus dem Ladungs-Log bleiben als unbenannt stehen
   btn.onclick=async()=>{
    const tag=btn.dataset.tag;
    if(!confirm('Namen „'+names[tag]+'" für Tag '+tag+' löschen?'))return;
    btn.disabled=true;
    try{
     const r=await fetch('/api/tagname',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},
      body:'tag='+encodeURIComponent(tag)+'&name='});
     if(!r.ok)throw new Error('HTTP '+r.status);
     load();
    }catch(e){btn.textContent='Fehler';btn.disabled=false}
   };
  }
  for(const btn of $('rows').querySelectorAll('button:not(.del)')){
   btn.onclick=()=>{const tag=btn.dataset.tag;const input=$('rows').querySelector('input[data-tag="'+CSS.escape(tag)+'"]');save(tag,input.value,btn)};
  }
 }catch(e){$('empty').textContent='Tags nicht ladbar: '+e.message;$('empty').style.display='block'}
}
$('addBtn').onclick=async()=>{
 const tag=$('newTag').value.trim(), name=$('newName').value.trim();
 if(!tag){$('msg').textContent='Bitte eine Tag-ID eingeben.';return}
 $('addBtn').disabled=true;
 try{
  const r=await fetch('/api/tagname',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},
   body:'tag='+encodeURIComponent(tag)+'&name='+encodeURIComponent(name)});
  if(!r.ok)throw new Error('HTTP '+r.status);
  $('newTag').value='';$('newName').value='';$('msg').textContent='Gespeichert.';$('msg').className='ok';
  load();
 }catch(e){$('msg').textContent='Fehler: '+e.message;$('msg').className='bad'}
 $('addBtn').disabled=false;
};
load();
</script></body></html>)HTML";

// ---------------------------------------------------------------------------
// Seite "Hilfe": kurze, allgemeinverstaendliche Erklaerung fuer alle, die nicht am Code sitzen.
// Rein statisch (kein API-Aufruf noetig ausser Menue/Design), daher ohne Login.
// ---------------------------------------------------------------------------
const char HELP_HEAD[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hilfe - Kathrein Gateway</title><style>)HTML";

const char HELP_BODY[] PROGMEM = R"HTML(</style></head><body><main>
<div class="topbar"><h1>Hilfe</h1>
<div class="menuWrap"><button id="menuBtn" class="menuBtn" type="button">☰ Menü</button>
<nav id="menu" class="menu">
<a href="/">Status</a>
<a href="/charges">Ladungen</a>
<a href="/log">Log</a>
<a href="/help" class="on">Hilfe</a>
<hr>
<a href="/settings">Einstellungen</a>
<a href="/tags">Tags benennen</a>
<a id="wbLink" href="#" target="_blank" rel="noopener">Wallbox-Webseite ↗</a>
<hr>
<a href="#" id="themeToggle">🖥 Design</a>
</nav></div></div>

<div class="card"><h2>Worum geht's?</h2>
<p>Dieses Gerät (das „Gateway") steht zwischen der Kathrein-Wallbox und deinem Heimnetz. Es liest die
Wallbox per Modbus aus, zeigt die Werte hier auf dieser Webseite und in der Android-App, und ersetzt
den defekten RFID-Leser der Box durch einen eigenen am Gateway.</p></div>

<div class="card"><h2>Status</h2>
<p>Die Punkte oben (<b>MQTT</b>, <b>Daten aktuell</b>, <b>Gateway</b>, <b>Wallbox</b>, <b>Leser</b>) zeigen
auf einen Blick, ob alles verbunden ist. Grün/farbig = in Ordnung, grau = unbekannt, rot = Problem.</p>
<p>Darunter der große Block zeigt, was die Box gerade macht (<i>Bereit, Fahrzeug verbunden, Wartet auf
Freigabe, Freigabe bestätigt, Lädt, Pausiert, Abgeschlossen</i>) sowie Leistung und freigegebenen Strom.</p>
<p>Einen Tag an den Leser am Gateway halten, startet (oder je nach Einstellung stoppt) das Laden - das
Ergebnis erscheint unter „RFID".</p></div>

<div class="card"><h2>Ladungen</h2>
<p>Zeigt vergangene Ladevorgänge als Tabelle: wann gestartet/gestoppt, mit welchem Tag, Zählerstand davor
und danach, Verbrauch. Lässt sich nach Tag filtern und als CSV exportieren (genau die gerade sichtbaren
Zeilen). Tags lassen sich unter „Tags benennen" mit einem Namen versehen, der hier dann statt der
Tag-ID angezeigt wird.</p></div>

<div class="card"><h2>Log</h2>
<p>Protokolliert alle Ereignisse (Tag akzeptiert/abgelehnt, Login, Fahrzeug an-/abgesteckt, Ladung
gestartet/gestoppt) mit Zeitstempel. Übersteht einen Neustart. Lässt sich filtern und exportieren.</p></div>

<div class="card"><h2>Einstellungen &amp; Tags benennen</h2>
<p>Beides verlangt eine Anmeldung (Benutzer <b>admin</b>). In den Einstellungen: MQTT-Broker, Adresse der
Wallbox, Home-Assistant-Integration, RFID-Optionen (inkl. „Leser am Gateway aktiv" - ausschalten, wenn der
interne Leser der Box wieder geht), Firmware-Update und das Admin-Passwort selbst ändern.
Unter „Tags benennen" bekommen RFID-Tags lesbare Namen.</p></div>

<div class="card"><h2>Häufige Probleme</h2>
<p><b>„MQTT getrennt"</b>: Der Broker ist nicht erreichbar oder falsch eingetragen - unter Einstellungen
prüfen. <b>„Box getrennt"</b>: Die Wallbox antwortet gerade nicht per Modbus (Netzwerk, IP, oder sie
erlaubt nur eine Verbindung gleichzeitig). <b>„RC522 Fehler"</b>: Der RFID-Leser am Gateway hängt - das
Gateway versucht selbst, ihn zurückzusetzen, und startet notfalls neu. <b>Admin-Passwort vergessen</b>:
ohne aktuelle Anmeldung lässt es sich nicht zurücksetzen - dann hilft nur ein neues Firmware-Update mit
einem bekannten Passwort in <code>secrets.h</code>.</p></div>

<div class="card"><h2>Design</h2>
<p>Über „🖥 Design" im Menü lässt sich zwischen System, Hell und Dunkel umschalten (wird im Browser
gemerkt).</p></div>
</main>
<script>
const $=id=>document.getElementById(id);
$('menuBtn').onclick=()=>$('menu').classList.toggle('open');
document.addEventListener('click',e=>{if(!e.target.closest('.menuWrap'))$('menu').classList.remove('open')});
const THEMES=['','light','dark'],THEME_LBL={'':'🖥 Design: System','light':'☀ Design: Hell','dark':'🌙 Design: Dunkel'};
function applyTheme(t){if(t)document.documentElement.setAttribute('data-theme',t);else document.documentElement.removeAttribute('data-theme');$('themeToggle').textContent=THEME_LBL[t]}
let theme=localStorage.getItem('theme')||'';applyTheme(theme);
$('themeToggle').onclick=e=>{e.preventDefault();theme=THEMES[(THEMES.indexOf(theme)+1)%3];localStorage.setItem('theme',theme);applyTheme(theme)};
fetch('/api/status',{cache:'no-store'}).then(r=>r.json()).then(d=>{const w=$('wbLink');w.href='https://'+d.wb_host;w.title=w.href}).catch(()=>{});
</script></body></html>)HTML";

const char SET_HEAD[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Einstellungen - Kathrein Gateway</title><style>)HTML";

const char SET_BODY[] PROGMEM = R"HTML(</style></head><body><main>
<div class="topbar"><h1>Einstellungen</h1>
<div class="menuWrap"><button id="menuBtn" class="menuBtn" type="button">☰ Menü</button>
<nav id="menu" class="menu">
<a href="/">Status</a>
<a href="/charges">Ladungen</a>
<a href="/log">Log</a>
<a href="/help">Hilfe</a>
<hr>
<a href="/settings" class="on">Einstellungen</a>
<a href="/tags">Tags benennen</a>
<a id="wbLink" href="#" target="_blank" rel="noopener">Wallbox-Webseite ↗</a>
<hr>
<a href="#" id="themeToggle">🖥 Design</a>
</nav></div></div>
<form id="f" autocomplete="off">
<div class="card"><h2>MQTT-Broker</h2>
<div class="two"><label>Server (Name oder IP)<input type="text" id="mqtt_host" required></label>
<label>Port<input type="number" id="mqtt_port" min="1" max="65535" required></label></div>
<label>Benutzer (leer = ohne Anmeldung)<input type="text" id="mqtt_user" autocomplete="off"></label>
<label>Passwort<input type="password" id="mqtt_pass" autocomplete="new-password"></label>
<small>Ein leeres Passwortfeld lässt das gespeicherte Passwort unverändert. Ohne Benutzer wird das Passwort gelöscht.</small></div>

<div class="card"><h2>Wallbox (Modbus TCP)</h2>
<div class="two"><label>Adresse (Name oder IP)<input type="text" id="wb_host" required></label>
<label>Port<input type="number" id="wb_port" min="1" max="65535" required></label></div></div>

<div class="card"><h2>Home Assistant</h2>
<label class="chk"><input type="checkbox" id="ha_discovery"><span>Gerät und Entitäten automatisch anlegen (MQTT-Discovery)</span></label>
<label class="chk"><input type="checkbox" id="ha_controls"><span>Schalter &quot;Laden freigegeben&quot; und Sollstrom in Home Assistant anbieten (kann mit evcc kollidieren)</span></label></div>

<div class="card"><h2>RFID-Leser</h2>
<label class="chk"><input type="checkbox" id="rfid_enabled"><span>Leser (RC522) am Gateway aktiv</span></label>
<small style="display:block;margin:-6px 0 10px 28px">Ausschalten, wenn z. B. der interne Leser der Box wieder funktioniert (neues PCB) und der Leser am Gateway nicht mehr gebraucht wird. Deaktiviert: keine SPI-Zugriffe, keine Tags werden mehr gemeldet.</small>
<label class="chk"><input type="checkbox" id="rfid_block"><span>Keine neuen Tags an die Box senden, solange sie bereits freigegeben ist (Status &quot;Freigabe bestätigt&quot;, LEDs weiß, 60 s)</span></label></div>

<div class="card"><h2>Zugang</h2>
<label>Admin-Passwort (Benutzer <b>admin</b>)<input type="password" id="admin_pw" autocomplete="new-password" minlength="4"></label>
<small>Leer lassen, um das aktuelle Passwort zu behalten. Mindestens 4 Zeichen.</small>
<p id="pwDefaultHint" style="display:none"><small>⚠ Noch das Standardpasswort aus secrets.h aktiv – bitte ändern.</small></p></div>

<p><button type="submit">Speichern</button> <button type="button" class="sec" id="reset">Auf Werte aus secrets.h zurücksetzen</button></p>
<p id="msg"></p>
<div class="card"><h2>Wartung</h2>
<button type="button" class="sec" id="reboot">Gateway neu starten</button>
<h2 style="margin-top:18px">Firmware-Update</h2>
<input type="file" id="fw" accept=".bin"> <button type="button" class="sec" id="upd">Hochladen</button>
<progress id="prog" value="0" max="100" style="width:100%;display:none;margin-top:8px"></progress>
<small style="display:block;margin-top:8px">Datei <b>firmware.bin</b> aus dem Build (.pio/build/esp32dev). Nach dem Upload startet der ESP32 neu.</small>
<small style="display:block;margin-top:8px">Startet nur den ESP32 neu, nicht die Wallbox. Das dauert etwa 10 Sekunden, Box- und MQTT-Verbindung sind dabei kurz unterbrochen.</small></div>
<small>Änderungen gelten sofort, ein Neustart ist nicht nötig. Diese Seite ist per HTTP Basic (Benutzer <b>admin</b>) geschützt, die Übertragung im WLAN ist aber unverschlüsselt.</small>
</form>
</main>
<script>
const $=id=>document.getElementById(id);
$('menuBtn').onclick=()=>$('menu').classList.toggle('open');
document.addEventListener('click',e=>{if(!e.target.closest('.menuWrap'))$('menu').classList.remove('open')});
const THEMES=['','light','dark'],THEME_LBL={'':'🖥 Design: System','light':'☀ Design: Hell','dark':'🌙 Design: Dunkel'};
function applyTheme(t){if(t)document.documentElement.setAttribute('data-theme',t);else document.documentElement.removeAttribute('data-theme');$('themeToggle').textContent=THEME_LBL[t]}
let theme=localStorage.getItem('theme')||'';applyTheme(theme);
$('themeToggle').onclick=e=>{e.preventDefault();theme=THEMES[(THEMES.indexOf(theme)+1)%3];localStorage.setItem('theme',theme);applyTheme(theme)};
fetch('/api/status',{cache:'no-store'}).then(r=>r.json()).then(d=>{const w=$('wbLink');w.href='https://'+d.wb_host;w.title=w.href}).catch(()=>{});
function msg(t,c){const m=$('msg');m.textContent=t;m.className=c||''}
async function load(){
 const r=await fetch('/api/config',{cache:'no-store'});const c=await r.json();
 $('mqtt_host').value=c.mqtt_host;$('mqtt_port').value=c.mqtt_port;$('mqtt_user').value=c.mqtt_user;
 $('mqtt_pass').value='';$('mqtt_pass').placeholder=c.mqtt_pass_set?'unverändert (gesetzt)':'nicht gesetzt';
 $('wb_host').value=c.wb_host;$('wb_port').value=c.wb_port;
 $('ha_discovery').checked=c.ha_discovery;$('ha_controls').checked=c.ha_controls;
 $('rfid_block').checked=c.rfid_block;$('rfid_enabled').checked=c.rfid_enabled;
 $('admin_pw').value='';$('admin_pw').placeholder='unverändert';
 $('pwDefaultHint').style.display=c.admin_pw_is_default?'block':'none'}
$('f').onsubmit=async e=>{
 e.preventDefault();
 if($('admin_pw').value&&$('admin_pw').value.length<4){msg('Admin-Passwort: mindestens 4 Zeichen','bad');return}
 const p=new URLSearchParams();
 for(const k of ['mqtt_host','mqtt_port','mqtt_user','mqtt_pass','wb_host','wb_port','admin_pw'])p.set(k,$(k).value);
 p.set('ha_discovery',$('ha_discovery').checked?'1':'0');p.set('ha_controls',$('ha_controls').checked?'1':'0');
 p.set('rfid_block',$('rfid_block').checked?'1':'0');p.set('rfid_enabled',$('rfid_enabled').checked?'1':'0');
 const pwChanged=$('admin_pw').value.length>0;
 msg('Speichere ...');
 try{const r=await fetch('/api/config',{method:'POST',body:p});const j=await r.json();
  if(j.ok){
   if(pwChanged)msg('Gespeichert. Admin-Passwort geändert – der Browser fragt beim nächsten Zugriff nach dem neuen Passwort.','ok');
   else{msg('Gespeichert. MQTT und Modbus verbinden sich neu.','ok');load()}
  }else msg(j.error||'Fehler beim Speichern','bad')}
 catch(err){msg('Gateway nicht erreichbar','bad')}};
$('reset').onclick=async()=>{
 if(!confirm('Gespeicherte Einstellungen löschen und auf die Werte aus secrets.h zurücksetzen?'))return;
 await fetch('/api/config/reset',{method:'POST'});msg('Zurückgesetzt.','ok');load()};
$('upd').onclick=()=>{
 const f=$('fw').files[0];if(!f){msg('Bitte eine .bin-Datei wählen','bad');return}
 if(!confirm('Firmware '+f.name+' ('+Math.round(f.size/1024)+' kB) installieren?'))return;
 const fd=new FormData();fd.append('firmware',f,f.name);
 const x=new XMLHttpRequest();x.open('POST','/api/update');
 $('prog').style.display='block';msg('Lade hoch ...');
 x.upload.onprogress=e=>{if(e.lengthComputable)$('prog').value=e.loaded*100/e.total};
 x.onload=()=>{let j={};try{j=JSON.parse(x.responseText)}catch(e){}
  if(x.status==200&&j.ok)msg('Update ok, das Gateway startet neu ...','ok');
  else msg('Update fehlgeschlagen: '+(j.error||x.status),'bad')};
 x.onerror=()=>msg('Verbindung abgebrochen','bad');
 x.send(fd)};
$('reboot').onclick=async()=>{
 if(!confirm('Gateway jetzt neu starten? Box- und MQTT-Verbindung sind kurz unterbrochen.'))return;
 msg('Starte neu ...');
 try{await fetch('/api/reboot',{method:'POST'})}catch(e){}
 for(let i=0;i<40;i++){
  await new Promise(r=>setTimeout(r,1500));
  try{const r=await fetch('/api/status',{cache:'no-store'});if(r.ok&&i>1){msg('Gateway ist wieder erreichbar.','ok');return}}catch(e){}
 }
 msg('Gateway antwortet noch nicht. Bitte kurz warten und die Seite neu laden.','bad')};
load();
</script></body></html>)HTML";

// Seite in drei Teilen senden (Kopf, CSS, Rest), damit nichts doppelt im Speicher liegt
void sendPage(const char* head, const char* body) {
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html; charset=utf-8", "");
  server.sendContent_P(head);
  server.sendContent_P(CSS);
  server.sendContent_P(body);
  server.sendContent("");
}

// ---------------------------------------------------------------------------
// WLAN-Setup (nur über den Setup-Hotspot erreichbar, nicht über das normale WLAN)
// ---------------------------------------------------------------------------
bool setupClient() {
  IPAddress ap = WiFi.softAPIP();
  return ap != IPAddress(0, 0, 0, 0) && server.client().localIP() == ap;
}

const char WIFI_PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>WLAN einrichten</title>
<style>body{font-family:sans-serif;max-width:420px;margin:24px auto;padding:0 12px}label{display:block;margin-top:12px}
input,select,button{width:100%;box-sizing:border-box;padding:8px;font-size:16px;margin-top:4px}button{margin-top:16px}</style>
</head><body><h2>WLAN einrichten</h2>
<p>Das Gateway konnte sich nicht mit dem WLAN verbinden. Netzwerk wählen und Passwort eingeben.</p>
<form id="f" method="post" action="/api/wifi">
<label>Netzwerk<select id="ssid" name="ssid"><option value="">Suche ...</option></select></label>
<label>Passwort<input type="password" name="pass" autocomplete="off"></label>
<button type="submit">Speichern und neu starten</button></form>
<p id="msg"></p>
<script>
fetch('/api/wifi/scan').then(r=>r.json()).then(list=>{const s=document.getElementById('ssid');s.innerHTML='';
 list.forEach(n=>{const o=document.createElement('option');o.value=n;o.textContent=n;s.appendChild(o)});
 if(!list.length)s.innerHTML='<option value="">Kein Netzwerk gefunden</option>'}).catch(()=>{});
document.getElementById('f').onsubmit=async e=>{e.preventDefault();
 const r=await fetch('/api/wifi',{method:'POST',body:new URLSearchParams(new FormData(e.target))});
 document.getElementById('msg').textContent=r.ok?'Gespeichert. Das Gateway startet neu und verbindet sich mit dem WLAN.':await r.text();};
</script></body></html>)HTML";

void handleWifiPage() {
  if (!setupClient()) return server.send(403, "text/plain", "nur ueber den Setup-Hotspot");
  server.send_P(200, "text/html; charset=utf-8", WIFI_PAGE);
}

void handleWifiScan() {
  if (!setupClient()) return server.send(403, "text/plain", "nur ueber den Setup-Hotspot");
  int n = WiFi.scanNetworks();
  String j = "[";
  bool first = true;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;  // versteckte Netze haben keinen Namen
    if (!first) j += ',';
    first = false;
    j += '"';
    j += esc(ssid);
    j += '"';
  }
  j += ']';
  WiFi.scanDelete();
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

void handleWifiPost() {
  if (!setupClient()) return server.send(403, "text/plain", "nur ueber den Setup-Hotspot");
  String err;
  if (!settings::saveWifi(server.arg("ssid"), server.arg("pass"), err)) return server.send(400, "text/plain", err);
  server.send(200, "text/plain", "ok");
  wifisetup::requestRestart();
}

}  // namespace

void begin() {
  server.on("/", HTTP_GET, []() { sendPage(PAGE_HEAD, PAGE_BODY); });
  server.on("/log", HTTP_GET, []() { sendPage(LOG_HEAD, LOG_BODY); });
  server.on("/charges", HTTP_GET, []() { sendPage(CHG_HEAD, CHG_BODY); });
  server.on("/api/status", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", statusJson());
  });
  server.on("/settings", HTTP_GET, []() {
    if (!authOk()) return;
    eventlog::log("Log In", server.client().remoteIP().toString());
    sendPage(SET_HEAD, SET_BODY);
  });
  server.on("/tags", HTTP_GET, []() {
    if (!authOk()) return;
    sendPage(TAG_HEAD, TAG_BODY);
  });
  server.on("/help", HTTP_GET, []() { sendPage(HELP_HEAD, HELP_BODY); });
  server.on("/api/config", HTTP_GET, handleConfigGet);
  server.on("/api/config", HTTP_POST, handleConfigPost);
  server.on("/api/config/reset", HTTP_POST, handleConfigReset);
  server.on("/api/reboot", HTTP_POST, handleReboot);
  server.on("/api/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.on("/api/reconnect", HTTP_POST, handleReconnect);
  server.on("/wifi", HTTP_GET, handleWifiPage);
  server.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
  server.on("/api/wifi", HTTP_POST, handleWifiPost);
  server.on("/api/log", HTTP_GET, handleLogRecent);
  server.on("/api/log/export", HTTP_GET, handleLogExport);
  server.on("/api/charges", HTTP_GET, handleChargesRecent);
  server.on("/api/tagnames", HTTP_GET, handleTagNamesGet);
  server.on("/api/tagname", HTTP_POST, handleTagNamePost);
  server.onNotFound([]() { server.send(404, "text/plain", "nicht gefunden"); });
  server.begin();
}

void loop() { server.handleClient(); }

}  // namespace web
