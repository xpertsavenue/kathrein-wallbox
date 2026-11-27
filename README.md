# Kathrein Wallbox

Modbus-TCP-↔-MQTT-Gateway für die Kathrein KWB-AC40 Wallbox, mit eigenem RC522-RFID-Leser (Ersatz für den
defekten Leser der Box), Webinterface und einer passenden Android-App.

![Screenshot der Status-Seite](gateway/docs/screenshot-status.jpg)

Zusammengeführtes Repo für das Kathrein-Wallbox-Gateway-Projekt:

- [`gateway/`](gateway/) – ESP32-Firmware (Modbus TCP ↔ MQTT, eigener RFID-Leser, Webinterface). Siehe [gateway/README.md](gateway/README.md), Pinlayout in [gateway/docs/pinout.md](gateway/docs/pinout.md).
- [`app/`](app/) – Android-App (Jetpack Compose) zur Steuerung per MQTT.
- [`releases/`](releases/) – fertig gebaute APK und ESP32-Firmware zum direkten Flashen/Installieren.

Beide Teilprojekte waren zuvor eigene Repos (`KathreinGateway`, `KathreinGatewayApp`) und wurden hier mit
voller Versionsgeschichte per `git subtree` zusammengeführt.
