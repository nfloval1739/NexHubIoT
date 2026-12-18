"""Standalone unit tests for micropython/nexhub_iot.py (runs under CPython 3)."""
import json
import sys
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
