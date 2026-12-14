#pragma once

#include <stddef.h>
#include <stdint.h>

enum class FrameKind : uint8_t {
  Ignored = 0,
  TcpOther,
  HttpCleartext,
  TlsOpaque,
  UdpNoise,
  UdpOpaque,
};

struct ParsedFrame {
  FrameKind kind = FrameKind::Ignored;
  uint8_t proto = 0;         // 6 = TCP, 17 = UDP
  uint8_t dst_ip[4] = {};
  uint16_t sport = 0;
  uint16_t dport = 0;
  uint16_t total_len = 0;
  bool auth_exposed = false;
  char req_line[80] = {};    // populated for HttpCleartext
  uint8_t head[4] = {};      // first 4 payload bytes for opaque frames
};

// Pure L2/L3/L4 frame parser (no lwIP/Arduino dependency so it can be unit-tested on host).
// ignore_ip_a / ignore_ip_b are network-byte-order IPv4 addresses (0 = unused).
ParsedFrame parse_ethernet_ipv4(const uint8_t *buf, size_t len, uint16_t total_len,
                                uint32_t ignore_ip_a, uint32_t ignore_ip_b);

// Formats a redacted, single-line log summary for HttpCleartext / TlsOpaque / UdpOpaque.
void format_frame_log(const ParsedFrame &f, char *out, size_t out_len);
