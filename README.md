# NexHubIoT

Official Tier-1 IoT client library for **NexHub** (`nexhub.earth`). Push live sensor telemetry and receive remote toggles, momentary buttons, sliders, and text commands directly from any NexHub IoT block over HTTPS — no MQTT broker or port forwarding required.

## Supported Hardware (Tier 1 — Native Wi-Fi & TLS)

* **ESP32 family** (ESP32, ESP32-S2, ESP32-S3, ESP32-C3, ESP32-C6)
* **ESP8266** (NodeMCU, Wemos D1 Mini)
* **Arduino UNO R4 WiFi**
* **Raspberry Pi Pico W / Pico 2 W** (Arduino core & MicroPython)
* **Raspberry Pi / Linux** (Python 3 via `micropython/nexhub_iot.py` or plain HTTPS REST)

> Classic 8-bit boards without native Wi-Fi/TLS (such as Arduino UNO R3) are intentionally unsupported so every device communicates strictly over TLS.

## Installation

### Arduino IDE
1. Open **Sketch → Include Library → Manage Libraries...**
2. Search for **NexHubIoT** (or install this folder via **Add .ZIP Library...**).
3. Ensure **ArduinoJson (v7+)** is installed.

### PlatformIO
Add to `platformio.ini`:
```ini
lib_deps =
  bblanchon/ArduinoJson@^7.0.0
  https://github.com/nfloval/NexHubIoT.git
```

### MicroPython (Pico W / ESP32)
Copy `micropython/nexhub_iot.py` onto your board's filesystem.

## Quick Start (Arduino C++)

```cpp
#include <NexHubIoT.h>

NexHubIoT hub("nxh_dev_YOUR_DEVICE_TOKEN");

void setup() {
  Serial.begin(115200);
  pinMode(2, OUTPUT);
  hub.connectWiFi("MyWiFi", "MyPassword");
  hub.onToggle("pump", [](bool on) { digitalWrite(2, on ? HIGH : LOW); });
}

void loop() {
  hub.sendEvery(5000, "temp", 26.4f);
  hub.loop();
}
```

## Wire Protocol (`POST https://my.govalid.org/api/v1/iot/sync/`)

Any HTTPS-capable device can talk to NexHub directly:

```http
POST /api/v1/iot/sync/ HTTP/1.1
Authorization: Bearer nxh_dev_YOUR_DEVICE_TOKEN
Content-Type: application/json

{
  "fw": "1.0.0",
  "state": { "temp": 26.4, "pump": false },
  "acks": [{ "id": "cmd-uuid", "ok": true }]
}
```

Response:
```json
{
  "success": true,
  "data": {
    "server_time": 1796376000,
    "next_sync_ms": 5000,
    "desired": { "pump": true },
    "commands": [
      { "id": "cmd-uuid", "channel": "pump", "value": true, "mode": "stateful" }
    ]
  }
}
```
