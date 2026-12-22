# NexHub IoT Sync Protocol

Version 1.3 (December 2026). Spoken by the NexHubIoT library and by any server that accepts NexHubIoT boards: NexHub (`my.govalid.org`) and RoomHub (`roomhub.me`).

The protocol is one HTTPS request that a board repeats: it sends its current values and receives the commands waiting for it. Everything added after 1.2 is **optional on both sides**. A 1.2 server ignores the new request fields, and a 1.3 board only uses a new feature after the server has said it supports it, so old and new boards and servers keep working together.

## 1. Transport and authentication

* HTTPS only, with the server certificate checked. HTTP/1.0 or 1.1.
* Every request carries the device token:
  * `Authorization: Bearer <token>` (preferred), or
  * `X-Device-Token: <token>`. RoomHub also accepts its older `X-Device-Key: <token>` header.
* Optional `X-NexHub-Client: NexHubIoT-Arduino/1.3.2 (esp32)` identifies the library and board for diagnostics. Servers must accept requests without it; they may use the version to avoid a known fault of an old library version.
* Request and response bodies are UTF-8 JSON.

## 2. `POST /api/v1/iot/sync/`

### 2.1 Request body

All fields are optional. An empty body (or `{}`) is a heartbeat.

| Field | Type | Since | Meaning |
| :--- | :--- | :--- | :--- |
| `fw` | string (≤ 32) | 1.0 | Version of the sketch running on the board. |
| `state` | object | 1.0 | Current values: `key → number \| boolean \| string \| null`. At most 16 keys. Keys match `^[A-Za-z][A-Za-z0-9_]{0,47}$`. Strings are cut to 160 characters. `null` means "no reading this time" (for example a sensor read failed). |
| `acks` | array | 1.0 | Results of commands the board ran: `{"id": "<command id>", "ok": true}` or `{"id": "…", "ok": false, "error": "<≤ 200 chars>"}`. At most 20. |
| `reason` | string | 1.3 | Why the board is syncing now: `interval` (default), `event` (a value the board considers important just changed), `boot` (first sync after start-up) or `ack` (sending acknowledgements straight after a pushed command). Unknown values count as `interval`. |
| `history` | array | 1.3 | Readings the board saved while it could not reach the server, oldest first: `{"t": <Unix seconds, UTC>, "state": {…}}`. At most 20 entries per request. Send only when the server lists `history` in `features`. |
| `net` | object | 1.3 | Network diagnostics: `{"rssi": -61, "mac": "AA:BB:CC:DD:EE:FF", "ip": "10.20.0.31"}`. Each part is optional. |

Servers ignore fields they do not know. Keys in `state` that do not match the pattern are ignored (and may be reported in diagnostics) rather than failing the whole request, so one bad key cannot lock a board out.

### 2.2 Successful response

HTTP 200:

```json
{
  "success": true,
  "data": {
    "server_time": 1796376000,
    "next_sync_ms": 30000,
    "desired": { "pump": true, "power": "ON" },
    "commands": [
      { "id": "6f1c…", "channel": "pump", "value": true, "mode": "stateful" },
      { "id": "a03e…", "channel": "gate", "value": true, "mode": "trigger" }
    ],
    "features": ["events", "history", "push"],
    "max_body": 16384,
    "push": {
      "mqtt": {
        "host": "mqtt.roomhub.me",
        "port": 8883,
        "username": "0b6c…",
        "topic": "roomhub/devices/0b6c…/commands",
        "status_topic": "roomhub/devices/0b6c…/status",
        "keepalive": 60
      }
    }
  }
}
```

| Field | Since | Meaning |
| :--- | :--- | :--- |
| `server_time` | 1.0 | Server clock, Unix seconds. |
| `next_sync_ms` | 1.0 | When to sync next. Boards must honour it (1 000 – 3 600 000 ms). The server uses it to slow boards down. |
| `desired` | 1.0 | Last value set from the server for each control channel. Boards apply it **once after start-up** (so a pump that was on comes back on after a power cut) and never again, so a local button is not overridden. |
| `commands` | 1.0 | Commands to run now, oldest first. `mode` is `stateful` (a switch, slider or text value; the newest one per channel wins) or `trigger` (a momentary action such as "open the gate"). |
| `features` | 1.3 | What this server supports beyond 1.2: `events`, `history`, `push`. Absent means none. |
| `max_body` | 1.3 | Largest request body the server accepts, in bytes. Absent means 4096. |
| `push` | 1.3 | Present only when the server can push commands instantly (section 4). |

### 2.3 Command rules

* A board runs each command `id` **at most once**, even if it arrives twice (once pushed over MQTT and once in a sync response, or sent again as described below). It remembers an id *before* running the command, keeps at least the last 20 ids, and acknowledges duplicates without running them again.
* A reply can get lost on the way to the board. A server may therefore send a command again while it is neither acknowledged nor expired. It must not do so after the board reports `reason: "boot"` (the board no longer knows which commands it ran; `desired` brings its switches back), and a `stateful` command only while it is the newest one for its channel.
* A board acknowledges every command it receives in the `acks` of its next request, `ok: false` with an `error` when it has no handler for the channel.
* After running a `stateful` command, the board reports the new value in `state`. A board that refuses it (the tank is already full) reports the real value.
* Servers expire commands nobody picked up: a `trigger` quickly (seconds), because opening a gate a minute late is worse than not opening it; a `stateful` one later. A newer `stateful` command for the same channel replaces older ones that were not yet delivered.

### 2.4 Errors

Errors use HTTP status codes and this body:

```json
{ "success": false, "error": "Readable message.", "error_code": "rate_limited", "retry_after_ms": 12000 }
```

| Status | `error_code` | What the board should do |
| :--- | :--- | :--- |
| 400 | `invalid_json`, `invalid_payload`, `invalid_value` | Fix the sketch; retry with back-off. |
| 401 | `unauthorized` | The token is wrong or was replaced. Retry slowly; a person must fix it. |
| 413 | `payload_too_large` | Send less (fewer history entries per request). |
| 429 | `rate_limited` | Wait at least `retry_after_ms`. |
| 5xx | — | Retry with back-off. |

Boards back off after failures: the library doubles the interval up to 60 s, but never retries faster than the normal interval. An event or a command result that could not be sent is tried again a little sooner (after 5, 10, 20… s). HTTP 429 is not a failure in this sense: the board waits `retry_after_ms`, or the normal interval if that is longer.

A board that has many events to report spaces them out: the library sends up to five early syncs 2 s apart, then one every 5 s, which stays within a limit of 20 requests a minute.

## 3. `GET /api/v1/iot/ping/`

A connection check that does not change any values. `?fw=<version>` is optional. Also accepts `POST` with `{"fw": "…"}`. Response:

```json
{
  "success": true,
  "data": {
    "ok": true,
    "device_id": "…",
    "device_name": "Toren Atap",
    "server_time": 1796376000,
    "sync_interval_ms": 30000,
    "channels": ["water_level_pct", "pump_on"],
    "message": "Connected to RoomHub."
  }
}
```

## 4. Instant commands over MQTT (optional)

Polling delivers a command at the next sync. When the server offers `push.mqtt`, a board can keep an MQTT connection open and get commands within about a second.

* MQTT 3.1.1 over TLS, certificate checked, to `host:port`.
* Username: `push.mqtt.username`. Password: the device token. Client id: any unique string.
* Subscribe to `push.mqtt.topic` (QoS 1).
* Will message: `offline` on `status_topic` (QoS 1, not retained). After connecting, publish `online` there.
* A message on the command topic is JSON. Boards read its `commands` array (same shape as in a sync response) and ignore other keys. After running pushed commands, the board syncs straight away with `reason: "ack"` so the server sees the result.
* MQTT only carries the wake-up and the commands. Readings and acknowledgements still go through `POST /sync/`, so a board without MQTT, or with MQTT down, loses nothing except speed.

## 5. Offline history

When a board cannot reach the server, it may keep snapshots of its numeric and boolean values with the time they were taken (the board's clock is set over NTP before any TLS connection, so `t` is real time). When the server lists `history`, the board sends them, oldest first, in as many requests as `max_body` needs.

Servers store history entries as readings at their own time `t`, drop entries more than 7 days old or more than 5 minutes in the future, and may evaluate alert rules on them. They must not run automations on history: acting on an old water level would be wrong.

## 6. Server notes

* Rate-limit per device; answer 429 with `retry_after_ms`.
* Store readings sparingly: record a value when it changes, when the board sends `event` or `boot`, or when enough time has passed. Do not write a row for every sync.
* `next_sync_ms` is the main tool for load: slow boards that report slow-changing values (power meters, temperature) and keep control boards quicker, or give them `push`.

## 7. Changes

* **1.3**: `reason`, `history`, `net`, `X-NexHub-Client`; response `features`, `max_body`, `push`; at-most-once command rule written down; MQTT push section.
* **1.2**: `GET /ping/`.
* **1.0**: `fw`, `state`, `acks`; `next_sync_ms`, `desired`, `commands`.
