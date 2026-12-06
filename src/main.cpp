#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <string>
#include <config.h>

#define MQTT_MAX_MESSAGE_SIZE 1024
#include <PubSubClient.h>

//
// Type definitions
//
struct RGB {
  int r, g, b;

  RGB multiply(float scalar) {
    return { (int)((float)r * scalar), (int)((float)g * scalar), (int)((float)b * scalar) };
  }
};

enum ConnectivityStatus {
  DISCONNECTED,
  WIFI,
  MQTT
};

enum ChargerStatus {
  INITIALIZING,
  READY,
  CHARGING,
  FULL,
  ERROR
};

//
// Function declaration
//
void mqttCallback(char* topic, byte* payload, unsigned int length);
uint64_t getCurrentMillis();

//
// Time-keeping
//
volatile uint32_t previousMillis = 0UL;
volatile uint32_t rolloverCount = 0UL;

//
// Wi-Fi / MQTT
//
WiFiClient wifiClient;
PubSubClient mqttClient(MQTT_ADDRESS, MQTT_PORT, mqttCallback, wifiClient);
String mqttName;
uint64_t lastWifiConnectionAttempt = 0UL;
bool wifiInitialized = false;
std::string discoveryMessage;

//
// Settings
//
volatile float brightness = 1.0f;
volatile bool nightMode = false;

//
// Status pins
//
bool initialized = false;
volatile bool statusChanged = false;
volatile uint64_t lastPinToggle = 0UL;

void IRAM_ATTR statusPinISR() {
  lastPinToggle = ((uint64_t)rolloverCount << 32) | millis();
  statusChanged = true;
}

//
// State machine
//
volatile ConnectivityStatus connectivityStatus = DISCONNECTED;
volatile ChargerStatus chargerStatus = INITIALIZING;

uint8 previousPinStatus = 0b00;
ChargerStatus previousChargerStatus = INITIALIZING;
ChargerStatus preliminaryChargerStatus = INITIALIZING;
uint64_t lastPreliminaryChargerStatusChange = 0UL;
bool preliminaryStatusApplied = false;

RGB ledColor = {255, 0, 0};
int lastLedColorChange = getCurrentMillis();
void setLedPins(RGB color, bool fresh) {
  if (fresh) {
    ledColor = color;
    lastLedColorChange = getCurrentMillis();
  }

  RGB actualColor = color.multiply(brightness);
  analogWrite(LED_PIN_R, actualColor.r);
  analogWrite(LED_PIN_G, actualColor.g);
  analogWrite(LED_PIN_B, actualColor.b);
}

void setLedColor() {
  RGB color;
  switch (chargerStatus) {
    case ERROR:
      color = COLOR_ERROR;
    break;
    case READY:
      switch (connectivityStatus) {
        case DISCONNECTED:
          color = COLOR_NO_WIFI;
          break;
        case WIFI:
          color = COLOR_NO_MQTT;
          break;
        case MQTT:
          color = COLOR_READY;
          break;
      }
    break;
    case CHARGING:
      color = COLOR_CHARGING;
    break;
    case FULL:
      color = COLOR_FULL;
    break;
  }
  setLedPins(color, true);
}

void setConnectivityStatus(ConnectivityStatus status) {
  if (connectivityStatus == status) return;
  connectivityStatus = status;
  setLedColor();
}

void setChargerStatus(ChargerStatus status) {
  if (chargerStatus == status) return;
  chargerStatus = status;
  setLedColor();
}

//
// Setup and loop
//
void setup() {
  pinMode(STATUS_PIN_1, INPUT);
  pinMode(STATUS_PIN_2, INPUT);

  pinMode(LED_PIN_R, OUTPUT);
  pinMode(LED_PIN_G, OUTPUT);
  pinMode(LED_PIN_B, OUTPUT);

  setLedColor();

  attachInterrupt(STATUS_PIN_1, statusPinISR, CHANGE);
  attachInterrupt(STATUS_PIN_2, statusPinISR, CHANGE);

  IPAddress lanAddress, lanGateway, lanSubnet;
  lanAddress.fromString(LAN_ADDRESS);
  lanGateway.fromString(LAN_GATEWAY);
  lanSubnet.fromString(LAN_SUBNET);
  WiFi.config(lanAddress, lanGateway, lanSubnet);
  WiFi.mode(WIFI_STA);

  mqttName = BOARD "-" MQTT_USERNAME "-";
  uint8_t mac[6];
  WiFi.macAddress(mac);
  for (int i = 0; i < 6; ++i) mqttName += String(mac[i], 16);
}

void loop() {
  uint64_t currentMillis = getCurrentMillis();

  if (WiFi.status() != WL_CONNECTED) {
    // Try to connect to the WiFi network
    setConnectivityStatus(DISCONNECTED);
    if (!wifiInitialized || currentMillis - lastWifiConnectionAttempt > 5000) {
      wifiInitialized = true;
      lastWifiConnectionAttempt = currentMillis;
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
  } else if (!mqttClient.connected()) {
    // Try to connect to the MQTT server
    setConnectivityStatus(WIFI);
    if (mqttClient.connect((char*)mqttName.c_str(), MQTT_USERNAME, MQTT_PASSWORD, MQTT_BASE "available", 0, true, "offline")) {
      mqttClient.subscribe(MQTT_BASE "brightness");
      mqttClient.subscribe(MQTT_BASE "night_mode");

      mqttClient.publish(MQTT_BASE "available", "online", true);

      mqttClient.publish(MQTT_BASE "charging", "off", true);
      mqttClient.publish(MQTT_BASE "full", "off", true);
      mqttClient.publish(MQTT_BASE "error", "off", true);

      discoveryMessage = {"{\"name\": \"Charging\", \"state_topic\": \"" MQTT_BASE "charging\", \"availability_topic\": \"" MQTT_BASE "available\", \"payload_available\": \"online\", \"payload_not_available\": \"offline\", \"payload_on\": \"on\", \"payload_off\": \"off\", \"device_class\": \"battery_charging\", \"retain\": true, \"unique_id\": \"wireless_charger_charging\", \"device\": {\"identifiers\": [\"" DEVICE_ID "\"], \"name\": \"" DEVICE_NAME "\", \"model\": \"" DEVICE_NAME "\", \"manufacturer\": \"" DEVICE_MANUFACTURER "\"}}"};
      mqttClient.publish_P("homeassistant/binary_sensor/" DEVICE_ID "/charging/config", (uint8_t*)discoveryMessage.c_str(), discoveryMessage.length(), true);
      discoveryMessage = {"{\"name\": \"Full\", \"state_topic\": \"" MQTT_BASE "full\", \"availability_topic\": \"" MQTT_BASE "available\", \"payload_available\": \"online\", \"payload_not_available\": \"offline\", \"payload_on\": \"on\", \"payload_off\": \"off\", \"icon\": \"mdi:battery-check\", \"retain\": true, \"unique_id\": \"wireless_charger_full\", \"device\": {\"identifiers\": [\"" DEVICE_ID "\"], \"name\": \"" DEVICE_NAME "\", \"model\": \"" DEVICE_NAME "\", \"manufacturer\": \"" DEVICE_MANUFACTURER "\"}}"};
      mqttClient.publish_P("homeassistant/binary_sensor/" DEVICE_ID "/full/config", (uint8_t*)discoveryMessage.c_str(), discoveryMessage.length(), true);
      discoveryMessage = {"{\"name\": \"Error\", \"state_topic\": \"" MQTT_BASE "error\", \"availability_topic\": \"" MQTT_BASE "available\", \"payload_available\": \"online\", \"payload_not_available\": \"offline\", \"payload_on\": \"on\", \"payload_off\": \"off\", \"device_class\": \"problem\", \"entity_category\": \"diagnostic\", \"retain\": true, \"unique_id\": \"wireless_charger_error\", \"device\": {\"identifiers\": [\"" DEVICE_ID "\"], \"name\": \"" DEVICE_NAME "\", \"model\": \"" DEVICE_NAME "\", \"manufacturer\": \"" DEVICE_MANUFACTURER "\"}}"};
      mqttClient.publish_P("homeassistant/binary_sensor/" DEVICE_ID "/error/config", (uint8_t*)discoveryMessage.c_str(), discoveryMessage.length(), true);
      discoveryMessage = {"{\"name\": \"Night Mode\", \"state_topic\": \"" MQTT_BASE "night_mode\", \"command_topic\": \"" MQTT_BASE "night_mode/set\", \"payload_on\": \"on\", \"payload_off\": \"off\", \"optimistic\": true, \"retain\": true, \"unique_id\": \"wireless_charger_night_mode\", \"device\": {\"identifiers\": [\"" DEVICE_ID "\"], \"name\": \"" DEVICE_NAME "\", \"model\": \"" DEVICE_NAME "\", \"manufacturer\": \"" DEVICE_MANUFACTURER "\"}}"};
      mqttClient.publish_P("homeassistant/switch/" DEVICE_ID "/night_mode/config", (uint8_t*)discoveryMessage.c_str(), discoveryMessage.length(), true);
      discoveryMessage = {"{\"name\": \"Brightness\", \"state_topic\": \"" MQTT_BASE "brightness\", \"command_topic\": \"" MQTT_BASE "brightness/set\", \"min\": 0, \"max\": 100, \"step\": 1, \"optimistic\": true, \"retain\": true, \"unique_id\": \"wireless_charger_brightness\", \"device\": {\"identifiers\": [\"" DEVICE_ID "\"], \"name\": \"" DEVICE_NAME "\", \"model\": \"" DEVICE_NAME "\", \"manufacturer\": \"" DEVICE_MANUFACTURER "\"}}"};
      mqttClient.publish_P("homeassistant/number/" DEVICE_ID "/brightness/config", (uint8_t*)discoveryMessage.c_str(), discoveryMessage.length(), true);

    }
  } else {
    // Handle MQTT loop
    setConnectivityStatus(MQTT);
    if (chargerStatus != previousChargerStatus) {
      previousChargerStatus = chargerStatus;
      switch (previousChargerStatus) {
        case INITIALIZING:
        case READY:
          mqttClient.publish(MQTT_BASE "charging", "off", true);
          mqttClient.publish(MQTT_BASE "full", "off", true);
          mqttClient.publish(MQTT_BASE "error", "off", true);
          break;
        case CHARGING:
          mqttClient.publish(MQTT_BASE "charging", "on", true);
          mqttClient.publish(MQTT_BASE "full", "off", true);
          mqttClient.publish(MQTT_BASE "error", "off", true);
          break;
        case FULL:
          mqttClient.publish(MQTT_BASE "charging", "on", true);
          mqttClient.publish(MQTT_BASE "full", "on", true);
          mqttClient.publish(MQTT_BASE "error", "off", true);
          break;
        case ERROR:
          mqttClient.publish(MQTT_BASE "charging", "off", true);
          mqttClient.publish(MQTT_BASE "full", "off", true);
          mqttClient.publish(MQTT_BASE "error", "on", true);
          break;
      }
    }
    mqttClient.loop();
  }

  if (nightMode && lastLedColorChange != 0UL) {
    int delta = currentMillis - lastLedColorChange;
    float percentage = (float)delta / 1000.0f;
    percentage *= -percentage;
    percentage += 1;
    if (percentage <= 0) {
      percentage = 0;
      lastLedColorChange = 0UL;
    }
    setLedPins(ledColor.multiply(percentage), false);
  }

  if (statusChanged && currentMillis - lastPinToggle >= 5UL) {
    statusChanged = false;

    uint8 pinsStatus = ((digitalRead(STATUS_PIN_1) & 1) << 1) | (digitalRead(STATUS_PIN_2) & 1);

    initialized = true;

    ChargerStatus previousPreliminaryChargerStatus = preliminaryChargerStatus;
    if (initialized) {
      switch (pinsStatus) {
        case 0b00:
          preliminaryChargerStatus = READY;
          break;
        case 0b01:
          preliminaryChargerStatus = CHARGING;
          break;
        case 0b10:
          if (preliminaryChargerStatus != ERROR || currentMillis - lastPinToggle >= 1000UL)
            preliminaryChargerStatus = READY;
          break;
        case 0b11:
          if (previousPinStatus == 0b01)
            preliminaryChargerStatus = FULL;
          else
            preliminaryChargerStatus = ERROR;
          break;
      }
    }
    if (preliminaryChargerStatus != previousPreliminaryChargerStatus) {
      lastPreliminaryChargerStatusChange = currentMillis;
      preliminaryStatusApplied = false;
    }

    previousPinStatus = pinsStatus;
  }
  if (!preliminaryStatusApplied && currentMillis - lastPreliminaryChargerStatusChange >= 250UL) {
    preliminaryStatusApplied = true;
    setChargerStatus(preliminaryChargerStatus);
  }

  if (chargerStatus == ERROR && currentMillis - lastPinToggle >= 1000UL) {
    statusChanged = true;
  }

  delay(10);
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  if (std::strcmp(topic, MQTT_BASE "brightness") == 0) {
    if (length == 0 || length > 3) return;
    int requestedBrightness = 0;
    for (unsigned int i = 0; i < length; ++i) {
      requestedBrightness *= 10;
      int digit = payload[i] - '0';
      if (digit < 0 || digit > 9) return;
      requestedBrightness += digit;
    }
    brightness = (float)requestedBrightness / 100.0f;
    setLedPins(ledColor, true);
  } else if (std::strcmp(topic, MQTT_BASE "night_mode") == 0) {
    if (length == 2 && payload[0] == 'o' && payload[1] == 'n') {
      nightMode = true;
      setLedPins(ledColor, true);
    } else if (length == 3 && payload[0] == 'o' && payload[1] == 'f' && payload[2] == 'f') {
      nightMode = false;
      setLedPins(ledColor, true);
    }
  }
}

uint64_t getCurrentMillis() {
  noInterrupts();
  uint32_t currentMillis = millis();
  if (currentMillis < previousMillis) rolloverCount++;
  previousMillis = currentMillis;
  uint64_t actualMillis = ((uint64_t)rolloverCount << 32) | currentMillis;
  interrupts();
  return actualMillis;
}