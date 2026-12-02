# Wokwi BMS Live Dashboard

This project serves a local dashboard at `http://localhost:3000` and receives
live four-cell battery telemetry from the ESP32 simulation over MQTT.

## Run locally

```powershell
npm install
npm start
```

Open `http://localhost:3000` in a browser, then start the Wokwi simulation with
the updated ESP32 source. The ESP32 publisher and this server must use the same
MQTT broker and topic. The defaults are `test.mosquitto.org` and
`bms/wokwi-four-cell-demo/telemetry`.

The public test broker is not private. Use simulation data only; messages on
the default topic may be visible to others. The dashboard server binds to
`127.0.0.1` and is intended for local access.
