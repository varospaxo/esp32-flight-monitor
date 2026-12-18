#include "Screens.h"
#include "ScreenCommon.h"
#include "FlightLogic.h"
#include "Globals.h"
#include "Config.h"
#include "Display.h"
#include "Utils.h"
#include <time.h>
#include <math.h>

// ─────────────────────────────────────────────────────────────────────────────
// Face: a touch-driven companion with moods.
//
//   Brain   (this file, top half)  decides the mood from touch, idle time, weather,
//                                  time of day and nearby planes. No drawing.
//   Renderer (bottom half)         draws the eyes/mouth/extras into an 8-bit sprite and
//                                  pushes it in one go, so the face never flickers.
//
// Touch:  tap an eye = ouch, tap the nose = boop, tap the mouth = giggle, hold = being petted,
//         drag = eyes follow the finger, poke too much = angry, leave it alone = bored then asleep.
// World:  rain = sad and wet, high UV = sunglasses, bad air = sick, wind = streaks,
//         night = sleepy, a plane overhead = looks up and calls out its callsign. (Temperature is ignored.)
// ─────────────────────────────────────────────────────────────────────────────

extern const ScreenDef kScreenFace;

// ─── Layout (screen coordinates) ─────────────────────────────────────────────
static const int SPR_W = 320, SPR_H = 160, SPR_Y = 30;     // sprite is pushed at (0, 30); no header bar, the face owns the screen
static const int EW = 84, EH = 88;                         // eye size
static const int EY = 52, EXL = 88, EXR = 232;             // eye centres inside the sprite
static const int MX = 160, MY = 122;                       // mouth centre inside the sprite
static const int SPEECH_Y = 206;

static TFT_eSprite spr = TFT_eSprite(&tft);
static bool s_haveSprite = false;
static int  s_bandH = 0;      // the face is drawn in horizontal bands of this height, so only a small buffer is needed

// ─── Moods ───────────────────────────────────────────────────────────────────
enum Mood : uint8_t {
  M_NEUTRAL, M_HAPPY, M_LOVE, M_SAD, M_ANGRY, M_SURPRISED, M_SLEEPY, M_SLEEPING, M_BORED,
  M_WET, M_COOL, M_SICK, M_OUCH, M_GIGGLE, M_BOOP, M_COUNT
};

static const char* const kMoodName[M_COUNT] = {
  "CONTENT", "HAPPY", "LOVE", "SAD", "ANGRY", "SURPRISED", "SLEEPY", "SLEEPING", "BORED",
  "WET", "COOL", "SICK", "OUCH", "GIGGLY", "BOOPED"
};

// Face parameters per mood. The renderer eases from one set to the next.
struct Look {
  uint16_t color;   // eye / mouth colour (RGB565)
  float open;       // eye height, 1 = normal
  float lid;        // flat upper lid, 0..1 of eye height
  float tilt;       // + angry (inner corners down)   - sad (outer corners down)
  float arc;        // 0..1 cuts the lower eye away: happy "^ ^" eyes
  float smile;      // mouth curve, + smile, - frown
  float mouthOpen;  // 0..1
  float mouthW;     // mouth width in px
};

static const Look kLook[M_COUNT] = {
  //               color   open  lid   tilt   arc   smile  mopen  mw
  /* NEUTRAL   */ {0x07FF, 1.00f, 0.00f,  0.00f, 0.00f,  0.25f, 0.00f, 44},
  /* HAPPY     */ {0x5FF0, 1.00f, 0.00f,  0.00f, 0.60f,  1.00f, 0.10f, 70},
  /* LOVE      */ {0xFB10, 1.00f, 0.00f,  0.00f, 0.00f,  1.00f, 0.30f, 60},
  /* SAD       */ {0x5D3F, 0.90f, 0.10f, -0.85f, 0.00f, -0.85f, 0.00f, 46},
  /* ANGRY     */ {0xFA20, 0.85f, 0.00f,  0.90f, 0.00f, -0.70f, 0.12f, 58},
  /* SURPRISED */ {0xFFFF, 1.18f, 0.00f,  0.00f, 0.00f,  0.00f, 0.75f, 28},
  /* SLEEPY    */ {0x04D2, 0.45f, 0.30f,  0.00f, 0.00f,  0.10f, 0.00f, 30},
  /* SLEEPING  */ {0x04D2, 0.05f, 0.00f,  0.00f, 0.00f,  0.30f, 0.00f, 30},
  /* BORED     */ {0x07FF, 0.60f, 0.45f,  0.00f, 0.00f, -0.10f, 0.00f, 36},
  /* WET       */ {0x3C9F, 0.85f, 0.05f, -0.55f, 0.00f, -0.60f, 0.00f, 46},
  /* COOL      */ {0x07FF, 1.00f, 0.00f,  0.00f, 0.00f,  0.60f, 0.00f, 50},
  /* SICK      */ {0x9FE0, 0.70f, 0.30f, -0.30f, 0.00f, -0.50f, 0.15f, 44},
  /* OUCH      */ {0xFFFF, 0.10f, 0.00f,  0.00f, 0.00f, -0.30f, 0.60f, 36},
  /* GIGGLE    */ {0x5FF0, 1.00f, 0.00f,  0.00f, 0.65f,  1.00f, 0.60f, 70},
  /* BOOP      */ {0x07FF, 1.05f, 0.00f,  0.00f, 0.00f,  0.20f, 0.00f, 30},
};

// ─── Speech ──────────────────────────────────────────────────────────────────
#define PICK(arr) ((arr)[random((long)(sizeof(arr) / sizeof((arr)[0])))])
static const char* const Q_GREET[]  = {"Hi there!", "Oh, hello!", "You're back!"};
static const char* const Q_OUCH[]   = {"Ouch! My eye!", "Hey! Watch it!", "Not the eyes!"};
static const char* const Q_GIGGLE[] = {"Hehe!", "That tickles!", "Hee hee!"};
static const char* const Q_PET[]    = {"Purrr~", "Mmm, nice...", "So cozy~"};
static const char* const Q_BORED[]  = {"So bored...", "Anything going on?", "*sigh*"};
static const char* const Q_WET[]    = {"It's raining...", "Stay dry out there", "Rainy day blues"};
static const char* const Q_COOL[]   = {"Sun's blazing. Shades on", "UV is high. Cool.", "Too bright!"};
static const char* const Q_SICK[]   = {"*cough* bad air", "Air is yucky", "Cough cough..."};
static const char* const Q_HAPPY[]  = {"Nice day!", "Feeling good!", "What a day!"};
static const char* const Q_ZZZ[]    = {"Zzz...", "zZz...", "Zzzz..."};
static const char* const Q_WAKE[]   = {"Huh?! I'm up!", "Five more minutes...", "Wha-? Hi!"};
static const char* const Q_ANGRY[]  = {"STOP POKING ME!", "Hmph!", "I'm not amused."};
static const char* const Q_SAD[]    = {"Feeling low...", "Hmm...", "Sigh..."};

// ─── Brain ───────────────────────────────────────────────────────────────────
struct Brain {
  // environment
  bool  haveWx = false;
  float rain = 0, wind = 0;
  int   uv = 0, aqi = -1;
  int   hour = 12;
  bool  plane = false;
  String planeCall;
  float planeGx = 0, planeGy = 0;
  unsigned long envAt = 0;
  // touch
  bool touching = false, petting = false;
  int downX = 0, downY = 0, curX = 160, curY = 120;
  unsigned long downAt = 0, lastTouch = 0;
  int tapCount = 0;
  unsigned long tapWindow = 0;
  // feelings
  float happy = 0.3f, annoy = 0;
  bool asleep = false, angry = false;
  Mood evMood = M_NEUTRAL;
  unsigned long evUntil = 0;
  unsigned long planeUntil = 0, planeSince = 0, lastPlaneAt = 0;
  String lastPlane;
  Mood target = M_NEUTRAL, lastTarget = M_COUNT;
  // animation
  Look cur = kLook[M_NEUTRAL];
  float gx = 0, gy = 0, gtx = 0, gty = 0;
  unsigned long nextGaze = 0, nextBlink = 0, blinkAt = 0;
  bool blinking = false;
  unsigned long lastFrame = 0, nextQuip = 0;
  // speech and direct-draw caches
  String speech;
  unsigned long speechUntil = 0;
  String drawnTop, drawnSpeech;
  unsigned long previewAt = 0;
  String lastPreview;
};
static Brain B;

static void speak(const String& s, unsigned long ms = 3500) {
  B.speech = s;
  B.speechUntil = millis() + ms;
}

static void setEvent(Mood m, unsigned long ms) {
  B.evMood = m;
  B.evUntil = millis() + ms;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Blend two RGB565 colours.
static uint16_t lerpColor(uint16_t a, uint16_t b, float k) {
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + (int)((br - ar) * k), g = ag + (int)((bg - ag) * k), bl = ab + (int)((bb - ab) * k);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

static bool isNight() { return B.hour >= 23 || B.hour < 6; }

// Reads weather, time and the nearest plane. Cheap, runs every couple of seconds.
static void sampleEnvironment(unsigned long now) {
  if (now - B.envAt < 2000) return;
  B.envAt = now;

  WeatherPtr w = hubWeather();
  B.haveWx = w && w->ok;
  if (B.haveWx) { B.rain = w->rain; B.wind = w->wind; B.uv = w->uv; B.aqi = w->aqi; }

  struct tm t;
  B.hour = getLocalTime(&t, 0) ? t.tm_hour : 12;

  B.plane = false;
  AdsbPtr a = hubAdsb();
  if (a && a->ok && isFresh(a->fetchedAt, 40000)) {
    UiCfg c = readUiCfg();
    for (const Aircraft& ac : a->ac) {          // sorted nearest first
      if (ac.alt <= 0 || ac.lat == 0) continue;
      if (ac.dist > 5.0f) break;
      float dx = (ac.lon - c.lon) * cos(radians(c.lat));
      float dy = (ac.lat - c.lat);
      float b = atan2(dx, dy);
      B.plane = true;
      B.planeCall = ac.flight;
      B.planeGx = clampf(sinf(b) * 22, -20, 20);
      B.planeGy = clampf(-cosf(b) * 12 - 8, -14, 6);
      break;
    }
  }
  if (B.plane && (B.planeCall != B.lastPlane || now - B.lastPlaneAt > 120000UL) && !B.asleep) {
    B.lastPlane = B.planeCall;
    B.lastPlaneAt = now;
    B.planeSince = now;
    B.planeUntil = now + 7000;
    speak("Plane! " + B.planeCall, 5000);
  }
}

static Mood weatherMood() {
  if (!B.haveWx) return M_NEUTRAL;
  bool day = B.hour >= 7 && B.hour < 18;
  if (B.rain > 0.2f)           return M_WET;
  if (B.aqi >= AQI_UNHEALTHY)  return M_SICK;
  if (B.uv >= 7 && day)        return M_COOL;
  return M_NEUTRAL;
}

static Mood pickMood(unsigned long now) {
  if (B.asleep) return M_SLEEPING;
  if (now < B.evUntil) return B.evMood;
  if (B.angry) return M_ANGRY;
  if (now < B.planeUntil) return (now - B.planeSince < 1200) ? M_SURPRISED : M_HAPPY;
  unsigned long idle = now - B.lastTouch;
  if (idle > (isNight() ? 25000UL : 100000UL)) return M_SLEEPY;
  if (idle > 60000UL) return M_BORED;
  Mood wm = weatherMood();
  if (wm != M_NEUTRAL) return wm;
  if (B.happy < -0.3f) return M_SAD;
  if (B.happy > 0.4f)  return M_HAPPY;
  return M_NEUTRAL;
}

static const char* quipFor(Mood m) {
  switch (m) {
    case M_WET:   return PICK(Q_WET);
    case M_COOL:  return PICK(Q_COOL);
    case M_SICK:  return PICK(Q_SICK);
    case M_BORED: return PICK(Q_BORED);
    case M_SLEEPY:return PICK(Q_ZZZ);
    case M_SAD:   return PICK(Q_SAD);
    case M_HAPPY: return PICK(Q_HAPPY);
    default:      return nullptr;
  }
}

// Wakes the face if it was asleep. Returns true if it was (the touch is then "used up").
static bool wakeUp() {
  if (!B.asleep) return false;
  B.asleep = false;
  B.annoy = clampf(B.annoy + 0.25f, 0, 1);
  setEvent(M_SURPRISED, 1300);
  speak(PICK(Q_WAKE), 2500);
  return true;
}

enum Zone { Z_EYE, Z_NOSE, Z_MOUTH, Z_OTHER };

static Zone classify(int x, int y) {
  int ey = SPR_Y + EY;
  int dl = (x - EXL) * (x - EXL) + (y - ey) * (y - ey);
  int dr = (x - EXR) * (x - EXR) + (y - ey) * (y - ey);
  if (dl < 48 * 48 || dr < 48 * 48) return Z_EYE;
  if (x > 132 && x < 188 && y > ey - 10 && y < ey + 50) return Z_NOSE;
  if (x > 90 && x < 230 && y > SPR_Y + MY - 28 && y < SPR_Y + MY + 30) return Z_MOUTH;
  return Z_OTHER;
}

static void handleTap(int x, int y) {
  unsigned long now = millis();
  if (now - B.tapWindow > 3000) { B.tapWindow = now; B.tapCount = 0; }
  B.tapCount++;

  if (B.tapCount >= 6) {                  // way too many pokes
    B.annoy = 1.0f;
    B.tapCount = 0;
    setEvent(M_ANGRY, 2500);
    speak("THAT'S IT! I'M DONE.", 3000);
    return;
  }
  switch (classify(x, y)) {
    case Z_EYE:
      B.annoy = clampf(B.annoy + 0.28f, 0, 1);
      B.happy -= 0.1f;
      setEvent(M_OUCH, 650);
      speak(B.annoy > 0.7f ? "STOP POKING ME!" : PICK(Q_OUCH), 2500);
      break;
    case Z_NOSE:
      B.happy += 0.1f;
      setEvent(M_BOOP, 900);
      speak("BOOP!", 1500);
      break;
    case Z_MOUTH:
      B.happy = clampf(B.happy + 0.3f, -1, 1);
      B.annoy = clampf(B.annoy - 0.1f, 0, 1);
      setEvent(M_GIGGLE, 1000);
      speak(PICK(Q_GIGGLE), 2000);
      break;
    default:
      B.happy += 0.05f;
      B.gtx = clampf((x - 160) / 160.0f * 20, -18, 18);
      B.gty = clampf((y - 130) / 110.0f * 14, -12, 12);
      B.nextGaze = now + 1500;
      setEvent(M_SURPRISED, 350);
      speak("Hm?", 1200);
      break;
  }
}

// Raw touch from the main loop. The controller's x axis is mirrored.
static void onFaceTouch(TouchPhase phase, uint16_t tx, uint16_t ty) {
  unsigned long now = millis();
  int x = 320 - (int)tx, y = (int)ty;
  B.lastTouch = now;
  switch (phase) {
    case TP_DOWN:
      B.touching = true; B.petting = false;
      B.downX = B.curX = x; B.downY = B.curY = y; B.downAt = now;
      if (wakeUp()) B.touching = false;     // waking up swallows this touch
      break;
    case TP_MOVE:
      B.curX = x; B.curY = y;
      break;
    case TP_UP: {
      bool wasTouching = B.touching;
      B.touching = false;
      int dx = x - B.downX, dy = y - B.downY;
      if (wasTouching && !B.petting && now - B.downAt < 500 && dx * dx + dy * dy < 20 * 20) handleTap(B.downX, B.downY);
      if (B.petting) setEvent(M_LOVE, 1200);   // linger a moment after the last stroke
      B.petting = false;
      break;
    }
  }
}

static void updateBrain(unsigned long now, float dt) {
  sampleEnvironment(now);

  // Petting: hold still on the face
  if (B.touching && !B.petting && now - B.downAt > 650) {
    int dx = B.curX - B.downX, dy = B.curY - B.downY;
    if (dx * dx + dy * dy < 25 * 25) {
      B.petting = true;
      speak(PICK(Q_PET), 3000);
    }
  }
  if (B.petting) {
    setEvent(M_LOVE, 400);
    B.happy = clampf(B.happy + dt * 0.25f, -1, 1);
    B.annoy = clampf(B.annoy - dt * 0.3f, 0, 1);
  }

  // Feelings relax over time: annoyance fades fast, happiness drifts to a weather-based baseline
  B.annoy = clampf(B.annoy - dt * 0.06f, 0, 1);
  float baseline = (B.haveWx && B.rain < 0.1f && B.aqi < 100) ? 0.5f : 0.2f;
  B.happy += (baseline - B.happy) * clampf(dt * 0.03f, 0, 1);

  if (!B.angry && B.annoy > 0.7f) { B.angry = true;  speak(PICK(Q_ANGRY), 3000); }
  if (B.angry && B.annoy < 0.35f) { B.angry = false; speak("Hmph. Fine.", 2500); }

  // Fall asleep when left alone (sooner at night)
  unsigned long idle = now - B.lastTouch;
  if (!B.asleep && !B.touching && idle > (isNight() ? 600000UL : 900000UL)) {
    B.asleep = true;
    speak(PICK(Q_ZZZ), 4000);
  }

  B.target = pickMood(now);
  if (B.target != B.lastTarget) {
    if (B.speech.length() == 0 || now > B.speechUntil) {
      const char* q = quipFor(B.target);
      if (q) speak(q, 3500);
    }
    B.lastTarget = B.target;
  }

  // Idle chatter
  if (now > B.nextQuip) {
    B.nextQuip = now + random(25000, 45000);
    if (!B.asleep && now > B.speechUntil) {
      const char* q = quipFor(B.target);
      if (q) speak(q, 3500);
    }
  }
  if (now > B.speechUntil && B.speech.length()) B.speech = "";

  // Where to look
  if (B.touching && !B.petting) {
    B.gtx = clampf((B.curX - 160) / 160.0f * 20, -18, 18);
    B.gty = clampf((B.curY - 130) / 110.0f * 14, -12, 12);
  } else if (B.plane && now < B.planeUntil) {
    B.gtx = B.planeGx; B.gty = B.planeGy;
  } else if (B.target == M_SLEEPING || B.target == M_OUCH) {
    B.gtx = 0; B.gty = 0;
  } else if (now > B.nextGaze) {
    float range = (B.target == M_BORED) ? 1.0f : 0.6f;
    B.gtx = (random(-100, 101) / 100.0f) * 16 * range;
    B.gty = (random(-100, 101) / 100.0f) * 8 * range;
    B.nextGaze = now + random(1200, 3500);
  }

  // Ease the look toward the target mood
  const Look& t = kLook[B.target];
  float k = 1.0f - expf(-dt / 0.11f);
  B.cur.color = lerpColor(B.cur.color, t.color, k);
  B.cur.open += (t.open - B.cur.open) * k;
  B.cur.lid  += (t.lid  - B.cur.lid)  * k;
  B.cur.tilt += (t.tilt - B.cur.tilt) * k;
  B.cur.arc  += (t.arc  - B.cur.arc)  * k;
  B.cur.smile += (t.smile - B.cur.smile) * k;
  B.cur.mouthOpen += (t.mouthOpen - B.cur.mouthOpen) * k;
  B.cur.mouthW += (t.mouthW - B.cur.mouthW) * k;
  float kg = 1.0f - expf(-dt / 0.09f);
  B.gx += (B.gtx - B.gx) * kg;
  B.gy += (B.gty - B.gy) * kg;

  // Blinking
  if (B.target != M_SLEEPING && !B.blinking && now >= B.nextBlink) {
    B.blinking = true; B.blinkAt = now;
  }
  if (B.blinking && now - B.blinkAt >= 150) {
    B.blinking = false;
    B.nextBlink = now + (random(100) < 20 ? 250 : random(2000, 6000));   // sometimes a double blink
  }
}

// ─── Renderer ────────────────────────────────────────────────────────────────
static void drawHeart(int cx, int cy, int s, uint16_t col) {
  int r = s / 2;
  spr.fillCircle(cx - r, cy - r / 2, r, col);
  spr.fillCircle(cx + r, cy - r / 2, r, col);
  spr.fillTriangle(cx - 2 * r + 1, cy - r / 4, cx + 2 * r - 1, cy - r / 4, cx, cy + 2 * r, col);
}

static void thickLine(int x0, int y0, int x1, int y1, uint16_t col) {
  for (int o = -2; o <= 2; o++) spr.drawLine(x0, y0 + o, x1, y1 + o, col);
}

static void drawEye(int cx, int cy, bool isLeft, float openEff, Mood m, int sx) {
  const Look& p = B.cur;
  cx += sx;

  if (m == M_LOVE) {                        // heart eyes that beat
    float beat = 1.0f + 0.12f * sinf(millis() / 160.0f);
    drawHeart(cx, cy - 6, (int)(26 * beat), p.color);
    return;
  }
  if (m == M_OUCH) {                        // > <  squint
    if (isLeft) { thickLine(cx - 22, cy - 22, cx + 16, cy, p.color); thickLine(cx + 16, cy, cx - 22, cy + 22, p.color); }
    else        { thickLine(cx + 22, cy - 22, cx - 16, cy, p.color); thickLine(cx - 16, cy, cx + 22, cy + 22, p.color); }
    return;
  }

  int w = EW;
  int h = max(6, (int)(EH * openEff));
  int x0 = cx - w / 2, y0 = cy - h / 2;
  spr.fillRoundRect(x0, y0, w, h, min(24, h / 2), p.color);
  if (h > 36 && m != M_SURPRISED) spr.fillCircle(x0 + (int)(w * 0.30f), y0 + (int)(h * 0.28f), 6, 0xFFFF);   // shine

  if (m == M_SURPRISED && h > 20) spr.fillCircle(cx + (int)(B.gx * 0.6f), cy + (int)(B.gy * 0.6f), 9, TFT_BLACK);   // small pupil

  if (p.lid > 0.01f) spr.fillRect(x0 - 1, y0 - 1, w + 2, (int)(h * p.lid) + 1, TFT_BLACK);

  if (fabsf(p.tilt) > 0.02f) {
    int t = (int)(fabsf(p.tilt) * h * 0.55f);
    int xi = isLeft ? x0 + w + 1 : x0 - 1;      // side nearer the nose
    int xo = isLeft ? x0 - 1 : x0 + w + 1;      // side nearer the ear
    if (p.tilt > 0) spr.fillTriangle(xo, y0 - 1, xi, y0 - 1, xi, y0 + t, TFT_BLACK);   // angry
    else            spr.fillTriangle(xo, y0 - 1, xi, y0 - 1, xo, y0 + t, TFT_BLACK);   // sad
  }
  if (p.arc > 0.02f) {                          // happy: remove the lower part, leaving an arch
    int ry = (int)(h * 0.6f);
    int top = cy + h / 2 - (int)(p.arc * h * 0.65f);
    spr.fillEllipse(cx, top + ry, (int)(w * 0.7f), ry, TFT_BLACK);
  }
}

static void drawMouth(int sx, int sy) {
  const Look& p = B.cur;
  int mx = MX + sx, my = MY + sy;
  int hw = (int)(p.mouthW / 2);
  if (p.mouthOpen > 0.12f) {
    int oh = 8 + (int)(p.mouthOpen * 30);
    spr.fillEllipse(mx, my, hw * 9 / 10, oh / 2 + 3, p.color);
    spr.fillEllipse(mx, my, hw * 9 / 10 - 3, oh / 2, 0x7800);
    if (p.smile > 0.5f) spr.fillRect(mx - hw, my - oh, hw * 2, oh, TFT_BLACK);       // D-shaped open smile
  } else {
    for (int i = -hw; i <= hw; i += 2) {
      float f = 1.0f - (float)(i * i) / (float)(hw * hw);
      int y = my + (int)(p.smile * 14 * f);
      spr.fillCircle(mx + i, y, 2, p.color);
    }
  }
}

static void drawExtras(Mood m, unsigned long now, int sx) {
  float t = now / 1000.0f;

  if (m == M_HAPPY || m == M_LOVE || m == M_GIGGLE || m == M_BOOP) {          // blush
    spr.fillEllipse(EXL - 10 + sx, EY + 56, 16, 7, 0xFC10);
    spr.fillEllipse(EXR + 10 + sx, EY + 56, 16, 7, 0xFC10);
  }
  if (m == M_SAD) {                                                          // tear
    float ph = fmodf(t * 0.8f, 1.0f);
    int ty = EY + 40 + (int)(ph * 40);
    spr.fillCircle(EXL + 20, ty, 4, 0x5D3F);
    spr.fillTriangle(EXL + 16, ty, EXL + 24, ty, EXL + 20, ty - 9, 0x5D3F);
  }
  if (m == M_SICK) {                                                         // sweat
    float ph = fmodf(t * 0.6f, 1.0f);
    int ty = 14 + (int)(ph * 24);
    spr.fillCircle(EXR + 42, ty, 4, 0x07FF);
    spr.fillTriangle(EXR + 38, ty, EXR + 46, ty, EXR + 42, ty - 9, 0x07FF);
  }
  if (m == M_SLEEPING || m == M_SLEEPY) {                                    // floating z's
    spr.setTextColor(0x7BEF);
    for (int i = 0; i < 3; i++) {
      float ph = fmodf(t * 0.35f + i / 3.0f, 1.0f);
      spr.setTextSize(1 + i);
      spr.setCursor(EXR + 30 + i * 14, 70 - (int)(ph * 60));
      spr.print("z");
    }
  }
  if (m == M_LOVE) {                                                         // rising hearts
    for (int i = 0; i < 3; i++) {
      float ph = fmodf(t * 0.5f + i / 3.0f, 1.0f);
      drawHeart(70 + i * 90 + (int)(sinf(t * 2 + i) * 8), 150 - (int)(ph * 130), 10, 0xFB10);
    }
  }
  if (m == M_WET || B.rain > 0.2f) {                                         // rain
    for (int i = 0; i < 16; i++) {
      int x = i * 20 + (i * 37) % 11;
      int y = (int)(fmodf(t * (140 + (i % 4) * 30) + i * 23, SPR_H + 20)) - 10;
      spr.drawLine(x, y, x - 2, y + 8, 0x3C9F);
    }
  }
  if (B.haveWx && B.wind >= 35) {                                            // wind streaks
    for (int i = 0; i < 4; i++) {
      int y = 20 + i * 36;
      int x = (int)(fmodf(t * 220 + i * 70, SPR_W + 80)) - 60;
      spr.drawFastHLine(x, y, 50, 0x7BEF);
    }
  }
  if (m == M_COOL) {                                                         // sunglasses
    for (int e = 0; e < 2; e++) {
      int cx = (e == 0 ? EXL : EXR) + sx;
      spr.fillRoundRect(cx - 50, EY - 24, 100, 52, 14, 0x18C3);
      spr.drawRoundRect(cx - 50, EY - 24, 100, 52, 14, 0xBDF7);
      spr.drawLine(cx - 30, EY - 14, cx - 10, EY - 2, 0xFFFF);
    }
    spr.fillRect(EXL + 50 + sx, EY - 14, EXR - EXL - 100, 5, 0xBDF7);
  }
  if (B.plane && now < B.planeUntil) {                                       // little plane crossing the top
    int px = (int)(fmodf((now - B.planeSince) / 7000.0f, 1.0f) * (SPR_W + 40)) - 20;
    spr.fillTriangle(px, 8, px + 18, 12, px, 16, 0xFFFF);
    spr.fillTriangle(px + 4, 12, px + 10, 3, px + 10, 21, 0xBDF7);
  }
}

static void renderFace(unsigned long now) {
  Mood m = B.target;
  const Look& p = B.cur;

  float breath = 1.0f + 0.02f * sinf(now / 900.0f);
  float openEff = p.open * breath;
  if (B.blinking) {
    float tt = (now - B.blinkAt) / 150.0f;
    openEff *= fabsf(2.0f * tt - 1.0f);
  }
  const int sx = 0;

  // Cross-eyed when booped, otherwise follow the gaze. Whole scene is drawn once per band.
  for (int y0 = 0; y0 < SPR_H; y0 += s_bandH) {
    spr.setOrigin(0, -y0);
    spr.fillSprite(TFT_BLACK);
    // Cross-eyed when booped, otherwise follow the gaze
    float gxl = B.gx, gxr = B.gx;
    if (m == M_BOOP) { gxl = 14; gxr = -14; }
    drawEye(EXL + (int)gxl, EY + (int)B.gy, true,  openEff, m, sx);
    drawEye(EXR + (int)gxr, EY + (int)B.gy, false, openEff, m, sx);
    drawMouth(sx, (int)(B.gy * 0.3f));
    drawExtras(m, now, sx);
    spr.pushSprite(0, SPR_Y + y0);
  }
  spr.setOrigin(0, 0);
}

// ─── Direct-drawn text (only when it changes) ────────────────────────────────
// Short weather note for the top-right corner and the dashboard (no temperature).
static String weatherNote() {
  if (!B.haveWx) return "weather...";
  if (B.rain > 0.2f)  return "RAIN";
  if (B.aqi >= AQI_UNHEALTHY) return "BAD AIR";
  if (B.uv >= 7)      return "UV" + String(B.uv);
  return "";
}

// Small mood + weather text in the top corners (no bar). Redrawn only when it changes.
static void drawTopLine(Mood m) {
  String wx = weatherNote();
  String line = String(kMoodName[m]) + "|" + wx;
  if (line == B.drawnTop) return;
  B.drawnTop = line;
  tft.fillRect(0, 0, 320, 16, TFT_BLACK);
  tft.setTextSize(1);
  tft.setTextColor(TFT_YELLOW, TFT_BLACK);
  tft.setCursor(6, 4); tft.print(kMoodName[m]);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setTextDatum(TR_DATUM);
  tft.drawString(wx, 314, 4);
  tft.setTextDatum(TL_DATUM);
}
static void drawSpeechLine() {
  if (B.speech == B.drawnSpeech) return;
  B.drawnSpeech = B.speech;
  tft.fillRect(0, SPEECH_Y, 320, 34, TFT_BLACK);
  if (B.speech.length() == 0) return;
  tft.setTextDatum(MC_DATUM);
  tft.setTextSize(B.speech.length() > 22 ? 1 : 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(B.speech, 160, SPEECH_Y + 17);
  tft.setTextDatum(TL_DATUM);
}

// ─── Screen hooks ────────────────────────────────────────────────────────────
static void onEnterFace() {
  s_haveSprite = false;
  s_bandH = 0;
  // Largest band that fits the biggest free heap block. The face is rendered band by band,
  // so even a fragmented heap (20-row band = 6 KB) works, and the network task keeps its memory.
  static const int kBands[] = {160, 80, 40, 20};
  for (int bh : kBands) {
    if (ESP.getMaxAllocHeap() < (size_t)SPR_W * bh + 6144) continue;
    spr.setColorDepth(8);
    if (spr.createSprite(SPR_W, bh) != nullptr) { s_bandH = bh; s_haveSprite = true; break; }
  }
  unsigned long now = millis();
  B.lastTouch = now;
  B.asleep = false;
  B.touching = B.petting = false;
  B.cur = kLook[M_NEUTRAL];
  B.lastTarget = M_COUNT;
  B.lastFrame = now;
  B.nextBlink = now + 1500;
  B.nextGaze = now + 1000;
  B.nextQuip = now + random(15000, 30000);
  B.envAt = 0;
  B.drawnTop = ""; B.drawnSpeech = "\x01";
  B.evUntil = 0;
  speak(PICK(Q_GREET), 2500);
}

static void onLeaveFace() {
  if (s_haveSprite) spr.deleteSprite();
  s_haveSprite = false;
  s_bandH = 0;
}

static uint32_t faceTick() { return B.asleep ? 120 : 50; }

static void drawFace() {
  if (!s_haveSprite) { showStatus("FACE NEEDS MORE\nFREE MEMORY"); return; }
  unsigned long now = millis();
  float dt = clampf((now - B.lastFrame) / 1000.0f, 0.001f, 0.25f);
  B.lastFrame = now;

  if (!screenOwned(&kScreenFace)) {
    B.drawnTop = ""; B.drawnSpeech = "\x01";
    screenClaim(&kScreenFace);
  }

  updateBrain(now, dt);
  renderFace(now);
  drawTopLine(B.target);
  drawSpeechLine();

  // Live view for the dashboard (rate limited, only when something changed)
  if (now - B.previewAt > 1000) {
    String p = "FACE\n" + String(kMoodName[B.target]) + "|" + B.speech + "|" + weatherNote();
    if (p != B.lastPreview) { setPreview(p); B.lastPreview = p; }
    B.previewAt = now;
  }
}

const ScreenDef kScreenFace = {
  "face", "Face", "\xF0\x9F\x98\x8A", "FACE",
  11,                    // legacyId
  true, true,
  GESTURE_NONE,
  NEED_WEATHER | NEED_ADSB,
  50, faceTick,
  drawFace, onEnterFace, onLeaveFace, nullptr,
  onFaceTouch,
  70                     // swipes must be long, so touching and dragging the face does not change screen
};
