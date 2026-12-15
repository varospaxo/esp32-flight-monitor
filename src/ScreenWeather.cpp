#include "Screens.h"
#include "ScreenCommon.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"

extern const ScreenDef kScreenWeather;

static uint32_t s_ver = 0;

static void drawWeather() {
  if (!requireWifi()) return;

  WeatherPtr w = hubWeather();
  if (!w) { showStatus("LOADING WEATHER..."); return; }
  if (!w->ok) { showStatus("WEATHER ERR\nRETRYING..."); return; }
  if (screenOwned(&kScreenWeather) && s_ver == w->version) return;
  s_ver = w->version;

  tftClear(); tftHeader(" WEATHER", 0x07E0);

  // 2 columns x 4 rows starting at y=26, each cell 160x53
  struct WCell { String label; uint16_t lColor; String value; uint16_t vColor; } cells[8];
  cells[0] = {"TEMPERATURE", TFT_YELLOW,  String(w->temp, 1) + " C",            TFT_WHITE};
  cells[1] = {"HUMIDITY",    TFT_CYAN,    String(w->humidity) + "%",            TFT_WHITE};
  cells[2] = {"WIND SPEED",  TFT_ORANGE,  String(w->wind, 1) + " kph",          TFT_WHITE};
  cells[3] = {"WIND DIR",    TFT_ORANGE,  String((int)w->windDir) + " deg",     TFT_WHITE};
  cells[4] = {"UV INDEX",    TFT_RED,     String(w->uv),                        TFT_WHITE};
  cells[5] = {"PRECIP",      TFT_CYAN,    String(w->rain, 1) + " mm",           TFT_WHITE};
  cells[6] = {"VISIBILITY",  TFT_MAGENTA, String(w->visibility / 1000) + " km", TFT_WHITE};
  int aqi = w->aqi;
  uint16_t aqiColor = aqi > 150 ? TFT_RED : aqi > 100 ? TFT_ORANGE : aqi > 50 ? TFT_YELLOW : TFT_GREEN;
  cells[7] = {"AQI",         aqiColor,    aqi >= 0 ? String(aqi) + " " + aqiLabel(aqi) : String("N/A"), aqiColor};

  const int cellW = 160, cellH = 53;
  for (int i = 0; i < 8; i++) {
    int cx = (i % 2) * cellW;
    int cy = 26 + (i / 2) * cellH;
    if (i > 0) {
      if (i % 2 == 0) tft.drawFastHLine(0, cy, 320, TFT_DARKGREY);
      if (i % 2 == 1) tft.drawFastVLine(160, cy, cellH, TFT_DARKGREY);
    }
    tft.setTextSize(1);
    tft.setTextColor(cells[i].lColor, TFT_BLACK);
    tft.setCursor(cx + 4, cy + 6);
    tft.print(cells[i].label.c_str());
    tft.setTextSize(2);
    tft.setTextColor(cells[i].vColor, TFT_BLACK);
    tft.setCursor(cx + 4, cy + 18);
    tft.print(cells[i].value);
  }

  String txt = "WEATHER\n";
  txt += "Temperature   " + String(w->temp, 1) + " C\n";
  txt += "Humidity      " + String(w->humidity) + "%\n";
  txt += "Precipitation " + String(w->rain, 1) + " mm\n";
  txt += "UV Index      " + String(w->uv) + "\n";
  txt += "Wind Speed    " + String(w->wind, 1) + " kph\n";
  txt += "Wind Dir      " + String((int)w->windDir) + "\xC2\xB0\n";
  txt += "Visibility    " + String(w->visibility / 1000) + " km\n";
  if (aqi >= 0) txt += "AQI           " + String(aqi) + " (" + aqiLabel(aqi) + ")";
  setPreview(txt);
  screenClaim(&kScreenWeather);
}

const ScreenDef kScreenWeather = {
  "weather", "Weather", "\xF0\x9F\x8C\xA4", "WEATHER",
  4,
  true, true,
  GESTURE_NONE,
  NEED_WEATHER,
  500, nullptr,
  drawWeather, nullptr, nullptr, nullptr
};
