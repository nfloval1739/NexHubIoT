// RoomHub instant gate & relay controller (ESP32 or Raspberry Pi Pico W).
//
// Putting #include <PubSubClient.h> ABOVE #include <NexHubIoT.h> enables
// instant commands over verified MQTTS (~1 s latency) automatically whenever
// RoomHub advertises MQTT push, while keeping HTTPS sync as fallback.
#include <PubSubClient.h>
#include <NexHubIoT.h>

const int GATE_RELAY_PIN  = 2;
const int LIGHT_RELAY_PIN = 4;
const uint32_t GATE_PULSE_MS = 1500;

NexHubIoT hub("rh_iot_REPLACE_WITH_YOUR_DEVICE_KEY", NEXHUB_IOT_ROOMHUB_ENDPOINT);

bool gatePulsing = false;
uint32_t gatePulseStartMs = 0;

void setup() {
  Serial.begin(115200);
  pinMode(GATE_RELAY_PIN, OUTPUT);
  pinMode(LIGHT_RELAY_PIN, OUTPUT);
  digitalWrite(GATE_RELAY_PIN, LOW);
  digitalWrite(LIGHT_RELAY_PIN, LOW);

  hub.setFirmwareVersion("1.3.0");
  hub.setDebug(true);
  hub.connectWiFi("YOUR_KOST_WIFI", "YOUR_WIFI_PASSWORD");

  // Momentary trigger: opens the gate for GATE_PULSE_MS without blocking loop().
  hub.onTrigger("gate", []() {
    Serial.println("Opening gate...");
    digitalWrite(GATE_RELAY_PIN, HIGH);
    gatePulsing = true;
    gatePulseStartMs = millis();
  });

  // Stateful switch: restored automatically after a power cut.
  hub.onToggle("power", [](bool on) {
    digitalWrite(LIGHT_RELAY_PIN, on ? HIGH : LOW);
  });
}

void loop() {
  if (gatePulsing && (millis() - gatePulseStartMs) >= GATE_PULSE_MS) {
    digitalWrite(GATE_RELAY_PIN, LOW);
    gatePulsing = false;
    Serial.println("Gate relay released.");
  }

  hub.loop();
}
