#ifndef SCREENS_H
#define SCREENS_H
// ─────────────────────────────────────────────────────────────────────────────
// Screen registry. Each screen lives in its own ScreenXxx.cpp and exports one
// ScreenDef. The table in Screens.cpp is the ONLY place that lists screens.
// Cycling, settings buttons, swipe gestures, refresh rates, the web dashboard
// and the config file all work off this table, so nothing else hardcodes
// screen numbers.
// ─────────────────────────────────────────────────────────────────────────────
#include <Arduino.h>
#include "DataHub.h"

enum ScreenGesture : uint8_t {
  GESTURE_NONE = 0,
  GESTURE_SWIPE_UP,     // swipe up opens this screen
  GESTURE_SWIPE_DOWN    // swipe down opens this screen
};

// Raw touch stream for screens that want more than a tap (e.g. the face).
enum TouchPhase : uint8_t { TP_DOWN, TP_MOVE, TP_UP };

struct ScreenDef {
  const char* id;            // stable string id, e.g. "flight"
  const char* label;         // dashboard label
  const char* icon;          // dashboard icon
  const char* shortLabel;    // on-device settings button text
  int         legacyId;      // number stored in config.json / used by the web API. Never reuse a retired number.
  bool        inCycle;       // eligible for auto-cycle, swipe left/right and the settings/dashboard lists
  bool        cycleDefault;  // enabled in cycle list on a fresh config
  ScreenGesture gesture;     // swipe gesture that jumps straight to this screen
  uint8_t     needs;         // DataNeeds the DataHub must fetch while this screen is active
  uint16_t    tickMs;        // how often draw() runs
  uint32_t  (*tickFn)();     // optional dynamic tick, overrides tickMs when set
  void      (*draw)();       // draws from snapshots; must never block on the network
  void      (*onEnter)();    // optional
  void      (*onLeave)();    // optional
  bool      (*onTap)(uint16_t x, uint16_t y);  // optional; return true to redraw
  // Optional extras (leave out for the default behaviour):
  void      (*onTouch)(TouchPhase phase, uint16_t x, uint16_t y);  // raw finger down/move/up, coordinates as reported by the controller
  uint16_t    swipeMinPx;    // minimum drag length that counts as a swipe; 0 = default (12 px)
};

// ─── Registry lookups ────────────────────────────────────────────────────────
int                screenCount();
const ScreenDef*   screenAt(int index);
const ScreenDef*   screenById(const char* id);
const ScreenDef*   screenByLegacyId(int legacyId);
const ScreenDef*   screenForGesture(ScreenGesture g);
int                cycleScreenCount();
const ScreenDef*   cycleScreenAt(int cycleIndex);       // only screens with inCycle
String             defaultCycleModes();                  // CSV of legacy ids with cycleDefault
const ScreenDef*   activeScreen();

// ─── Screen manager (called from loop) ───────────────────────────────────────
void screensSync(int legacyMode);                       // enter/leave on change, run draw() when due
bool screensTap(uint16_t x, uint16_t y);                // forwards a tap to the active screen
void screensRedrawNow();
void screensTouch(TouchPhase phase, uint16_t x, uint16_t y);   // forwards raw touch to the active screen
uint16_t screensSwipeMinPx();                                  // swipe threshold of the active screen

#endif // SCREENS_H
