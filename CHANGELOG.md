# Changelog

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
