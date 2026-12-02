
#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <WiFi.h>
#include <PubSubClient.h>

// ======================================================
// MODULAR BATTERY MANAGEMENT SYSTEM
// ESP32 DEVKIT V4 - WOKWI
// ======================================================

// Current circuit has 4 simulated battery cells.
constexpr uint8_t NUM_CELLS = 4;

// Actual potentiometer connections in your diagram.json
const uint8_t CELL_PINS[NUM_CELLS] = {
  32, 33, 34, 35
};

// LED connections
constexpr uint8_t RED_LED = 25;
constexpr uint8_t GREEN_LED = 26;

// LCD connections
constexpr uint8_t LCD_SDA = 21;
constexpr uint8_t LCD_SCL = 22;
constexpr uint8_t LCD_ADDRESS = 0x27;

// Your LCD is 20 columns x 4 rows.
LiquidCrystal_I2C lcd(LCD_ADDRESS, 20, 4);

// MQTT is used only to export simulation telemetry to the local dashboard.
const char* WIFI_SSID = "Wokwi-GUEST";
const char* MQTT_BROKER = "test.mosquitto.org";
const char* MQTT_TOPIC = "bms/wokwi-four-cell-demo/telemetry";
const char* MQTT_CLIENT_ID = "wokwi-bms-simulation";

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

// ======================================================
// BATTERY SETTINGS
// ======================================================

// Potentiometer simulation mapping
constexpr float SIM_MIN_VOLTAGE = 2.50f;
constexpr float SIM_MAX_VOLTAGE = 4.30f;

// Battery operating limits
constexpr float LOW_VOLTAGE_LIMIT = 3.00f;
constexpr float OVER_VOLTAGE_LIMIT = 4.20f;
constexpr float FULL_CHARGE_VOLTAGE = 4.20f;

// Adaptive imbalance threshold
constexpr float BASE_IMBALANCE_LIMIT = 0.020f;
constexpr float SOC_ADJUSTMENT = 0.015f;
constexpr float DISCHARGE_ADJUSTMENT = 0.010f;

// Maximum reference discharge rate (V/min)
constexpr float REFERENCE_DISCHARGE_RATE = 0.05f;

// ======================================================
// TIMING SETTINGS
// ======================================================

constexpr unsigned long SAMPLE_INTERVAL = 1000;
constexpr unsigned long LCD_INTERVAL = 250;
constexpr unsigned long LED_BLINK_INTERVAL = 500;
constexpr unsigned long MQTT_RETRY_INTERVAL = 5000;

// ======================================================
// SHARED BATTERY DATA
// ======================================================

struct BatteryData {

  float cellVoltage[NUM_CELLS] = {};
  float cellSOC[NUM_CELLS] = {};

  float averageVoltage = 0.0f;
  float averageSOC = 0.0f;

  float weakestVoltage = 0.0f;
  float strongestVoltage = 0.0f;

  float imbalance = 0.0f;
  float adaptiveThreshold = BASE_IMBALANCE_LIMIT;

  float dischargeRate = 0.0f;

  uint8_t weakestCell = 0;
  uint8_t strongestCell = 0;

  bool lowVoltage = false;
  bool overVoltage = false;
  bool imbalanceWarning = false;
  bool protectionWarning = false;
};

BatteryData battery;

// ======================================================
// IMBALANCE TREND
// ======================================================

enum ImbalanceTrend {
  TREND_STARTING,
  TREND_INCREASING,
  TREND_DECREASING,
  TREND_STABLE
};

ImbalanceTrend imbalanceTrend = TREND_STARTING;

// ======================================================
// SYSTEM VARIABLES
// ======================================================

float previousImbalance = 0.0f;
float previousAverageVoltage = 0.0f;

bool hasPreviousSample = false;
bool redLedState = false;

unsigned long lastSampleTime = 0;
unsigned long lastLCDTime = 0;
unsigned long lastBlinkTime = 0;
unsigned long previousMeasurementTime = 0;
unsigned long lastMQTTAttempt = 0;

// ======================================================
// 1. READ CELL VOLTAGE
// ======================================================

float readCellVoltage(uint8_t pin) {

  uint32_t totalADC = 0;

  // Take multiple readings to reduce ADC noise.
  for (uint8_t i = 0; i < 16; i++) {
    totalADC += analogRead(pin);
  }

  float averageADC = totalADC / 16.0f;

  // Convert ADC reading into a simulated cell voltage.
  float voltage =
    SIM_MIN_VOLTAGE +
    (averageADC / 4095.0f) *
    (SIM_MAX_VOLTAGE - SIM_MIN_VOLTAGE);

  return voltage;
}

// ======================================================
// 2. CALCULATE STATE OF CHARGE
// ======================================================

float calculateSOC(float voltage) {

  // Simplified voltage-based SoC estimate for simulation.
  float soc =
    ((voltage - SIM_MIN_VOLTAGE) /
    (FULL_CHARGE_VOLTAGE - SIM_MIN_VOLTAGE)) * 100.0f;

  return constrain(soc, 0.0f, 100.0f);
}

// ======================================================
// 3. BATTERY ANALYSIS MODULE
// ======================================================

void analyzeBattery() {

  battery.averageVoltage = 0.0f;
  battery.averageSOC = 0.0f;

  battery.weakestVoltage = 100.0f;
  battery.strongestVoltage = 0.0f;

  battery.weakestCell = 0;
  battery.strongestCell = 0;

  battery.lowVoltage = false;
  battery.overVoltage = false;

  for (uint8_t i = 0; i < NUM_CELLS; i++) {

    // Read voltage
    battery.cellVoltage[i] =
      readCellVoltage(CELL_PINS[i]);

    // Calculate SoC
    battery.cellSOC[i] =
      calculateSOC(battery.cellVoltage[i]);

    battery.averageVoltage +=
      battery.cellVoltage[i];

    battery.averageSOC +=
      battery.cellSOC[i];

    // Find weakest cell
    if (battery.cellVoltage[i] <
        battery.weakestVoltage) {

      battery.weakestVoltage =
        battery.cellVoltage[i];

      battery.weakestCell = i;
    }

    // Find strongest cell
    if (battery.cellVoltage[i] >
        battery.strongestVoltage) {

      battery.strongestVoltage =
        battery.cellVoltage[i];

      battery.strongestCell = i;
    }

    // Low-voltage detection
    if (battery.cellVoltage[i] <
        LOW_VOLTAGE_LIMIT) {

      battery.lowVoltage = true;
    }

    // Overvoltage detection
    if (battery.cellVoltage[i] >
        OVER_VOLTAGE_LIMIT) {

      battery.overVoltage = true;
    }
  }

  battery.averageVoltage /= NUM_CELLS;
  battery.averageSOC /= NUM_CELLS;

  // Voltage difference between strongest and weakest cells.
  battery.imbalance =
    battery.strongestVoltage -
    battery.weakestVoltage;
}

// ======================================================
// 4. IMBALANCE TREND ANALYSIS
// ======================================================

void analyzeImbalanceTrend() {

  if (!hasPreviousSample) {

    imbalanceTrend = TREND_STARTING;
    return;
  }

  float difference =
    battery.imbalance - previousImbalance;

  // Ignore very small measurement variations.
  constexpr float TREND_DEADBAND = 0.0005f;

  if (difference > TREND_DEADBAND) {

    imbalanceTrend = TREND_INCREASING;
  }
  else if (difference < -TREND_DEADBAND) {

    imbalanceTrend = TREND_DECREASING;
  }
  else {

    imbalanceTrend = TREND_STABLE;
  }
}

// ======================================================
// 5. ADAPTIVE IMBALANCE THRESHOLD
// ======================================================

void updateAdaptiveThreshold(unsigned long now) {

  battery.dischargeRate = 0.0f;

  if (hasPreviousSample) {

    float elapsedMinutes =
      (now - previousMeasurementTime) / 60000.0f;

    if (elapsedMinutes > 0.0f) {

      // Positive rate indicates decreasing voltage.
      float voltageChange =
        previousAverageVoltage -
        battery.averageVoltage;

      battery.dischargeRate =
        voltageChange / elapsedMinutes;

      // Ignore charging or increasing voltage.
      if (battery.dischargeRate < 0.0f) {
        battery.dischargeRate = 0.0f;
      }
    }
  }

  // Lower SoC increases the adaptive threshold.
  float socFactor =
    1.0f - battery.averageSOC / 100.0f;

  // Higher discharge rate increases the threshold.
  float dischargeFactor =
    constrain(
      battery.dischargeRate / REFERENCE_DISCHARGE_RATE,
      0.0f,
      1.0f
    );

  battery.adaptiveThreshold =
    BASE_IMBALANCE_LIMIT +
    (SOC_ADJUSTMENT * socFactor) +
    (DISCHARGE_ADJUSTMENT * dischargeFactor);
}

// ======================================================
// 6. PROTECTION DECISION MODULE
// ======================================================

void updateProtection() {

  battery.imbalanceWarning =
    battery.imbalance > battery.adaptiveThreshold;

  battery.protectionWarning =
    battery.lowVoltage ||
    battery.overVoltage ||
    battery.imbalanceWarning;
}

// ======================================================
// 7. LED CONTROL
// ======================================================

void updateLEDs(unsigned long now) {

  // Any battery fault: red blinking, green OFF.
  if (battery.protectionWarning) {

    digitalWrite(GREEN_LED, LOW);

    if (now - lastBlinkTime >= LED_BLINK_INTERVAL) {

      lastBlinkTime = now;

      redLedState = !redLedState;

      digitalWrite(RED_LED, redLedState);
    }
  }

  // Normal battery condition: red OFF, green ON.
  else {

    redLedState = false;

    digitalWrite(RED_LED, LOW);
    digitalWrite(GREEN_LED, HIGH);
  }
}

// ======================================================
// 8. FIXED LCD DISPLAY
// ======================================================

// Write one 20-character LCD row.
// Existing labels do not rotate or move.
void writeLCDRow(uint8_t row, const char* message) {

  lcd.setCursor(0, row);

  uint8_t length = strlen(message);

  lcd.print(message);

  while (length < 20) {
    lcd.print(' ');
    length++;
  }
}

// ======================================================
// 9. LCD STATUS
// ======================================================

void updateLCD(unsigned long now) {

  if (now - lastLCDTime < LCD_INTERVAL) {
    return;
  }

  lastLCDTime = now;

  char line[21];

  // Row 1: Battery status
  if (battery.lowVoltage && battery.overVoltage) {

    writeLCDRow(0, "BMS: MULTIPLE ALERTS");

  }
  else if (battery.lowVoltage) {

    writeLCDRow(0, "BMS: LOW VOLTAGE");

  }
  else if (battery.overVoltage) {

    writeLCDRow(0, "BMS: OVERVOLTAGE");

  }
  else if (battery.imbalanceWarning) {

    writeLCDRow(0, "BMS: IMBALANCE");

  }
  else {

    writeLCDRow(0, "BMS: NORMAL");

  }

  // Row 2: First two cell voltages
  snprintf(
    line,
    sizeof(line),
    "C1:%.2fV C2:%.2fV",
    battery.cellVoltage[0],
    battery.cellVoltage[1]
  );

  writeLCDRow(1, line);

  // Row 3: Third and fourth cell voltages
  snprintf(
    line,
    sizeof(line),
    "C3:%.2fV C4:%.2fV",
    battery.cellVoltage[2],
    battery.cellVoltage[3]
  );

  writeLCDRow(2, line);

  // Row 4: Imbalance and adaptive threshold
  snprintf(
    line,
    sizeof(line),
    "I:%3.0fmV T:%3.0fmV",
    battery.imbalance * 1000.0f,
    battery.adaptiveThreshold * 1000.0f
  );

  writeLCDRow(3, line);
}

// ======================================================
// 10. SERIAL MONITOR REPORT
// ======================================================

void printBatteryReport() {

  Serial.println();
  Serial.println("======================================");
  Serial.println("       MODULAR BATTERY MANAGEMENT");
  Serial.println("======================================");

  for (uint8_t i = 0; i < NUM_CELLS; i++) {

    Serial.print("CELL ");
    Serial.print(i + 1);

    Serial.print(" | VOLTAGE: ");
    Serial.print(battery.cellVoltage[i], 3);

    Serial.print(" V | SOC: ");
    Serial.print(battery.cellSOC[i], 1);

    Serial.println(" %");
  }

  Serial.println("--------------------------------------");

  Serial.print("AVERAGE VOLTAGE: ");
  Serial.println(battery.averageVoltage, 3);

  Serial.print("AVERAGE SOC: ");
  Serial.println(battery.averageSOC, 1);

  Serial.print("WEAKEST CELL: C");
  Serial.println(battery.weakestCell + 1);

  Serial.print("STRONGEST CELL: C");
  Serial.println(battery.strongestCell + 1);

  Serial.print("VOLTAGE IMBALANCE: ");
  Serial.print(battery.imbalance * 1000.0f, 2);
  Serial.println(" mV");

  Serial.print("ADAPTIVE THRESHOLD: ");
  Serial.print(battery.adaptiveThreshold * 1000.0f, 2);
  Serial.println(" mV");

  Serial.print("DISCHARGE RATE: ");
  Serial.print(battery.dischargeRate, 5);
  Serial.println(" V/min");

  Serial.print("IMBALANCE TREND: ");

  switch (imbalanceTrend) {

    case TREND_INCREASING:
      Serial.println("INCREASING");
      break;

    case TREND_DECREASING:
      Serial.println("DECREASING");
      break;

    case TREND_STABLE:
      Serial.println("STABLE");
      break;

    default:
      Serial.println("INITIALIZING");
      break;
  }

  Serial.print("RED LED: ");
  Serial.println(battery.protectionWarning ? "BLINKING" : "OFF");

  Serial.print("GREEN LED: ");
  Serial.println(battery.protectionWarning ? "OFF" : "ON");

  Serial.println("======================================");
}

// ======================================================
// 11. MQTT TELEMETRY
// ======================================================

const char* getImbalanceTrendName() {

  switch (imbalanceTrend) {

    case TREND_INCREASING:
      return "INCREASING";

    case TREND_DECREASING:
      return "DECREASING";

    case TREND_STABLE:
      return "STABLE";

    default:
      return "INITIALIZING";
  }
}

void maintainMQTT(unsigned long now) {

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (mqttClient.connected()) {
    mqttClient.loop();
    return;
  }

  if (now - lastMQTTAttempt < MQTT_RETRY_INTERVAL) {
    return;
  }

  lastMQTTAttempt = now;

  if (mqttClient.connect(MQTT_CLIENT_ID)) {
    Serial.println("MQTT connected");
  }
  else {
    Serial.print("MQTT connection failed, state: ");
    Serial.println(mqttClient.state());
  }
}

void publishBatteryData() {

  if (!mqttClient.connected()) {
    return;
  }

  char payload[512];

  int length = snprintf(
    payload,
    sizeof(payload),
    "{\"uptimeMs\":%lu,"
    "\"cells\":["
      "{\"voltage\":%.3f,\"soc\":%.1f},"
      "{\"voltage\":%.3f,\"soc\":%.1f},"
      "{\"voltage\":%.3f,\"soc\":%.1f},"
      "{\"voltage\":%.3f,\"soc\":%.1f}],"
    "\"averageVoltage\":%.3f,"
    "\"averageSOC\":%.1f,"
    "\"weakestCell\":%u,"
    "\"strongestCell\":%u,"
    "\"imbalanceMv\":%.2f,"
    "\"adaptiveThresholdMv\":%.2f,"
    "\"dischargeRateVPerMin\":%.5f,"
    "\"trend\":\"%s\","
    "\"lowVoltage\":%s,"
    "\"overVoltage\":%s,"
    "\"imbalanceWarning\":%s,"
    "\"protectionWarning\":%s}",
    millis(),
    battery.cellVoltage[0], battery.cellSOC[0],
    battery.cellVoltage[1], battery.cellSOC[1],
    battery.cellVoltage[2], battery.cellSOC[2],
    battery.cellVoltage[3], battery.cellSOC[3],
    battery.averageVoltage,
    battery.averageSOC,
    battery.weakestCell + 1,
    battery.strongestCell + 1,
    battery.imbalance * 1000.0f,
    battery.adaptiveThreshold * 1000.0f,
    battery.dischargeRate,
    getImbalanceTrendName(),
    battery.lowVoltage ? "true" : "false",
    battery.overVoltage ? "true" : "false",
    battery.imbalanceWarning ? "true" : "false",
    battery.protectionWarning ? "true" : "false"
  );

  if (length > 0 && length < sizeof(payload)) {
    if (!mqttClient.publish(MQTT_TOPIC, payload)) {
      Serial.println("MQTT publish failed");
    }
  }
  else {
    Serial.println("MQTT payload exceeded its buffer");
  }
}

// ======================================================
// 12. SETUP
// ======================================================

void setup() {

  Serial.begin(115200);

  // Configure ADC
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  // Configure input pins
  for (uint8_t i = 0; i < NUM_CELLS; i++) {
    pinMode(CELL_PINS[i], INPUT);
  }

  // Configure LEDs
  pinMode(RED_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);

  digitalWrite(RED_LED, LOW);
  digitalWrite(GREEN_LED, LOW);

  // Initialize LCD I2C
  Wire.begin(LCD_SDA, LCD_SCL);

  lcd.init();
  lcd.backlight();

  // Initial fixed LCD layout
  writeLCDRow(0, "BMS: INITIALIZING");
  writeLCDRow(1, "C1:--.--V C2:--.--V");
  writeLCDRow(2, "C3:--.--V C4:--.--V");
  writeLCDRow(3, "I:---mV T:---mV");

  Serial.println();
  Serial.println("MODULAR BMS STARTED");
  Serial.println("ESP32 INITIALIZED");
  Serial.println("FOUR CELL MODE");

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, "", 6);
  mqttClient.setServer(MQTT_BROKER, 1883);
  mqttClient.setBufferSize(512);
  mqttClient.setSocketTimeout(1);
  Serial.println("Connecting to Wokwi WiFi for MQTT telemetry");

  lastSampleTime = millis();
  lastLCDTime = millis();
  lastBlinkTime = millis();
}

// ======================================================
// 13. MAIN LOOP
// ======================================================

void loop() {

  unsigned long now = millis();

  maintainMQTT(now);

  // Read and analyze battery every second.
  if (now - lastSampleTime >= SAMPLE_INTERVAL) {

    lastSampleTime = now;

    analyzeBattery();

    analyzeImbalanceTrend();

    updateAdaptiveThreshold(now);

    updateProtection();

    // Store data for next comparison.
    previousImbalance = battery.imbalance;
    previousAverageVoltage = battery.averageVoltage;
    previousMeasurementTime = now;

    hasPreviousSample = true;

    printBatteryReport();
    publishBatteryData();
  }

  // LED blinking without blocking other operations.
  updateLEDs(now);

  // LCD values update without changing the layout.
  updateLCD(now);
}
