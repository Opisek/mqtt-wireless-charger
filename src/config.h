#define BOARD "ESP8266"

#define WIFI_SSID "SSID"
#define WIFI_PASSWORD "PASSWORD"
#define LAN_ADDRESS "10.0.0.3"
#define LAN_GATEWAY "10.0.0.1"
#define LAN_SUBNET "255.255.0.0"

#define MQTT_ADDRESS "10.0.0.2"
#define MQTT_PORT 1883
#define MQTT_USERNAME "USERNAME"
#define MQTT_PASSWORD "PASSWORD"

#define MQTT_BASE "bedroom/wireless-charger/"

#define DEVICE_NAME "Wireless Charger"
#define DEVICE_ID "wireless-charger"
#define DEVICE_MANUFACTURER "Your name here <3"

#define STATUS_PIN_1 5
#define STATUS_PIN_2 4
#define LED_PIN_R 14
#define LED_PIN_G 13
#define LED_PIN_B 12

#define COLOR_ERROR {255, 0, 0}
#define COLOR_NO_WIFI {30, 0, 255}
#define COLOR_NO_MQTT {0, 0, 255}
#define COLOR_READY {0, 20, 255}
#define COLOR_CHARGING {255, 30, 0}
#define COLOR_FULL {0, 255, 0}