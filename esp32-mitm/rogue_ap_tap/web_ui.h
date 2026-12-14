#pragma once

#include <Arduino.h>

void web_ui_begin(const char *ap_ssid, IPAddress ap_ip, void (*on_reset)());
void web_ui_record_event(const char *line);
void web_ui_clear_events();
void web_ui_loop();
