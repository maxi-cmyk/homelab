# Tutorial: Proving Zero-Trust Photo Backups with an ESP32 Rogue-AP

This walkthrough turns a \$5 **ESP32** into a controlled, lab-only **Rogue Access Point** with a live web dashboard so you can *see* the difference between uploading photos over plain LAN HTTP vs. over a **Tailscale WireGuard** overlay.

> **Lab Safety Rules:**
> - Broadcast **only** a dedicated lab SSID (`Lab-Untrusted-AP`) with WPA2 enabled.
> - Connect **only** your own test devices.
> - Never spoof someone else's SSID or transmit deauthentication frames on shared networks.

---

## How the Experiment Works

```mermaid
flowchart LR
    iPhone["Test Client (iPhone)"] -->|"2.4 GHz Wi-Fi (Lab-Untrusted-AP)"| ESP32["ESP32 Rogue AP + L3 Tap"]
    ESP32 -->|"lwIP NAPT -> Home 2.4 GHz Wi-Fi"| Router["Home Router"]
    Router --> S22["S22 Ultra Homelab (Immich :2283)"]
    ESP32 -.->|"Live Dashboard (HTTP :80)"| Mac["Mac Browser (Results View)"]
```

- **What the ESP32 does:** It joins your home 2.4 GHz Wi-Fi as a station (`STA`), broadcasts `Lab-Untrusted-AP` as a SoftAP (`192.168.4.0/24`), enables **lwIP NAPT** so traffic flows transparently to your network, and hooks the SoftAP's L3 `netif->input` callback to inspect every forwarded IPv4 packet before NAT.
- **What the live webpage shows:** Open `http://<esp32-sta-ip>/` from your Mac to watch live packet counters, an **EXPOSED / PROTECTED** verdict banner, and a redacted feed of captured HTTP requests vs. encrypted UDP/TCP frames.

---

## Prerequisites
- **Hardware:** Classic ESP32 (`ESP32-D0WD-V3`, rev `v3.1`, 4 MB flash) + data-capable USB cable.
- **Host tools:** `arduino-cli` with `esp32:esp32@4.0.0` installed.
- **Network:** A 2.4 GHz upstream Wi-Fi network (classic ESP32 does not support 5 GHz).
- **Target:** S22 Ultra running Homedroid + Immich (`:2283`) + Tailscale.

---

## Step 1 — Identify Your Board & Port
Plug the ESP32 into your Mac via USB and confirm the serial port and chip before flashing:

```sh
ls /dev/cu.usbserial-*
uvx esptool --port /dev/cu.usbserial-0001 flash-id
```

Expected output includes `Chip type: ESP32-D0WD-V3` and `Detected flash size: 4MB`.

---

## Step 2 — Add Your Lab Wi-Fi Credentials (Gitignored)
Copy the template and edit it with your **2.4 GHz** home Wi-Fi credentials:

```sh
cp rogue_ap_tap/secrets.h.example rogue_ap_tap/secrets.h
```

`secrets.h` is listed in the root `.gitignore` so your Wi-Fi password is never committed.

---

## Step 3 — Compile, Flash & Open the Live Dashboard
```sh
arduino-cli compile --fqbn esp32:esp32:esp32 rogue_ap_tap
arduino-cli upload --fqbn esp32:esp32:esp32 -p /dev/cu.usbserial-0001 rogue_ap_tap
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200
```

Watch the serial output for:
```text
[AP] Broadcast started: SSID=Lab-Untrusted-AP IP=192.168.4.1
[STA] Connected, upstream IP: <esp32-lan-ip>
[WEB] Open dashboard at: http://<esp32-lan-ip>/ (or http://192.168.4.1/ from SoftAP)
[NAPT] Forwarding enabled (AP -> Upstream)
[TAP] Installed L3 packet inspector on SoftAP netif
```

Open `http://<esp32-lan-ip>/` in a browser on your Mac. You should see the **ESP32 Rogue-AP MitM Lab** dashboard polling live every 2 seconds.

---

## Step 4 — Test 1: Vulnerable Baseline (Plain LAN HTTP)
1. On your iPhone, turn **Tailscale OFF** and join `Lab-Untrusted-AP`.
2. Open Safari (or Immich) and hit your S22 Ultra over plain LAN HTTP (`http://<s22-lan-ip>:2283`), or upload a single dummy test photo.
3. Look at the ESP32 web dashboard:
   - Banner flips red: **`EXPOSED — Cleartext HTTP metadata observed by Rogue AP`**.
   - The event feed logs `[CLEARTEXT HTTP] -> <lan-ip>:2283 | POST /api/assets HTTP/1.1 | auth_hdr=EXPOSED(redacted)`.
   - **Takeaway:** Anyone controlling a cafe/hotel/rogue Wi-Fi AP can read your API endpoints, session tokens/cookies, and raw photo bytes over plain HTTP.

---

## Step 5 — Test 2: Hardened Path (Tailscale WireGuard ON)
1. Click **Reset Counters** on the dashboard (or press `r` in serial monitor).
2. Keep your iPhone connected to the **exact same untrusted AP** (`Lab-Untrusted-AP`), turn **Tailscale ON**, and upload a dummy photo to Immich via its Tailscale IP (`http://<s22-tailscale-ip>:2283`).
3. Look at the ESP32 web dashboard:
   - Banner turns green: **`PROTECTED — Encrypted / opaque traffic only (0 cleartext HTTP)`**.
   - `Cleartext HTTP Hits` stays **`0`**, while `UDP Forwarded` (WireGuard `:41641`) or `Opaque TCP` (DERP `:443`) climbs with high-entropy hex payloads.
   - **Takeaway:** WireGuard wraps every IP packet inside ChaCha20-Poly1305 before it ever leaves the iPhone. Even a fully compromised AP sees only opaque ciphertext; any forged or altered byte fails Poly1305 authentication and is silently dropped.

---

## Step 6 — Cleanup
1. Disconnect your iPhone from `Lab-Untrusted-AP` and forget the test network.
2. Unplug the ESP32 so `Lab-Untrusted-AP` stops broadcasting.

---

## Recorded Results
Captured live on the ESP32 (`ESP32-D0WD-V3`, `Lab-Untrusted-AP`) with an iPhone browsing and uploading to Immich on the S22 Ultra. All real LAN, Tailscale, and public WAN IPs are redacted.

| Metric | Test 1: Plain LAN HTTP (Tailscale OFF) | Test 2: Tailscale WireGuard ON |
| --- | --- | --- |
| Dashboard Verdict | **EXPOSED** (cleartext Immich HTTP) | **PROTECTED** (all Immich traffic encrypted inside WireGuard) |
| Cleartext HTTP Hits | `233` (Immich `:2283` asset/thumbnail requests) | `4` *(iOS background/captive-portal probes; `0` Immich `:2283` hits)* |
| Readable Immich Metadata | Full paths & photo UUIDs (`GET /api/assets/<uuid>/thumbnail?...`) | **None** |
| TCP Forwarded | `5,687` pkts (`880.1 KB`) | `106` pkts (`29.6 KB`) |
| UDP Forwarded | `1,265` pkts (`588.0 KB` — background Apple QUIC) | `4,482` pkts (`735.9 KB` — WireGuard `:41641`) |
| Opaque / Encrypted Packets | `1,742` | `4,486` |

### Protocol-Level Evidence Observed in Test 2
Instead of readable HTTP paths, the ESP32's L3 tap saw only two WireGuard/Tailscale UDP signatures on port `41641`:
- **`head=04000000`** (`122–154 B`+ frames): WireGuard **Type 4 Transport Data** header — every inner IP packet, HTTP header, and photo byte is encrypted with **ChaCha20-Poly1305**.
- **`head=5453f09f`** (`152–166 B` frames): Tailscale **DISCO** (`"TS💬"`) encrypted peer-discovery probe negotiating a direct P2P tunnel to the S22 Ultra.

### Key Takeaway
On an untrusted Wi-Fi network, plain HTTP exposes every Immich API endpoint and photo UUID in transit (`233` cleartext hits, `880.1 KB` TCP). Routing through Tailscale shifts the entire upload stream into authenticated WireGuard UDP (`4,482` packets, `735.9 KB` UDP, `0` Immich cleartext hits), reducing a compromised Wi-Fi AP to seeing only opaque ciphertext and packet sizes.

### Bonus Real-World Finding: Split-Tunnel vs. Exit Node
While Test 2 confirmed **zero** cleartext Immich (`:2283`) leaks, the ESP32 tap caught a third-party iOS app (`appKey=aliwallet`) sending unencrypted background HTTP (`:80`) requests (`GET /rest/1.1/token?...`) straight across `Lab-Untrusted-AP`. Because Tailscale was running in **split-tunnel** mode (routing only `100.64.0.0/10` tailnet traffic), non-homelab internet traffic still exited through the untrusted AP. Enabling a **Tailscale Exit Node** (e.g., on the S22 Ultra or Mac mini at home) closes that gap for all background app traffic on public Wi-Fi too.

### Screenshots
| iOS Captive-Portal Baseline (`GET /hotspot-detect.html`) | Test 1 — Plain LAN HTTP Exposed (`233` Immich hits) |
| :---: | :---: |
| ![iOS captive portal probe](screenshots/01-ios-captive-portal-probe.jpg) | ![Test 1 plain HTTP exposed](screenshots/02-test1-plain-http-exposed.jpg) |

| Test 2 — Tailscale WireGuard (`:41641`) + Bonus Split-Tunnel Finding |
| :---: |
| ![Test 2 Tailscale WireGuard and split-tunnel finding](screenshots/03-test2-tailscale-encrypted-and-bonus-finding.jpg) |

*(Top-left: iOS `GET /hotspot-detect.html` probe on Wi-Fi join. Top-right: plain LAN HTTP exposes `233` Immich `/api/assets/<uuid>/thumbnail` requests. Bottom: Tailscale `:41641` shows only encrypted `5453f09f` DISCO / `04000000` WireGuard frames for Immich, while revealing a third-party app's unencrypted `:80` background call bypassing the split tunnel.)*
