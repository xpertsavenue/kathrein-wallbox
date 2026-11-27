#include "EventLog.h"

#include <LittleFS.h>
#include <time.h>

#include <vector>

#include "config.h"

namespace eventlog {
namespace {

bool g_ready = false;

// Zeitstempel: echtes Datum, sobald NTP synchronisiert hat (main.cpp startet configTzTime beim
// ersten WLAN-Connect); 1700000000 entspricht Mitte November 2023, also lange vor jedem echten Sync.
String nowStamp() {
  time_t t = time(nullptr);
  if (t > 1700000000) {
    struct tm tmv;
    localtime_r(&t, &tmv);
    char buf[24];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
    return String(buf);
  }
  return "uptime:" + String(millis() / 1000) + "s";
}

// Semikolon trennt die Felder, also aus dem Freitext escapen (selten noetig, aber sauber).
String esc(const String& s) {
  String r = s;
  r.replace(";", ",");
  r.replace("\n", " ");
  r.replace("\r", "");
  return r;
}

// Haelt die Datei unter LOG_MAX_BYTES: aelteste Haelfte der Zeilen verwerfen.
// Laeuft selten (Ereignisse sind menschen-getrieben, kein Hochfrequenz-Log) und liest die ganze
// Datei einmal ein - bei 150 KB Obergrenze unkritisch fuer RAM/Zeit.
void compact() {
  File f = LittleFS.open(LOG_PATH, "r");
  if (!f) return;
  std::vector<String> lines;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (l.length()) lines.push_back(l);
  }
  f.close();
  if (lines.size() < 10) return;  // kaum etwas zu gewinnen, Risiko meiden

  File out = LittleFS.open(LOG_PATH, "w");
  if (!out) return;
  size_t keepFrom = lines.size() / 2;
  for (size_t i = keepFrom; i < lines.size(); i++) {
    out.print(lines[i]);
    out.print('\n');
  }
  out.close();
  Serial.printf("EventLog: komprimiert, %u von %u Zeilen behalten\n", (unsigned)(lines.size() - keepFrom), (unsigned)lines.size());
}

}  // namespace

void begin() {
  g_ready = LittleFS.begin(true);  // true = bei Bedarf formatieren (erster Start / Korruption)
  if (!g_ready) {
    Serial.println("EventLog: LittleFS konnte nicht gemountet werden - Log bleibt aus");
    return;
  }
  if (!LittleFS.exists(LOG_PATH)) {
    File f = LittleFS.open(LOG_PATH, "w");
    if (f) f.close();
  }
  Serial.printf("EventLog: bereit, %u Byte belegt\n", (unsigned)sizeBytes());
}

void log(const char* event, const String& detail) {
  if (!g_ready) return;
  File f = LittleFS.open(LOG_PATH, "a");
  if (!f) return;
  f.print(nowStamp());
  f.print(';');
  f.print(esc(event));
  f.print(';');
  f.print(esc(detail));
  f.print('\n');
  size_t sz = f.size();
  f.close();
  Serial.printf("Log: %s %s\n", event, detail.c_str());
  if (sz > LOG_MAX_BYTES) compact();
}

size_t sizeBytes() {
  if (!g_ready || !LittleFS.exists(LOG_PATH)) return 0;
  File f = LittleFS.open(LOG_PATH, "r");
  if (!f) return 0;
  size_t sz = f.size();
  f.close();
  return sz;
}

String recentJson(uint16_t limit, const char* eventPrefix) {
  String j = "[";
  if (!g_ready) return j + "]";
  if (limit == 0 || limit > LOG_RECENT_MAX) limit = LOG_RECENT_MAX;
  const bool filter = eventPrefix && eventPrefix[0];
  File f = LittleFS.open(LOG_PATH, "r");
  if (!f) return j + "]";

  // Ringpuffer ueber die letzten 'limit' PASSENDEN Zeilen, damit nicht die ganze Datei im RAM landen
  // muss. Der Filter wird VOR dem Einsortieren angewendet, sonst koennten z. B. aeltere Ladungen durch
  // viel dazwischenliegenden anderen Verkehr aus den letzten 'limit' Rohzeilen herausfallen.
  std::vector<String> ring(limit);
  size_t count = 0, pos = 0;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (!l.length()) continue;
    if (filter) {
      int p1 = l.indexOf(';');
      if (p1 < 0 || !l.startsWith(eventPrefix, p1 + 1)) continue;
    }
    ring[pos] = l;
    pos = (pos + 1) % limit;
    count++;
  }
  f.close();

  size_t n = count < limit ? count : limit;
  size_t start = (count < limit) ? 0 : pos;  // aelteste Position im Ring
  bool first = true;
  // rueckwaerts durchgehen: neueste zuerst
  for (size_t k = 0; k < n; k++) {
    size_t idx = (start + (n - 1 - k)) % limit;
    const String& line = ring[idx];
    int p1 = line.indexOf(';');
    int p2 = p1 < 0 ? -1 : line.indexOf(';', p1 + 1);
    if (p1 < 0 || p2 < 0) continue;
    String t = line.substring(0, p1);
    String e = line.substring(p1 + 1, p2);
    String d = line.substring(p2 + 1);
    if (!first) j += ',';
    first = false;
    j += "{\"t\":\"" + t + "\",\"e\":\"" + e + "\",\"d\":\"";
    // Anfuehrungszeichen/Backslashes fuer JSON escapen (Detailtext ist sonst frei)
    for (size_t ci = 0; ci < d.length(); ci++) {
      char c = d[ci];
      if (c == '"' || c == '\\') j += '\\';
      if ((unsigned char)c >= 0x20) j += c;
    }
    j += "\"}";
  }
  return j + "]";
}

}  // namespace eventlog
