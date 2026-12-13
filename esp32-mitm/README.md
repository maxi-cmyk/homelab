# ESP32 Rogue-AP MitM Verification Experiment

Empirically testing what an attacker who controls a Wi-Fi access point (implemented on an ESP32 SoftAP + NAT forwarder) can and cannot observe when uploading photos to the S22 Ultra homelab.

> **Lab Safety Scope:** Run strictly on an isolated test SSID (e.g., `Lab-Untrusted-AP`) with only your own test devices connected. Never broadcast someone else's SSID or send deauthentication frames on shared networks.

## Experiment Plan
1. **Test 1 — Vulnerable Baseline (Plain LAN HTTP, Tailscale OFF):**
   - Connect test client to the ESP32 test AP and upload a dummy image over plain HTTP.
   - Expected result: HTTP headers, endpoint paths, and payload bytes are visible in transit.
2. **Test 2 — Hardened Path (Same Untrusted AP, Tailscale WireGuard ON):**
   - Enable Tailscale on the client and upload to Immich via the Tailscale IP (`http://<tailscale-ip>:2283`).
   - Expected result: Only encrypted WireGuard UDP (or TLS DERP) frames traverse the ESP32; zero readable metadata or photo data, and any tampered packet fails Poly1305 authentication and is silently dropped.

## Hardware & Firmware *(fill in once board is selected)*
- **Board:** TBD (e.g., ESP32-WROOM / ESP32-S3 / ESP32-C3)
- **Mode:** 2.4 GHz SoftAP + NAT forwarding + serial packet/metadata logger

## Results
*(Pending capture runs — store redacted screenshots/summaries here, never raw credentials or real IPs.)*
