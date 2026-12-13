import json
import pathlib
import socket
import tempfile
import unittest

import monitor


class MonitorTests(unittest.TestCase):
    def test_parse_meminfo(self) -> None:
        mem = monitor.parse_meminfo("MemTotal:       12000000 kB\nMemAvailable:    6000000 kB\n")
        self.assertEqual(mem, {"total_gb": 11.44, "used_gb": 5.72, "used_pct": 50.0})
        self.assertIsNone(monitor.parse_meminfo(""))

    def test_active_port_probe_and_tcp_latency(self) -> None:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as srv:
            srv.bind(("127.0.0.1", 0))
            srv.listen(5)
            port = srv.getsockname()[1]

            found = monitor.probe_ports([port])
            self.assertEqual(found, [port])
            self.assertEqual(sorted(set(found) - monitor.DEFAULT_ALLOWED_PORTS), [port])

            svc = monitor.probe_service(port, None)
            self.assertTrue(svc["up"])
            self.assertIsInstance(svc["latency_ms"], float)

    def test_atomic_write_permissions_and_overwrite(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            target = pathlib.Path(td) / "status.json"
            monitor.atomic_write(target, "v1")
            monitor.atomic_write(target, "v2")
            self.assertEqual(target.read_text(encoding="utf-8"), "v2")
            self.assertEqual(target.stat().st_mode & 0o777, 0o644)

    def test_append_history_caps_entries(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            hist_path = pathlib.Path(td) / "history.json"
            for i in range(5):
                snap = {
                    "timestamp_utc": f"2026-12-13T00:00:0{i}+00:00",
                    "hardware": {"load_avg": [1.0, 1.0, 1.0], "memory": {"used_pct": 50.0}},
                    "security": {"services": {"Immich": {"latency_ms": float(10 + i)}}},
                }
                entries = monitor.append_history(hist_path, snap, max_entries=3)
            self.assertEqual(len(entries), 3)
            saved = json.loads(hist_path.read_text(encoding="utf-8"))
            self.assertEqual([e["immich_ms"] for e in saved], [12.0, 13.0, 14.0])


if __name__ == "__main__":
    unittest.main()
