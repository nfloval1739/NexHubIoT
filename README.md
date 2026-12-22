# NexHubIoT

[![CI](https://github.com/nfloval1739/NexHubIoT/actions/workflows/ci.yml/badge.svg)](https://github.com/nfloval1739/NexHubIoT/actions/workflows/ci.yml)
[![Licence: MIT](https://img.shields.io/badge/Licence-MIT-blue.svg)](LICENSE)

Official client library for **NexHub** (`my.govalid.org`) and **RoomHub** (`roomhub.me`). Send live sensor readings, instant alarms, and offline history over verified HTTPS, receive confirmed remote switches, momentary triggers, sliders, and text commands, and optionally accept sub-second commands over verified MQTTS.

Every connection **checks the server certificate by default**, so a board only ever talks to the real server and its device token cannot be intercepted in transit.

## Supported hardware

Boards with built-in Wi-Fi and TLS:

* **ESP32 family** (ESP32, ESP32-S2, ESP32-S3, ESP32-C3, ESP32-C6) — full features including MQTT push and phone Wi-Fi setup page
* **ESP8266** (NodeMCU, Wemos D1 Mini) — HTTPS sync, offline history, and phone Wi-Fi setup page
* **Raspberry Pi Pico W / Pico 2 W** (Arduino core by Earle Philhower, or MicroPython 1.23+) — full features including MQTT push and phone Wi-Fi setup page
* **Arduino UNO R4 WiFi** — HTTPS sync and offline history
* **Raspberry Pi / Linux / desktop** (Python 3 with `micropython/nexhub_iot.py`)

Classic 8-bit boards without Wi-Fi/TLS (such as the Arduino UNO R3) are not supported, so every device talks over TLS.

## Installation

### Arduino IDE
1. Download `NexHubIoT-1.3.1.zip` from the [GitHub Releases](https://github.com/nfloval1739/NexHubIoT/releases) page (or from your RoomHub/NexHub dashboard) and install it via **Sketch → Include Library → Add .ZIP Library…**.
2. Install **ArduinoJson** (version 7 or newer) from the Library Manager.
3. Optional — for sub-second commands over MQTT push (ESP32 and Pico W): install **PubSubClient** (`>= 2.8`) and add `#include <PubSubClient.h>` **above** `#include <NexHubIoT.h>`.
4. ESP32: the HTTPS + setup stack is large. If the sketch does not fit in the default 1.25 MB partition, select **Tools → Partition Scheme → Huge APP**. You can also define `NEXHUB_IOT_DISABLE_SETUP` or `NEXHUB_IOT_DISABLE_PUSH` before including `NexHubIoT.h` to omit features you do not need.

### PlatformIO
```ini
lib_deps =
  bblanchon/ArduinoJson@^7.0.0
  https://github.com/nfloval1739/NexHubIoT.git#v1.3.1
  ; Optional for instant MQTT push on ESP32 / Pico W:
  ; knolleary/PubSubClient@^2.8
```
On ESP32, add `board_build.partitions = huge_app.csv` when enabling both MQTT push and the setup portal.

Raspberry Pi Pico W requires the Earle Philhower core:
```ini
platform = https://github.com/maxgerhardt/platform-raspberrypi.git
board = rpipicow
board_build.core = earlephilhower
```

### MicroPython (Pico W / ESP32, MicroPython 1.23 or newer)
Copy `micropython/nexhub_iot.py` onto the board, or install it directly with `mip`:
```python
import mip
mip.install("github:nfloval1739/NexHubIoT/micropython/nexhub_iot.py")
```

## Quick start (Arduino C++)

### NexHub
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
  hub.sendEvery(10000, "temp", 26.4f);
  hub.loop();
}
```

### RoomHub (`roomhub.me`)
Pass `NEXHUB_IOT_ROOMHUB_ENDPOINT` as the second argument:
```cpp
#include <PubSubClient.h>  // Optional: enables <1 s MQTT push on ESP32 / Pico W
#include <NexHubIoT.h>

NexHubIoT hub("rh_iot_YOUR_DEVICE_KEY", NEXHUB_IOT_ROOMHUB_ENDPOINT);
```
See the included RoomHub examples:
* **examples/RoomHubWaterTank** — ultrasonic water tank with local overflow protection, remote pump toggle, and instant low-water alert.
* **examples/RoomHubGate** — instant gate trigger (`onTrigger`) and relay switch over MQTT push.
* **examples/RoomHubSetupPortal** — zero-reflash captive-portal Wi-Fi setup surviving kost Wi-Fi password rotations.
* **examples/ConnectionCheck** — verifies Wi-Fi, NTP clock, TLS certificate verification, and device token via `hub.ping(&ms)`.

## Key v1.3 features

### Instant events (`event()` / `sendNow()`)
Do not wait for the next sync interval when a smoke detector trips or a tank runs dry:
```cpp
if (smokePpm > 250.0f) {
  hub.event("smoke_ppm", smokePpm);  // sends straight away (rate-limited to 1 per 2 s)
}
```

### Offline history
While Wi-Fi or the server is unreachable, the board stores timestamped snapshots of numeric and boolean channels every 60 s (configurable via `hub.setHistoryInterval(ms)`, `0` to disable; up to 24 snapshots, or 6 on UNO R4). Once the server reconnects and advertises `"history"`, snapshots upload oldest-first within the server's `max_body` limit. A snapshot too large to ever fit in `max_body` is dropped rather than retried for ever. The UNO R4 WiFi has no NTP clock, so it timestamps snapshots with the server's clock and starts saving them after its first successful sync.

### Instant commands over MQTT push (ESP32 & Pico W)
Include `<PubSubClient.h>` **above** `<NexHubIoT.h>`. Whenever the server advertises `push.mqtt` in a sync response (as RoomHub does when MQTT is active), the board maintains a verified TLS MQTT connection automatically, runs pushed commands immediately (at most once, deduplicated with HTTP sync), and sends an immediate `ack` sync. Disable at runtime with `hub.setPushEnabled(false)` or at compile time with `#define NEXHUB_IOT_DISABLE_PUSH`.

### Phone Wi-Fi setup page (ESP32, ESP8266 & Pico W)
Deploy boards without hardcoding Wi-Fi passwords or device tokens:
```cpp
NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);

void setup() {
  hub.setSetupButton(0, true);      // hold BOOT/FLASH at start-up to open setup
  hub.setSetupFallback(600000);     // reopen automatically after 10 min offline
  hub.beginWithSetup("RoomHub-Sensor", "change-this-password");  // 8-63 characters, different per site
}
```
The setup password must be 8–63 characters. A password of the wrong length is refused (the page does not open) instead of opening an unprotected network. Use a different password for each site: anyone who knows it can change the board's Wi-Fi and token while the page is open.

The board opens a WPA2 access point with a captive portal showing nearby Wi-Fi networks, the board's MAC address (useful for MikroTik hotspot whitelisting), and fields for Wi-Fi SSID, password, and device token. Leaving the token blank preserves the previously saved token when updating only the Wi-Fi password, and leaving the password blank for the same network keeps the saved password when updating only the token. Call `hub.forgetSettings()` to erase stored credentials.

### Wi-Fi auto-reconnect, network diagnostics & status LED
Call `hub.loop()` on every pass of Arduino `loop()`:
* **Automatic Wi-Fi recovery:** enables `WiFi.setAutoReconnect(true)` (ESP32/ESP8266) and retries every 15 s (`hub.setWiFiReconnectInterval(ms)`).
* **Network diagnostics:** reports RSSI, MAC address, and local IP (`net`) by default (`hub.setReportNetwork(false)` to disable). RoomHub uses the reported MAC address to whitelist the board on MikroTik hotspots automatically.
* **Wi-Fi state callback & heartbeat LED:** `hub.onWiFiChange([](bool up) { ... })`, `hub.wifiRSSI()`, `hub.macAddress()`, and `hub.setStatusLed(pin)` (non-blocking double-blink when connected).

## Quick start (MicroPython / Python 3)

```python
import time
from nexhub_iot import NexHubIoT, ROOMHUB_ENDPOINT

hub = NexHubIoT("rh_iot_YOUR_DEVICE_KEY", endpoint=ROOMHUB_ENDPOINT, firmware_version="1.3.0")
hub.connect_wifi("MyWiFi", "MyPassword")
hub.ensure_time()                      # certificates need the real date
hub.on_toggle("pump_on", lambda on: print("pump", on))
hub.on_trigger("gate", lambda: print("open gate"))

while True:
    if hub.ensure_wifi():
        hub.set("water_level_pct", 82.5)
        if not hub.sync():
            print("Sync failed:", hub.last_error)
        elif hub.history_pending:
            time.sleep_ms(1000)  # more offline snapshots waiting: send the next batch soon
            continue
    time.sleep_ms(max(hub.sync_interval_ms, hub.retry_after_ms))
```

MicroPython v1.3 also supports `hub.event(key, value)`, `hub.send_now()`, `hub.record_history()`, `hub.handle_commands(cmds)`, `hub.server_supports(feature)`, `hub.push_config`, `hub.history_pending`, `hub.retry_after_ms`, `hub.mac_address()`, and `hub.ping()`. `event()` / `send_now()` sync at most once every 2 s; a sooner call waits out the rest of the 2 s first. If the board is offline or the server asked for a longer pause, they return `False` and the event goes with the next `sync()`.

## Security (TLS)

* **Certificate check on by default.** The library trusts Google Trust Services (GTS Root R1, R4), Let's Encrypt (ISRG Root X1, X2), and SSL.com. ESP8266 uses a lighter set of six roots to save RAM.
* **The clock is set over NTP** before the first connection because certificates are only valid between two dates. Change servers with `hub.setTimeServers("ntp.example.org")`.
* **The UNO R4 WiFi** checks certificates in its Wi-Fi module against that module's built-in root store.
* **Your own server:** `hub.setCACert(myRootPem)` (C++) or `NexHubIoT(token, endpoint, ca_pem=my_root_pem)` (Python).
* **Testing only:** `hub.setInsecureTLS(true)` / `insecure=True` switches the check off and prints a warning. Never ship a device like that.
* See `tools/update_root_ca.md` for how the root list is generated and verified.

## Restoring switches after a power cut

On start-up the library applies, once, the switch/slider/text values last set from the server (through your `onToggle` / `onSlider` / `onText` callbacks), so a pump that was on comes back on. After that only new commands change outputs, so local buttons are never overridden. Turn it off with `hub.setRestoreDesiredState(false)` (C++) or `restore_desired=False` (Python).

## Troubleshooting

| Message (`hub.lastError()` / `hub.last_error`) | What to do |
| :--- | :--- |
| `Waiting for network time (NTP)…` | The network blocks NTP. Try another network or `setTimeServers(...)`. |
| `TLS failed (certificate or network)…` | Check the endpoint address. Networks that intercept HTTPS break verification. |
| `HTTP 401` | TLS works, but the token is wrong or was rotated. Issue a new token on the device page. |
| `HTTP 413` | Offline history batch was too large; the library halves the batch automatically (and drops a single snapshot the server can never accept). |
| `HTTP 429` | Syncing faster than allowed; the library backs off and waits at least the server's `retry_after_ms`. |

## Wire protocol

See [PROTOCOL.md](PROTOCOL.md) for the complete v1.3 specification (`POST /api/v1/iot/sync/`, `GET /api/v1/iot/ping/`, command deduplication, offline history, and optional MQTT push).

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## Licence

MIT, see [LICENSE](LICENSE).
