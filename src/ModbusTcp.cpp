#include "ModbusTcp.h"
#include <algorithm>
#include "config.h"

bool ModbusTcp::connect() {
  if (client_.connected()) return true;

  uint32_t now = millis();
  if ((int32_t)(retryAt_ - now) > 0) {
    err_ = "backoff";
    return false;
  }

  // Die Box mag keine sehr schnellen Wiederverbindungen (hat Connection-Resets ausgeloest)
  uint32_t sinceClose = now - lastClose_;
  if (sinceClose < MODBUS_MIN_GAP_MS) delay(MODBUS_MIN_GAP_MS - sinceClose);

  client_.stop();
  if (!client_.connect(host_.c_str(), port_, MODBUS_CONNECT_TIMEOUT_MS)) {
    err_ = "connect failed";
    connectFailed_ = true;
    failBackoff_ = failBackoff_ ? std::min<uint32_t>(failBackoff_ * 2, 15000) : 1000;
    retryAt_ = millis() + failBackoff_;
    return false;
  }
  client_.setNoDelay(true);
  connectFailed_ = false;
  failBackoff_ = 0;
  return true;
}

void ModbusTcp::release() {
  client_.stop();
  lastClose_ = millis();
}

bool ModbusTcp::readExact(uint8_t* buf, uint16_t n) {
  uint32_t start = millis();
  uint16_t got = 0;
  while (got < n) {
    int avail = client_.available();
    if (avail > 0) {
      int c = client_.read(buf + got, n - got);
      if (c > 0) got += c;
    } else {
      if (!client_.connected()) {
        err_ = "closed by peer";
        return false;
      }
      if (millis() - start > MODBUS_IO_TIMEOUT_MS) {
        err_ = "timeout";
        return false;
      }
      delay(1);
    }
  }
  return true;
}

// resp = Response-PDU (inkl. Function-Code). Bei Modbus-Exception: false und exception() != 0.
bool ModbusTcp::transact(const uint8_t* pdu, uint16_t pduLen, uint8_t* resp, uint16_t respMax, uint16_t& respLen) {
  ex_ = 0;
  if (!connect()) return false;

  while (client_.available()) client_.read();  // Altlasten verwerfen

  uint8_t req[7 + 260];
  uint16_t tid = ++tid_;
  uint16_t len = pduLen + 1;  // Unit-ID + PDU
  req[0] = tid >> 8;
  req[1] = tid & 0xFF;
  req[2] = 0;
  req[3] = 0;
  req[4] = len >> 8;
  req[5] = len & 0xFF;
  req[6] = unit_;
  memcpy(req + 7, pdu, pduLen);

  if (client_.write(req, 7 + pduLen) != (size_t)(7 + pduLen)) {
    err_ = "send failed";
    failCount++;
    release();
    return false;
  }

  uint8_t hdr[7];
  if (!readExact(hdr, 7)) {
    failCount++;
    release();
    return false;
  }
  uint16_t rtid = (hdr[0] << 8) | hdr[1];
  uint16_t rlen = (hdr[4] << 8) | hdr[5];
  if (rtid != tid || hdr[2] != 0 || hdr[3] != 0 || rlen < 2 || (uint16_t)(rlen - 1) > respMax) {
    err_ = "bad response";
    failCount++;
    release();
    return false;
  }
  uint16_t n = rlen - 1;
  if (!readExact(resp, n)) {
    failCount++;
    release();
    return false;
  }
  respLen = n;

  if (resp[0] & 0x80) {
    ex_ = n > 1 ? resp[1] : 0xFF;
    err_ = "modbus exception";
    return false;  // Verbindung bleibt gueltig
  }
  okCount++;
  return true;
}

bool ModbusTcp::readHolding(uint16_t addr, uint16_t count, uint16_t* out) {
  if (count == 0 || count > 125) {
    err_ = "bad count";
    return false;
  }
  uint8_t pdu[5] = {3, (uint8_t)(addr >> 8), (uint8_t)(addr & 0xFF), (uint8_t)(count >> 8), (uint8_t)(count & 0xFF)};
  uint8_t resp[256];
  uint16_t rl = 0;
  if (!transact(pdu, sizeof(pdu), resp, sizeof(resp), rl)) return false;
  if (rl < 2u + count * 2u || resp[1] != count * 2) {
    err_ = "bad length";
    return false;
  }
  for (uint16_t i = 0; i < count; i++) out[i] = (resp[2 + 2 * i] << 8) | resp[3 + 2 * i];
  return true;
}

bool ModbusTcp::writeSingle(uint16_t addr, uint16_t value) {
  uint8_t pdu[5] = {6, (uint8_t)(addr >> 8), (uint8_t)(addr & 0xFF), (uint8_t)(value >> 8), (uint8_t)(value & 0xFF)};
  uint8_t resp[16];
  uint16_t rl = 0;
  return transact(pdu, sizeof(pdu), resp, sizeof(resp), rl);
}

bool ModbusTcp::writeMultiple(uint16_t addr, const uint16_t* values, uint16_t count) {
  if (count == 0 || count > 120) {
    err_ = "bad count";
    return false;
  }
  uint8_t pdu[6 + 240];
  pdu[0] = 16;
  pdu[1] = addr >> 8;
  pdu[2] = addr & 0xFF;
  pdu[3] = count >> 8;
  pdu[4] = count & 0xFF;
  pdu[5] = count * 2;
  for (uint16_t i = 0; i < count; i++) {
    pdu[6 + 2 * i] = values[i] >> 8;
    pdu[7 + 2 * i] = values[i] & 0xFF;
  }
  uint8_t resp[16];
  uint16_t rl = 0;
  return transact(pdu, 6 + count * 2, resp, sizeof(resp), rl);
}
