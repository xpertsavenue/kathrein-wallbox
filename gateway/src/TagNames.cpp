#include "TagNames.h"

#include <LittleFS.h>

#include <vector>

namespace tagnames {
namespace {

constexpr const char* PATH = "/tagnames.csv";

struct Entry {
  String tag;
  String name;
};
std::vector<Entry> g_entries;
bool g_ready = false;

String esc(const String& s) {
  String r = s;
  r.replace(";", ",");
  r.replace("\n", " ");
  r.replace("\r", "");
  return r;
}

void save() {
  if (!g_ready) return;
  File f = LittleFS.open(PATH, "w");
  if (!f) return;
  for (auto& e : g_entries) {
    f.print(esc(e.tag));
    f.print(';');
    f.print(esc(e.name));
    f.print('\n');
  }
  f.close();
}

void load() {
  g_entries.clear();
  if (!LittleFS.exists(PATH)) return;
  File f = LittleFS.open(PATH, "r");
  if (!f) return;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    int p = l.indexOf(';');
    if (p < 0) continue;
    Entry e;
    e.tag = l.substring(0, p);
    e.name = l.substring(p + 1);
    e.name.trim();
    if (e.tag.length() && e.name.length()) g_entries.push_back(e);
  }
  f.close();
}

}  // namespace

void begin() {
  g_ready = LittleFS.begin(true);
  if (!g_ready) return;
  load();
}

String nameFor(const String& tag) {
  for (auto& e : g_entries)
    if (e.tag == tag) return e.name;
  return "";
}

void setName(const String& tag, const String& name) {
  if (!g_ready || tag.isEmpty()) return;
  for (size_t i = 0; i < g_entries.size(); i++) {
    if (g_entries[i].tag == tag) {
      if (name.isEmpty()) {
        g_entries.erase(g_entries.begin() + i);
      } else {
        g_entries[i].name = name;
      }
      save();
      return;
    }
  }
  if (!name.isEmpty()) {
    g_entries.push_back({tag, name});
    save();
  }
}

String listJson() {
  String j = "[";
  for (size_t i = 0; i < g_entries.size(); i++) {
    if (i) j += ',';
    j += "{\"tag\":\"" + g_entries[i].tag + "\",\"name\":\"";
    for (size_t ci = 0; ci < g_entries[i].name.length(); ci++) {
      char c = g_entries[i].name[ci];
      if (c == '"' || c == '\\') j += '\\';
      if ((unsigned char)c >= 0x20) j += c;
    }
    j += "\"}";
  }
  return j + "]";
}

}  // namespace tagnames
