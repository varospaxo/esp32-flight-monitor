#include <Arduino.h>
#include <LittleFS.h>
#include <ElegantOTA.h>
#include <time.h>
#include <TJpg_Decoder.h>
#include "Globals.h"
#include "Config.h"
#include "Display.h"
#include "WiFiHelper.h"
#include "Utils.h"
#include "DataHub.h"
#include "Screens.h"
#include "WebServerHelper.h"

// ─── Globals Definition ───────────────────────────────────────────────────────
SemaphoreHandle_t configMutex  = nullptr;
SemaphoreHandle_t previewMutex = nullptr;
volatile bool adsbOk    = false;
volatile bool weatherOk = false;
volatile bool updating    = false;
volatile bool savePending = false;
String        preview     = "";
unsigned long lastModeCycle = 0;
unsigned long lastSuccess   = 0;
int gifDelayMs = 100;
volatile bool gifUploadPending = false;

// ─── Setup ────────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  // Mutexes first -- everything else may touch shared state.
  configMutex  = xSemaphoreCreateMutex();
  previewMutex = xSemaphoreCreateMutex();

  if (!LittleFS.begin(true)) Log.println("LittleFS mount failed");
  loadConfig();

  // Bring the display up before the (slow) WiFi connect so the user sees progress.
#if defined(TFT_BL) && defined(TFT_BACKLIGHT_ON)
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, TFT_BACKLIGHT_ON);
#endif
  tft.init();
  tft.setRotation(1);
  tftClear();
  TJpgDec.setJpgScale(1);
  TJpgDec.setSwapBytes(true); // TFT_eSPI requires byte swapping
  TJpgDec.setCallback(tft_output);
  drawText("BOOTING...\nCONNECTING WIFI...");

  connectWiFi();

  long c_offset;
  int bPin;
  bool c_telnet_en;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  c_offset = tzOffset;
  bPin = btnPin;
  c_telnet_en = telnetEnabled;
  xSemaphoreGive(configMutex);
  configTime(c_offset, 0, "pool.ntp.org", "time.nist.gov");

  if (bPin >= 0 && bPin <= 39) pinMode(bPin, INPUT_PULLUP);
  else Log.printf("Invalid btnPin: %d, skipping pinMode\n", bPin);

  setupServer();
  if (c_telnet_en) {
    Log.startServer();
  }

  dataHubBegin();   // network fetching runs on its own task from here on

  String ipStr = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "AP: 192.168.4.1";
  drawText("READY\nIP " + ipStr);
  lastModeCycle = millis();
}

// ─── Mode switching helpers ───────────────────────────────────────────────────
// Only changes which screen is wanted. The screen manager does the actual enter/leave/draw.
static void gotoScreen(int legacyId, bool persist) {
  xSemaphoreTake(configMutex, portMAX_DELAY);
  mode = legacyId;
  if (persist) saveConfig();
  xSemaphoreGive(configMutex);
  lastModeCycle = millis();
}

// ─── Non-blocking touch tracking ──────────────────────────────────────────────
// Samples once per loop pass. A gesture completes when the finger lifts (or after 600 ms).
enum TouchState { TOUCH_IDLE, TOUCH_TRACKING, TOUCH_WAIT_RELEASE };
static TouchState touchState = TOUCH_IDLE;
static TouchPoint touchStart = {0, 0}, touchEnd = {0, 0};
static unsigned long touchT0 = 0, touchLastDown = 0;

static bool pollTouch(TouchPoint& outStart, TouchPoint& outEnd) {
  uint16_t x, y;
  bool down = tft.getTouch(&x, &y);
  unsigned long now = millis();
  switch (touchState) {
    case TOUCH_IDLE:
      if (down) {
        touchStart = {x, y}; touchEnd = touchStart;
        touchT0 = touchLastDown = now;
        touchState = TOUCH_TRACKING;
        screensTouch(TP_DOWN, x, y);
      }
      return false;
    case TOUCH_TRACKING:
      if (down) {
        touchEnd = {x, y};
        touchLastDown = now;
        screensTouch(TP_MOVE, x, y);
        if (now - touchT0 >= 600) {          // held too long: treat as finished
          touchState = TOUCH_WAIT_RELEASE;
          outStart = touchStart; outEnd = touchEnd;
          return true;
        }
        return false;
      }
      if (now - touchLastDown < 25) return false;   // ignore single dropped samples mid-drag
      touchState = TOUCH_IDLE;
      screensTouch(TP_UP, touchEnd.x, touchEnd.y);
      outStart = touchStart; outEnd = touchEnd;
      return true;
    case TOUCH_WAIT_RELEASE:
      if (down) {
        touchLastDown = now;
        touchEnd = {x, y};
        screensTouch(TP_MOVE, x, y);
      } else if (now - touchLastDown >= 25) {
        touchState = TOUCH_IDLE;
        screensTouch(TP_UP, touchEnd.x, touchEnd.y);
      }
      return false;
  }
  return false;
}

// ─── Loop (Core 1): input + drawing only. No network calls. ──────────────────
void loop() {
  handleDNS();
  ElegantOTA.loop();
  Log.handleClient();

  int c_mode;
  bool c_autoCycle;
  int c_cycleMins;
  String c_cycleModes;
  int c_btnPin;

  xSemaphoreTake(configMutex, portMAX_DELAY);
  c_mode = mode;
  c_autoCycle = autoCycle;
  c_cycleMins = cycleMins;
  c_cycleModes = cycleModes;
  c_btnPin = btnPin;
  xSemaphoreGive(configMutex);

  // 1. Hardware button (debounce 400ms)
  static unsigned long lastBtnPress = 0;
  if (c_btnPin >= 0 && c_btnPin <= 39 && digitalRead(c_btnPin) == LOW && (millis() - lastBtnPress > 400)) {
    lastBtnPress = millis();
    c_mode = getNextCycleMode(c_mode, c_cycleModes);
    gotoScreen(c_mode, true);
    Log.printf("Button press: switched to mode %d\n", c_mode);
  }

  // 2. Touch: swipes change screen, taps go to the active screen
  TouchPoint ts, te;
  if (pollTouch(ts, te)) {
    Log.printf("Touch: (%d,%d)->(%d,%d)\n", ts.x, ts.y, te.x, te.y);
    SwipeDirection swipe = detectSwipe(ts, te, screensSwipeMinPx());
    if (swipe == SWIPE_LEFT) {
      c_mode = getNextCycleMode(c_mode, c_cycleModes);
      gotoScreen(c_mode, true);
      Log.printf("Swipe left -> mode %d\n", c_mode);
    } else if (swipe == SWIPE_RIGHT) {
      c_mode = getPrevCycleMode(c_mode, c_cycleModes);
      gotoScreen(c_mode, true);
      Log.printf("Swipe right -> mode %d\n", c_mode);
    } else if (swipe == SWIPE_UP || swipe == SWIPE_DOWN) {
      const ScreenDef* target = screenForGesture(swipe == SWIPE_UP ? GESTURE_SWIPE_UP : GESTURE_SWIPE_DOWN);
      if (target) {
        c_mode = target->legacyId;
        gotoScreen(c_mode, false);
        Log.printf("Swipe -> %s\n", target->id);
      }
    } else {
      screensTap(ts.x, ts.y);   // tap: the screen decides what it means
    }
    // Config may have changed (e.g. toggles on the settings screen)
    xSemaphoreTake(configMutex, portMAX_DELAY);
    c_mode = mode;
    c_autoCycle = autoCycle;
    c_cycleMins = cycleMins;
    c_cycleModes = cycleModes;
    xSemaphoreGive(configMutex);
  }

  // 3. Auto-cycle (never pulls you away from a non-cycle screen such as Settings)
  if (c_autoCycle) {
    const ScreenDef* cur = screenByLegacyId(c_mode);
    if (lastModeCycle == 0) lastModeCycle = millis();
    unsigned long cycleIntervalMs = (unsigned long)max(1, c_cycleMins) * 60000UL;
    if (cur && cur->inCycle && millis() - lastModeCycle >= cycleIntervalMs) {
      c_mode = getNextCycleMode(c_mode, c_cycleModes);
      gotoScreen(c_mode, true);
      Log.printf("Auto-cycle: switching to mode %d\n", c_mode);
    }
  }

  // 4. Draw the active screen when due. Mode changes from touch, button, auto-cycle
  //    or the web API are all picked up here through the `mode` config value.
  xSemaphoreTake(configMutex, portMAX_DELAY);
  c_mode = mode;
  xSemaphoreGive(configMutex);
  screensSync(c_mode);

  delay(5);   // yield; touch is sampled every pass
}
