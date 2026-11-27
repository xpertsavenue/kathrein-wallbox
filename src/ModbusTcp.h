#pragma once
#include <Arduino.h>
#include <WiFiClient.h>

// Minimaler Modbus-TCP-Client (FC3, FC6, FC16) fuer die Kathrein-Wallbox.
//
// Die Box bedient nur EINE Verbindung gleichzeitig (weitere warten ohne Antwort).
// Darum laufen alle Zugriffe seriell ueber genau diese eine Instanz, und die
// Verbindung kann nach jedem Zyklus mit release() wieder freigegeben werden.
class ModbusTcp {
 public:
  ModbusTcp(const char* host, uint16_t port, uint8_t unit) : host_(host), port_(port), unit_(unit) {}

  // Zieladresse zur Laufzeit aendern (schliesst die Verbindung und setzt den Backoff zurueck)
  void setTarget(const String& host, uint16_t port) {
    release();
    host_ = host;
    port_ = port;
    retryAt_ = 0;
    failBackoff_ = 0;
  }

  bool connect();   // oeffnet bei Bedarf. false = derzeit nicht moeglich (Fehler/Backoff)
  void release();   // Verbindung schliessen, Platz an der Box freigeben
  bool isOpen() { return client_.connected(); }

  bool readHolding(uint16_t addr, uint16_t count, uint16_t* out);
  bool writeSingle(uint16_t addr, uint16_t value);
  bool writeMultiple(uint16_t addr, const uint16_t* values, uint16_t count);

  // false, wenn der letzte Verbindungsaufbau gescheitert ist (Box aus oder nicht erreichbar).
  // true = die Box nimmt TCP-Verbindungen an, auch wenn sie nicht antwortet.
  bool tcpReachable() const { return !connectFailed_; }

  uint8_t exception() const { return ex_; }   // != 0: Modbus-Exception der Box (z. B. 2 = illegal data address)
  const char* error() const { return err_; }

  uint32_t okCount = 0;
  uint32_t failCount = 0;

 private:
  bool transact(const uint8_t* pdu, uint16_t pduLen, uint8_t* resp, uint16_t respMax, uint16_t& respLen);
  bool readExact(uint8_t* buf, uint16_t n);

  String host_;
  uint16_t port_;
  uint8_t unit_;
  WiFiClient client_;
  uint16_t tid_ = 0;
  uint8_t ex_ = 0;
  const char* err_ = "";
  uint32_t lastClose_ = 0;
  uint32_t retryAt_ = 0;
  uint32_t failBackoff_ = 0;
  bool connectFailed_ = false;
};
