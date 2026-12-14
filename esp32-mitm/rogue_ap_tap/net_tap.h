#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

struct TapSnapshot {
  bool tap_ok;
  uint32_t tcp_pkts;
  uint32_t tcp_bytes;
  uint32_t udp_pkts;
  uint32_t udp_bytes;
  uint32_t http_hits;
  uint32_t opaque_hits;
  uint32_t dropped_logs;
};

void tap_install(IPAddress ap_ip);
void tap_set_sta_ip(IPAddress sta_ip);
void tap_drain_logs(void (*on_line)(const char *line));
void tap_reset();
TapSnapshot tap_snapshot();
