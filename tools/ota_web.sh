#!/usr/bin/env bash
# Baut die Firmware und laedt sie per Web-Update auf den ESP32.
# Aufruf: tools/ota_web.sh <IP-oder-Hostname> [firmware.bin]
# Das Admin-Passwort (WEB_ADMIN_PASSWORD) wird aus include/secrets.h gelesen.
set -e
cd "$(dirname "$0")/.."
HOST="${1:?Aufruf: tools/ota_web.sh <IP-oder-Hostname> [firmware.bin]}"
BIN="${2:-}"
if [ -z "$BIN" ]; then
  "$HOME/.platformio/penv/Scripts/pio.exe" run -e esp32dev
  BIN=.pio/build/esp32dev/firmware.bin
fi
PW=$(sed -n 's/^#define WEB_ADMIN_PASSWORD *"\(.*\)".*/\1/p' include/secrets.h)
curl -sS --fail-with-body -u "admin:$PW" -F "firmware=@$BIN" "http://$HOST/api/update"
echo
