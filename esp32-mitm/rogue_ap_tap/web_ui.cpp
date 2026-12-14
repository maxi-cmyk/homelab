#include "web_ui.h"
#include "dashboard_html.h"
#include "net_tap.h"

#include <WebServer.h>
#include <WiFi.h>
#include <string.h>

static const size_t HISTORY_SIZE = 24;
static const size_t LINE_LEN = 192;

static WebServer g_server(80);
static const char *g_ap_ssid = "";
static IPAddress g_ap_ip;
static void (*g_on_reset)() = nullptr;

static char g_history[HISTORY_SIZE][LINE_LEN];
static size_t g_history_count = 0;
static size_t g_history_next = 0;

static void append_json_str(String &out, const char *s) {
  out += '"';
  for (; *s; ++s) {
    char c = *s;
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if ((unsigned char)c >= 0x20) {
      out += c;
    }
  }
  out += '"';
}

static void handle_root() {
  g_server.send_P(200, "text/html; charset=utf-8", DASHBOARD_HTML);
}

static void handle_status() {
  TapSnapshot s = tap_snapshot();
  String json;
  json.reserve(2048);
  json += "{\"uptime_s\":";       json += (unsigned long)(millis() / 1000);
  json += ",\"ap_ssid\":";        append_json_str(json, g_ap_ssid);
  json += ",\"ap_ip\":";          append_json_str(json, g_ap_ip.toString().c_str());
  json += ",\"sta_ip\":";         append_json_str(json, WiFi.STA.localIP().toString().c_str());
  json += ",\"tap_ok\":";         json += s.tap_ok ? "true" : "false";
  json += ",\"tcp_pkts\":";       json += (unsigned long)s.tcp_pkts;
  json += ",\"tcp_bytes\":";      json += (unsigned long)s.tcp_bytes;
  json += ",\"udp_pkts\":";       json += (unsigned long)s.udp_pkts;
  json += ",\"udp_bytes\":";      json += (unsigned long)s.udp_bytes;
  json += ",\"http_hits\":";      json += (unsigned long)s.http_hits;
  json += ",\"opaque_hits\":";    json += (unsigned long)s.opaque_hits;
  json += ",\"events\":[";

  size_t start = (g_history_count < HISTORY_SIZE) ? 0 : g_history_next;
  for (size_t i = 0; i < g_history_count; i++) {
    if (i > 0) json += ',';
    append_json_str(json, g_history[(start + i) % HISTORY_SIZE]);
  }
  json += "]}";
  g_server.send(200, "application/json", json);
}

static void handle_reset() {
  if (g_on_reset != nullptr) g_on_reset();
  g_server.send(200, "application/json", "{\"ok\":true}");
}

void web_ui_begin(const char *ap_ssid, IPAddress ap_ip, void (*on_reset)()) {
  g_ap_ssid = ap_ssid;
  g_ap_ip = ap_ip;
  g_on_reset = on_reset;
  g_server.on("/", HTTP_GET, handle_root);
  g_server.on("/api/status", HTTP_GET, handle_status);
  g_server.on("/api/reset", HTTP_POST, handle_reset);
  g_server.begin();
}

void web_ui_record_event(const char *line) {
  strncpy(g_history[g_history_next], line, LINE_LEN - 1);
  g_history[g_history_next][LINE_LEN - 1] = '\0';
  g_history_next = (g_history_next + 1) % HISTORY_SIZE;
  if (g_history_count < HISTORY_SIZE) g_history_count++;
}

void web_ui_clear_events() {
  g_history_count = 0;
  g_history_next = 0;
}

void web_ui_loop() {
  g_server.handleClient();
}
