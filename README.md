# Kathrein Wallbox

Zusammengeführtes Repo für das Kathrein-Wallbox-Gateway-Projekt:

- [`gateway/`](gateway/) – ESP32-Firmware (Modbus TCP ↔ MQTT, eigener RFID-Leser, Webinterface). Siehe [gateway/README.md](gateway/README.md).
- [`app/`](app/) – Android-App (Jetpack Compose) zur Steuerung per MQTT.

Beide Teilprojekte waren zuvor eigene Repos (`KathreinGateway`, `KathreinGatewayApp`) und wurden hier mit
voller Versionsgeschichte per `git subtree` zusammengeführt.
