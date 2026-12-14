# Changelog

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
