const path = require("path");
const express = require("express");
const mqtt = require("mqtt");

const app = express();
const port = Number(process.env.PORT || 3000);
const brokerUrl =
  process.env.BMS_MQTT_BROKER || "mqtt://test.mosquitto.org:1883";
const topic =
  process.env.BMS_MQTT_TOPIC || "bms/wokwi-four-cell-demo/telemetry";

let latestTelemetry = null;
let brokerConnected = false;
const eventClients = new Set();

function sendEvent(response, eventName, data) {
  response.write(`event: ${eventName}\n`);
  response.write(`data: ${JSON.stringify(data)}\n\n`);
}

function broadcast(eventName, data) {
  for (const response of eventClients) {
    if (response.destroyed) {
      eventClients.delete(response);
      continue;
    }
    sendEvent(response, eventName, data);
  }
}

function isValidTelemetry(data) {
  const numericFields = [
    "uptimeMs",
    "averageVoltage",
    "averageSOC",
    "weakestCell",
    "strongestCell",
    "imbalanceMv",
    "adaptiveThresholdMv",
    "dischargeRateVPerMin",
  ];
  const booleanFields = [
    "lowVoltage",
    "overVoltage",
    "imbalanceWarning",
    "protectionWarning",
  ];

  return (
    data !== null &&
    typeof data === "object" &&
    Array.isArray(data.cells) &&
    data.cells.length === 4 &&
    data.cells.every(
      (cell) =>
        cell !== null &&
        typeof cell === "object" &&
        Number.isFinite(cell.voltage) &&
        Number.isFinite(cell.soc),
    ) &&
    numericFields.every((field) => Number.isFinite(data[field])) &&
    booleanFields.every((field) => typeof data[field] === "boolean") &&
    typeof data.trend === "string"
  );
}

app.get("/", (request, response) => {
  response.sendFile(path.join(__dirname, "dashboard.html"));
});

app.get("/events", (request, response) => {
  response.writeHead(200, {
    "Content-Type": "text/event-stream",
    "Cache-Control": "no-cache",
    Connection: "keep-alive",
  });
  response.write("retry: 2000\n\n");
  eventClients.add(response);

  sendEvent(response, "status", { connected: brokerConnected });
  if (latestTelemetry) {
    sendEvent(response, "telemetry", latestTelemetry);
  }

  request.on("close", () => {
    eventClients.delete(response);
  });
});

const mqttClient = mqtt.connect(brokerUrl, {
  clientId: `local-bms-dashboard-${process.pid}`,
  reconnectPeriod: 3000,
  connectTimeout: 10000,
});

mqttClient.on("connect", () => {
  brokerConnected = true;
  broadcast("status", { connected: true });
  mqttClient.subscribe(topic, (error) => {
    if (error) {
      console.error(`MQTT subscribe failed for "${topic}":`, error.message);
    } else {
      console.log(`Subscribed to MQTT topic: ${topic}`);
    }
  });
});

mqttClient.on("offline", () => {
  brokerConnected = false;
  broadcast("status", { connected: false });
  console.log("MQTT broker offline; reconnecting...");
});

mqttClient.on("error", (error) => {
  console.error("MQTT connection error:", error.message);
});

mqttClient.on("message", (receivedTopic, message) => {
  if (receivedTopic !== topic) {
    return;
  }

  let data;
  try {
    data = JSON.parse(message.toString());
  } catch (error) {
    console.error("Ignoring invalid MQTT JSON:", error.message);
    return;
  }

  if (!isValidTelemetry(data)) {
    console.error("Ignoring MQTT message with an unexpected BMS data shape.");
    return;
  }

  latestTelemetry = data;
  broadcast("telemetry", data);
});

app.listen(port, "127.0.0.1", () => {
  console.log(`BMS dashboard: http://localhost:${port}`);
  console.log(`MQTT broker: ${brokerUrl}`);
  console.log(`MQTT topic: ${topic}`);
});

process.on("SIGINT", () => {
  mqttClient.end(true);
  process.exit(0);
});
