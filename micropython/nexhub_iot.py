"""
NexHubIoT — Single-file MicroPython & Python client for NexHub IoT blocks.

Targets:
  - Raspberry Pi Pico W / Pico 2 W (MicroPython)
  - ESP32 / ESP8266 (MicroPython)
  - Raspberry Pi / Linux (CPython 3)
"""
import json
import time

try:
    import urequests as _http
except ImportError:  # CPython fallback for Raspberry Pi / desktop testing
    import urllib.request as _urllib_req

    class _CompatResponse:
        def __init__(self, status_code, body):
            self.status_code = status_code
            self._body = body

        def json(self):
            return json.loads(self._body.decode("utf-8"))

        def close(self):
            pass

    class _CompatHttp:
        @staticmethod
        def post(url, data="", headers=None, timeout=10):
            req = _urllib_req.Request(
                url,
                data=data.encode("utf-8") if isinstance(data, str) else data,
                headers=headers or {},
                method="POST",
            )
            with _urllib_req.urlopen(req, timeout=timeout) as resp:
                return _CompatResponse(resp.status, resp.read())

    _http = _CompatHttp

DEFAULT_ENDPOINT = "https://my.govalid.org/api/v1/iot/sync/"


class NexHubIoT:
    def __init__(self, device_token, endpoint=DEFAULT_ENDPOINT, firmware_version="1.0.0"):
        self.token = device_token
        self.endpoint = endpoint
        self.firmware_version = firmware_version
        self.sync_interval_ms = 5000
        self.state = {}
        self.desired = {}
        self._handlers = {}
        self._pending_acks = []

    def connect_wifi(self, ssid, password, timeout_s=15):
        """Connect to Wi-Fi on MicroPython boards (no-op on CPython)."""
        try:
            import network
        except ImportError:
            return True

        wlan = network.WLAN(network.STA_IF)
        wlan.active(True)
        if not wlan.isconnected():
            wlan.connect(ssid, password)
            deadline = time.time() + timeout_s
            while not wlan.isconnected() and time.time() < deadline:
                time.sleep(0.25)
        return wlan.isconnected()

    def set(self, key, value):
        """Buffer a sensor reading or state value for the next sync."""
        self.state[key] = value

    def on_control(self, channel, callback):
        """Register a callback `fn(value)` for toggle, button, slider, or text commands."""
        self._handlers[channel] = callback

    def sync(self):
        """Send buffered state + acks to NexHub and dispatch incoming commands."""
        payload = {
            "fw": self.firmware_version,
            "state": self.state,
        }
        if self._pending_acks:
            payload["acks"] = self._pending_acks

        headers = {
            "Authorization": "Bearer " + self.token,
            "Content-Type": "application/json",
        }
        resp = None
        try:
            resp = _http.post(self.endpoint, data=json.dumps(payload), headers=headers)
            if not (200 <= resp.status_code < 300):
                return False
            parsed = resp.json()
        finally:
            if resp is not None:
                resp.close()

        self._pending_acks = []
        data = parsed.get("data") or {}
        next_ms = data.get("next_sync_ms")
        if isinstance(next_ms, int) and 1000 <= next_ms <= 3600000:
            self.sync_interval_ms = next_ms

        self.desired = data.get("desired") or {}
        for cmd in data.get("commands") or []:
            cmd_id = cmd.get("id", "")
            channel = cmd.get("channel", "")
            value = cmd.get("value")
            handler = self._handlers.get(channel)
            if handler is None:
                self._pending_acks.append({"id": cmd_id, "ok": False, "error": "No handler registered"})
                continue
            try:
                handler(value)
                if cmd.get("mode") != "trigger":
                    self.state[channel] = value
                self._pending_acks.append({"id": cmd_id, "ok": True})
            except Exception as exc:
                self._pending_acks.append({"id": cmd_id, "ok": False, "error": str(exc)[:180]})
        return True
