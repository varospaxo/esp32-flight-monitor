#include "ScreenCommon.h"
#include "Globals.h"
#include "Config.h"
#include "Display.h"
#include <WiFi.h>

static int s_noWifiMarker;
static String s_statusText;
static int s_statusMarker;

bool requireWifi() {
  if (WiFi.status() == WL_CONNECTED) return true;
  if (!screenOwned(&s_noWifiMarker)) {
    drawText("NO WIFI\nCONNECT TO: ESP32-Radar\nCONFIG AT: 192.168.4.1");
    screenClaim(&s_noWifiMarker);
  }
  return false;
}

void showStatus(const String& text) {
  if (screenOwned(&s_statusMarker) && s_statusText == text) return;
  drawText(text);
  s_statusText = text;
  screenClaim(&s_statusMarker);
}

bool isFresh(unsigned long at, unsigned long maxAgeMs) {
  return at != 0 && (millis() - at) <= maxAgeMs;
}

long clockTzOffset() {
  xSemaphoreTake(configMutex, portMAX_DELAY);
  long off = tzOffset;
  xSemaphoreGive(configMutex);
  return off;
}

String clockTzLabel() {
  String abbr;
  long off;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  abbr = tzAbbr; off = tzOffset;
  xSemaphoreGive(configMutex);
  if (abbr.length() > 0) return abbr;
  char buf[16];
  snprintf(buf, sizeof(buf), "GMT%s%02ld:%02ld", off >= 0 ? "+" : "-", labs(off) / 3600, (labs(off) % 3600) / 60);
  return String(buf);
}

UiCfg readUiCfg() {
  UiCfg c;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  c.lat = lat; c.lon = lon; c.range = range_km; c.units = units;
  c.filterGround = filterGround; c.filterGliders = filterGliders;
  c.version = configVersion;
  xSemaphoreGive(configMutex);
  return c;
}
