#include "Screens.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"
#include <WiFi.h>

// System monitor. The static labels are drawn once; only the live values are rewritten each tick.

extern const ScreenDef kScreenSystem;

static const int Y_SIG = 68, Y_API = 132, Y_LAST = 152, Y_HEAP = 196, Y_SCREEN = 216;

static void clearLine(int y) { tft.fillRect(0, y, 320, 16, TFT_BLACK); }

static void drawSystem() {
  const bool first = !screenOwned(&kScreenSystem);
  if (first) {
    tftClear(); tftHeader(" SYSTEM MONITOR", TFT_BLUE);
    tft.setTextSize(2);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.setCursor(4, 28);  tft.print("-- WiFi --");
    tft.setCursor(4, 112); tft.print("-- API --");
    tft.setCursor(4, 176); tft.print("-- Sys --");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, 48);  tft.printf("SSID: %.14s", WiFi.SSID().c_str());
    tft.setCursor(4, 88);  tft.printf("IP: %s", WiFi.localIP().toString().c_str());
    screenClaim(&kScreenSystem);
  }

  int rssi = WiFi.RSSI();
  int bars = rssi > -50 ? 4 : rssi > -60 ? 3 : rssi > -70 ? 2 : rssi > -80 ? 1 : 0;
  unsigned long ago = (millis() - lastSuccess) / 1000;
  bool snapAdsb = adsbOk, snapWx = weatherOk;
  const ScreenDef* cur = activeScreen();

  tft.setTextSize(2);
  clearLine(Y_SIG);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setCursor(4, Y_SIG); tft.printf("Sig: %d dBm", rssi);
  for (int i = 0; i < 4; i++) {
    tft.setTextColor(i < bars ? TFT_GREEN : TFT_DARKGREY, TFT_BLACK);
    tft.setCursor(200 + i * 8, Y_SIG); tft.print("|");
  }

  clearLine(Y_API);
  tft.setCursor(4, Y_API);
  tft.setTextColor(snapAdsb ? TFT_GREEN : TFT_RED, TFT_BLACK);
  tft.printf("ADSB: %s ", snapAdsb ? "OK" : "FAIL");
  tft.setTextColor(snapWx ? TFT_GREEN : TFT_RED, TFT_BLACK);
  tft.printf("WX: %s", snapWx ? "OK" : "FAIL");

  clearLine(Y_LAST);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setCursor(4, Y_LAST); tft.printf("Last : %lus ago", ago);

  clearLine(Y_HEAP);
  tft.setCursor(4, Y_HEAP); tft.printf("Heap: %d KB", ESP.getFreeHeap() / 1024);

  clearLine(Y_SCREEN);
  tft.setCursor(4, Y_SCREEN); tft.printf("Screen: %s", cur ? cur->id : "?");

  String txt = "SYSTEM MONITOR\n";
  txt += "SSID: " + WiFi.SSID() + "\n";
  txt += "Signal: " + String(rssi) + " dBm\n";
  txt += "Ch: " + String(WiFi.channel()) + "\n";
  txt += "IP: " + WiFi.localIP().toString() + "\n";
  txt += "ADSB API: "    + String(snapAdsb ? "OK" : "FAIL") + "\n";
  txt += "Weather API: " + String(snapWx   ? "OK" : "FAIL") + "\n";
  txt += "Last update: " + String(ago) + "s ago\n";
  txt += "Heap: " + String(ESP.getFreeHeap() / 1024) + " KB";
  setPreview(txt);
}

const ScreenDef kScreenSystem = {
  "system", "System", "\xE2\x9A\x99", "SYSTEM",
  6,
  true, true,
  GESTURE_NONE,
  NEED_HEALTH,
  1000, nullptr,
  drawSystem, nullptr, nullptr, nullptr
};
