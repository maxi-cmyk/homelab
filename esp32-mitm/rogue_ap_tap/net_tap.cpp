#include "net_tap.h"
#include "packet_parser.h"

#include <atomic>
#include <lwip/netif.h>
#include <lwip/pbuf.h>
#include <lwip/tcpip.h>
#include <string.h>

static const uint16_t WG_PORT = 41641;
static const size_t LOG_RING_SIZE = 16;
static const size_t LOG_LINE_LEN = 192;

static std::atomic<uint32_t> g_tcp_pkts{0};
static std::atomic<uint32_t> g_tcp_bytes{0};
static std::atomic<uint32_t> g_udp_pkts{0};
static std::atomic<uint32_t> g_udp_bytes{0};
static std::atomic<uint32_t> g_http_hits{0};
static std::atomic<uint32_t> g_opaque_hits{0};
static std::atomic<uint32_t> g_dropped_logs{0};

static std::atomic<uint32_t> g_ap_ip_raw{0};
static std::atomic<uint32_t> g_sta_ip_raw{0};
static std::atomic<bool> g_tap_ok{false};
static netif_input_fn g_orig_input = nullptr;

// Lock-free SPSC ring: lwIP tcpip_thread produces, Arduino loop() consumes.
static char g_ring[LOG_RING_SIZE][LOG_LINE_LEN];
static std::atomic<uint32_t> g_head{0};
static std::atomic<uint32_t> g_tail{0};

static void push_log(const char *msg) {
  uint32_t head = g_head.load(std::memory_order_relaxed);
  uint32_t next = (head + 1) % LOG_RING_SIZE;
  if (next == g_tail.load(std::memory_order_acquire)) {
    g_dropped_logs.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  strncpy(g_ring[head], msg, LOG_LINE_LEN - 1);
  g_ring[head][LOG_LINE_LEN - 1] = '\0';
  g_head.store(next, std::memory_order_release);
}

static err_t ap_tap_input(struct pbuf *p, struct netif *inp) {
  if (p != nullptr) {
    // shortcut: copies first 512 bytes per packet (enough for L3/L4 + HTTP request line);
    // upgrade to TCP stream reassembly if multi-segment HTTP headers are ever needed.
    uint8_t buf[512];
    uint16_t copied = pbuf_copy_partial(p, buf, sizeof(buf), 0);
    ParsedFrame f = parse_ethernet_ipv4(buf, copied, p->tot_len,
                                        g_ap_ip_raw.load(std::memory_order_relaxed),
                                        g_sta_ip_raw.load(std::memory_order_relaxed));
    if (f.proto == 6) {
      g_tcp_pkts.fetch_add(1, std::memory_order_relaxed);
      g_tcp_bytes.fetch_add(p->tot_len, std::memory_order_relaxed);
    } else if (f.proto == 17) {
      g_udp_pkts.fetch_add(1, std::memory_order_relaxed);
      g_udp_bytes.fetch_add(p->tot_len, std::memory_order_relaxed);
    }

    char line[LOG_LINE_LEN];
    if (f.kind == FrameKind::HttpCleartext) {
      g_http_hits.fetch_add(1, std::memory_order_relaxed);
      format_frame_log(f, line, sizeof(line));
      push_log(line);
    } else if (f.kind == FrameKind::TlsOpaque) {
      uint32_t n = g_opaque_hits.fetch_add(1, std::memory_order_relaxed) + 1;
      if ((n % 25) == 1) {
        format_frame_log(f, line, sizeof(line));
        push_log(line);
      }
    } else if (f.kind == FrameKind::UdpOpaque) {
      uint32_t n = g_opaque_hits.fetch_add(1, std::memory_order_relaxed) + 1;
      if ((n % 20) == 1 || f.dport == WG_PORT || f.sport == WG_PORT) {
        format_frame_log(f, line, sizeof(line));
        push_log(line);
      }
    }
  }
  return g_orig_input(p, inp);
}

static void install_on_tcpip(void *arg) {
  (void)arg;
  if (g_tap_ok.load(std::memory_order_relaxed)) return;
  uint32_t want = g_ap_ip_raw.load(std::memory_order_relaxed);
  for (struct netif *n = netif_list; n != nullptr; n = n->next) {
    if (ip4_addr_get_u32(netif_ip4_addr(n)) == want && n->input != nullptr) {
      g_orig_input = n->input;
      n->input = ap_tap_input;
      g_tap_ok.store(true, std::memory_order_release);
      push_log("[TAP] Installed L3 packet inspector on SoftAP netif");
      return;
    }
  }
  push_log("[TAP] Warning: SoftAP netif not found");
}

void tap_install(IPAddress ap_ip) {
  g_ap_ip_raw.store((uint32_t)ap_ip, std::memory_order_relaxed);
  tcpip_callback(install_on_tcpip, nullptr);
}

void tap_set_sta_ip(IPAddress sta_ip) {
  g_sta_ip_raw.store((uint32_t)sta_ip, std::memory_order_relaxed);
}

void tap_drain_logs(void (*on_line)(const char *line)) {
  uint32_t tail = g_tail.load(std::memory_order_relaxed);
  while (tail != g_head.load(std::memory_order_acquire)) {
    on_line(g_ring[tail]);
    tail = (tail + 1) % LOG_RING_SIZE;
    g_tail.store(tail, std::memory_order_release);
  }
}

void tap_reset() {
  g_tcp_pkts.store(0, std::memory_order_relaxed);
  g_tcp_bytes.store(0, std::memory_order_relaxed);
  g_udp_pkts.store(0, std::memory_order_relaxed);
  g_udp_bytes.store(0, std::memory_order_relaxed);
  g_http_hits.store(0, std::memory_order_relaxed);
  g_opaque_hits.store(0, std::memory_order_relaxed);
  g_dropped_logs.store(0, std::memory_order_relaxed);
}

TapSnapshot tap_snapshot() {
  return TapSnapshot{
      g_tap_ok.load(std::memory_order_acquire),
      g_tcp_pkts.load(std::memory_order_relaxed),
      g_tcp_bytes.load(std::memory_order_relaxed),
      g_udp_pkts.load(std::memory_order_relaxed),
      g_udp_bytes.load(std::memory_order_relaxed),
      g_http_hits.load(std::memory_order_relaxed),
      g_opaque_hits.load(std::memory_order_relaxed),
      g_dropped_logs.load(std::memory_order_relaxed),
  };
}
