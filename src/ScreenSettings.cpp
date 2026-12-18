#include "Screens.h"
#include "ScreenCommon.h"
#include "Globals.h"
#include "Config.h"
#include "Display.h"
#include "Utils.h"

// On-device settings: auto-cycle toggle and one button per cycle-able screen.
// The button list comes from the screen registry, so new screens show up here automatically.

extern const ScreenDef kScreenSettings;

#define SETT_AUTOCYCLE_X  4
#define SETT_AUTOCYCLE_Y  26
#define SETT_AUTOCYCLE_W  150
#define SETT_AUTOCYCLE_H  30
#define SETT_INT_X        166
#define SETT_INT_Y        26
#define SETT_INT_W        150
#define SETT_INT_H        30
// Interval modal
#define SETT_MIN_MINS     1
#define SETT_MAX_MINS     120
#define MOD_MINUS_X       40
#define MOD_PLUS_X        210
#define MOD_STEP_Y        100
#define MOD_STEP_W        70
#define MOD_STEP_H        50
#define MOD_DONE_X        100
#define MOD_DONE_Y        162
#define MOD_DONE_W        120
#define MOD_DONE_H        34
#define SETT_BTN_W        96
#define SETT_BTN_H        34
#define SETT_COLS         3
#define SETT_MAX_ROWS     4
#define SETT_COL_X(c)     (4 + (c) * 108)
#define SETT_ROW_Y(r)     (70 + (r) * 38)

static uint32_t s_cfgVer = 0xFFFFFFFF;
static bool s_modal = false;        // interval modal open
static bool s_modalDrawn = false;   // modal state of the last full draw

static bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static void drawIntervalModal(int mins) {
  tft.fillRect(20, 48, 280, 160, TFT_BLACK);
  tft.drawRect(20, 48, 280, 160, TFT_YELLOW);
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(2);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.drawString("CYCLE INTERVAL", 160, 68);
  tft.setTextSize(3);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(String(mins), 160, 118);
  tft.setTextSize(1);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString(mins == 1 ? "minute" : "minutes", 160, 142);
  tft.setTextDatum(TL_DATUM);
  drawButton(MOD_MINUS_X, MOD_STEP_Y, MOD_STEP_W, MOD_STEP_H, false, "-");
  drawButton(MOD_PLUS_X,  MOD_STEP_Y, MOD_STEP_W, MOD_STEP_H, false, "+");
  drawButton(MOD_DONE_X, MOD_DONE_Y, MOD_DONE_W, MOD_DONE_H, true, "DONE");
}

static int visibleButtons() {
  return min(cycleScreenCount(), SETT_COLS * SETT_MAX_ROWS);
}

static void drawSettings() {
  UiCfg ui = readUiCfg();
  if (screenOwned(&kScreenSettings) && s_cfgVer == ui.version && s_modalDrawn == s_modal) return;
  s_cfgVer = ui.version;
  s_modalDrawn = s_modal;

  tftClear();
  tftHeader(" SETTINGS", TFT_MAGENTA);

  bool c_autoCycle; int c_cycleMins;
  String c_cycleModes;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  c_autoCycle = autoCycle;
  c_cycleMins = cycleMins;
  c_cycleModes = cycleModes;
  xSemaphoreGive(configMutex);

  drawButton(SETT_AUTOCYCLE_X, SETT_AUTOCYCLE_Y, SETT_AUTOCYCLE_W, SETT_AUTOCYCLE_H,
             c_autoCycle, c_autoCycle ? "AUTO: ON" : "AUTO: OFF");
  char ibuf[24];
  snprintf(ibuf, sizeof(ibuf), "EVERY %d MIN", constrain(c_cycleMins, SETT_MIN_MINS, SETT_MAX_MINS));
  drawButton(SETT_INT_X, SETT_INT_Y, SETT_INT_W, SETT_INT_H, false, ibuf);

  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setCursor(4, 59);
  tft.print("Cycle modes:");

  for (int i = 0; i < visibleButtons(); i++) {
    const ScreenDef* s = cycleScreenAt(i);
    bool on = cycleModeEnabled(c_cycleModes, s->legacyId);
    drawButton(SETT_COL_X(i % SETT_COLS), SETT_ROW_Y(i / SETT_COLS), SETT_BTN_W, SETT_BTN_H, on, s->shortLabel);
  }

  tft.setTextSize(1);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.setCursor(4, 226);
  tft.print("Tap to toggle  |  Swipe to exit");

  String txt = "SETTINGS\nAuto-Cycle: " + String(c_autoCycle ? "ON" : "OFF") + "\n";
  txt += "Enabled Modes: " + c_cycleModes;
  setPreview(txt);
  if (s_modal) drawIntervalModal(constrain(c_cycleMins, SETT_MIN_MINS, SETT_MAX_MINS));
  screenClaim(&kScreenSettings);
}

static void onLeaveSettings() { s_modal = false; }

static bool onTapSettings(uint16_t tx, uint16_t ty) {
  // x-axis is mirrored on this touch controller
  uint16_t x = 320 - tx;
  uint16_t y = ty;
  Log.printf("Settings touch raw=(%d,%d) cal=(%d,%d)\n", tx, ty, x, y);

  if (s_modal) {
    int delta = 0;
    if (inRect(x, y, MOD_MINUS_X, MOD_STEP_Y, MOD_STEP_W, MOD_STEP_H)) delta = -1;
    else if (inRect(x, y, MOD_PLUS_X, MOD_STEP_Y, MOD_STEP_W, MOD_STEP_H)) delta = 1;
    else if (inRect(x, y, MOD_DONE_X, MOD_DONE_Y, MOD_DONE_W, MOD_DONE_H)) { s_modal = false; return true; }
    else return false;   // ignore taps elsewhere while the modal is open
    xSemaphoreTake(configMutex, portMAX_DELAY);
    cycleMins = constrain(cycleMins + delta, SETT_MIN_MINS, SETT_MAX_MINS);
    saveConfig();
    int m = cycleMins;
    xSemaphoreGive(configMutex);
    Log.printf("Cycle interval -> %d min\n", m);
    return true;
  }

  if (inRect(x, y, SETT_INT_X, SETT_INT_Y, SETT_INT_W, SETT_INT_H)) {
    s_modal = true;
    return true;
  }

  if (x >= SETT_AUTOCYCLE_X && x < SETT_AUTOCYCLE_X + SETT_AUTOCYCLE_W &&
      y >= SETT_AUTOCYCLE_Y && y < SETT_AUTOCYCLE_Y + SETT_AUTOCYCLE_H) {
    xSemaphoreTake(configMutex, portMAX_DELAY);
    autoCycle = !autoCycle;
    saveConfig();
    bool now = autoCycle;
    xSemaphoreGive(configMutex);
    Log.printf("Auto-cycle -> %s\n", now ? "ON" : "OFF");
    return true;
  }

  for (int i = 0; i < visibleButtons(); i++) {
    int bx = SETT_COL_X(i % SETT_COLS);
    int by = SETT_ROW_Y(i / SETT_COLS);
    if (x >= bx && x < bx + SETT_BTN_W && y >= by && y < by + SETT_BTN_H) {
      const ScreenDef* tapped = cycleScreenAt(i);
      xSemaphoreTake(configMutex, portMAX_DELAY);
      bool currentlyOn = cycleModeEnabled(cycleModes, tapped->legacyId);
      String newCycles = "";
      for (int k = 0; k < cycleScreenCount(); k++) {
        const ScreenDef* s = cycleScreenAt(k);
        bool keep = (s == tapped) ? !currentlyOn : cycleModeEnabled(cycleModes, s->legacyId);
        if (keep) {
          if (newCycles.length() > 0) newCycles += ",";
          newCycles += String(s->legacyId);
        }
      }
      String normalized = normalizeCycleModes(newCycles);
      if (normalized.length() > 0) {
        cycleModes = normalized;
        saveConfig();
      } else {
        Log.println("Ignoring toggle: at least one cycle mode must stay enabled");
      }
      xSemaphoreGive(configMutex);
      Log.printf("Screen %s toggled, cycles: %s\n", tapped->id, cycleModes.c_str());
      return true;
    }
  }
  return false;
}

const ScreenDef kScreenSettings = {
  "settings", "Settings", "\xE2\x9A\x99", "SETTINGS",
  8,
  false, false,          // not in the cycle
  GESTURE_SWIPE_UP,
  NEED_NONE,
  500, nullptr,
  drawSettings, nullptr, onLeaveSettings, onTapSettings
};
