// Wee Glo: remembers why Wee Glo last restarted, for the Error Log screen.
// The reason is kept in memory that survives a software restart but not a power cut,
// and checked with a marker so a power-on never reads leftover values.
#include <Arduino.h>
#include <esp_system.h>
#include <esp_attr.h>
#include "WeeGloRestart.h"

#define WG_WHY_MARK 0x57470000UL   // "WG"

static RTC_NOINIT_ATTR uint32_t wgWhyStored;
static const char *wgReason = "unknown";

void wgRestart(uint8_t why) {
  wgWhyStored = WG_WHY_MARK | why;
  ESP.restart();
}

void wgRestartInit() {
  uint32_t stored = wgWhyStored;
  wgWhyStored = 0;
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  wgReason = "power"; return;
    case ESP_RST_BROWNOUT: wgReason = "low power"; return;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      wgReason = "crash"; return;
    case ESP_RST_SW:       break;
    default:               wgReason = "restart"; return;
  }
  if ((stored & 0xFFFF0000UL) != WG_WHY_MARK) { wgReason = "restart"; return; }
  switch (stored & 0xFF) {
    case WG_WHY_WIFI:     wgReason = "Wi-Fi lost"; break;
    case WG_WHY_UPDATE:   wgReason = "update"; break;
    case WG_WHY_SETTINGS: wgReason = "settings"; break;
    case WG_WHY_ERRORS:   wgReason = "errors"; break;
    case WG_WHY_PLANNED:  wgReason = "planned"; break;
    default:              wgReason = "restart"; break;
  }
}

const char *wgRestartReason() { return wgReason; }
