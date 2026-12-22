// RoomHub zero-reflash Wi-Fi setup portal (ESP32, ESP8266, Raspberry Pi Pico W).
//
// No Wi-Fi password or device token is hardcoded in this sketch.
// - On first boot, the board opens a Wi-Fi network ("RoomHub-Sensor") with a
//   phone-friendly setup page showing the board's MAC address (useful for
//   MikroTik hotspot whitelisting).
// - If the kos Wi-Fi password later changes and the board stays offline for
//   10 minutes, it reopens the setup page automatically so staff can update
//   Wi-Fi without reflashing (leaving the device token blank keeps the stored one).
// - Holding the setup button for 3 seconds while the board is running also opens
//   the setup page. (Do not hold BOOT/FLASH while switching the board on: the chip
//   then waits for a new sketch instead of starting this one.)
// - The status LED blinks quickly while the setup page is open.
#include <NexHubIoT.h>

const int SETUP_BUTTON_PIN = 0;  // BOOT button on ESP32 / FLASH button on ESP8266
#ifdef LED_BUILTIN
const int STATUS_LED_PIN = LED_BUILTIN;
#else
const int STATUS_LED_PIN = 2;
#endif

// Empty token: entered on the phone setup page and stored in flash.
NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);

void setup() {
  Serial.begin(115200);
  hub.setFirmwareVersion("1.0.0");
  hub.setDebug(true);
  hub.setSetupButton(SETUP_BUTTON_PIN, true);  // LOW when pressed; hold for 3 s
  hub.setSetupFallback(600000);                // reopen setup after 10 min offline
  hub.setStatusLed(STATUS_LED_PIN);

  // WPA2 password for the temporary setup network: 8-63 characters, and a
  // different one for each site (anyone who knows it can change Wi-Fi and token
  // while the page is open). A wrong length keeps the page closed.
  hub.beginWithSetup("RoomHub-Sensor", "change-this-password");

  hub.onToggle("power", [](bool on) {
    Serial.print("Relay -> ");
    Serial.println(on ? "ON" : "OFF");
  });
}

void loop() {
  // Replace with your real sensor reading.
  hub.sendEvery(30000, "temperature_c", 26.4f);
  hub.sendEvery(30000, "humidity_pct", 58.0f);
  hub.loop();
}
