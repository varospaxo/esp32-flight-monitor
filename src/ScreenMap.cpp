#include "Screens.h"
#include "ScreenCommon.h"
#include "FlightLogic.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"

// Radar map: aircraft projected around home, plus the inferred airport.
// On refresh the previous markers are erased and the new ones drawn (no full-screen clear), so it does not flash.

extern const ScreenDef kScreenMap;

static const unsigned long MAX_AGE_MS = 40000;
static const int CX = 160, CY = 130, MAXR = 100;
static uint32_t s_adsbVer = 0, s_aptVer = 0, s_cfgVer = 0;

struct DrawnMark {
  int px, py, x2, y2;
  bool hasTrack;
  String label, type;
};
static std::vector<DrawnMark> s_prev;
static bool s_prevApt = false;
static int s_aptX = 0, s_aptY = 0;
static String s_aptCode;

static void drawStatic(int range) {
  tft.drawCircle(CX, CY, MAXR,     TFT_DARKCYAN);
  tft.drawCircle(CX, CY, MAXR / 2, TFT_DARKCYAN);
  tft.drawCircle(CX, CY, 3,        TFT_WHITE);
  tft.drawFastHLine(CX - MAXR, CY, MAXR * 2, TFT_DARKCYAN);
  tft.drawFastVLine(CX, CY - MAXR, MAXR * 2, TFT_DARKCYAN);
  tft.setTextColor(TFT_CYAN, TFT_BLACK); tft.setTextSize(2);
  tft.setCursor(4, 2); tft.printf("RADAR  %dkm", range);
  tft.setTextSize(1);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.setCursor(CX + MAXR + 4, CY - 4); tft.printf("%dkm", range);
  tft.setCursor(CX + MAXR / 2 - 8, CY + 4); tft.printf("%d", range / 2);
}

static void erasePrevious() {
  tft.setTextColor(TFT_BLACK, TFT_BLACK);
  for (const DrawnMark& m : s_prev) {
    if (m.hasTrack) tft.drawLine(m.px, m.py, m.x2, m.y2, TFT_BLACK);
    tft.fillCircle(m.px, m.py, 3, TFT_BLACK);
    tft.setTextSize(1);
    tft.setCursor(m.px + 6, m.py - 8); tft.print(m.label);
    if (m.type.length()) { tft.setCursor(m.px + 6, m.py + 8); tft.print(m.type); }
  }
  if (s_prevApt) {
    tft.fillCircle(s_aptX, s_aptY, 4, TFT_BLACK);
    tft.setTextSize(2);
    tft.setCursor(s_aptX + 6, s_aptY - 8); tft.print(s_aptCode);
  }
  s_prev.clear();
  s_prevApt = false;
}

static void drawMap() {
  if (!requireWifi()) return;

  AdsbPtr adsb = hubAdsb();
  if (!adsb || !isFresh(adsb->fetchedAt, MAX_AGE_MS)) { showStatus("LOADING MAP..."); return; }
  if (!adsb->ok) { showStatus("MAP ERR " + String(adsb->httpCode)); return; }

  AirportPtr apt = hubAirport();
  UiCfg cfg = readUiCfg();
  uint32_t aptVer = apt ? apt->version : 0;
  if (screenOwned(&kScreenMap) && s_adsbVer == adsb->version && s_aptVer == aptVer && s_cfgVer == cfg.version) return;
  const bool full = !screenOwned(&kScreenMap) || s_cfgVer != cfg.version;
  s_adsbVer = adsb->version; s_aptVer = aptVer; s_cfgVer = cfg.version;

  if (full) {
    tftClear();
    s_prev.clear();
    s_prevApt = false;
  } else {
    erasePrevious();
  }
  drawStatic(cfg.range);

  String txt = "RADAR MAP\n";
  float rangeNm = cfg.range * 0.54f;
  float maxDeg = cfg.range / 111.0f;
  int plotCount = 0;
  for (const Aircraft& a : adsb->ac) {
    if (plotCount >= 15) break;
    if (a.alt <= 0) continue;
    if (a.dist > rangeNm || a.lat == 0) continue;
    if (maxDeg == 0) continue;
    String fl = a.flight;
    if (fl.length() == 0 || fl == "???") {
      fl = a.reg;
      if (fl.length() == 0) fl = "?";
    }
    float dx = (a.lon - cfg.lon) * cos(radians(cfg.lat));
    float dy = (a.lat - cfg.lat);
    DrawnMark m;
    m.px = constrain(CX + (int)((dx / maxDeg) * MAXR), 10, 310);
    m.py = constrain(CY - (int)((dy / maxDeg) * MAXR), 20, 230);
    m.hasTrack = a.hdg >= 0;
    m.x2 = m.px; m.y2 = m.py;
    if (m.hasTrack) {
      float trad = (a.hdg - 90) * PI / 180.0;
      m.x2 = m.px + cos(trad) * 10;
      m.y2 = m.py + sin(trad) * 10;
      tft.drawLine(m.px, m.py, m.x2, m.y2, TFT_CYAN);
      tft.fillCircle(m.px, m.py, 2, TFT_CYAN);
    } else {
      tft.fillCircle(m.px, m.py, 3, TFT_CYAN);
    }
    tft.setTextSize(1);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setCursor(m.px + 6, m.py - 8); tft.print(fl);
    if (a.type.length()) { tft.setCursor(m.px + 6, m.py + 8); tft.print(a.type); }
    m.label = fl; m.type = a.type;
    s_prev.push_back(m);

    float bearingRad = atan2(dx, dy);
    int bearing = ((int)(degrees(bearingRad) + 360)) % 360;
    txt += fl + " (" + a.type + ") " + String(a.dist, 1) + "nm B" + String(bearing) + " T" + String((int)a.hdg) + "\n";
    plotCount++;
  }

  if (apt && apt->valid && apt->lat != 0 && apt->code.length()) {
    float aptKm = haversine(cfg.lat, cfg.lon, apt->lat, apt->lon);
    float aptNm = aptKm / 1.852f;
    if (aptKm <= (float)cfg.range && maxDeg > 0) {
      float adx = (apt->lon - cfg.lon) * cos(radians(cfg.lat));
      float ady = (apt->lat - cfg.lat);
      s_aptX = constrain(CX + (int)((adx / maxDeg) * MAXR), CX - MAXR, CX + MAXR);
      s_aptY = constrain(CY - (int)((ady / maxDeg) * MAXR), CY - MAXR, CY + MAXR);
      s_aptCode = apt->code;
      s_prevApt = true;
      tft.fillCircle(s_aptX, s_aptY, 4, TFT_RED);
      tft.setTextSize(2);
      tft.setTextColor(TFT_RED, TFT_BLACK);
      tft.setCursor(s_aptX + 6, s_aptY - 8); tft.print(apt->code);
      int aptBearing = ((int)(degrees(atan2(adx, ady)) + 360)) % 360;
      txt += "[APT] " + apt->code + " " + String(aptNm, 1) + "nm B" + String(aptBearing) + " T0\n";
    }
  }

  if (txt == "RADAR MAP\n") txt += "No aircraft in range";
  setPreview(txt);
  screenClaim(&kScreenMap);
}

const ScreenDef kScreenMap = {
  "map", "Radar Map", "\xF0\x9F\x97\xBA", "MAP",
  3,
  true, true,
  GESTURE_NONE,
  NEED_ADSB | NEED_AIRPORT,
  250, nullptr,
  drawMap, nullptr, nullptr, nullptr
};
