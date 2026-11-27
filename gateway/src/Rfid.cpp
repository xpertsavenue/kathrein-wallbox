#include "Rfid.h"

#include <MFRC522.h>
#include <SPI.h>

#include "MqttBus.h"
#include "Settings.h"
#include "Sys.h"
#include "Wallbox.h"
#include "config.h"

namespace rfid {
namespace {

MFRC522 reader(PIN_RC522_SS, PIN_RC522_RST);

uint32_t lastPoll = 0;
uint32_t lastHealth = 0;
String lastUid;
uint32_t lastUidAt = 0;
bool readerOk = false;
byte readerVer = 0;
uint32_t tagCounter = 0;

String uidHex(const byte* uid, byte n) {
  String s;
  for (byte i = 0; i < n; i++) {
    byte b = TAG_REVERSE_BYTES ? uid[n - 1 - i] : uid[i];
    char h[3];
    snprintf(h, sizeof(h), "%02X", b);
    s += h;
  }
  return s;
}

uint32_t lastStatusPub = 0;
uint32_t failStreak = 0;     // aufeinanderfolgende fehlgeschlagene Pruefungen
uint32_t resetCount = 0;     // durchgefuehrte Wiederherstellungen seit Start
uint32_t lastGoodAt = 0;
String lastError;
String lastRecovery;

// Prueft nicht nur das Version-Register, sondern auch, ob die Konfiguration aus PCD_Init noch
// im Chip steht (Antenne an, Modulation, Timer). Nach Spannungseinbruch/Stoerung stehen dort Standardwerte.
const char* probe(byte& ver) {
  ver = reader.PCD_ReadRegister(MFRC522::VersionReg);
  if (ver == 0x00 || ver == 0xFF) return "keine SPI-Antwort";
  if ((reader.PCD_ReadRegister(MFRC522::TxControlReg) & 0x03) != 0x03) return "Antenne aus";
  if (reader.PCD_ReadRegister(MFRC522::TxASKReg) != 0x40) return "Konfiguration verloren (TxASK)";
  if (reader.PCD_ReadRegister(MFRC522::ModeReg) != 0x3D) return "Konfiguration verloren (Mode)";
  if (reader.PCD_ReadRegister(MFRC522::TModeReg) != 0x80) return "Konfiguration verloren (TMode)";
  return nullptr;
}

void publishStatus() {
  lastStatusPub = millis();
  bus::pub("rfid/reader_enabled", settings::rfidReaderEnabled() ? 1L : 0L);
  bus::pub("rfid/reader_ok", readerOk ? 1L : 0L);
  bus::pub("rfid/reader_version", String(readerVer, HEX));
  bus::pub("rfid/reader_resets", (long)resetCount);
  bus::pub("rfid/reader_last_error", lastError.length() ? lastError : String("-"));
}

void recover(const char* stage) {
  resetCount++;
  lastRecovery = stage;
  Serial.printf("RC522: Wiederherstellung (%s)\n", stage);
  if (strcmp(stage, "hart") == 0) {
    SPI.end();
    delay(5);
    SPI.begin(PIN_RC522_SCK, PIN_RC522_MISO, PIN_RC522_MOSI, PIN_RC522_SS);
    pinMode(PIN_RC522_RST, OUTPUT);
    digitalWrite(PIN_RC522_RST, LOW);
    delay(10);
    digitalWrite(PIN_RC522_RST, HIGH);
    delay(50);
  }
  reader.PCD_Init();
  delay(4);
}

void checkReader() {
  byte v = 0;
  const char* err = probe(v);
  bool ok = (err == nullptr);
  bool changed = (ok != readerOk) || v != readerVer;
  readerVer = v;

  if (ok) {
    failStreak = 0;
    lastGoodAt = millis();
  } else {
    failStreak++;
    lastError = err;
    Serial.printf("RC522 Fehler #%lu: %s\n", (unsigned long)failStreak, err);
    // Stufe 1: weich neu initialisieren, ab 3. Fehlschlag in Folge hart zuruecksetzen (RST + SPI),
    // nach 20 Fehlschlaegen (~1 Minute) Neustart des Gateways (nur wenn es schon laenger laeuft)
    if (failStreak >= 20 && millis() > 600000UL) {
      sys::requestReboot("RC522 haengt");
      return;
    }
    recover(failStreak >= 3 ? "hart" : "weich");
    byte v2 = 0;
    ok = (probe(v2) == nullptr);   // sofort pruefen, ob die Wiederherstellung geholfen hat
    if (ok) { failStreak = 0; lastGoodAt = millis(); readerVer = v2; }
    changed = true;
  }
  readerOk = ok;
  if (changed || lastStatusPub == 0) publishStatus();
}

}  // namespace

void begin() {
  SPI.begin(PIN_RC522_SCK, PIN_RC522_MISO, PIN_RC522_MOSI, PIN_RC522_SS);
  reader.PCD_Init();
  delay(4);
  checkReader();
}

void forceReset() { recover("hart"); checkReader(); }

void loop() {
  // Ueber die Einstellungen abschaltbar: z. B. wenn der interne Leser der Box (neues PCB vom
  // Hersteller) wieder funktioniert und der Leser am Gateway nicht mehr gebraucht wird.
  // Deaktiviert: keine SPI-Zugriffe, kein Polling, keine Tags werden mehr an die Box gemeldet.
  static bool wasEnabled = true;
  const bool enabled = settings::rfidReaderEnabled();
  if (!enabled) {
    if (wasEnabled) {
      readerOk = false;
      lastError = "deaktiviert";
      publishStatus();
      Serial.println("RC522: per Einstellung deaktiviert");
    }
    wasEnabled = false;
    return;
  }
  if (!wasEnabled) {
    Serial.println("RC522: wieder aktiviert, initialisiere neu");
    lastError = "";
    begin();  // SPI neu starten, PCD_Init, sofortiger Statuscheck
    wasEnabled = true;
  }

  uint32_t now = millis();

  if (now - lastHealth > 3000) {
    lastHealth = now;
    checkReader();
  }
  if (now - lastStatusPub > 30000) publishStatus();   // regelmaessig, nicht nur bei Aenderung
  if (now - lastPoll < 100) return;
  lastPoll = now;

  if (!reader.PICC_IsNewCardPresent()) return;
  if (!reader.PICC_ReadCardSerial()) return;

  String uid = uidHex(reader.uid.uidByte, reader.uid.size);
  reader.PICC_HaltA();
  reader.PCD_StopCrypto1();

  if (uid == lastUid && (now - lastUidAt) < RFID_DEBOUNCE_MS) return;
  lastUid = uid;
  lastUidAt = now;
  tagCounter++;

  Serial.printf("RFID: %s\n", uid.c_str());
  bus::pub("rfid/uid", uid, true);  // retained: bleibt in Home Assistant auch nach einem Neustart sichtbar

  String tag = String(TAG_PREFIX) + uid;
  int state = wallbox::chargingState();
  bool stop = RFID_TOGGLE_STOP && (state == 4 || state == 5);  // Tag waehrend Laden/Pause beendet die Ladung
  const bool active = (state == 3);  // Freigabe bestaetigt (60-s-Fenster, LEDs weiss)
  if (active && settings::rfidBlockWhenActive()) {
    Serial.println("RFID: Box bereits freigegeben, Tag wird nicht gesendet");
    bus::pub("rfid/result", "blocked_active", true);
    return;
  }
  wallbox::cmdAuthorize(tag.c_str(), stop ? 2 : 1);
}

String lastTag() { return lastUid; }
uint32_t lastTagAgeMs() { return lastUid.length() ? millis() - lastUidAt : 0; }
uint32_t tagCount() { return tagCounter; }
bool readerHealthy() { return readerOk; }
uint8_t readerVersion() { return readerVer; }
uint32_t readerResets() { return resetCount; }
String readerLastError() { return lastError; }
uint32_t readerFailStreak() { return failStreak; }
bool readerEnabled() { return settings::rfidReaderEnabled(); }

}  // namespace rfid
