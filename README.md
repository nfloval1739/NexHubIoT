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
1. Download `NexHubIoT-1.3.2.zip` from the [GitHub Releases](https://github.com/nfloval1739/NexHubIoT/releases) page (or from your RoomHub/NexHub dashboard) and install it via **Sketch → Include Library → Add .ZIP Library…**.
2. Install **ArduinoJson** (version 7 or newer) from the Library Manager.
3. Optional — for sub-second commands over MQTT push (ESP32 and Pico W): install **PubSubClient** (`>= 2.8`) and add `#include <PubSubClient.h>` **above** `#include <NexHubIoT.h>`.
4. ESP32: the HTTPS + setup stack is large. If the sketch does not fit in the default 1.25 MB partition, select **Tools → Partition Scheme → Huge APP**. You can also define `NEXHUB_IOT_DISABLE_SETUP` or `NEXHUB_IOT_DISABLE_PUSH` before including `NexHubIoT.h` to omit features you do not need.

### PlatformIO
```ini
lib_deps =
  bblanchon/ArduinoJson@^7.0.0
  https://github.com/nfloval1739/NexHubIoT.git#v1.3.2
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
* **examples/RoomHubWaterTank** — ultrasonic water tank with local overflow protection (also when the sensor fails), remote pump toggle, and instant low-water alert.
* **examples/RoomHubGate** — instant gate trigger (`onTrigger`) and relay switch over MQTT push.
* **examples/RoomHubSetupPortal** — zero-reflash captive-portal Wi-Fi setup surviving kos Wi-Fi password changes.
* **examples/ConnectionCheck** — verifies Wi-Fi, NTP clock, TLS certificate verification, and device token via `hub.ping(&ms)`.

## Key v1.3 features

### Instant events (`event()` / `sendNow()`)
Do not wait for the next sync interval when a smoke detector trips or a tank runs dry:
```cpp
static bool alarm = false;
bool smoke = smokePpm > 250.0f;
if (smoke != alarm) {  // when it starts and when it ends
  alarm = smoke;
  hub.event("smoke_ppm", smokePpm);  // sends straight away
}
```
Up to 5 events in a row go out 2 s apart; after that the library sends one every 5 s, so a sketch that calls `event()` all the time stays within the server's rate limit and always sends the latest value. An event that cannot be sent is tried again after 5, 10, 20… s.

### Offline history
While Wi-Fi or the server is unreachable, the board stores timestamped snapshots of numeric and boolean channels every 60 s (configurable via `hub.setHistoryInterval(ms)`, `0` to disable; up to 24 snapshots, or 6 on UNO R4). Once the server reconnects and advertises `"history"`, snapshots upload oldest-first within the server's `max_body` limit. A snapshot too large to ever fit in `max_body` is dropped rather than retried for ever. The UNO R4 WiFi has no NTP clock, so it timestamps snapshots with the server's clock and starts saving them after its first successful sync.

### Instant commands over MQTT push (ESP32 & Pico W)
Include `<PubSubClient.h>` **above** `<NexHubIoT.h>`. Whenever the server advertises `push.mqtt` in a sync response (as RoomHub does when MQTT is active), the board maintains a verified TLS MQTT connection automatically, runs pushed commands immediately (at most once, deduplicated with HTTP sync), and sends an immediate `ack` sync. On a network that blocks the MQTT port, the board tries less and less often (at most 5 s per attempt, up to 10 minutes apart) and keeps working by polling. Disable at runtime with `hub.setPushEnabled(false)` or at compile time with `#define NEXHUB_IOT_DISABLE_PUSH`.

### Phone Wi-Fi setup page (ESP32, ESP8266 & Pico W)
Deploy boards without hardcoding Wi-Fi passwords or device tokens:
```cpp
NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);

void setup() {
  hub.setSetupButton(0, true);      // hold BOOT/FLASH for 3 s while running to open setup
  hub.setSetupFallback(600000);     // reopen automatically after 10 min offline
  hub.beginWithSetup("RoomHub-Sensor", "change-this-password");  // 8-63 characters, different per site
}
```
Do not hold BOOT/FLASH while switching the board on: the chip then waits for a new sketch and nothing runs. A button on another pin also works at start-up. The status LED (`setStatusLed`) blinks quickly while the page is open.

If the board cannot connect with what was typed, the page comes back within a minute and says so. A page opened with the button closes after 5 minutes without use. When the page opened because the saved Wi-Fi is unreachable, the board returns to it by itself as soon as it is back (the Pico W checks every few minutes, because its radio cannot do both at once).

The setup password must be 8–63 characters. A password of the wrong length is refused (the page does not open) instead of opening an unprotected network. Use a different password for each site: anyone who knows it can change the board's Wi-Fi and token while the page is open.

The board opens a WPA2 access point with a captive portal showing nearby Wi-Fi networks, the board's MAC address (useful for MikroTik hotspot whitelisting), and fields for Wi-Fi SSID, password, and device token. Leaving the token blank preserves the previously saved token when updating only the Wi-Fi password, and leaving the password blank for the same network keeps the saved password when updating only the token. Call `hub.forgetSettings()` to erase stored credentials.

> **EEPROM on ESP8266 and Pico W:** the settings use bytes 3840–4095 of the emulated EEPROM. If your sketch uses `EEPROM` too, call `EEPROM.begin(4096)` and stay below address 3840: a smaller size erases everything above it, including the saved Wi-Fi. (Define `NEXHUB_IOT_EEPROM_OFFSET` to move them.) The ESP32 keeps them apart from the sketch's data.

### Wi-Fi auto-reconnect, network diagnostics & status LED
Call `hub.loop()` on every pass of Arduino `loop()`. While Wi-Fi, NTP or the server is unreachable it returns quickly, so your sketch keeps running; an actual connection attempt can take a few seconds (up to 10 s when a server does not answer), so keep safety functions such as an overflow stop in hardware or in code that tolerates that pause.
* **Automatic Wi-Fi recovery:** enables `WiFi.setAutoReconnect(true)` (ESP32/ESP8266) and retries every 15 s (`hub.setWiFiReconnectInterval(ms)`). The Pico W first looks in the background whether the network is there, because joining holds up the sketch on that board. Networks without a password work on every board.
* **Network diagnostics:** reports RSSI, MAC address, and local IP (`net`) by default (`hub.setReportNetwork(false)` to disable). RoomHub uses the reported MAC address to whitelist the board on MikroTik hotspots automatically.
* **Wi-Fi state callback & heartbeat LED:** `hub.onWiFiChange([](bool up) { ... })`, `hub.wifiRSSI()`, `hub.macAddress()`, and `hub.setStatusLed(pin)` (non-blocking double-blink when connected, quick blinking while the setup page is open).

## Quick start (MicroPython / Python 3)

```python
import time
from nexhub_iot import NexHubIoT, ROOMHUB_ENDPOINT

hub = NexHubIoT("rh_iot_YOUR_DEVICE_KEY", endpoint=ROOMHUB_ENDPOINT, firmware_version="1.0.0")
hub.connect_wifi("MyWiFi", "MyPassword")
hub.ensure_time()                      # certificates need the real date
hub.on_toggle("pump_on", lambda on: print("pump", on))
hub.on_trigger("gate", lambda: print("open gate"))

while True:
    if hub.ensure_wifi():
        hub.set("water_level_pct", 82.5)
        if not hub.sync():
            print("Sync failed:", hub.last_error)
    # The interval the server asked for; shorter when something is waiting, longer after errors.
    time.sleep(hub.next_delay_ms / 1000)
```

MicroPython v1.3 also supports `hub.event(key, value)`, `hub.send_now()`, `hub.record_history()`, `hub.handle_commands(cmds)`, `hub.server_supports(feature)`, `hub.push_config`, `hub.next_delay_ms`, `hub.history_pending`, `hub.retry_after_ms`, `hub.mac_address()`, and `hub.ping()`. `event()` / `send_now()` send up to 5 events 2 s apart (a sooner call waits out the rest of the 2 s), then one every 5 s. When an event cannot go out now (offline, too many events, the server asked for a pause, or called inside a control callback) they return `False` and it goes with the next `sync()`.

## Security (TLS)

* **Certificate check on by default.** The library trusts Google Trust Services (GTS Root R1, R4), Let's Encrypt (ISRG Root X1, X2), and SSL.com. ESP8266 uses a lighter set of six roots to save RAM.
* **The clock is set over NTP** before the first connection because certificates are only valid between two dates. Change servers with `hub.setTimeServers("ntp.example.org")`.
* **The UNO R4 WiFi** checks certificates in its Wi-Fi module against that module's built-in root store.
* **Your own server:** `hub.setCACert(myRootPem)` (C++) or `NexHubIoT(token, endpoint, ca_pem=my_root_pem)` (Python).
* **Testing only:** `hub.setInsecureTLS(true)` / `insecure=True` switches the check off and prints a warning. Never ship a device like that.
* See `tools/update_root_ca.md` for how the root list is generated and verified.

## Rules for callbacks and channels

* A command runs **at most once**. Keep callbacks short; `hub.set()` and `hub.event()` may be used inside them. `hub.syncNow()` inside a callback is postponed until the callback has finished.
* A callback may refuse a command by reporting the real value, for example `hub.set("pump_on", false)` when the tank is full.
* A board has at most 16 channels and 16 controls; the serial monitor warns when a sketch uses more. Channel names start with a letter, then letters, digits or `_` (at most 48). Texts are cut to 160 characters.
* A sensor library that returns `NAN` for a failed reading is fine: it is sent as "no reading".

## Restoring switches after a power cut

On start-up the library applies, once, the switch/slider/text values last set from the server (through your `onToggle` / `onSlider` / `onText` callbacks), so a pump that was on comes back on. After that only new commands change outputs, so local buttons are never overridden. Turn it off with `hub.setRestoreDesiredState(false)` (C++) or `restore_desired=False` (Python).

## Troubleshooting

| Message (`hub.lastError()` / `hub.last_error`) | What to do |
| :--- | :--- |
| `Waiting for network time (NTP)…` | The network blocks NTP. Try another network or `setTimeServers(...)`. |
| `TLS failed (certificate or network)…` | Check the endpoint address. Networks that intercept HTTPS break verification. |
| `No reply from the server (timed out)` (UNO R4 WiFi) | The connection was made but no answer came. The library tries again by itself. |
| `HTTP 401` | TLS works, but the token is wrong or was rotated. Issue a new token on the device page. |
| `HTTP 413` | Offline history batch was too large; the library halves the batch automatically (and drops a single snapshot the server can never accept). |
| `HTTP 429` | Syncing faster than allowed; the library backs off and waits at least the server's `retry_after_ms`. |

## Testing

`python3 -m unittest discover -s tests` tests the Python client. `tests/host/run.sh` runs the C++ library on your computer as an ESP32, ESP8266, Pico W and UNO R4 WiFi against a simulated router, server and phone (needs a C++17 compiler).

## Wire protocol

See [PROTOCOL.md](PROTOCOL.md) for the complete v1.3 specification (`POST /api/v1/iot/sync/`, `GET /api/v1/iot/ping/`, command deduplication, offline history, and optional MQTT push).

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

## Licence

MIT, see [LICENSE](LICENSE).
