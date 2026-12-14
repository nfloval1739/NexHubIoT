# NexHubIoT

Official client library for **NexHub IoT blocks** (`nexhub.earth`). Push live sensor readings and receive remote switches, buttons, sliders and text messages from any NexHub hub, over HTTPS. No MQTT broker or port forwarding needed.

Every connection **checks the server certificate**, so a board only ever talks to the real NexHub server and its device token cannot be captured on the way.

## Supported hardware

Boards with built-in Wi-Fi and TLS:

* **ESP32 family** (ESP32, ESP32-S2, ESP32-S3, ESP32-C3, ESP32-C6)
* **ESP8266** (NodeMCU, Wemos D1 Mini)
* **Arduino UNO R4 WiFi**
* **Raspberry Pi Pico W / Pico 2 W** (Arduino core by Earle Philhower, or MicroPython)
* **Raspberry Pi / Linux / desktop** (Python 3 with `micropython/nexhub_iot.py`, or plain HTTPS)

Classic 8-bit boards without Wi-Fi/TLS (such as the Arduino UNO R3) are not supported, so every device talks over TLS.

## Installation

### Arduino IDE
1. **Sketch → Include Library → Manage Libraries…**, search for **NexHubIoT** and install it. (Or download the .zip from your NexHub IoT device page and use **Add .ZIP Library…**.)
2. Install **ArduinoJson** (version 7 or newer) from the Library Manager.
3. ESP32: the HTTPS stack is large. If the sketch does not fit, pick **Tools → Partition Scheme → Huge APP**.

### PlatformIO
```ini
lib_deps =
  bblanchon/ArduinoJson@^7.0.0
  nexhub/NexHubIoT@^1.2.0
```
Raspberry Pi Pico W needs the Earle Philhower core:
```ini
platform = https://github.com/maxgerhardt/platform-raspberrypi.git
board = rpipicow
board_build.core = earlephilhower
```

### MicroPython (Pico W / ESP32, MicroPython 1.23 or newer)
Copy `micropython/nexhub_iot.py` onto the board, or install it with `mip`:
```python
import mip
mip.install("github:nfloval/NexHubIoT/micropython/nexhub_iot.py")
```

## Quick start (Arduino C++)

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

Start with **examples/ConnectionCheck**: it runs `hub.ping(&ms)` to verify Wi-Fi, NTP clock, TLS certificate verification, and device token, and prints the round-trip latency or exact failure reason.

## Wi-Fi Auto-Reconnect & Status Helpers

Call `hub.loop()` on every pass of Arduino `loop()`:

* **Automatic Wi-Fi recovery:** enables `WiFi.setAutoReconnect(true)` (ESP32/ESP8266) and retries `WiFi.disconnect()` + `WiFi.begin()` every 15 s (customisable via `hub.setWiFiReconnectInterval(ms)`).
* **Wi-Fi state callback & RSSI:** `hub.onWiFiChange([](bool up) { ... })` and `hub.wifiRSSI()`.
* **Optional heartbeat LED:** `hub.setStatusLed(LED_BUILTIN)` produces a non-blocking double-blink when connected and turns off when Wi-Fi drops.
* **MicroPython:** call `hub.ensure_wifi()` before `hub.sync()` in your loop, and `hub.ping()` to test connectivity.

## Quick start (MicroPython)

```python
import time
from nexhub_iot import NexHubIoT

hub = NexHubIoT("nxh_dev_YOUR_DEVICE_TOKEN")
hub.connect_wifi("MyWiFi", "MyPassword")
hub.ensure_time()                      # certificates need the real date
hub.on_control("pump", lambda on: print("pump", on))

while True:
    hub.set("temp", 24.5)
    if not hub.sync():
        print("Sync failed:", hub.last_error)
    time.sleep_ms(hub.sync_interval_ms)
```

## Security (TLS)

* **Certificate check on by default.** The library trusts the root certificates that can sign NexHub's certificates: Google Trust Services (GTS Root R1, R4), Let's Encrypt (ISRG Root X1, X2) and SSL.com. NexHub sits behind Cloudflare, which may switch between these authorities, so all of them are bundled. ESP8266 uses a lighter set of six to save RAM.
* **The clock is set over NTP** before the first connection, because certificates are only valid between two dates. If NTP (UDP port 123) is blocked, use `hub.setTimeServers("ntp.example.org")`.
* **The UNO R4 WiFi** checks certificates in its Wi-Fi module, against that module's own root store.
* **Your own server:** `hub.setCACert(myRootPem)` (C++) or `NexHubIoT(token, endpoint, ca_pem=my_root_pem)` (Python).
* **Testing only:** `hub.setInsecureTLS(true)` / `insecure=True` switches the check off and prints a warning. Never ship a device like that: anyone on the network path could then read the device token.
* The root list is generated from a trusted store and checked against the live servers: see `tools/update_root_ca.md`.

## Restoring switches after a power cut

On start-up the library applies, once, the switch/slider/text values last set from NexHub (through your `onToggle` / `onSlider` / `onText` callbacks), so a pump that was on comes back on. After that only new commands change outputs, so local buttons are never overridden. Turn it off with `hub.setRestoreDesiredState(false)` (C++) or `restore_desired=False` (Python).

## Troubleshooting

| Message (`hub.lastError()` / `hub.last_error`) | What to do |
| :--- | :--- |
| `Waiting for network time (NTP)…` | The network blocks NTP. Try another network or `setTimeServers(...)`. |
| `TLS failed (certificate or network)…` | Check the endpoint address. Networks that intercept HTTPS (some schools and offices) break the check: use another network. |
| `HTTP 401` | TLS works, but the token is wrong or was replaced. Make a new token on the device page. |
| `HTTP 429` | Syncing faster than your plan allows; the library slows down automatically. |

## Wire protocol (`POST https://my.govalid.org/api/v1/iot/sync/`)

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

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## Licence

MIT, see [LICENSE](LICENSE).
