// Combined Viewer + Remote Control example for ESP32 / ESP8266 / UNO R4 WiFi / Pico W
#include <NexHubIoT.h>

const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char* DEVICE_TOKEN  = "nxh_dev_REPLACE_WITH_YOUR_TOKEN";

const int RELAY_PIN = 2;

NexHubIoT hub(DEVICE_TOKEN);

void setup() {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);

  hub.setDebug(true);
  hub.setFirmwareVersion("1.0.0");
  hub.setSyncInterval(5000);
  hub.connectWiFi(WIFI_SSID, WIFI_PASSWORD);

  hub.onToggle("pump", [](bool on) {
    digitalWrite(RELAY_PIN, on ? HIGH : LOW);
    Serial.print("Water pump -> ");
    Serial.println(on ? "ON" : "OFF");
  });

  hub.onTrigger("mist", []() {
    Serial.println("Misting pulse triggered!");
    digitalWrite(RELAY_PIN, HIGH);
    delay(500);
    digitalWrite(RELAY_PIN, LOW);
  });
}

void loop() {
  // Replace with your real sensor readings (e.g. DHT22 / BME280 / analog moisture)
  hub.sendEvery(5000, "temp", 26.4f);
  hub.sendEvery(5000, "moisture", 62.0f);
  hub.loop();
}
