#include "Screens.h"
#include "ScreenCommon.h"
#include "FlightLogic.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"
#include <TJpg_Decoder.h>

// Flight radar: nearest aircraft in detail plus two more below.
// Draws from DataHub snapshots only. Route, logo and flags appear as they arrive.

extern const ScreenDef kScreenFlight;

static const unsigned long MAX_AGE_MS = 40000;

static uint32_t s_adsbVer = 0, s_routeVer = 0, s_cfgVer = 0;
static String s_callsign;

static void drawJpeg(const std::vector<uint8_t>& jpg, int x, int y) {
  if (jpg.empty()) return;
  TJpgDec.setJpgScale(1);
  TJpgDec.drawJpg(x, y, jpg.data(), jpg.size());
}

static String fullAirportName(const String& name, const String& city, const String& icao, const String& iata) {
  if (name.length() == 0) return "";
  String s;
  if (city.length() && name.indexOf(city) == -1) s += city + ", ";
  String code = icao.length() ? icao : iata;
  if (code.length()) s += code + " - ";
  return s + name;
}

static void drawFlight() {
  if (!requireWifi()) return;

  AdsbPtr adsb = hubAdsb();
  if (!adsb || !isFresh(adsb->fetchedAt, MAX_AGE_MS)) { showStatus("LOADING FLIGHTS..."); return; }
  if (!adsb->ok) { showStatus("FLIGHT ERR " + String(adsb->httpCode)); return; }
  if (adsb->total == 0) { showStatus("NO AIRCRAFT\nIN RANGE"); return; }

  UiCfg cfg = readUiCfg();
  int idx[3];
  int count = selectNearest(*adsb, cfg.filterGround, cfg.filterGliders, idx, 3);
  if (count == 0) { showStatus("NO AIRCRAFT\nIN RANGE"); return; }
  const Aircraft& top = adsb->ac[idx[0]];

  RoutePtr route = hubRoute();
  bool haveRoute = route && route->callsign == top.flight;
  uint32_t routeVer = haveRoute ? route->version : 0;

  if (screenOwned(&kScreenFlight) && s_adsbVer == adsb->version && s_routeVer == routeVer && s_cfgVer == cfg.version) return;
  // Full repaint only when the layout content changes (new plane, route data arrived, settings changed).
  // A plain ADS-B refresh just rewrites the moving numbers in place, so the screen never blanks.
  const bool full = !screenOwned(&kScreenFlight) || s_callsign != top.flight || s_cfgVer != cfg.version;   // wipe + redraw everything
  const bool staticPart = full || s_routeVer != routeVer;                                                   // route data arrived: redo top section only
  s_adsbVer = adsb->version; s_routeVer = routeVer; s_cfgVer = cfg.version; s_callsign = top.flight;

  static const RouteInfo kEmpty{};
  const RouteInfo& r = haveRoute ? *route : kEmpty;

  String fullOrig = fullAirportName(r.originName, r.originCity, r.originIcao, r.originIata);
  String fullDest = fullAirportName(r.destName,   r.destCity,   r.destIcao,   r.destIata);
  String oCode = airportCode(r.originIata, r.originIcao);
  String dCode = airportCode(r.destIata,   r.destIcao);

  if (full) {
    tftClear();
    tft.fillRect(0, 0, 320, 22, TFT_YELLOW);
    tft.setTextColor(TFT_BLACK, TFT_YELLOW); tft.setTextSize(1);
    tft.setCursor(4, 8); tft.printf("OVERHEAD TRACKER  %dkm", cfg.range);
  }
  tft.fillRect(286, 4, 34, 14, TFT_YELLOW);   // aircraft count
  tft.setTextColor(TFT_BLACK, TFT_YELLOW); tft.setTextSize(1);
  tft.setCursor(290, 8); tft.print(String(1) + "/" + String(adsb->total));
  int y = 26;

  float dAlt = top.alt, dSpd = top.spd, dVSpd = top.vspd, dDist = top.dist;
  const char* uAlt = "FT", *uSpd = "KT", *uVSpd = "FPM", *uDist = "NM";
  if (cfg.units == 1) { // Metric
    dAlt *= 0.3048f;  uAlt = "M";
    dSpd *= 1.852f;   uSpd = "KM/H";
    dVSpd *= 0.3048f; uVSpd = "M/M";
    dDist *= 1.852f;  uDist = "KM";
  }

  String modelStr = r.acType;
  if (modelStr.length() == 0) modelStr = top.type;
  if (modelStr.length() == 0) modelStr = categoryName(top.cat);
  String routeStr = "UNKNOWN";
  String route2 = "";
  if (oCode.length() && dCode.length()) { routeStr = oCode + " > " + dCode; route2 = oCode + "-" + dCode; }

  if (staticPart) {   // top section: callsign, airline, logo, type/reg/route, airports, flags
  if (!full) tft.fillRect(0, 24, 320, 126, TFT_BLACK);
  // Row 1: Callsign & Airline
  tft.setTextSize(3);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setCursor(4, y); tft.print(top.flight);
  y += 24;
  tft.setTextSize(2);
  tft.setTextColor(TFT_ORANGE, TFT_BLACK);
  tft.setCursor(4, y); tft.print(r.airline.length() ? r.airline : "UNKNOWN");
  drawJpeg(r.logo, 260, 32);   // 50x50 airline logo

  y = 86; // Prevent intersection with logo ending at y=84
  tft.drawFastHLine(4, y, 250, TFT_CYAN); y += 4;

  // Row 2: Type & Reg & Route
  tft.setTextSize(1);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.setCursor(4, y); tft.print("AIRCRAFT TYPE");
  tft.setCursor(110, y); tft.print("REGISTRATION");
  tft.setCursor(200, y); tft.print("ROUTE");
  y += 10;
  tft.setTextSize(2);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setCursor(4, y); tft.print(modelStr.substring(0, 8));
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setCursor(110, y); tft.print(top.reg.length() ? top.reg : "???");
  tft.setTextColor(TFT_GREENYELLOW, TFT_BLACK);
  tft.setCursor(200, y); tft.print(routeStr.substring(0, 10));
  y += 18;
  tft.drawFastHLine(4, y, 312, TFT_CYAN); y += 4;

  // Row 3: Airports (flag + name)
  auto drawAirportLine = [&](int curY, const String& name, const std::vector<uint8_t>& flag) {
    if (name.length() == 0) return;
    drawJpeg(flag, 4, curY - 2);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.setTextSize(1);
    tft.setCursor(4 + 24, curY);
    tft.print(name.substring(0, 42)); // Truncated to prevent overflow
  };
  if (fullOrig.length() || fullDest.length()) {
    drawAirportLine(y, fullOrig, r.originFlag); y += 14;
    drawAirportLine(y, fullDest, r.destFlag);   y += 14;
  } else {
    y += 28;
  }
  }   // end static part

  // Row 4: Altitude, Speed, Distance (rewritten in place on every refresh)
  y = 150;   // fixed layout position after the airport rows
  if (full) tft.drawFastHLine(4, y, 312, TFT_CYAN);
  y += 4;
  String phase = "CRUISE";
  uint16_t phaseColor = TFT_GREEN;
  if (dAlt < 4000 && dVSpd < -250) { phase = "LANDING"; phaseColor = TFT_RED; }
  else if (dAlt < 4000 && dVSpd > 250) { phase = "TAKEOFF"; phaseColor = TFT_ORANGE; }
  else if (dVSpd > 250) { phase = "CLIMBING"; phaseColor = TFT_ORANGE; }
  else if (dVSpd < -250) { phase = "DESCENT"; phaseColor = TFT_RED; }
  if (full) {
    tft.setTextSize(1);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(4, y); tft.print("PHASE");
    tft.setCursor(100, y); tft.printf("ALT (%s)", uAlt);
    tft.setCursor(190, y); tft.printf("SPD (%s)", uSpd);
    tft.setCursor(265, y); tft.printf("DST (%s)", uDist);
  }
  y += 10;
  tft.fillRect(0, y, 320, 16, TFT_BLACK);
  tft.setTextSize(2);
  tft.setTextColor(phaseColor, TFT_BLACK);
  tft.setCursor(4, y); tft.print(phase);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setCursor(100, y); tft.printf("%.0f", dAlt);
  tft.setCursor(190, y); tft.printf("%.0f", dSpd);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setCursor(265, y); tft.printf("%.1f", dDist);
  y += 18;
  tft.fillRect(0, y, 320, 10, TFT_BLACK);
  uint16_t vsColor = dVSpd > 100 ? TFT_GREEN : (dVSpd < -100 ? TFT_RED : TFT_WHITE);
  tft.setTextSize(1);
  tft.setTextColor(vsColor, TFT_BLACK);
  tft.setCursor(4, y); tft.printf("%.0f %s", dVSpd, uVSpd);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  if (top.hdg >= 0) {
    tft.setCursor(110, y); tft.printf("HDG: %.0f\xC2\xB0", top.hdg);
  }
  y += 12;

  // Bottom: secondary aircraft
  if (full) tft.drawFastHLine(4, y, 312, TFT_DARKGREY);
  y += 4;
  tft.fillRect(0, y, 320, 240 - y, TFT_BLACK);
  for (int i = 1; i < count; i++) {
    const Aircraft& s = adsb->ac[idx[i]];
    float sAlt = s.alt, sDist = s.dist, sSpd = s.spd, sHdg = s.hdg;
    if (cfg.units == 1) { sAlt *= 0.3048f; sDist *= 1.852f; sSpd *= 1.852f; }
    tft.setTextSize(2);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setCursor(4, y);   tft.print(s.flight.substring(0, 6));
    tft.setTextColor(TFT_GREENYELLOW, TFT_BLACK);
    tft.setCursor(85, y);  tft.printf("%.0f", sAlt);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setCursor(155, y); tft.printf("%.0f", sSpd);
    tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    tft.setCursor(205, y); tft.printf("%03d", (int)sHdg);
    tft.setTextColor(TFT_CYAN, TFT_BLACK);
    tft.setCursor(255, y); tft.printf("%.1f", sDist);
    y += 18;
    if (y > 230) break;
  }

  // Live-view text for the web dashboard (format unchanged)
  String ptxt = "FLIGHT RADAR\n" + top.flight;
  ptxt += "|" + route2;
  ptxt += "|" + String(1) + "/" + String(adsb->total);
  ptxt += "|" + String(dAlt, 0) + uAlt;
  ptxt += "|" + String(dVSpd, 0) + uVSpd;
  ptxt += "|" + String(dSpd, 0) + uSpd;
  ptxt += "|" + String(dDist, 1) + uDist;
  ptxt += "|" + top.reg;
  ptxt += "|" + modelStr;
  ptxt += "|" + formatDMS(top.lat, true) + " " + formatDMS(top.lon, false);
  ptxt += "|" + (top.hdg >= 0 ? String(top.hdg, 0) : String("---"));
  ptxt += "|" + r.airline;
  ptxt += "|" + fullOrig + "|" + r.originCountry;
  ptxt += "|" + fullDest + "|" + r.destCountry;
  for (int i = 1; i < count; i++) {
    const Aircraft& s = adsb->ac[idx[i]];
    float sAlt = s.alt, sDist = s.dist, sSpd = s.spd, sHdg = s.hdg;
    if (cfg.units == 1) { sAlt *= 0.3048f; sDist *= 1.852f; sSpd *= 1.852f; }
    char sbuf[128];
    snprintf(sbuf, sizeof(sbuf), "SEC|%s|%.0f|%.0f|%03d|%.1f", s.flight.substring(0, 6).c_str(), sAlt, sSpd, (int)sHdg, sDist);
    ptxt += "\n" + String(sbuf);
  }
  setPreview(ptxt);
  screenClaim(&kScreenFlight);
}

const ScreenDef kScreenFlight = {
  "flight", "Flight Radar", "\xE2\x9C\x88", "FLIGHT",
  1,                     // legacyId (config.json / web API)
  true, true,            // inCycle, cycleDefault
  GESTURE_NONE,
  NEED_ADSB | NEED_ROUTE,
  250, nullptr,          // tickMs, tickFn
  drawFlight, nullptr, nullptr, nullptr
};
