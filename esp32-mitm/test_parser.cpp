// Host unit tests for rogue_ap_tap/packet_parser.cpp
// Run: clang++ -std=c++17 -Wall -Wextra test_parser.cpp rogue_ap_tap/packet_parser.cpp -o /tmp/test_parser && /tmp/test_parser

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <vector>

#include "rogue_ap_tap/packet_parser.h"

static uint32_t ip_raw(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
  uint8_t bytes[4] = {a, b, c, d};
  uint32_t v = 0;
  memcpy(&v, bytes, 4);
  return v;
}

static std::vector<uint8_t> make_frame(uint8_t proto, const uint8_t dst[4],
                                       uint16_t sport, uint16_t dport,
                                       const uint8_t *payload, size_t plen) {
  std::vector<uint8_t> f(14 + 20, 0);
  f[12] = 0x08; f[13] = 0x00;         // IPv4 EtherType
  f[14] = 0x45;                        // IPv4, IHL=5 (20B)
  f[14 + 9] = proto;
  memcpy(&f[14 + 16], dst, 4);

  if (proto == 6) {                    // 20B TCP header
    std::vector<uint8_t> tcp(20, 0);
    tcp[0] = sport >> 8; tcp[1] = sport & 0xFF;
    tcp[2] = dport >> 8; tcp[3] = dport & 0xFF;
    tcp[12] = 0x50;                    // data offset = 5 (20B)
    f.insert(f.end(), tcp.begin(), tcp.end());
  } else if (proto == 17) {            // 8B UDP header
    std::vector<uint8_t> udp(8, 0);
    udp[0] = sport >> 8; udp[1] = sport & 0xFF;
    udp[2] = dport >> 8; udp[3] = dport & 0xFF;
    f.insert(f.end(), udp.begin(), udp.end());
  }
  f.insert(f.end(), payload, payload + plen);
  return f;
}

int main() {
  const uint8_t s22_ip[4] = {198, 51, 100, 10};
  const uint8_t ap_ip[4]  = {192, 168, 4, 1};
  const uint8_t sta_ip[4] = {198, 51, 100, 20};
  uint32_t ap_raw = ip_raw(192, 168, 4, 1);
  uint32_t sta_raw = ip_raw(198, 51, 100, 20);

  // 1. Cleartext HTTP POST with secret header -> detected & redacted
  const char *http = "POST /api/assets HTTP/1.1\r\nHost: lab\r\nAuthorization: Bearer SUPERSECRET123\r\n\r\n";
  auto f1 = make_frame(6, s22_ip, 50000, 2283, (const uint8_t *)http, strlen(http));
  ParsedFrame p1 = parse_ethernet_ipv4(f1.data(), f1.size(), (uint16_t)f1.size(), ap_raw, sta_raw);
  assert(p1.kind == FrameKind::HttpCleartext);
  assert(p1.auth_exposed == true);
  char log[192];
  format_frame_log(p1, log, sizeof(log));
  assert(strstr(log, "POST /api/assets HTTP/1.1") != nullptr);
  assert(strstr(log, "EXPOSED(redacted)") != nullptr);
  assert(strstr(log, "SUPERSECRET123") == nullptr);

  // 2. Plain HTTP JPEG body chunk on :2283 -> NOT misclassified as encrypted/opaque
  const uint8_t jpeg_chunk[8] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10, 0x4A, 0x46};
  auto f2 = make_frame(6, s22_ip, 50000, 2283, jpeg_chunk, sizeof(jpeg_chunk));
  ParsedFrame p2 = parse_ethernet_ipv4(f2.data(), f2.size(), (uint16_t)f2.size(), ap_raw, sta_raw);
  assert(p2.kind == FrameKind::TcpOther);

  // 3. WireGuard UDP on :41641 -> UdpOpaque
  const uint8_t wg[8] = {0x04, 0x00, 0x00, 0x00, 0xDE, 0xAD, 0xBE, 0xEF};
  auto f3 = make_frame(17, s22_ip, 51820, 41641, wg, sizeof(wg));
  ParsedFrame p3 = parse_ethernet_ipv4(f3.data(), f3.size(), (uint16_t)f3.size(), ap_raw, sta_raw);
  assert(p3.kind == FrameKind::UdpOpaque);
  assert(p3.head[0] == 0x04);

  // 4. Dashboard self-traffic to AP_IP or STA_IP -> Ignored
  auto f4 = make_frame(6, ap_ip, 50001, 80, (const uint8_t *)"GET / HTTP/1.1\r\n", 16);
  assert(parse_ethernet_ipv4(f4.data(), f4.size(), (uint16_t)f4.size(), ap_raw, sta_raw).kind == FrameKind::Ignored);
  auto f5 = make_frame(6, sta_ip, 50002, 80, (const uint8_t *)"GET / HTTP/1.1\r\n", 16);
  assert(parse_ethernet_ipv4(f5.data(), f5.size(), (uint16_t)f5.size(), ap_raw, sta_raw).kind == FrameKind::Ignored);

  // 5. Truncated frame -> safe Ignored
  uint8_t tiny[10] = {};
  assert(parse_ethernet_ipv4(tiny, sizeof(tiny), sizeof(tiny), ap_raw, sta_raw).kind == FrameKind::Ignored);

  printf("All 5 packet_parser tests passed.\n");
  return 0;
}
