#include <Arduino.h>
#include "secrets.h"
#include <DHTesp.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <esp_system.h>

namespace {
constexpr char WIFI_SSID[] = PROJECT_WIFI_SSID;
constexpr char WIFI_PASSWORD[] = PROJECT_WIFI_PASSWORD;
constexpr char MQTT_HOST[] = PROJECT_MQTT_HOST;
constexpr uint16_t MQTT_PORT = PROJECT_MQTT_PORT;
constexpr char MQTT_USER[] = PROJECT_MQTT_USER;
constexpr char MQTT_PASSWORD[] = PROJECT_MQTT_PASSWORD;
constexpr char USER_TOPIC[] = "ttpu/nazirov/greenhouse";
constexpr char COMMAND_TOPIC[] = "ttpu/nazirov/greenhouse/cmd";
constexpr char TELEMETRY_TOPIC[] = "ttpu/nazirov/greenhouse/telemetry";
constexpr char SUMMARY_TOPIC[] = "ttpu/nazirov/greenhouse/summary";
constexpr char STATUS_TOPIC[] = "ttpu/nazirov/greenhouse/status";

constexpr uint8_t SOIL_PIN = 34;
constexpr uint8_t LIGHT_PIN = 33;
constexpr uint8_t DHT_PIN = 15;
constexpr uint8_t PUMP_PIN = 26;
constexpr uint8_t GROW_LIGHT_PIN = 27;
constexpr uint8_t FAN_PIN = 14;
constexpr unsigned long SENSOR_INTERVAL_MS = 5000;
constexpr unsigned long MQTT_RETRY_MS = 5000;
constexpr unsigned long PUMP_PULSE_MS = 2000;
constexpr unsigned long PUMP_COOLDOWN_MS = 15000;
constexpr int SOIL_DRY_THRESHOLD = 35;
constexpr int LIGHT_LOW_THRESHOLD = 30;
constexpr float FAN_TEMP_THRESHOLD_C = 30.0f;

WiFiClient networkClient;
PubSubClient mqttClient(networkClient);
DHTesp dht;

int soilPercent = 0;
int lightPercent = 0;
int lightRaw = 0;
float temperatureC = NAN;
float humidityPercent = NAN;
bool autoMode = true;
bool pumpOn = false;
bool growLightOn = false;
bool fanOn = false;
bool pumpPulseActive = false;
bool mqttAttempted = false;
bool sensorReadComplete = false;
unsigned long lastMqttAttempt = 0;
unsigned long lastSensorRead = 0;
unsigned long pumpStartedAt = 0;
unsigned long lastPumpStoppedAt = 0;

void setOutputs() {
  digitalWrite(PUMP_PIN, pumpOn ? HIGH : LOW);
  digitalWrite(GROW_LIGHT_PIN, growLightOn ? HIGH : LOW);
  digitalWrite(FAN_PIN, fanOn ? HIGH : LOW);
}

void publishStatus() {
  if (!mqttClient.connected()) {
    return;
  }

  char status[96];
  snprintf(status, sizeof(status),
           "mode=%s,pump=%s,light=%s,fan=%s",
           autoMode ? "auto" : "manual",
           pumpOn ? "on" : "off",
           growLightOn ? "on" : "off",
           fanOn ? "on" : "off");
  mqttClient.publish(STATUS_TOPIC, status, true);
}

void publishTelemetry() {
  if (!mqttClient.connected() || !sensorReadComplete) {
    return;
  }

  char temperature[16];
  char humidity[16];
  if (isnan(temperatureC)) {
    snprintf(temperature, sizeof(temperature), "null");
  } else {
    snprintf(temperature, sizeof(temperature), "%.1f", temperatureC);
  }
  if (isnan(humidityPercent)) {
    snprintf(humidity, sizeof(humidity), "null");
  } else {
    snprintf(humidity, sizeof(humidity), "%.1f", humidityPercent);
  }

  char payload[240];
  snprintf(payload, sizeof(payload),
           "{\"soil_pct\":%d,\"light_pct\":%d,\"light_raw\":%d,"
           "\"temp_c\":%s,\"humidity_pct\":%s,\"mode\":\"%s\","
           "\"pump\":\"%s\",\"grow_light\":\"%s\",\"fan\":\"%s\"}",
           soilPercent, lightPercent, lightRaw, temperature, humidity,
           autoMode ? "auto" : "manual",
           pumpOn ? "on" : "off",
           growLightOn ? "on" : "off",
           fanOn ? "on" : "off");

  if (mqttClient.publish(TELEMETRY_TOPIC, payload, true)) {
    Serial.println("MQTT: JSON-показания обновлены");
  } else {
    Serial.println("Telemetry publish failed");
  }
}

void publishSummary() {
  if (!mqttClient.connected() || !sensorReadComplete) {
    return;
  }

  char temperature[24];
  char humidity[24];
  if (isnan(temperatureC)) {
    snprintf(temperature, sizeof(temperature), "нет данных");
  } else {
    snprintf(temperature, sizeof(temperature), "%.1f °C", temperatureC);
  }
  if (isnan(humidityPercent)) {
    snprintf(humidity, sizeof(humidity), "нет данных");
  } else {
    snprintf(humidity, sizeof(humidity), "%.1f%%", humidityPercent);
  }

  char summary[384];
  snprintf(summary, sizeof(summary),
           "ПОКАЗАНИЯ ТЕПЛИЦЫ\r\n"
           "Почва: %d%% (%s)\r\n"
           "Освещённость: %d%% (%s)\r\n"
           "Температура: %s\r\n"
           "Влажность воздуха: %s\r\n"
           "Режим: %s\r\n"
           "Насос: %s | Лампа: %s | Вентилятор: %s",
           soilPercent, soilPercent < SOIL_DRY_THRESHOLD ? "сухо" : "норма",
           lightPercent, lightPercent < LIGHT_LOW_THRESHOLD ? "темно" : "достаточно",
           temperature, humidity,
           autoMode ? "автоматический" : "ручной",
           pumpOn ? "ВКЛ" : "ВЫКЛ",
           growLightOn ? "ВКЛ" : "ВЫКЛ",
           fanOn ? "ВКЛ" : "ВЫКЛ");

  if (mqttClient.publish(SUMMARY_TOPIC, summary, true)) {
    Serial.println();
    Serial.println(summary);
    Serial.println();
  } else {
    Serial.println("Не удалось отправить понятную сводку по MQTT");
  }
}

void readSensors() {
  const int soilRaw = analogRead(SOIL_PIN);
  soilPercent = map(soilRaw, 0, 4095, 0, 100);
  soilPercent = constrain(soilPercent, 0, 100);

  lightRaw = analogRead(LIGHT_PIN);
  lightPercent = map(lightRaw, 0, 4095, 0, 100);
  lightPercent = constrain(lightPercent, 0, 100);

  const TempAndHumidity climate = dht.getTempAndHumidity();
  if (!isnan(climate.temperature) && !isnan(climate.humidity)) {
    temperatureC = climate.temperature;
    humidityPercent = climate.humidity;
  } else {
    Serial.print("DHT22: нет данных — ");
    Serial.println(dht.getStatusString());
  }
  sensorReadComplete = true;
}

void updateAutomaticControl() {
  if (!autoMode || !sensorReadComplete) {
    return;
  }

  const unsigned long now = millis();
  if (pumpPulseActive && now - pumpStartedAt >= PUMP_PULSE_MS) {
    pumpOn = false;
    pumpPulseActive = false;
    lastPumpStoppedAt = now;
  } else if (!pumpPulseActive && !pumpOn &&
             soilPercent < SOIL_DRY_THRESHOLD &&
             now - lastPumpStoppedAt >= PUMP_COOLDOWN_MS) {
    pumpOn = true;
    pumpPulseActive = true;
    pumpStartedAt = now;
  }

  growLightOn = lightPercent < LIGHT_LOW_THRESHOLD;
  fanOn = !isnan(temperatureC) && temperatureC >= FAN_TEMP_THRESHOLD_C;
  setOutputs();
}

void setAutoMode(bool enabled) {
  autoMode = enabled;
  pumpPulseActive = false;
  if (autoMode) {
    pumpOn = false;
    setOutputs();
    updateAutomaticControl();
  } else {
    pumpOn = false;
    setOutputs();
  }
  publishStatus();
}

void enterManualMode() {
  autoMode = false;
  pumpOn = false;
  pumpPulseActive = false;
  setOutputs();
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  if (String(topic) != COMMAND_TOPIC) {
    return;
  }

  String command;
  command.reserve(length);
  for (unsigned int i = 0; i < length; ++i) {
    command += static_cast<char>(payload[i]);
  }
  command.trim();
  command.toLowerCase();
  Serial.print("Получена команда: ");
  Serial.println(command);

  if (command == "mode:auto") {
    setAutoMode(true);
  } else if (command == "mode:manual") {
    setAutoMode(false);
  } else if (command == "pump:on" || command == "pump:off") {
    enterManualMode();
    pumpOn = command == "pump:on";
    setOutputs();
    publishStatus();
  } else if (command == "light:on" || command == "light:off") {
    enterManualMode();
    growLightOn = command == "light:on";
    setOutputs();
    publishStatus();
  } else if (command == "fan:on" || command == "fan:off") {
    enterManualMode();
    fanOn = command == "fan:on";
    setOutputs();
    publishStatus();
  } else if (command == "status") {
    publishStatus();
    publishTelemetry();
    publishSummary();
  } else {
    Serial.println("Unknown command");
  }
}

void connectMqttIfNeeded() {
  if (mqttClient.connected() ||
      (mqttAttempted && millis() - lastMqttAttempt < MQTT_RETRY_MS)) {
    return;
  }

  mqttAttempted = true;
  lastMqttAttempt = millis();
  const uint32_t chipId = static_cast<uint32_t>(ESP.getEfuseMac());
  const String clientId =
      String("gh-") + String(chipId, HEX) + String(esp_random(), HEX);

  Serial.print("Connecting to MQTT...");
  if (mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASSWORD,
                         STATUS_TOPIC, 0, true, "offline")) {
    Serial.println("connected");
    mqttClient.subscribe(COMMAND_TOPIC);
    mqttClient.publish(STATUS_TOPIC, "online", true);
    publishStatus();
    publishTelemetry();
    publishSummary();
  } else {
    Serial.print("failed, MQTT state=");
    Serial.println(mqttClient.state());
  }
}

void handleCommandSerialHelp() {
  Serial.print("MQTT command topic: ");
  Serial.println(COMMAND_TOPIC);
  Serial.println("Commands: mode:auto, mode:manual, pump:on/off,");
  Serial.println("          light:on/off, fan:on/off, status");
  Serial.print("Telemetry topic: ");
  Serial.println(TELEMETRY_TOPIC);
  Serial.print("Readable summary topic: ");
  Serial.println(SUMMARY_TOPIC);
}
}  // namespace

void setup() {
  Serial.begin(115200);
  pinMode(PUMP_PIN, OUTPUT);
  pinMode(GROW_LIGHT_PIN, OUTPUT);
  pinMode(FAN_PIN, OUTPUT);
  setOutputs();
  dht.setup(DHT_PIN, DHTesp::DHT22);
  analogReadResolution(12);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
  }
  Serial.println();
  Serial.print("ESP32 IP: ");
  Serial.println(WiFi.localIP());

  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(384);
  handleCommandSerialHelp();
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
    delay(250);
    return;
  }

  connectMqttIfNeeded();
  mqttClient.loop();
  updateAutomaticControl();

  if (millis() - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = millis();
    readSensors();
    updateAutomaticControl();
    publishTelemetry();
    publishSummary();
    publishStatus();
  }
}
