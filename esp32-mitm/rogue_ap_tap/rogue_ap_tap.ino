// ESP32 Rogue-AP MitM Verification Tap (Lab-only)
// Thin entrypoint wiring Wi-Fi SoftAP + lwIP NAPT, the L3 packet tap (net_tap), and the live dashboard (web_ui).

#include <Arduino.h>
#include <WiFi.h>

#include "net_tap.h"
#include "web_ui.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#warning "Using placeholder secrets.h.example — copy to secrets.h with your Wi-Fi credentials before flashing"
#include "secrets.h.example"
#endif

static const IPAddress AP_IP(192, 168, 4, 1);
static const IPAddress AP_MASK(255, 255, 255, 0);
static const IPAddress AP_LEASE_START(192, 168, 4, 2);
static const IPAddress AP_DNS(1, 1, 1, 1);

static void reset_all() {
  tap_reset();
  web_ui_clear_events();
  Serial.println("[RESET] Counters and event log cleared.");
}

static void print_summary() {
  TapSnapshot s = tap_snapshot();
  Serial.printf("[SUMMARY] TCP=%lu (%lu B) | UDP=%lu (%lu B) | HTTP_CLEARTEXT=%lu | OPAQUE=%lu | dropped=%lu\n",
                (unsigned long)s.tcp_pkts, (unsigned long)s.tcp_bytes,
                (unsigned long)s.udp_pkts, (unsigned long)s.udp_bytes,
                (unsigned long)s.http_hits, (unsigned long)s.opaque_hits,
                (unsigned long)s.dropped_logs);
}

static void on_event(arduino_event_id_t event, arduino_event_info_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      tap_set_sta_ip(WiFi.STA.localIP());
      Serial.printf("[STA] Connected: %s\n", WiFi.STA.localIP().toString().c_str());
      Serial.printf("[WEB] Dashboard: http://%s/ (or http://%s/ from SoftAP)\n",
                    WiFi.STA.localIP().toString().c_str(), AP_IP.toString().c_str());
      Serial.println(WiFi.AP.enableNAPT(true) ? "[NAPT] Enabled" : "[NAPT] ERROR: enable failed");
      tap_install(AP_IP);
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      WiFi.AP.enableNAPT(false);
      Serial.println("[STA] Disconnected — NAPT disabled");
      break;
    case ARDUINO_EVENT_WIFI_AP_START:
      Serial.printf("[AP] SSID=%s IP=%s\n", LAB_AP_SSID, AP_IP.toString().c_str());
      break;
    case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
      Serial.printf("[AP] Client joined: %s\n", IPAddress(info.wifi_ap_staipassigned.ip.addr).toString().c_str());
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== ESP32 Rogue-AP MitM Tap (keys: [r] reset, [s] summary) ===");

  Network.onEvent(on_event);
  WiFi.AP.begin();
  WiFi.AP.config(AP_IP, AP_IP, AP_MASK, AP_LEASE_START, AP_DNS);
  WiFi.AP.create(LAB_AP_SSID, LAB_AP_PASS);
  if (!WiFi.AP.waitStatusBits(ESP_NETIF_STARTED_BIT, 2000)) {
    Serial.println("[AP] ERROR: Failed to start SoftAP");
    return;
  }

  web_ui_begin(LAB_AP_SSID, AP_IP, reset_all);
  Serial.printf("[STA] Connecting to %s...\n", UPSTREAM_SSID);
  WiFi.begin(UPSTREAM_SSID, UPSTREAM_PASS);
}

void loop() {
  web_ui_loop();
  tap_drain_logs([](const char *line) {
    Serial.println(line);
    web_ui_record_event(line);
  });

  while (Serial.available()) {
    int c = Serial.read();
    if (c == 'r' || c == 'R') reset_all();
    else if (c == 's' || c == 'S') print_summary();
  }
  delay(10);
}
