# Changelog

## 1.3.2 (December 2026)

Bug fixes; no function removed. Sketches written for 1.3.x build unchanged. One behaviour changed: the setup button now also works while the board is running (hold it for 3 seconds).

**Commands**
- **A command never runs twice.** A callback that called `syncNow()` (or `event()` in Python) could run the same pushed command again, for example open a gate twice. Commands are remembered before they run, the last 24 instead of 12, and a sync asked for inside a callback waits until the callback is finished.
- **A callback can refuse a command.** When it reported another value with `set()` ("tank full, pump stays off"), the library overwrote it and the dashboard showed the pump as on.
- A lost MQTT connection is followed by an early sync, so commands sent in between arrive at once. The server may send an unconfirmed command again (PROTOCOL.md §2.3).

**The sketch keeps running when the network does not**
- **Blocked MQTT port**: attempts took up to 30 s each, 61% of the time. Now at most 5 s, further and further apart (up to 10 minutes).
- **Blocked NTP**: the clock is set in the background. It used to stop the sketch for 10 s at a time.
- **ESP32**: a stalled TLS handshake is given up after 10 s instead of 120 s.
- **UNO R4 WiFi and Pico W**: reconnecting no longer stops the sketch most of the time while Wi-Fi is down.

**Alarms**
- A sketch that calls `event()` continuously was refused by RoomHub's rate limit and then stayed quiet for up to a minute. Events are now spaced out (5 quickly, then one every 5 s).
- An event or command result that could not be sent is tried again within seconds, not at the next normal interval.

**Wi-Fi**
- **Pico W: the board notices when the router disappears** and reconnects. It kept believing it was connected, and never came back, until it was restarted.
- **Pico W and UNO R4 WiFi: networks without a password** can be joined.

**Setup page**
- The phone now really receives the "Settings saved" page: the setup network used to vanish at the same moment.
- **A mistyped Wi-Fi password brings the page back within a minute**, with an explanation (it took 10 minutes). Passwords shorter than 8 characters are refused straight away.
- **Pico W**: the page no longer closes at once when opened by `startSetup()` or because the saved Wi-Fi is unreachable.
- **The setup button** works while the board is running. Holding BOOT/FLASH at start-up, as documented before, puts the chip in upload mode instead.
- After entering another device token, readings and command results of the old device are no longer sent for the new one.
- **ESP8266 and Pico W**: saving the settings no longer erases what the sketch keeps in `EEPROM`. Settings saved by 1.3.0 and 1.3.1 are still read.

**Values**
- `set()`, `sendEvery()` and `event()` accept every number type. Natural lines such as `hub.set("uptime", millis() / 1000)`, `hub.event("people", 3)` and `hub.sendEvery(10000, "volt", analogRead(34) * 3.3 / 4095)` did not compile on the ESP32.
- Text with bytes that are not UTF-8 no longer makes the server refuse every request.
- Using too many channels or controls, or an invalid channel name, is reported on the serial monitor.
- The time zone chosen by the sketch is kept when the clock is set (ESP32, ESP8266).

**Python / MicroPython**
- `NaN` and infinity are sent as "no reading"; they made the server refuse the whole request, so commands did not arrive either.
- New `next_delay_ms` says how long to sleep in the main loop, with back-off after errors. The example in the README now also runs on a Raspberry Pi (it used `time.sleep_ms`, which only exists in MicroPython).
- An unexpected reply no longer stops the program. An endpoint with its own port gets the right `Host` header.

**Tests**: `tests/host` runs the library as each of the four boards against a simulated network.

## 1.3.1 (December 2026)

Bug fixes; no API removed. Sketches written for 1.3.0 build unchanged.

- **Offline history no longer causes a sync storm** (C++ and MicroPython). A saved reading too large to ever fit in the server's `max_body` used to stay queued for ever and make the board sync every second. It is now dropped (but kept when only pending acknowledgements left no room), and a follow-up sync is only scheduled when the last request actually carried history. A single reading the server still refuses with HTTP 413 is dropped too. The batch size returns to 20 once the backlog is sent (it used to stay halved until reboot).
- **Back-off never retries faster than the normal interval.** A board the server had slowed to more than 60 s used to retry *every 60 s* during an outage.
- **HTTP 429 `retry_after_ms` is honoured** in C++, and error messages from the server are shown in `lastError()` (`HTTP 429: …`).
- **UNO R4 WiFi offline history now works.** The board has no NTP clock, so snapshots are timestamped from the server's `server_time` (recorded on every sync).
- **UNO R4 WiFi reply parsing**: a reply already buffered when the server closed the connection is no longer misread (headers ended up in the body and commands were lost). Endpoints with an explicit port now work.
- **Setup page security**: a setup password of the wrong length (not 8–63 characters) is refused instead of silently opening an unprotected network. An empty password still opens an open network on purpose but prints a warning. The examples no longer share one public password.
- **Setup page**: leaving the password blank for the same network keeps the saved password, so changing only the token no longer wipes it (a "no password" tick box is offered for open networks). While a phone is connected to the setup network, the board no longer retries the old Wi-Fi (which changed the radio channel and dropped the phone); otherwise it retries every 2 minutes. The ESP32/ESP8266's own auto-reconnect is paused too while the page is open.
- **`startSetup()` while Wi-Fi is connected** (ESP32/ESP8266) no longer closes the page again straight away.
- **`ping()` stays on the configured server.** An endpoint not ending in `/sync/` used to fall back to `my.govalid.org` and send it the device token.
- `forgetSettings()` also forgets the saved token in memory (falls back to the constructor's token).
- The failure counter is capped at 255 instead of wrapping to 0 after about 4 hours of outage.
- **MicroPython**: more than 20 pending acknowledgements are carried over to the next sync instead of being lost; `event()` / `send_now()` sync at most once every 2 s, as documented (a sooner call waits up to 2 s, so an alarm is never held back until the next interval), and leave the event pending while the server's `retry_after_ms` runs; `ping()` stays on the configured server; new `history_pending` tells a loop when to send the next history batch straight away (used by `example_pico_w.py`).

## 1.3.0 (December 2026)

- **Shared NexHub / RoomHub Protocol v1.3** ([PROTOCOL.md](PROTOCOL.md)):
  - Added `NEXHUB_IOT_ROOMHUB_ENDPOINT` (`https://roomhub.me/api/v1/iot/sync/`) in C++ and `ROOMHUB_ENDPOINT` in MicroPython.
  - Fully backwards-compatible with 1.2 servers: new fields are optional and gated by server-advertised `features` (`events`, `history`, `push`) and `max_body`.
- **Instant events (`event()` / `sendNow()`)**: push urgent state changes (smoke alarms, low water level) straight away with `reason: "event"` (rate-limited to one early sync every 2 s).
- **Offline history buffer**: snapshots numeric and boolean state while Wi-Fi or the server is unreachable (`setHistoryInterval()`, default 60 s, 24 entries / 6 on UNO R4) and uploads oldest-first when the server lists `history`, shrinking batches automatically on HTTP 413.
- **Instant commands over MQTT push (ESP32 & Raspberry Pi Pico W)**: include `<PubSubClient.h>` above `<NexHubIoT.h>` to connect automatically over verified TLS whenever the server advertises `push.mqtt`, delivering commands in ~1 s with immediate `reason: "ack"` sync and at-most-once command deduplication (`NEXHUB_IOT_RECENT_COMMANDS`).
- **Phone Wi-Fi setup page (ESP32, ESP8266 & Raspberry Pi Pico W)**: `beginWithSetup()`, `startSetup()`, `setSetupButton()`, `setSetupFallback()`, and `forgetSettings()` provide a captive portal to enter Wi-Fi credentials and device tokens without reflashing (preserving existing tokens when rotating only the Wi-Fi password). Uses ESP-IDF NVS on ESP32 and checksummed EEPROM on ESP8266/Pico W.
- **Network diagnostics**: reports Wi-Fi RSSI, MAC address, and local IP (`net`) with each sync (`setReportNetwork()`, `macAddress()`), enabling automatic MikroTik hotspot whitelisting on RoomHub.
- **Flexible toggle parsing**: `onToggle` accepts `"ON"`/`"OFF"`, `"true"`/`"false"`, `"yes"`, and `1`/`0` in addition to JSON booleans.
- **MicroPython v1.3 parity**: added `ROOMHUB_ENDPOINT`, `X-NexHub-Client`, `event()`, `send_now()`, `on_toggle()`, `on_trigger()`, `record_history()`, `handle_commands()` deduplication, `server_supports()`, `push_config`, `mac_address()`, `retry_after_ms`, and proper MicroPython 2000-epoch Unix timestamp conversion.
- **New RoomHub examples**: `RoomHubWaterTank`, `RoomHubGate`, and `RoomHubSetupPortal`.

## 1.2.0 (December 2026)

- New `ping()` connection check (`hub.ping(&latencyMs)` in C++, `hub.ping()` in MicroPython) targeting `/api/v1/iot/ping/` so boards can verify TLS and token auth without mutating sensor channels.
- Robust non-blocking Wi-Fi auto-reconnect: enables `WiFi.setAutoReconnect(true)` on ESP32/ESP8266, tracks disconnection duration, performs clean `WiFi.disconnect()` + `WiFi.begin()` retries inside `loop()`, and resets failure backoff on reconnect (`setWiFiReconnectInterval(ms)`).
- New Wi-Fi & status helpers: `onWiFiChange(cb)`, `setStatusLed(pin, activeHigh)` (non-blocking double-blink heartbeat when connected), and `wifiRSSI()`.
- MicroPython: new `ensure_wifi()` non-blocking reconnect helper and `ping()`.
- Updated `ConnectionCheck` example to use `hub.ping(&ms)` without creating an extra `connection_check` channel.

## 1.1.0 (December 2026)

- **Certificate check on by default** on every board. Bundled roots: Google Trust Services (GTS Root R1, R4), Let's Encrypt (ISRG Root X1, X2) and SSL.com (TLS ECC/RSA Root CA 2022, Root Certification Authority ECC/RSA). ESP8266 uses a lighter set of six.
- The clock is set over NTP before the first connection (certificates need the date). New `setTimeServers()`.
- `setInsecureTLS(true)` is now the only way to skip the check, and it prints a warning.
- New `lastError()` and `timeIsSet()` for diagnostics; clearer errors for NTP, TLS and HTTP failures.
- After start-up the last switch/slider/text values set from NexHub are applied once (`setRestoreDesiredState()`, default on).
- UNO R4 WiFi: `setCACert()` supported; the request uses HTTP/1.0 so replies are never chunked.
- Raspberry Pi Pico W (Earle Philhower core) uses BearSSL trust anchors like the ESP8266.
- New example `ConnectionCheck`. `SmartGreenhouse` no longer uses `Serial.printf` (not available on UNO R4).
- MicroPython module: verified HTTPS via `ssl.SSLContext` (MicroPython 1.23+), `ensure_time()`, `last_error`, `ca_pem` / `insecure` / `restore_desired` options. Also runs on CPython.

## 1.0.0 (December 2026)

- First version (not published).
