#include "Screens.h"
#include "ScreenCommon.h"
#include "Globals.h"
#include "Config.h"
#include "Display.h"
#include "Utils.h"
#include <time.h>

extern const ScreenDef kScreenClock;

static String s_lastDate = "";
static String s_lastTz = "";

static void drawClock() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 0)) {   // 0 = do not wait for NTP
    showStatus("NTP SYNC...");
    return;
  }
  String c_timezone, c_tzAbbr;
  long c_offset;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  c_timezone = timezone;
  c_offset = tzOffset;
  c_tzAbbr = tzAbbr;
  xSemaphoreGive(configMutex);

  char timeBuf[9], dateBuf[20];
  strftime(timeBuf, sizeof(timeBuf), "%H:%M:%S",     &timeinfo);
  strftime(dateBuf, sizeof(dateBuf), "%a, %d %b %Y", &timeinfo);

  int h = abs(c_offset) / 3600;
  int m = (abs(c_offset) % 3600) / 60;
  char gmtStr[16];
  snprintf(gmtStr, sizeof(gmtStr), "GMT%s%02d:%02d", (c_offset >= 0 ? "+" : "-"), h, m);
  String fullTz = String(gmtStr);
  if (c_tzAbbr.length() > 0) {
    String upperAbbr = c_tzAbbr;
    upperAbbr.toUpperCase();
    if (!upperAbbr.startsWith("GMT+") && !upperAbbr.startsWith("GMT-") &&
        !upperAbbr.startsWith("UTC+") && !upperAbbr.startsWith("UTC-")) {
      fullTz += " (" + c_tzAbbr + ")";
    }
  }

  bool fullRedraw = !screenOwned(&kScreenClock) || (s_lastDate != String(dateBuf)) || (s_lastTz != (fullTz + c_timezone));
  if (fullRedraw) {
    tftClear();
    tft.fillRect(0, 0, 320, 22, TFT_CYAN);
    tft.setTextColor(TFT_BLACK, TFT_CYAN); tft.setTextSize(1);
    tft.setTextDatum(TL_DATUM);
    tft.drawString("CLOCK", 4, 7);

    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setTextSize(3);
    tft.drawString(dateBuf, 160, 140);

    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextSize(2);
    tft.drawString(fullTz, 160, 180);

    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setTextSize(2);
    tft.drawString(c_timezone, 160, 210);

    screenClaim(&kScreenClock);
    s_lastDate = String(dateBuf);
    s_lastTz = fullTz + c_timezone;
  }

  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setTextSize(6);
  tft.drawString(timeBuf, 160, 80);
  tft.setTextDatum(TL_DATUM);

  setPreview("CLOCK\n" + String(timeBuf) + "\n" + String(dateBuf) + "\n" + fullTz + "\n" + c_timezone);
}

const ScreenDef kScreenClock = {
  "clock", "Clock", "\xE2\x8F\xB0", "CLOCK",
  5,
  true, true,
  GESTURE_NONE,
  NEED_NONE,
  1000, nullptr,
  drawClock, nullptr, nullptr, nullptr
};
