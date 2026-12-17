#include "Screens.h"
#include "ScreenCommon.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"

// Weather grid, refreshed every 10 s by the DataHub. After the first paint only the cells whose
// value changed are rewritten, so the screen does not flash on each refresh.

extern const ScreenDef kScreenWeather;

static uint32_t s_ver = 0;
static String   s_vals[8];
static uint16_t s_cols[8];

struct WCell { const char* label; uint16_t lColor; String value; uint16_t vColor; };

static const int CELL_W = 160, CELL_H = 53, GRID_Y = 26;

static void cellOrigin(int i, int& cx, int& cy) {
  cx = (i % 2) * CELL_W;
  cy = GRID_Y + (i / 2) * CELL_H;
}

static void drawValue(int i, const WCell& c) {
  int cx, cy; cellOrigin(i, cx, cy);
  tft.fillRect(cx + 2, cy + 16, CELL_W - 4, 26, TFT_BLACK);
  tft.setTextSize(2);
  tft.setTextColor(c.vColor, TFT_BLACK);
  tft.setCursor(cx + 4, cy + 18);
  tft.print(c.value);
}

static void drawWeather() {
  if (!requireWifi()) return;

  WeatherPtr w = hubWeather();
  if (!w) { showStatus("LOADING WEATHER..."); return; }
  if (!w->ok) { showStatus("WEATHER ERR\nRETRYING..."); return; }
  if (screenOwned(&kScreenWeather) && s_ver == w->version) return;
  s_ver = w->version;

  int aqi = w->aqi;
  uint16_t aqiColor = aqi >= AQI_UNHEALTHY ? TFT_RED : aqi > 100 ? TFT_ORANGE : aqi > 50 ? TFT_YELLOW : TFT_GREEN;
  WCell cells[8] = {
    {"TEMPERATURE", TFT_YELLOW,  String(w->temp, 1) + " C",            TFT_WHITE},
    {"HUMIDITY",    TFT_CYAN,    String(w->humidity) + "%",            TFT_WHITE},
    {"WIND SPEED",  TFT_ORANGE,  String(w->wind, 1) + " kph",          TFT_WHITE},
    {"WIND DIR",    TFT_ORANGE,  String((int)w->windDir) + " deg",     TFT_WHITE},
    {"UV INDEX",    TFT_RED,     String(w->uv),                        TFT_WHITE},
    {"PRECIP",      TFT_CYAN,    String(w->rain, 1) + " mm",           TFT_WHITE},
    {"VISIBILITY",  TFT_MAGENTA, String(w->visibility / 1000) + " km", TFT_WHITE},
    {"AQI",         aqiColor,    aqi >= 0 ? String(aqi) + " " + aqiLabel(aqi) : String("N/A"), aqiColor},
  };

  const bool full = !screenOwned(&kScreenWeather);
  if (full) {
    tftClear(); tftHeader(" WEATHER", 0x07E0);
    for (int i = 0; i < 8; i++) {
      int cx, cy; cellOrigin(i, cx, cy);
      if (i > 0) {
        if (i % 2 == 0) tft.drawFastHLine(0, cy, 320, TFT_DARKGREY);
        if (i % 2 == 1) tft.drawFastVLine(160, cy, CELL_H, TFT_DARKGREY);
      }
      tft.setTextSize(1);
      tft.setTextColor(cells[i].lColor, TFT_BLACK);
      tft.setCursor(cx + 4, cy + 6);
      tft.print(cells[i].label);
    }
  }
  for (int i = 0; i < 8; i++) {
    if (full || s_vals[i] != cells[i].value || s_cols[i] != cells[i].vColor) {
      drawValue(i, cells[i]);
      s_vals[i] = cells[i].value;
      s_cols[i] = cells[i].vColor;
    }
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
  1000, nullptr,
  drawWeather, nullptr, nullptr, nullptr,
  nullptr, 0
};
