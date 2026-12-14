// Viewer-only telemetry example (temperature & humidity sensor)
#include <NexHubIoT.h>

NexHubIoT hub("nxh_dev_REPLACE_WITH_YOUR_TOKEN");

void setup() {
  Serial.begin(115200);
  // Optional: hub.setStatusLed(LED_BUILTIN);
  hub.setSyncInterval(10000);
  hub.connectWiFi("YOUR_WIFI_SSID", "YOUR_WIFI_PASSWORD");
}

void loop() {
  hub.sendEvery(10000, "temp", 23.8f);
  hub.sendEvery(10000, "humidity", 55.0f);
  // hub.loop() also handles Wi-Fi auto-reconnect automatically — call it every pass.
  hub.loop();
}
