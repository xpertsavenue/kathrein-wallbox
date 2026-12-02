#include "Settings.h"

#include <Preferences.h>

#include "config.h"
#include "secrets.h"

namespace settings {
namespace {

Preferences prefs;

String g_mqttHost, g_mqttUser, g_mqttPass, g_wbHost, g_adminPw, g_wifiSsid, g_wifiPass;
uint16_t g_mqttPort = 1883;
uint16_t g_wbPort = 502;
bool g_haDisc = true;
bool g_haCtl = false;
bool g_rfidBlock = true;
bool g_rfidEnabled = true;
uint32_t g_rev = 1;

void load() {
  g_mqttHost = prefs.getString("mqttHost", MQTT_HOST);
  g_mqttPort = prefs.getUShort("mqttPort", MQTT_PORT);
  g_mqttUser = prefs.getString("mqttUser", MQTT_USER);
  g_mqttPass = prefs.getString("mqttPass", MQTT_PASS);
  g_wbHost = prefs.getString("wbHost", WALLBOX_HOST);
  g_wbPort = prefs.getUShort("wbPort", WALLBOX_PORT);
  g_haDisc = prefs.getBool("haDisc", true);
  g_haCtl = prefs.getBool("haCtl", false);
  g_rfidBlock = prefs.getBool("rfBlock", true);
  g_rfidEnabled = prefs.getBool("rfEnabled", true);
  g_adminPw = prefs.getString("adminPw", WEB_ADMIN_PASSWORD);
  g_wifiSsid = prefs.getString("wifiSsid", WIFI_SSID);
  g_wifiPass = prefs.getString("wifiPass", WIFI_PASS);
}

bool validHost(const String& h) {
  if (h.length() < 1 || h.length() > 63) return false;
  for (size_t i = 0; i < h.length(); i++) {
    char c = h[i];
    if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_')) return false;
  }
  return true;
}

}  // namespace

void begin() {
  prefs.begin("gw", false);
  load();
}

const String& mqttHost() { return g_mqttHost; }
uint16_t mqttPort() { return g_mqttPort; }
const String& mqttUser() { return g_mqttUser; }
const String& mqttPass() { return g_mqttPass; }
const String& wbHost() { return g_wbHost; }
uint16_t wbPort() { return g_wbPort; }
bool haDiscovery() { return g_haDisc; }
bool haControls() { return g_haCtl; }
bool rfidBlockWhenActive() { return g_rfidBlock; }
bool rfidReaderEnabled() { return g_rfidEnabled; }
const String& adminPassword() { return g_adminPw; }
const String& wifiSsid() { return g_wifiSsid; }
const String& wifiPass() { return g_wifiPass; }
uint32_t revision() { return g_rev; }

bool saveWifi(const String& ssid, const String& pass, String& error) {
  if (ssid.length() < 1 || ssid.length() > 32) {
    error = "WLAN-Name: 1 bis 32 Zeichen";
    return false;
  }
  if (pass.length() != 0 && (pass.length() < 8 || pass.length() > 63)) {
    error = "WLAN-Passwort: 8 bis 63 Zeichen (leer = offenes Netz)";
    return false;
  }
  prefs.putString("wifiSsid", ssid);
  prefs.putString("wifiPass", pass);
  load();
  g_rev++;
  return true;
}

bool save(const Update& u, String& error) {
  if (!validHost(u.mqttHost)) {
    error = "MQTT-Server: Name oder IP ungueltig (erlaubt: Buchstaben, Ziffern, Punkt, Minus, Unterstrich, max. 63 Zeichen)";
    return false;
  }
  if (u.mqttPort < 1) {
    error = "MQTT-Port ungueltig";
    return false;
  }
  if (!validHost(u.wbHost)) {
    error = "Wallbox: Name oder IP ungueltig";
    return false;
  }
  if (u.wbPort < 1) {
    error = "Wallbox-Port ungueltig";
    return false;
  }
  if (u.mqttUser.length() > 64 || u.mqttPass.length() > 64) {
    error = "MQTT-Benutzer und -Passwort duerfen hoechstens 64 Zeichen haben";
    return false;
  }
  if (u.setAdminPassword && (u.adminPassword.length() < 4 || u.adminPassword.length() > 64)) {
    error = "Admin-Passwort: 4 bis 64 Zeichen";
    return false;
  }

  prefs.putString("mqttHost", u.mqttHost);
  prefs.putUShort("mqttPort", u.mqttPort);
  prefs.putString("mqttUser", u.mqttUser);
  // Ohne Benutzer gibt es kein Passwort
  if (u.mqttUser.length() == 0) prefs.putString("mqttPass", "");
  else if (u.setMqttPass) prefs.putString("mqttPass", u.mqttPass);
  prefs.putString("wbHost", u.wbHost);
  prefs.putUShort("wbPort", u.wbPort);
  prefs.putBool("haDisc", u.haDiscovery);
  prefs.putBool("haCtl", u.haControls);
  prefs.putBool("rfBlock", u.rfidBlockWhenActive);
  prefs.putBool("rfEnabled", u.rfidReaderEnabled);
  if (u.setAdminPassword) prefs.putString("adminPw", u.adminPassword);

  load();
  g_rev++;
  return true;
}

void resetToDefaults() {
  prefs.clear();
  load();
  g_rev++;
}

}  // namespace settings
