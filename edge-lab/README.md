# Homelab Experiment — Zero-Trust Edge Lab on Repurposed Mobile Silicon

Turning an unrooted **Samsung Galaxy S22 Ultra** (ARM64, 12 GB RAM, 256 GB UFS, built-in battery UPS) into a hardened, observable private cloud and photo-backup node—with zero open WAN ports and a zero-dependency telemetry dashboard.

## Architecture

```mermaid
flowchart LR
  Clients["iPhone & macOS Clients"] -->|WireGuard Mesh / Tailscale| Phone["Galaxy S22 Ultra (Unrooted Android 16 + SELinux)"]
  subgraph Phone
    TS["Tailscale (tun interface)"] --> HD["Homedroid (PRoot Alpine ARM64)"]
    HD --> Immich["Immich (:2283) + Postgres + Valkey"]
    HD --> Sync["Syncthing (:8384)"]
    HD --> SSH["SSH / SFTP (:8022, key-only)"]
    HD --> Caddy["Caddy Static Server (:8080)"]
    Mon["monitor.py (Python stdlib)"] -->|atomic JSON| Caddy
  end
```

## Key Design Decisions & Security Findings
- **Zero-Trust Overlay over Port Forwarding:** All remote access flows over a private WireGuard mesh (Tailscale). Zero router ports are exposed to the public internet, neutralizing untrusted Wi-Fi MitM attacks even when local services speak plain HTTP inside the tunnel.
- **Unrooted User-Space Isolation:** Services run via Homedroid's Alpine `proot` container layer rather than rooting the phone, preserving Android's verified boot and SELinux app sandbox.
- **Empirical Android SELinux Finding:** Android 10+ SELinux blocks unprivileged containers from reading `/proc/net/tcp*` and `/sys/class/power_supply/battery`. Instead of reporting a false-green audit, `monitor.py` uses a concurrent loopback TCP watchlist probe (`127.0.0.1`) plus HTTP/TCP latency probes to verify service health and catch unexpected open ports.
- **Hardware Longevity & Power:** Capped charging at 80% (Samsung Battery Protection Maximum), disabled fast charging, removed the phone case for passive cooling, and disabled Android's Phantom Process Killer for background daemons.

## Measured Baseline & Stress Benchmarks (Galaxy S22 Ultra)
### Idle Stack
- **Memory:** `5.79 / 10.94 GB` (`52.9%`) running Immich + Postgres + Valkey + Syncthing + Caddy + SSH
- **Storage:** `8.5 / 223.3 GB` (`3.8%` used)
- **Loopback Service Latency:** SSH `2.6–4.3 ms`, Caddy `6.0–10.8 ms`, Syncthing `8.0–11.8 ms`, Homedroid `10.4–15.6 ms`, Immich `12.8–20.2 ms`
- **Active Port Probe:** 9 expected ports open (`2283, 5432, 6379, 8022, 8023, 8080, 8384, 8800, 8801`), 0 unexpected

### Immich Bulk-Upload Stress Test (18 samples over ~5 min via Tailscale)
| Metric | Min | Median | p95 | Peak |
| --- | ---: | ---: | ---: | ---: |
| **1m CPU Load** | `2.27` | `2.44` | `3.46` | `3.55` |
| **Immich Ping Latency** | `10.5 ms` | `21.4 ms` | `107.0 ms` | `111.8 ms` |
| **Memory Used** | `52.9%` | `52.9%` | `52.9%` | `52.9%` |
| **Availability / Unexpected Ports** | 100% UP | 0 unexpected | — | — |

- Storage grew by `+0.1 GB` (`8.5 → 8.6 GB`); API latency stayed under `112 ms` at peak ingestion with zero memory pressure or dropped services.

### Simulated Power-Outage ("Built-in UPS") Test (17 min unplugged + active uploads)
- **Battery conditions:** `76% → 75%` (`1%` drop in `17 min`) on an aged battery at **61% health** (`~11.8 Wh` effective capacity vs. `~19.4 Wh` nominal `5,000 mAh` pack).
- **Drain rate & estimated power:** `~3.5%/hr` (`~0.42 W` nominal; conservatively **`~0.4–0.8 W`** accounting for `±1%` integer battery-reporting quantization over a 17-minute window)—compared to `~3–5 W` idle on a Raspberry Pi 5 or `~6–12 W` on an x86 mini PC.
- **Estimated blackout runtime (from 80% cap down to 10% reserve):** `~10–20 hours` of uninterrupted self-hosted operation with zero external UPS hardware.
- **Continuity:** `60/60` consecutive 10-second telemetry samples recorded `0` drops while unplugged (`Immich` median latency `22.2 ms`, peak `238.3 ms` during uploads).

## Project Structure
- `monitor.py` — Zero-dependency Python 3 collector (writes `status.json` + capped rolling `history.json`).
- `index.html` — Static dark-mode dashboard served by Caddy; polls JSON via `fetch()` with an inline SVG latency sparkline.
- `test_monitor.py` — Standard `unittest` suite covering `/proc/meminfo` parsing, active port probing, atomic file writes, and history capping.
- `BENCHMARKS.md` — Detailed idle, bulk-upload stress, and built-in UPS power-outage benchmark results.

## Run Tests Locally
```sh
python3 -m unittest -v
```

## Deploy to S22 Ultra (Homedroid)
```sh
# 1. Copy collector and static dashboard to the phone
scp -P 8022 monitor.py s22lab:~/
scp -P 8022 index.html s22lab:~/www/monitor/index.html

# 2. Run in Alpine PRoot inside tmux
ssh s22lab
alpine
tmux new -s monitor 'python3 /mnt/homedroid/monitor.py --interval 30 --out-dir /mnt/homedroid/www/monitor'
```
Open `http://<tailscale-ip>:8080/monitor/` from any device on your Tailnet.
