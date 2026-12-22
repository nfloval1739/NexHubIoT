// RoomHub water tank + pump controller (ESP32, ESP8266, Pico W, UNO R4 WiFi).
//
// Reads water level, obeys remote pump commands from RoomHub, pushes instant
// alerts on low water or full tank, and stops the pump locally before the tank
// overflows, or when the level sensor stops answering — even when the internet is down.
#include <NexHubIoT.h>

const int TRIG_PIN = 5;
const int ECHO_PIN = 18;
const int PUMP_PIN = 2;

const float TANK_EMPTY_CM = 120.0f;  // distance from sensor when tank is empty
const float TANK_FULL_CM  = 20.0f;   // distance from sensor when tank is full
const float OVERFLOW_PCT  = 95.0f;   // local safety shut-off threshold
const float LOW_WATER_PCT = 20.0f;   // push an immediate alert below this level

NexHubIoT hub("rh_iot_REPLACE_WITH_YOUR_DEVICE_KEY", NEXHUB_IOT_ROOMHUB_ENDPOINT);

bool pumpRunning = false;
bool lowAlertSent = false;
uint8_t failedReadings = 0;
uint32_t lastMeasureMs = 0;

void setPump(bool on) {
  pumpRunning = on;
  digitalWrite(PUMP_PIN, on ? HIGH : LOW);
  hub.set("pump_on", pumpRunning);
}

float readWaterLevelPct() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  unsigned long us = pulseIn(ECHO_PIN, HIGH, 30000UL);
  if (us == 0) return -1.0f;  // no echo
  float cm = (us * 0.0343f) / 2.0f;
  float pct = 100.0f * (TANK_EMPTY_CM - cm) / (TANK_EMPTY_CM - TANK_FULL_CM);
  if (pct < 0.0f) pct = 0.0f;
  if (pct > 100.0f) pct = 100.0f;
  return pct;
}

void setup() {
  Serial.begin(115200);
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(PUMP_PIN, OUTPUT);
  setPump(false);

  hub.setFirmwareVersion("1.0.0");
  hub.setDebug(true);
  hub.connectWiFi("YOUR_KOS_WIFI", "YOUR_WIFI_PASSWORD");

  hub.onToggle("pump_on", [](bool on) {
    // Local safety beats any remote command if the tank is already full.
    float pct = readWaterLevelPct();
    if (on && pct >= OVERFLOW_PCT) {
      Serial.println("Refusing pump ON: tank is full.");
      setPump(false);  // RoomHub shows this value, not the refused one
      return;
    }
    setPump(on);
  });
}

void loop() {
  uint32_t now = millis();
  if (lastMeasureMs == 0 || (now - lastMeasureMs) >= 5000) {
    lastMeasureMs = now;
    float pct = readWaterLevelPct();
    if (pct < 0.0f) {
      // Without a level nobody notices a full tank: stop after 30 s without a reading.
      if (failedReadings < 6) failedReadings++;
      if (failedReadings == 6 && pumpRunning) {
        Serial.println("Level sensor does not answer: stopping pump.");
        setPump(false);
        hub.sendNow();
      }
    } else {
      failedReadings = 0;
      hub.set("water_level_pct", pct);

      // Local overflow protection runs even without Wi-Fi.
      if (pumpRunning && pct >= OVERFLOW_PCT) {
        Serial.println("Tank full: stopping pump locally.");
        setPump(false);
        hub.event("water_level_pct", pct);
      }

      if (pct < LOW_WATER_PCT && !lowAlertSent) {
        lowAlertSent = true;
        hub.event("water_level_pct", pct);
      } else if (pct >= LOW_WATER_PCT + 5.0f) {
        lowAlertSent = false;
      }
    }
  }

  hub.loop();
}
