#ifndef SCREEN_COMMON_H
#define SCREEN_COMMON_H
// Small helpers shared by the screen files.
#include <Arduino.h>
#include "Screens.h"

// True when WiFi is up. Otherwise draws the "NO WIFI" message once and returns false.
bool requireWifi();

// Draws a full-screen status message once (e.g. "LOADING...") and keeps it until something else clears the screen.
void showStatus(const String& text);

// True when a snapshot timestamp is recent enough to trust.
bool isFresh(unsigned long at, unsigned long maxAgeMs);

// Copy of the settings the UI needs, taken under one lock.
struct UiCfg {
  float lat, lon;
  int   range;
  int   units;          // 0 imperial, 1 metric
  bool  filterGround, filterGliders;
  uint32_t version;     // changes whenever config is saved
};
UiCfg readUiCfg();

// Timezone configured for the clock screen: UTC offset in seconds and a short label ("IST" or "GMT+05:30").
long   clockTzOffset();
String clockTzLabel();

#endif // SCREEN_COMMON_H
