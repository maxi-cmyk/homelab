#!/usr/bin/env python3
"""Zero-dependency hardware telemetry & security collector for Homelab Experiment.

Writes status.json and a capped rolling history.json into --out-dir (served by Caddy).
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import datetime as dt
import json
import os
import pathlib
import shutil
import socket
import tempfile
import time
import urllib.error
import urllib.request

# Services to probe: (name, port, http_path_or_none)
SERVICES = [
    ("Immich", 2283, "/api/server/ping"),
    ("Homedroid", 8800, "/"),
    ("Syncthing", 8384, "/"),
    ("Caddy", 8080, "/"),
    ("SSH", 8022, None),
]

DEFAULT_ALLOWED_PORTS = {
    2283, 5432, 6379, 8022, 8023, 8080, 8384, 8800, 8801, 22000,
}

# shortcut: probes a curated watchlist on 127.0.0.1 instead of all 65535 ports (Android SELinux blocks /proc/net/tcp); expand WATCHED_PORTS if you add more services
WATCHED_PORTS = sorted(
    DEFAULT_ALLOWED_PORTS | {22, 80, 443, 3000, 3306, 5000, 5212, 8000, 8081, 8096, 8123, 9000}
)


def read_text(path: str) -> str | None:
    try:
        return pathlib.Path(path).read_text(encoding="utf-8", errors="ignore").strip()
    except OSError:
        return None


def parse_meminfo(text: str | None) -> dict[str, float] | None:
    if not text:
        return None
    vals: dict[str, int] = {}
    for line in text.splitlines():
        parts = line.split()
        if len(parts) >= 2 and parts[0].endswith(":"):
            try:
                vals[parts[0][:-1]] = int(parts[1])
            except ValueError:
                pass
    total_kb = vals.get("MemTotal")
    avail_kb = vals.get("MemAvailable", vals.get("MemFree"))
    if not total_kb or avail_kb is None:
        return None
    used_kb = max(total_kb - avail_kb, 0)
    return {
        "total_gb": round(total_kb / 1024 / 1024, 2),
        "used_gb": round(used_kb / 1024 / 1024, 2),
        "used_pct": round((used_kb / total_kb) * 100, 1),
    }


def get_battery() -> dict[str, object] | None:
    base = "/sys/class/power_supply/battery"
    cap = read_text(f"{base}/capacity")
    status = read_text(f"{base}/status")
    temp_raw = read_text(f"{base}/temp")
    if cap is None and status is None and temp_raw is None:
        return None
    temp_c = round(int(temp_raw) / 10.0, 1) if temp_raw and temp_raw.lstrip("-").isdigit() else None
    return {
        "capacity_pct": int(cap) if cap and cap.isdigit() else None,
        "status": status,
        "temp_c": temp_c,
    }


def tcp_open(port: int, host: str = "127.0.0.1", timeout: float = 0.3) -> bool:
    try:
        with socket.create_connection((host, port), timeout=timeout):
            return True
    except OSError:
        return False


def probe_ports(ports: list[int], host: str = "127.0.0.1") -> list[int]:
    with ThreadPoolExecutor(max_workers=16) as pool:
        results = pool.map(lambda p: (p, tcp_open(p, host=host)), ports)
    return sorted(p for p, is_open in results if is_open)


def probe_service(port: int, http_path: str | None, host: str = "127.0.0.1", timeout: float = 1.5) -> dict[str, object]:
    start = time.perf_counter()
    if http_path is None:
        up = tcp_open(port, host=host, timeout=timeout)
        ms = round((time.perf_counter() - start) * 1000, 1) if up else None
        return {"up": up, "latency_ms": ms}

    url = f"http://{host}:{port}{http_path}"
    try:
        with urllib.request.urlopen(url, timeout=timeout) as resp:
            status = resp.status
    except urllib.error.HTTPError as err:
        # 401/403/etc. still proves the HTTP service is alive and responding
        status = err.code
    except OSError:
        return {"up": False, "latency_ms": None, "http_status": None}

    ms = round((time.perf_counter() - start) * 1000, 1)
    return {"up": True, "latency_ms": ms, "http_status": status}


def collect_snapshot(allowed_ports: set[int] = DEFAULT_ALLOWED_PORTS) -> dict[str, object]:
    now = dt.datetime.now(dt.timezone.utc).isoformat(timespec="seconds")
    try:
        load_1, load_5, load_15 = (round(x, 2) for x in os.getloadavg())
    except OSError:
        load_1 = load_5 = load_15 = None

    disk = shutil.disk_usage(pathlib.Path.home())
    disk_info = {
        "total_gb": round(disk.total / (1024**3), 1),
        "used_gb": round(disk.used / (1024**3), 1),
        "free_gb": round(disk.free / (1024**3), 1),
        "used_pct": round((disk.used / disk.total) * 100, 1) if disk.total else 0.0,
    }

    services = {name: probe_service(port, path) for name, port, path in SERVICES}
    open_ports = probe_ports(WATCHED_PORTS)
    unexpected = sorted(set(open_ports) - allowed_ports)

    return {
        "timestamp_utc": now,
        "hostname": socket.gethostname(),
        "hardware": {
            "load_avg": [load_1, load_5, load_15],
            "memory": parse_meminfo(read_text("/proc/meminfo")),
            "disk": disk_info,
            "battery": get_battery(),
        },
        "security": {
            "watched_port_count": len(WATCHED_PORTS),
            "open_ports": open_ports,
            "unexpected_ports": unexpected,
            "services": services,
        },
    }


def atomic_write(path: pathlib.Path, content: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp_path: pathlib.Path | None = None
    try:
        with tempfile.NamedTemporaryFile("w", dir=path.parent, delete=False, encoding="utf-8") as tmp:
            tmp_path = pathlib.Path(tmp.name)
            tmp.write(content)
        os.chmod(tmp_path, 0o644)
        os.replace(tmp_path, path)
    except OSError:
        if tmp_path is not None:
            tmp_path.unlink(missing_ok=True)
        raise


def append_history(path: pathlib.Path, snap: dict[str, object], max_entries: int = 60) -> list[dict[str, object]]:
    entries: list[dict[str, object]] = []
    if path.exists():
        try:
            loaded = json.loads(path.read_text(encoding="utf-8"))
            if isinstance(loaded, list):
                entries = loaded
        except (OSError, ValueError):
            entries = []

    hw = snap["hardware"]
    sec = snap["security"]
    mem = hw["memory"]
    entries.append(
        {
            "t": snap["timestamp_utc"],
            "load1": hw["load_avg"][0],
            "mem_pct": mem["used_pct"] if mem else None,
            "immich_ms": sec["services"]["Immich"]["latency_ms"],
        }
    )
    entries = entries[-max_entries:]
    atomic_write(path, json.dumps(entries) + "\n")
    return entries


def main() -> None:
    parser = argparse.ArgumentParser(description="Homelab Experiment hardware & security collector")
    parser.add_argument("--out-dir", default=str(pathlib.Path.home() / "www" / "monitor"))
    parser.add_argument("--interval", type=int, default=30)
    parser.add_argument("--once", action="store_true")
    args = parser.parse_args()

    out_dir = pathlib.Path(args.out_dir)

    while True:
        snap = collect_snapshot()
        atomic_write(out_dir / "status.json", json.dumps(snap, indent=2) + "\n")
        append_history(out_dir / "history.json", snap)
        if args.once:
            break
        time.sleep(max(args.interval, 5))


if __name__ == "__main__":
    main()
