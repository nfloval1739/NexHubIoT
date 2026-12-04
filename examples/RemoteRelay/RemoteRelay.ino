// Controls-only example (relay toggle + PWM dimmer slider)
#include <NexHubIoT.h>

const int LED_PIN = 2;
NexHubIoT hub("nxh_dev_REPLACE_WITH_YOUR_TOKEN");

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  hub.setSyncInterval(3000);
  hub.connectWiFi("YOUR_WIFI_SSID", "YOUR_WIFI_PASSWORD");

  hub.onToggle("light", [](bool on) {
    digitalWrite(LED_PIN, on ? HIGH : LOW);
  });

  hub.onSlider("brightness", [](float pct) {
    int duty = constrain((int)(pct * 2.55f), 0, 255);
    analogWrite(LED_PIN, duty);
  });
}

void loop() {
  hub.loop();
}
