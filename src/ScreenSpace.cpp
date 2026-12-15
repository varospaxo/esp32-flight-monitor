#include "Screens.h"
#include "ScreenCommon.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"
#include <time.h>

// Space launches: countdown to the next launch with mission, vehicle, agency, country and
// local launch time, plus the next two launches in brief. Data comes from DataHub (Launch Library 2).
// The static layout is painted once per data update; only the countdowns are rewritten each second.

extern const ScreenDef kScreenSpace;

static uint32_t s_ver = 0;
static String   s_tz;

// ─── Formatting helpers ──────────────────────────────────────────────────────
static String countdownLong(long secs) {
  char buf[24];
  char sign = secs >= 0 ? '-' : '+';
  long s = labs(secs);
  long d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60, sec = s % 60;
  if (d > 0) snprintf(buf, sizeof(buf), "T%c%ldd %02ld:%02ld:%02ld", sign, d, h, m, sec);
  else       snprintf(buf, sizeof(buf), "T%c%02ld:%02ld:%02ld", sign, h, m, sec);
  return String(buf);
}

static String countdownShort(long secs) {
  char buf[16];
  long s = labs(secs);
  long d = s / 86400, h = (s % 86400) / 3600, m = (s % 3600) / 60;
  if (d > 0)      snprintf(buf, sizeof(buf), "%ldd %ldh", d, h);
  else if (h > 0) snprintf(buf, sizeof(buf), "%ldh %ldm", h, m);
  else            snprintf(buf, sizeof(buf), "%ldm %lds", m, s % 60);
  return String(buf);
}

// Launch time shown in the clock screen's timezone.
static String localTime(time_t utc, long tzOff, bool withYear) {
  time_t t = utc + tzOff;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  char buf[32];
  strftime(buf, sizeof(buf), withYear ? "%d %b %Y  %H:%M" : "%d %b %H:%M", &tmv);
  return String(buf);
}

static String countryName(const String& code) {
  struct Map { const char* c; const char* n; };
  static const Map kMap[] = {
    {"USA", "USA"}, {"CHN", "CHINA"}, {"RUS", "RUSSIA"}, {"IND", "INDIA"}, {"JPN", "JAPAN"},
    {"NZL", "N.ZEALAND"}, {"FRA", "FRANCE"}, {"GUF", "F.GUIANA"}, {"KAZ", "KAZAKHSTAN"},
    {"KOR", "S.KOREA"}, {"PRK", "N.KOREA"}, {"IRN", "IRAN"}, {"ISR", "ISRAEL"}, {"GBR", "UK"},
    {"AUS", "AUSTRALIA"}, {"NOR", "NORWAY"}, {"BRA", "BRAZIL"}, {"SWE", "SWEDEN"}, {"UNK", "UNKNOWN"},
  };
  for (const Map& m : kMap) if (code == m.c) return m.n;
  return code.length() ? code : String("---");
}

static uint16_t statusColor(const String& s) {
  if (s == "Go" || s == "Success") return TFT_GREEN;
  if (s == "TBC")                  return TFT_YELLOW;
  if (s == "Hold" || s == "Failure") return TFT_RED;
  return TFT_LIGHTGREY;               // TBD and anything else
}

static String clip(const String& s, int n) { return s.length() > (unsigned)n ? s.substring(0, n) : s; }

// ─── Draw ────────────────────────────────────────────────────────────────────
static const int Y_COUNT = 38;      // big countdown
static const int Y_BRIEF = 206;     // first brief row

static void drawCountdown(long secs) {
  String s = countdownLong(secs);
  tft.fillRect(0, Y_COUNT, 320, 32, TFT_BLACK);
  tft.setTextSize(s.length() * 24 > 312 ? 3 : 4);   // long day counts need the smaller font
  tft.setTextColor(secs >= 0 ? TFT_WHITE : TFT_GREEN, TFT_BLACK);
  tft.setCursor(4, Y_COUNT + (s.length() * 24 > 312 ? 4 : 0));
  tft.print(s);
}

static void drawBriefTimes(const LaunchSnapshot& L, time_t now) {
  tft.setTextSize(1);
  for (int i = 1; i < 3 && i < (int)L.items.size(); i++) {
    int y = Y_BRIEF + (i - 1) * 16;
    tft.fillRect(262, y, 58, 10, TFT_BLACK);
    tft.setTextColor(TFT_GREENYELLOW, TFT_BLACK);
    tft.setCursor(262, y);
    tft.print(countdownShort((long)(L.items[i].net - now)));
  }
}

static void drawSpace() {
  if (!requireWifi()) return;

  LaunchPtr snap = hubLaunches();
  if (!snap) { showStatus("LOADING LAUNCHES..."); return; }
  if (!snap->ok || snap->items.empty()) { showStatus("NO UPCOMING\nLAUNCHES"); return; }

  time_t now = time(nullptr);
  if (now < 1700000000) { showStatus("SYNCING CLOCK..."); return; }   // NTP not set yet

  const long tzOff = clockTzOffset();
  const String tz = clockTzLabel();
  const Launch& next = snap->items[0];
  const long secs = (long)(next.net - now);

  const bool full = !screenOwned(&kScreenSpace) || s_ver != snap->version || s_tz != tz;
  s_ver = snap->version; s_tz = tz;

  if (full) {
    tftClear();
    tftHeader(" SPACE LAUNCHES", TFT_VIOLET);

    // Row 0: label and status badge
    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(4, 27); tft.print("NEXT LAUNCH");
    tft.setTextColor(statusColor(next.status), TFT_BLACK);
    tft.setCursor(244, 27); tft.printf("STATUS: %s", next.status.length() ? next.status.c_str() : "?");

    // Mission and vehicle
    tft.setTextSize(2);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setCursor(4, 76); tft.print(clip(next.mission, 26));
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.setCursor(4, 94); tft.print(clip(next.vehicle, 26));
    tft.drawFastHLine(4, 114, 312, TFT_CYAN);

    // Agency and country
    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(4, 118);   tft.print("AGENCY");
    tft.setCursor(172, 118); tft.print("COUNTRY");
    tft.setTextSize(2);
    tft.setTextColor(TFT_ORANGE, TFT_BLACK);
    tft.setCursor(4, 128);   tft.print(clip(next.agency, 13));
    tft.setTextColor(TFT_GREENYELLOW, TFT_BLACK);
    tft.setCursor(172, 128); tft.print(clip(countryName(next.country), 12));
    tft.drawFastHLine(4, 148, 312, TFT_CYAN);

    // Launch time in the clock screen's timezone
    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(4, 152); tft.printf("LAUNCH TIME (%s)", tz.c_str());
    tft.setTextSize(2);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, 162); tft.print(localTime(next.net, tzOff, true));
    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(4, 182); tft.print(clip(next.location, 52));
    tft.drawFastHLine(4, 194, 312, TFT_DARKGREY);

    // The next two, in brief
    tft.setTextSize(1);
    for (int i = 1; i < 3 && i < (int)snap->items.size(); i++) {
      const Launch& l = snap->items[i];
      int y = Y_BRIEF + (i - 1) * 16;
      tft.setTextColor(TFT_WHITE, TFT_BLACK);
      tft.setCursor(4, y);   tft.print(clip(l.vehicle + " - " + l.mission, 30));
      tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      tft.setCursor(190, y); tft.print(localTime(l.net, tzOff, false));
    }

    // Live-view text for the dashboard
    String txt = "SPACE LAUNCH\n";
    txt += next.mission + "|" + next.vehicle + "|" + next.agency + "|" + countryName(next.country) + "|"
         + localTime(next.net, tzOff, true) + " " + tz + "|" + countdownLong(secs) + "|" + next.status + "|" + next.location;
    for (int i = 1; i < 3 && i < (int)snap->items.size(); i++) {
      const Launch& l = snap->items[i];
      txt += "\nNEXT|" + l.mission + "|" + l.vehicle + "|" + localTime(l.net, tzOff, false) + "|" + countdownShort((long)(l.net - now));
    }
    setPreview(txt);
    screenClaim(&kScreenSpace);
  }

  // Every tick: only the moving numbers
  drawCountdown(secs);
  drawBriefTimes(*snap, now);
}

const ScreenDef kScreenSpace = {
  "space", "Space Launches", "\xF0\x9F\x9A\x80", "SPACE",
  12,                    // legacyId. 11 is the face screen.
  true, true,
  GESTURE_NONE,
  NEED_LAUNCH,
  1000, nullptr,
  drawSpace, nullptr, nullptr, nullptr,
  nullptr, 0
};
