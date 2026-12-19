// Wee Glo: remembers why Wee Glo last restarted, for the Error Log screen.
#ifndef WEEGLO_RESTART_H
#define WEEGLO_RESTART_H

#include <stdint.h>

#define WG_WHY_WIFI     1   // the Wi-Fi was lost
#define WG_WHY_UPDATE   2   // after an update
#define WG_WHY_SETTINGS 3   // after saving settings or Wi-Fi setup
#define WG_WHY_ERRORS   4   // too many errors in a row (a setting)
#define WG_WHY_PLANNED  5   // the daily restart time (a setting)

// Remembers why, then restarts. Use in place of ESP.restart().
void wgRestart(uint8_t why);

// Call once, early in setup(): reads why the last restart happened.
void wgRestartInit();

// Short reason for the Error Log, e.g. "power", "Wi-Fi lost", "update".
const char *wgRestartReason();

#endif
