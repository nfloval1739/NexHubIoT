"""Standalone unit tests for micropython/nexhub_iot.py (runs under CPython 3)."""
import json
import sys
import types
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "micropython"))

import nexhub_iot  # noqa: E402


class NexHubMicroPythonTests(unittest.TestCase):
    def test_https_only_enforced(self):
        with self.assertRaises(nexhub_iot.NexHubError):
            nexhub_iot._split_url("http://roomhub.me/api/v1/iot/sync/")
        host, port, path = nexhub_iot._split_url(nexhub_iot.ROOMHUB_ENDPOINT)
        self.assertEqual((host, port, path), ("roomhub.me", 443, "/api/v1/iot/sync/"))

    def test_as_bool_handles_strings_and_numbers(self):
        for truthy in (True, 1, 2.5, "ON", "on", "true", "True", "1", "yes"):
            self.assertTrue(nexhub_iot.as_bool(truthy), truthy)
        for falsy in (False, 0, 0.0, "OFF", "off", "false", "0", "", None):
            self.assertFalse(nexhub_iot.as_bool(falsy), falsy)

    def test_at_most_once_command_deduplication(self):
        hub = nexhub_iot.NexHubIoT("rh_iot_token", endpoint=nexhub_iot.ROOMHUB_ENDPOINT)
        calls = []
        hub.on_toggle("pump_on", lambda on: calls.append(("pump", on)))
        hub.on_trigger("gate", lambda: calls.append(("gate", True)))

        cmds = [
            {"id": "cmd-1", "channel": "pump_on", "value": "ON", "mode": "stateful"},
            {"id": "cmd-2", "channel": "gate", "value": True, "mode": "trigger"},
        ]
        self.assertEqual(hub.handle_commands(cmds), 2)
        self.assertEqual(hub.handle_commands(cmds), 0)  # duplicate must not re-run
        self.assertEqual(calls, [("pump", True), ("gate", True)])
        self.assertEqual(len(hub._pending_acks), 2)

    def test_offline_history_upload_and_413_shrink(self):
        hub = nexhub_iot.NexHubIoT("rh_iot_token", endpoint=nexhub_iot.ROOMHUB_ENDPOINT)
        hub.features = ("events", "history")
        hub.set("water_level_pct", 70.0)
        self.assertTrue(hub.record_history(force=True))
        self.assertTrue(hub.record_history(force=True))
        self.assertEqual(hub.history_count, 2)

        with patch.object(nexhub_iot, "https_request", return_value=(413, b'{"success":false,"error":"too big"}')):
            self.assertFalse(hub.sync())
            self.assertEqual(hub._history_batch, 10)
            self.assertEqual(hub.history_count, 2)

        ok_reply = json.dumps({
            "success": True,
            "data": {"next_sync_ms": 30000, "features": ["events", "history"], "max_body": 16384},
        }).encode("utf-8")
        with patch.object(nexhub_iot, "https_request", return_value=(200, ok_reply)):
            self.assertTrue(hub.sync())
            self.assertEqual(hub.history_count, 0)
            self.assertEqual(hub.sync_interval_ms, 30000)

    # --- 1.3.1 regressions -------------------------------------------------

    def _fake_server(self, status=200, data=None, sent=None):
        reply = json.dumps({"success": status == 200, "data": data or {}}).encode("utf-8")

        def fake(method, url, body=None, headers=None, **kwargs):
            if sent is not None:
                sent.append(json.loads(body) if body else None)
            return status, reply
        return fake

    def test_more_than_20_acks_are_carried_over_not_lost(self):
        hub = nexhub_iot.NexHubIoT("t")
        hub.on_trigger("gate", lambda: None)
        hub.handle_commands([{"id": "c%d" % i, "channel": "gate"} for i in range(25)])
        sent = []
        with patch.object(nexhub_iot, "https_request", self._fake_server(sent=sent)):
            self.assertTrue(hub.sync())
            self.assertEqual(len(sent[0]["acks"]), 20)
            self.assertEqual(len(hub._pending_acks), 5)
            self.assertTrue(hub._ack_sync_pending)
            self.assertTrue(hub.sync())
        self.assertEqual([a["id"] for a in sent[1]["acks"]], ["c%d" % i for i in range(20, 25)])
        self.assertEqual(hub._pending_acks, [])

    def test_history_that_never_fits_is_dropped_without_a_sync_storm(self):
        hub = nexhub_iot.NexHubIoT("t")
        hub.features = ("history",)
        hub.max_body = 1024
        for i in range(16):
            hub.set("k%02d_%s" % (i, "x" * 40), 1.0)
        # The base request alone fits; base + one snapshot does not.
        hub.state = {k: v for k, v in list(hub.state.items())[:9]}
        hub._history.append({"t": 1800000000, "state": {("h%02d_" % i) + "y" * 40: 1.0 for i in range(16)}})
        data = {"features": ["history"], "max_body": 1024}
        with patch.object(nexhub_iot, "https_request", self._fake_server(data=data)):
            self.assertTrue(hub.sync())
        self.assertEqual(hub.history_count, 0)
        self.assertFalse(hub.history_pending)

    def test_history_kept_when_rest_of_request_is_too_big(self):
        hub = nexhub_iot.NexHubIoT("t")
        hub.features = ("history",)
        hub.max_body = 1024
        hub.set("note", "z" * 900)  # the request itself leaves no room this time
        hub._history.append({"t": 1800000000, "state": {"temp": 21.0}})
        data = {"features": ["history"], "max_body": 1024}
        with patch.object(nexhub_iot, "https_request", self._fake_server(data=data)):
            self.assertTrue(hub.sync())
        self.assertEqual(hub.history_count, 1)  # kept for later
        self.assertFalse(hub.history_pending)   # but no 1 s retry loop

    def test_single_snapshot_refused_with_413_is_dropped_and_batch_recovers(self):
        hub = nexhub_iot.NexHubIoT("t")
        hub.features = ("history",)
        hub.set("temp", 20.0)
        for _ in range(3):
            hub.record_history(force=True)
        hub._history_batch = 1
        with patch.object(nexhub_iot, "https_request", self._fake_server(status=413)):
            self.assertFalse(hub.sync())
        self.assertEqual(hub.history_count, 2)
        data = {"features": ["history"]}
        with patch.object(nexhub_iot, "https_request", self._fake_server(data=data)):
            self.assertTrue(hub.sync())
            self.assertTrue(hub.history_pending)
            self.assertTrue(hub.sync())
        self.assertEqual(hub.history_count, 0)
        self.assertEqual(hub._history_batch, 20)

    def test_history_pending_after_first_contact(self):
        hub = nexhub_iot.NexHubIoT("t")
        hub.set("temp", 20.0)
        hub.record_history(force=True)  # saved before the server's features were known
        data = {"features": ["history"]}
        with patch.object(nexhub_iot, "https_request", self._fake_server(data=data)):
            self.assertTrue(hub.sync())
        self.assertEqual(hub.history_count, 1)
        self.assertTrue(hub.history_pending)

    def test_send_now_is_rate_limited_to_one_every_2_s(self):
        hub = nexhub_iot.NexHubIoT("t")
        sent = []
        waits = []
        with patch.object(nexhub_iot, "https_request", self._fake_server(sent=sent)), \
                patch.object(nexhub_iot.time, "sleep", waits.append):
            self.assertTrue(hub.event("smoke", True))
            self.assertEqual(waits, [])
            self.assertTrue(hub.event("smoke", False))  # too soon: waits, then sends
            self.assertEqual(len(waits), 1)
            self.assertTrue(1.5 < waits[0] <= 2.0, waits)
            hub._last_sync_ms -= 2500
            self.assertTrue(hub.event("smoke", True))  # gap already over: no wait
            self.assertEqual(len(waits), 1)
        self.assertEqual(len(sent), 3)
        self.assertEqual(sent[1]["reason"], "event")
        self.assertFalse(hub._event_pending)

    def test_history_kept_when_only_acks_leave_no_room(self):
        hub = nexhub_iot.NexHubIoT("t")
        hub.features = ("history",)
        hub.max_body = 1024
        for i in range(4):
            hub._queue_ack("c%d" % i, False, "e" * 130)
        hub._history.append({"t": 1800000000, "state": {("k%d_" % i) + "y" * 20: 1.0 for i in range(4)}})
        sent = []
        data = {"features": ["history"], "max_body": 1024}
        with patch.object(nexhub_iot, "https_request", self._fake_server(data=data, sent=sent)):
            self.assertTrue(hub.sync())
            self.assertEqual(hub.history_count, 1)  # the acks took the room: kept
            self.assertTrue(hub.sync())
        self.assertNotIn("history", sent[0])
        self.assertEqual(len(sent[1]["history"]), 1)  # delivered once the acks are gone
        self.assertEqual(hub.history_count, 0)

    def test_send_now_waits_for_retry_after(self):
        hub = nexhub_iot.NexHubIoT("t")
        reply = json.dumps({"success": False, "error": "Slow down", "retry_after_ms": 12000}).encode("utf-8")
        with patch.object(nexhub_iot, "https_request", lambda *a, **k: (429, reply)):
            self.assertFalse(hub.sync())
        self.assertEqual(hub.last_error, "HTTP 429: Slow down")
        sent = []
        with patch.object(nexhub_iot, "https_request", self._fake_server(sent=sent)):
            hub._last_sync_ms -= 5000
            self.assertFalse(hub.event("smoke", True))
            hub._last_sync_ms -= 8000
            self.assertTrue(hub.event("smoke", True))
        self.assertEqual(len(sent), 1)

    def test_ensure_wifi_works_without_connect_wifi(self):
        class FakeWLAN:
            def __init__(self, _iface):
                pass

            def active(self, _on):
                pass

            def isconnected(self):
                return False
        fake = types.ModuleType("network")
        fake.WLAN = FakeWLAN
        fake.STA_IF = 0
        hub = nexhub_iot.NexHubIoT("t")
        with patch.dict(sys.modules, {"network": fake}):
            self.assertFalse(hub.ensure_wifi())

    def test_ping_url_stays_on_the_configured_server(self):
        hub = nexhub_iot.NexHubIoT("t", endpoint="https://iot.example.org:8443/custom/endpoint")
        self.assertEqual(hub._ping_url(), "https://iot.example.org:8443/api/v1/iot/ping/")
        hub = nexhub_iot.NexHubIoT("t", endpoint=nexhub_iot.ROOMHUB_ENDPOINT)
        self.assertEqual(hub._ping_url(), "https://roomhub.me/api/v1/iot/ping/")

    def test_version_consistency_across_manifests(self):
        props = dict(
            line.split("=", 1)
            for line in (ROOT / "library.properties").read_text().splitlines()
            if "=" in line
        )
        lib_json = json.loads((ROOT / "library.json").read_text())
        header = (ROOT / "src" / "NexHubIoT.h").read_text()
        self.assertEqual(props["version"], nexhub_iot.__version__)
        self.assertEqual(lib_json["version"], nexhub_iot.__version__)
        self.assertIn(f'#define NEXHUB_IOT_VERSION "{nexhub_iot.__version__}"', header)


if __name__ == "__main__":
    unittest.main()
