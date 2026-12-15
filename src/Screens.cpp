#include "Screens.h"
#include "Globals.h"
#include "Display.h"

// ─── Screens (defined in ScreenXxx.cpp) ──────────────────────────────────────
extern const ScreenDef kScreenFlight;
extern const ScreenDef kScreenAirport;
extern const ScreenDef kScreenMap;
extern const ScreenDef kScreenWeather;
extern const ScreenDef kScreenClock;
extern const ScreenDef kScreenSystem;
extern const ScreenDef kScreenGif;
extern const ScreenDef kScreenText;
extern const ScreenDef kScreenFace;
extern const ScreenDef kScreenSpace;
extern const ScreenDef kScreenSettings;
extern const ScreenDef kScreenNetwork;

// THE screen list. Order = order in settings, dashboard and the cycle.
// To add a screen: write ScreenXxx.cpp, declare it above, add one line here.
static const ScreenDef* const kScreens[] = {
  &kScreenFlight,
  &kScreenAirport,
  &kScreenMap,
  &kScreenWeather,
  &kScreenClock,
  &kScreenSystem,
  &kScreenGif,
  &kScreenText,
  &kScreenFace,
  &kScreenSpace,
  &kScreenSettings,
  &kScreenNetwork,
};
static const int kScreenTotal = sizeof(kScreens) / sizeof(kScreens[0]);

int screenCount() { return kScreenTotal; }

const ScreenDef* screenAt(int index) {
  return (index >= 0 && index < kScreenTotal) ? kScreens[index] : nullptr;
}

const ScreenDef* screenById(const char* id) {
  if (!id) return nullptr;
  for (int i = 0; i < kScreenTotal; i++)
    if (strcmp(kScreens[i]->id, id) == 0) return kScreens[i];
  return nullptr;
}

const ScreenDef* screenByLegacyId(int legacyId) {
  for (int i = 0; i < kScreenTotal; i++)
    if (kScreens[i]->legacyId == legacyId) return kScreens[i];
  return nullptr;
}

const ScreenDef* screenForGesture(ScreenGesture g) {
  if (g == GESTURE_NONE) return nullptr;
  for (int i = 0; i < kScreenTotal; i++)
    if (kScreens[i]->gesture == g) return kScreens[i];
  return nullptr;
}

int cycleScreenCount() {
  int n = 0;
  for (int i = 0; i < kScreenTotal; i++) if (kScreens[i]->inCycle) n++;
  return n;
}

const ScreenDef* cycleScreenAt(int cycleIndex) {
  int n = 0;
  for (int i = 0; i < kScreenTotal; i++) {
    if (!kScreens[i]->inCycle) continue;
    if (n == cycleIndex) return kScreens[i];
    n++;
  }
  return nullptr;
}

String defaultCycleModes() {
  String csv;
  for (int i = 0; i < kScreenTotal; i++) {
    if (!kScreens[i]->inCycle || !kScreens[i]->cycleDefault) continue;
    if (csv.length()) csv += ",";
    csv += String(kScreens[i]->legacyId);
  }
  return csv;
}

// ─── Manager ─────────────────────────────────────────────────────────────────
static const ScreenDef* s_active = nullptr;
static unsigned long    s_lastTick = 0;
static bool             s_drawNow = false;

const ScreenDef* activeScreen() { return s_active; }

void screensRedrawNow() { s_drawNow = true; }

void screensSync(int legacyMode) {
  const ScreenDef* want = screenByLegacyId(legacyMode);
  if (!want) want = screenAt(0);
  if (!want) return;

  if (want != s_active) {
    if (s_active && s_active->onLeave) s_active->onLeave();
    s_active = want;
    dataHubSetNeeds(want->needs);
    tftClear();
    if (want->onEnter) want->onEnter();
    s_drawNow = true;
    Log.printf("Screen -> %s\n", want->id);
  }

  if (savePending) return;   // a config save is writing; skip this frame

  unsigned long now = millis();
  uint32_t tick = s_active->tickFn ? s_active->tickFn() : s_active->tickMs;
  if (s_drawNow || now - s_lastTick >= tick) {
    s_drawNow = false;
    s_lastTick = now;
    s_active->draw();
  }
}

void screensTouch(TouchPhase phase, uint16_t x, uint16_t y) {
  if (s_active && s_active->onTouch) s_active->onTouch(phase, x, y);
}

uint16_t screensSwipeMinPx() {
  return (s_active && s_active->swipeMinPx) ? s_active->swipeMinPx : 12;
}

bool screensTap(uint16_t x, uint16_t y) {
  if (!s_active || !s_active->onTap) return false;
  if (s_active->onTap(x, y)) {
    tftClear();
    s_drawNow = true;
    return true;
  }
  return false;
}
