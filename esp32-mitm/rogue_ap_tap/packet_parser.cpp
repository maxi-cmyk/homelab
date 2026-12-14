#include "packet_parser.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static uint16_t read_u16_be(const uint8_t *p) {
  return (uint16_t)((p[0] << 8) | p[1]);
}

static uint32_t read_u32_raw(const uint8_t *p) {
  uint32_t v = 0;
  memcpy(&v, p, sizeof(v));
  return v;
}

static bool starts_with(const uint8_t *buf, size_t len, const char *prefix) {
  size_t plen = strlen(prefix);
  return len >= plen && memcmp(buf, prefix, plen) == 0;
}

static bool is_http_request(const uint8_t *p, size_t len) {
  static const char *const METHODS[] = {"GET ", "POST ", "PUT ", "DELETE ", "HEAD ", "PATCH ", "OPTIONS "};
  for (const char *m : METHODS) {
    if (starts_with(p, len, m)) return true;
  }
  return false;
}

static bool contains_ci(const uint8_t *haystack, size_t len, const char *needle) {
  size_t nlen = strlen(needle);
  if (nlen == 0 || len < nlen) return false;
  for (size_t i = 0; i + nlen <= len; i++) {
    size_t j = 0;
    while (j < nlen && tolower(haystack[i + j]) == tolower((unsigned char)needle[j])) j++;
    if (j == nlen) return true;
  }
  return false;
}

ParsedFrame parse_ethernet_ipv4(const uint8_t *buf, size_t len, uint16_t total_len,
                                uint32_t ignore_ip_a, uint32_t ignore_ip_b) {
  ParsedFrame f;
  f.total_len = total_len;
  if (buf == nullptr || len < 34) return f;        // 14B Ethernet + 20B IPv4 minimum
  if (read_u16_be(buf + 12) != 0x0800) return f;   // IPv4 only

  const uint8_t *ip = buf + 14;
  uint8_t ihl = (uint8_t)((ip[0] & 0x0F) * 4);
  if (ihl < 20 || (size_t)(14 + ihl) > len) return f;

  uint32_t dst_raw = read_u32_raw(ip + 16);
  if ((ignore_ip_a != 0 && dst_raw == ignore_ip_a) ||
      (ignore_ip_b != 0 && dst_raw == ignore_ip_b)) {
    return f;
  }

  f.proto = ip[9];
  memcpy(f.dst_ip, ip + 16, 4);
  const uint8_t *l4 = ip + ihl;
  size_t l4_len = len - (14 + ihl);

  if (f.proto == 6 && l4_len >= 20) {  // TCP
    f.kind = FrameKind::TcpOther;
    f.sport = read_u16_be(l4);
    f.dport = read_u16_be(l4 + 2);
    uint8_t tcp_hl = (uint8_t)(((l4[12] >> 4) & 0x0F) * 4);
    if (tcp_hl < 20 || tcp_hl > l4_len) return f;

    const uint8_t *payload = l4 + tcp_hl;
    size_t plen = l4_len - tcp_hl;
    if (plen == 0) return f;

    if (is_http_request(payload, plen)) {
      f.kind = FrameKind::HttpCleartext;
      size_t rlen = 0;
      while (rlen < sizeof(f.req_line) - 1 && rlen < plen && payload[rlen] != '\r' && payload[rlen] != '\n') {
        f.req_line[rlen] = isprint(payload[rlen]) ? (char)payload[rlen] : '.';
        rlen++;
      }
      f.auth_exposed = contains_ci(payload, plen, "authorization:") ||
                       contains_ci(payload, plen, "x-api-key:") ||
                       contains_ci(payload, plen, "cookie:");
    } else if (f.dport == 443) {  // TLS / Tailscale DERP only; never misclassify cleartext HTTP body chunks
      f.kind = FrameKind::TlsOpaque;
      for (size_t i = 0; i < 4 && i < plen; i++) f.head[i] = payload[i];
    }
    return f;
  }

  if (f.proto == 17 && l4_len >= 8) {  // UDP
    f.sport = read_u16_be(l4);
    f.dport = read_u16_be(l4 + 2);
    if (f.dport == 53 || f.dport == 67 || f.dport == 68 || f.dport == 5353) {
      f.kind = FrameKind::UdpNoise;
      return f;
    }
    f.kind = FrameKind::UdpOpaque;
    const uint8_t *payload = l4 + 8;
    size_t plen = l4_len - 8;
    for (size_t i = 0; i < 4 && i < plen; i++) f.head[i] = payload[i];
    return f;
  }

  return f;
}

void format_frame_log(const ParsedFrame &f, char *out, size_t out_len) {
  if (f.kind == FrameKind::HttpCleartext) {
    snprintf(out, out_len, "[CLEARTEXT HTTP] -> %u.%u.%u.%u:%u | %s | auth_hdr=%s",
             f.dst_ip[0], f.dst_ip[1], f.dst_ip[2], f.dst_ip[3], f.dport,
             f.req_line, f.auth_exposed ? "EXPOSED(redacted)" : "none");
  } else if (f.kind == FrameKind::TlsOpaque) {
    snprintf(out, out_len, "[OPAQUE TCP] :%u -> %u.%u.%u.%u:%u (%uB) hex=%02x%02x%02x%02x",
             f.sport, f.dst_ip[0], f.dst_ip[1], f.dst_ip[2], f.dst_ip[3], f.dport,
             (unsigned)f.total_len, f.head[0], f.head[1], f.head[2], f.head[3]);
  } else if (f.kind == FrameKind::UdpOpaque) {
    snprintf(out, out_len, "[ENCRYPTED/UDP] :%u -> %u.%u.%u.%u:%u (%uB) head=%02x%02x%02x%02x",
             f.sport, f.dst_ip[0], f.dst_ip[1], f.dst_ip[2], f.dst_ip[3], f.dport,
             (unsigned)f.total_len, f.head[0], f.head[1], f.head[2], f.head[3]);
  } else if (out_len > 0) {
    out[0] = '\0';
  }
}
