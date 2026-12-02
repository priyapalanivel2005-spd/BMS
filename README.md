# Wokwi BMS Live Dashboard

Live four-cell battery telemetry from the ESP32 Wokwi simulation is shown in a
static web dashboard. The page subscribes to MQTT from the browser over secure
WebSockets, so the same dashboard can run locally or on GitHub Pages.

## GitHub Pages

The site is published at <https://priyapalanivel2005-spd.github.io/BMS/>.
`index.html` redirects to `dashboard.html`, the actual dashboard page.

## Run locally

```powershell
npm install
npm start
```

Open `http://localhost:3000` in a browser, then start the Wokwi simulation with
the updated ESP32 source. The page and ESP32 publisher use the same broker and
topic:

- MQTT broker: `test.mosquitto.org`
- Browser WebSocket: `wss://test.mosquitto.org:8081/mqtt`
- Topic: `bms/wokwi-four-cell-demo/telemetry`

GitHub Pages hosts static files only; it does not run `server.js`. The local
Node.js server is only used to serve the same static dashboard on localhost.

The public test broker is not private. Use simulation data only; messages on
the default topic may be visible to others. Wokwi must also have working
internet access through its IoT Gateway to publish telemetry.
