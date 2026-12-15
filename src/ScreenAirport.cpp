#include "Screens.h"
#include "ScreenCommon.h"
#include "FlightLogic.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"

// Airport board: arrivals and departures near home, with the inferred airport on top.

extern const ScreenDef kScreenAirport;

static const unsigned long MAX_AGE_MS = 40000;
static uint32_t s_adsbVer = 0, s_aptVer = 0, s_cfgVer = 0;
static String s_layout;

static void drawAirport() {
  if (!requireWifi()) return;

  AdsbPtr adsb = hubAdsb();
  if (!adsb || !isFresh(adsb->fetchedAt, MAX_AGE_MS)) { showStatus("LOADING AIRPORT..."); return; }
  if (!adsb->ok) { showStatus("AIRPORT ERR " + String(adsb->httpCode)); return; }

  AirportPtr apt = hubAirport();
  UiCfg cfg = readUiCfg();
  uint32_t aptVer = apt ? apt->version : 0;
  if (screenOwned(&kScreenAirport) && s_adsbVer == adsb->version && s_aptVer == aptVer && s_cfgVer == cfg.version) return;
  s_adsbVer = adsb->version; s_aptVer = aptVer; s_cfgVer = cfg.version;

  AirportBoard board = buildAirportBoard(*adsb);
  bool known = apt && apt->valid;
  String airport = (known && apt->code.length()) ? apt->code : String("LOCAL");

  // Full repaint only when the layout changes (airport, row counts, settings); otherwise rewrite the rows in place.
  String layout = String(aptVer) + "|" + String(board.arrCount) + "|" + String(board.depCount) + "|" + String(cfg.version);
  const bool full = !screenOwned(&kScreenAirport) || layout != s_layout;
  s_layout = layout;
  int y = 28;
  if (full) {
  tftClear();
  tftHeader((" " + airport + " ARRIVALS (" + String(cfg.range) + "km)").c_str(), TFT_ORANGE);
  if (known && apt->name.length() > 0) {
    tft.setTextSize(2);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, y); tft.print(apt->city); y += 20;
    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(4, y); tft.print(apt->name); y += 12;
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.setCursor(4, y); tft.print("ICAO:" + apt->icao + "  IATA:" + apt->code + "  ALT:" + String(apt->alt) + "ft"); y += 16;
  } else { y += 12; }
  } else {
    // same layout: jump to where the rows start
    y = (known && apt->name.length() > 0) ? 28 + 20 + 12 + 16 : 28 + 12;
  }

  if (board.arrCount == 0 && board.depCount == 0) {
    tft.setTextColor(TFT_YELLOW, TFT_BLACK); tft.setCursor(4, y); tft.print("No traffic detected");
  } else {
    if (board.arrCount > 0) {
      tft.setTextSize(1);
      tft.setTextColor(TFT_CYAN, TFT_BLACK); tft.setCursor(4, y); tft.print("ARRIVALS"); y += 12;
      for (int i = 0; i < board.arrCount; i++) {
        tft.fillRect(0, y, 320, 12, TFT_BLACK);
        tft.setTextColor(TFT_WHITE,    TFT_BLACK); tft.setCursor(4,   y); tft.print(board.arr[i].flight);
        tft.setTextColor(TFT_GREEN,    TFT_BLACK); tft.setCursor(100, y); tft.printf("%d ft", board.arr[i].alt);
        tft.setTextColor(TFT_DARKGREY, TFT_BLACK); tft.setCursor(200, y); tft.printf("%.1f nm", board.arr[i].dist);
        y += 14;
      }
      y += 4;
    }
    if (board.depCount > 0) {
      tft.setTextSize(1);
      tft.setTextColor(TFT_MAGENTA, TFT_BLACK); tft.setCursor(4, y); tft.print("DEPARTURES"); y += 12;
      for (int i = 0; i < board.depCount; i++) {
        tft.fillRect(0, y, 320, 12, TFT_BLACK);
        tft.setTextColor(TFT_WHITE,    TFT_BLACK); tft.setCursor(4,   y); tft.print(board.dep[i].flight);
        tft.setTextColor(TFT_GREEN,    TFT_BLACK); tft.setCursor(100, y); tft.printf("%d ft", board.dep[i].alt);
        tft.setTextColor(TFT_DARKGREY, TFT_BLACK); tft.setCursor(200, y); tft.printf("%.1f nm", board.dep[i].dist);
        y += 14;
      }
    }
  }

  String coords = known ? (String(apt->lat, 4) + "," + String(apt->lon, 4)) : String("0.0000,0.0000");
  String txt = "AIRPORT MONITOR\n" + airport + "\n"
             + (known ? apt->name : String("")) + "|" + (known ? apt->city : String("")) + "|"
             + (known ? apt->icao : String("")) + "|" + coords + "|" + String(known ? apt->alt : 0) + "\n";
  for (int i = 0; i < board.arrCount; i++)
    txt += "ARR:" + board.arr[i].flight + "|" + String(board.arr[i].alt) + " ft|" + String(board.arr[i].dist, 1) + " nm\n";
  for (int i = 0; i < board.depCount; i++)
    txt += "DEP:" + board.dep[i].flight + "|" + String(board.dep[i].alt) + " ft|" + String(board.dep[i].dist, 1) + " nm\n";
  if (board.arrCount == 0 && board.depCount == 0) txt += "No traffic detected";
  setPreview(txt);
  screenClaim(&kScreenAirport);
}

const ScreenDef kScreenAirport = {
  "airport", "Airport", "\xF0\x9F\x9B\xAC", "AIRPORT",
  2,
  true, true,
  GESTURE_NONE,
  NEED_ADSB | NEED_AIRPORT,
  250, nullptr,
  drawAirport, nullptr, nullptr, nullptr
};
