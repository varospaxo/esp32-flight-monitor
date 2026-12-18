#include "Screens.h"
#include "Globals.h"
#include "Config.h"
#include "Display.h"
#include "Utils.h"
#include <WiFi.h>
#include <LittleFS.h>

// Network info plus "Forget WiFi" and "Factory reset" and "Reboot" (each needs a confirm tap).

extern const ScreenDef kScreenNetwork;

#define NET_FORGET_X   4
#define NET_FORGET_Y   198
#define NET_FORGET_W   100
#define NET_FORGET_H   32
#define NET_RESET_X    110
#define NET_RESET_Y    198
#define NET_RESET_W    100
#define NET_RESET_H    32
#define NET_REBOOT_X   216
#define NET_REBOOT_Y   198
#define NET_REBOOT_W   100
#define NET_REBOOT_H   32
#define NET_CONFIRM_X  36
#define NET_CONFIRM_Y  150
#define NET_CONFIRM_W  110
#define NET_CONFIRM_H  36
#define NET_CANCEL_X   174
#define NET_CANCEL_Y   150
#define NET_CANCEL_W   110
#define NET_CANCEL_H   36
#define NET_CONFIRM_TIMEOUT_MS 6000UL

enum NetPending { NET_NONE = 0, NET_FORGET_ARMED = 1, NET_RESET_ARMED = 2, NET_REBOOT_ARMED = 3 };
static int s_pending = NET_NONE;
static unsigned long s_armedAt = 0;

static String s_lastKey;

static bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static int signalBars(int rssi) {
  return rssi > -50 ? 4 : rssi > -60 ? 3 : rssi > -70 ? 2 : rssi > -80 ? 1 : 0;
}

static void drawNetwork() {
  // Drop an expired confirmation so a stray later tap cannot trigger it
  if (s_pending != NET_NONE && millis() - s_armedAt > NET_CONFIRM_TIMEOUT_MS) {
    s_pending = NET_NONE;
    screenRelease(&kScreenNetwork);
  }

  bool connected = (WiFi.status() == WL_CONNECTED);
  int rssi = connected ? WiFi.RSSI() : 0;
  String key = String(s_pending) + "|" + String(connected) + "|" + String(signalBars(rssi)) + "|" + (connected ? WiFi.localIP().toString() : String(""));
  if (screenOwned(&kScreenNetwork) && key == s_lastKey) return;
  s_lastKey = key;

  tftClear();
  tftHeader(" NETWORK INFO", TFT_GREEN);
  int y = 30;

  tft.setTextSize(2);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setCursor(4, y);
  tft.print("WiFi:");
  y += 22;

  if (connected) {
    tft.setTextSize(1);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, y);
    tft.print("Network Name:");
    y += 12;

    tft.setTextSize(2);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setCursor(4, y);
    String ssidStr = WiFi.SSID();
    if (ssidStr.length() > 16) ssidStr = ssidStr.substring(0, 16) + "...";
    tft.print(ssidStr);
    y += 24;

    tft.setTextSize(1);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, y);
    tft.printf("Signal: %d dBm", rssi);
    y += 14;

    int bars = signalBars(rssi);
    for (int i = 0; i < 4; i++) {
      tft.setTextColor(i < bars ? TFT_GREEN : TFT_DARKGREY, TFT_BLACK);
      tft.setCursor(200 + i * 8, y - 4);
      tft.print("|");
    }
    y += 14;
    y += 8;

    tft.setTextSize(2);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.setCursor(4, y);
    tft.print("IP Address:");
    y += 22;

    tft.setTextSize(1);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setCursor(4, y);
    tft.print("LAN:");
    y += 12;

    tft.setTextSize(2);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, y);
    tft.print(WiFi.localIP().toString());
    y += 22;

    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(4, y);
    tft.printf("GW: %s", WiFi.gatewayIP().toString().c_str());

    String txt = "NETWORK INFO\n";
    txt += "WiFi Network: " + WiFi.SSID() + "\n";
    txt += "Signal: " + String(rssi) + " dBm\n";
    txt += "LAN IP: " + WiFi.localIP().toString() + "\n";
    txt += "Gateway: " + WiFi.gatewayIP().toString();
    setPreview(txt);
  } else {
    tft.setTextSize(2);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.setCursor(4, y);
    tft.print("NOT CONNECTED");
    y += 30;

    tft.setTextSize(1);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setCursor(4, y);
    tft.print("AP Mode Available:");
    y += 14;

    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, y);
    tft.print("SSID: ESP32-Radar");
    y += 12;
    tft.setCursor(4, y);
    tft.print("IP: 192.168.4.1");

    setPreview("NETWORK INFO\nNOT CONNECTED\nAP: ESP32-Radar\nIP: 192.168.4.1");
  }

  if (s_pending != NET_NONE) {
    // Confirmation overlay: blocks all other taps until CONFIRM/CANCEL or timeout
    const char* title  = (s_pending == NET_FORGET_ARMED) ? "FORGET WIFI?" : (s_pending == NET_REBOOT_ARMED) ? "REBOOT?" : "FACTORY RESET?";
    const char* detail = (s_pending == NET_FORGET_ARMED) ? "Reboots into AP mode" : (s_pending == NET_REBOOT_ARMED) ? "Restarts the device" : "Erases ALL settings";
    tft.fillRect(0, 100, 320, 100, TFT_BLACK);
    tft.drawRect(2, 100, 316, 100, TFT_RED);
    tft.setTextDatum(MC_DATUM);
    tft.setTextSize(2);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.drawString(title, 160, 118);
    tft.setTextSize(1);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.drawString(detail, 160, 138);
    tft.setTextDatum(TL_DATUM);
    drawButton(NET_CONFIRM_X, NET_CONFIRM_Y, NET_CONFIRM_W, NET_CONFIRM_H, true,  "CONFIRM");
    drawButton(NET_CANCEL_X,  NET_CANCEL_Y,  NET_CANCEL_W,  NET_CANCEL_H,  false, "CANCEL");
  } else {
    drawButton(NET_FORGET_X, NET_FORGET_Y, NET_FORGET_W, NET_FORGET_H, false, "FORGET WIFI");
    drawButton(NET_RESET_X,  NET_RESET_Y,  NET_RESET_W,  NET_RESET_H,  false, "FACTORY RESET");
    drawButton(NET_REBOOT_X, NET_REBOOT_Y, NET_REBOOT_W, NET_REBOOT_H, false, "REBOOT");
  }
  screenClaim(&kScreenNetwork);
}

static void doForgetWifi() {
  Log.println("Network info: Forget WiFi CONFIRMED, clearing credentials and rebooting");
  xSemaphoreTake(configMutex, portMAX_DELAY);
  ssid = ""; pass = "";
  bool ok = saveConfig();
  xSemaphoreGive(configMutex);
  drawText(ok ? "WIFI FORGOTTEN\nREBOOTING..." : "SAVE FAILED");
  delay(800);
  if (ok) ESP.restart();
}

static void doReboot() {
  Log.println("Network info: Reboot CONFIRMED");
  drawText("REBOOTING...");
  delay(800);
  ESP.restart();
}

static void doFactoryReset() {
  Log.println("Network info: Factory Reset CONFIRMED, wiping config and rebooting");
  drawText("FACTORY RESET\nREBOOTING...");
  LittleFS.remove("/config.json");
  delay(800);
  ESP.restart();
}

static bool onTapNetwork(uint16_t tx, uint16_t ty) {
  // x-axis is mirrored on this touch controller
  int x = 320 - tx;
  int y = ty;

  if (s_pending != NET_NONE && millis() - s_armedAt > NET_CONFIRM_TIMEOUT_MS) {
    s_pending = NET_NONE;
    Log.println("Network info: confirmation expired");
    return true;
  }

  if (s_pending != NET_NONE) {
    if (inRect(x, y, NET_CONFIRM_X, NET_CONFIRM_Y, NET_CONFIRM_W, NET_CONFIRM_H)) {
      int armed = s_pending;
      s_pending = NET_NONE;
      if (armed == NET_FORGET_ARMED) doForgetWifi();
      else if (armed == NET_REBOOT_ARMED) doReboot();
      else doFactoryReset();
      return true;
    }
    if (inRect(x, y, NET_CANCEL_X, NET_CANCEL_Y, NET_CANCEL_W, NET_CANCEL_H)) {
      s_pending = NET_NONE;
      Log.println("Network info: confirmation cancelled");
      return true;
    }
    return false; // ignore taps elsewhere while a confirmation is showing
  }

  if (inRect(x, y, NET_FORGET_X, NET_FORGET_Y, NET_FORGET_W, NET_FORGET_H)) {
    s_pending = NET_FORGET_ARMED; s_armedAt = millis();
    Log.println("Network info: Forget WiFi armed, awaiting confirmation");
    return true;
  }
  if (inRect(x, y, NET_RESET_X, NET_RESET_Y, NET_RESET_W, NET_RESET_H)) {
    s_pending = NET_RESET_ARMED; s_armedAt = millis();
    Log.println("Network info: Factory Reset armed, awaiting confirmation");
    return true;
  }
  if (inRect(x, y, NET_REBOOT_X, NET_REBOOT_Y, NET_REBOOT_W, NET_REBOOT_H)) {
    s_pending = NET_REBOOT_ARMED; s_armedAt = millis();
    Log.println("Network info: Reboot armed, awaiting confirmation");
    return true;
  }
  return false;
}

static void onLeaveNetwork() { s_pending = NET_NONE; }   // never leave a confirmation armed in the background

const ScreenDef kScreenNetwork = {
  "network", "Network Info", "\xF0\x9F\x93\xB6", "NETWORK",
  9,
  false, false,
  GESTURE_SWIPE_DOWN,
  NEED_NONE,
  1000, nullptr,
  drawNetwork, nullptr, onLeaveNetwork, onTapNetwork
};
