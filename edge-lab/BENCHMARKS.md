# Hardware & Stress Benchmarks (Galaxy S22 Ultra)

All measurements were collected directly on an unrooted **Samsung Galaxy S22 Ultra (`SM-S908E`, ARM64, 12 GB RAM, 256 GB UFS, Android 16)** running Homedroid (`dev.homedroid` v1.2.2) with **Immich, Postgres, Valkey, Syncthing, Caddy, SSH, and Tailscale** active.

---

## 1. Idle Stack Baseline
- **Memory:** `5.79 / 10.94 GB` (`52.9%` used)
- **Storage:** `8.5 / 223.3 GB` (`3.8%` used, `214.6 GB` free)
- **Active Port Probe (`127.0.0.1`, 22 watched ports):** 9 expected ports open (`2283, 5432, 6379, 8022, 8023, 8080, 8384, 8800, 8801`), `0` unexpected
- **Loopback Service Latency:**
  | Service | Endpoint | Latency | Status |
  | --- | --- | ---: | --- |
  | SSH | `127.0.0.1:8022` (TCP) | `2.6–4.3 ms` | UP |
  | Caddy | `http://127.0.0.1:8080/` | `6.0–10.8 ms` | HTTP 200 |
  | Syncthing | `http://127.0.0.1:8384/` | `8.0–11.8 ms` | HTTP 200 |
  | Homedroid | `http://127.0.0.1:8800/` | `10.4–15.6 ms` | HTTP 200 |
  | Immich | `http://127.0.0.1:2283/api/server/ping` | `12.8–20.2 ms` | HTTP 200 |

---

## 2. Immich Bulk-Upload Stress Test
- **Setup:** Foreground photo backup from iPhone over Tailscale WireGuard mesh; telemetry polled every `10 s` (`18` samples over ~5 min).
- **Results:**
  | Metric | Min | Median | p95 | Peak |
  | --- | ---: | ---: | ---: | ---: |
  | **1m CPU Load** | `2.27` | `2.44` | `3.46` | `3.55` |
  | **Immich Ping Latency** | `10.5 ms` | `21.4 ms` | `107.0 ms` | `111.8 ms` |
  | **Memory Used** | `52.9%` | `52.9%` | `52.9%` | `52.9%` |
  | **Unexpected Open Ports** | `0` | `0` | `0` | `0` |
- **Observations:**
  - Storage grew `+0.1 GB` (`8.5 → 8.6 GB`, `214.5 GB` free).
  - API latency stayed under `112 ms` during active upload and thumbnailing with `100%` availability across all 5 services and zero memory growth.

---

## 3. Simulated Power-Outage ("Built-in UPS") Test
- **Setup:** Unplugged USB power for `17 min` with screen off while Homedroid, Tailscale, Immich, and `monitor.py` (`--interval 10`) ran normally and additional photos were uploaded.
- **Battery Math:**
  - Nominal pack: `5,000 mAh` (`~19.4 Wh` at `3.88 V`)
  - Measured battery health: **`61%`** → effective capacity **`~11.8 Wh`**
  - Observed drain: `76% → 75%` (`1%` over `17 min` ≈ `3.5%/hr`)
  - Estimated power draw: `~0.42 W` nominal, conservatively **`~0.4–0.8 W`** accounting for `±1%` integer battery-percentage quantization over a 17-minute window
  - Estimated blackout runtime (from `80%` charge cap down to `10%` reserve): **`~10–20 hours`**
- **Continuity:** `60 / 60` consecutive 10-second telemetry samples recorded **`0` service drops** (`Immich` median latency `22.2 ms`, peak `238.3 ms` during uploads).
- **Hardware Comparison (Idle Power):**
  - Repurposed S22 Ultra (with built-in UPS): **`~0.4–0.8 W`**
  - Raspberry Pi 5 (no UPS): `~3–5 W`
  - x86 N100 Mini PC (no UPS): `~6–12 W`

---

## Limitations & Methodology Notes
- **Android SELinux:** `/proc/net/tcp*` and `/sys/class/power_supply/battery` are hidden inside PRoot; port auditing uses active loopback TCP probes and battery % was read from the Android host UI.
- **Quantization margin:** Because Android reports integer battery percentages, a 2+ hour unplugged run is recommended to narrow the `±1%` power-draw error bar.
