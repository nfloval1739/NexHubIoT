// ConnectionCheck: proves the board can reach NexHub over a verified TLS
// connection. Open the Serial Monitor at 115200 baud.
//
//   1. Fill in your Wi-Fi name, password and device token below.
//   2. Upload. You should see "Clock set" and then "Connected to NexHub".
//
// Messages you might see instead:
//   "Waiting for network time"  NTP (UDP port 123) is blocked: try another network
//                               or hub.setTimeServers("your.ntp.server").
//   "TLS failed ..."            the certificate check failed: check the endpoint
//                               address, or that your network is not intercepting HTTPS.
//   "HTTP 401"                  TLS works, but the token is wrong (make a new one
//                               on the device page).
#include <NexHubIoT.h>

const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
const char* DEVICE_TOKEN  = "nxh_dev_REPLACE_WITH_YOUR_TOKEN";

NexHubIoT hub(DEVICE_TOKEN);

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.print("NexHubIoT ");
  Serial.println(NEXHUB_IOT_VERSION);
  hub.setDebug(true);
#ifdef LED_BUILTIN
  hub.setStatusLed(LED_BUILTIN);  // double-blink heartbeat when Wi-Fi is connected
#endif
  hub.onWiFiChange([](bool connected) {
    Serial.println(connected ? "Wi-Fi is up" : "Wi-Fi dropped — auto-reconnecting...");
  });
  if (!hub.connectWiFi(WIFI_SSID, WIFI_PASSWORD)) {
    Serial.println("Wi-Fi did not connect yet: check SSID and password (loop() will retry).");
    return;
  }
  uint32_t ms = 0;
  if (hub.ping(&ms)) {
    Serial.print("Connected to NexHub over a verified TLS connection (");
    Serial.print(ms);
    Serial.println(" ms).");
  } else {
    Serial.print("Not connected (HTTP ");
    Serial.print(hub.lastHttpStatus());
    Serial.print("): ");
    Serial.println(hub.lastError());
  }
}

void loop() {
  hub.loop();
}
