#include "Screens.h"
#include "Globals.h"
#include "Config.h"
#include "Display.h"
#include "Utils.h"

// Custom text: static (word-wrapped, centred) or a scrolling marquee.

extern const ScreenDef kScreenText;

static float  marqueeX = 0;
static String lastMarqueeText = "";
static int    lastMarqueeDir = -1;
static int    lastTextStyle = -1;
static bool   marqueeNeedsReset = false;

// Word-wraps text to fit within the TFT width at the given text size, then
// draws it centered (horizontally & vertically) in the area below the header.
static void drawWrappedCenteredText(const String& text, int textSize, uint16_t color) {
  tft.setTextSize(textSize);
  tft.setTextColor(color, TFT_BLACK);
  const int maxWidth = 300;
  const int maxLines = 12;
  String lines[maxLines];
  int lineCount = 0;
  String cur = "";
  int start = 0;
  int len = text.length();
  for (int i = 0; i <= len; i++) {
    if (i == len || text.charAt(i) == ' ') {
      String word = text.substring(start, i);
      start = i + 1;
      if (word.length() == 0) continue;
      String test = cur.length() ? cur + " " + word : word;
      if (tft.textWidth(test) > maxWidth && cur.length() > 0) {
        if (lineCount < maxLines) lines[lineCount++] = cur;
        cur = word;
      } else {
        cur = test;
      }
    }
  }
  if (cur.length() > 0 && lineCount < maxLines) lines[lineCount++] = cur;
  if (lineCount == 0) { lines[0] = text; lineCount = 1; }

  int lineHeight = textSize * 8 + 6;
  int totalHeight = lineCount * lineHeight;
  int areaTop = 24, areaBottom = 236;
  int y = areaTop + max(0, ((areaBottom - areaTop) - totalHeight) / 2);

  tft.setTextDatum(MC_DATUM);
  for (int i = 0; i < lineCount; i++) {
    tft.drawString(lines[i], 160, y + lineHeight / 2);
    y += lineHeight;
  }
  tft.setTextDatum(TL_DATUM);
}

static uint32_t textTick() {
  int style;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  style = customTextStyle;
  xSemaphoreGive(configMutex);
  return style == 1 ? 60 : 500;   // marquee needs frequent redraws to animate
}

static void drawText_() {
  String c_text; int c_style, c_dir;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  c_text = customText; c_style = customTextStyle; c_dir = customTextDirection;
  xSemaphoreGive(configMutex);

  if (c_text.length() == 0) c_text = "No text set.\nConfigure via Web Dashboard.";

  if (c_style == 0) {
    // Static: draw once, redraw only if the text/style changed
    if (!screenOwned(&kScreenText) || lastMarqueeText != c_text || lastTextStyle != c_style) {
      tftClear();
      tftHeader(" CUSTOM TEXT", TFT_MAGENTA);
      drawWrappedCenteredText(c_text, 3, TFT_WHITE);
      screenClaim(&kScreenText);
      lastMarqueeText = c_text;
      lastTextStyle = c_style;
    }
  } else {
    // Marquee: scroll continuously, resetting position whenever text/direction changes
    bool changed = !screenOwned(&kScreenText) || (c_text != lastMarqueeText) || (c_dir != lastMarqueeDir) || (c_style != lastTextStyle);
    if (!screenOwned(&kScreenText) || c_style != lastTextStyle) {   // also wipes static text when switching to marquee
      tftClear();
      tftHeader(" CUSTOM TEXT", TFT_MAGENTA);
      screenClaim(&kScreenText);
    }
    if (changed) {
      tft.setTextSize(5);
      int textW = tft.textWidth(c_text);
      marqueeX = (c_dir == 0) ? 320 : -textW;
      lastMarqueeText = c_text;
      lastMarqueeDir = c_dir;
      lastTextStyle = c_style;
      marqueeNeedsReset = false;
    }

    if (marqueeNeedsReset) {
      tft.fillScreen(TFT_BLACK); // full reset once the text has scrolled fully off-screen (not tftClear(), which drops ownership)
      tftHeader(" CUSTOM TEXT", TFT_MAGENTA);
      marqueeNeedsReset = false;
    }

    const int y = 92, rowH = 44;
    tft.setTextSize(5);
    int textW = tft.textWidth(c_text);
    tft.fillRect(0, y - 2, 320, rowH, TFT_BLACK);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setTextWrap(false); // text runs wider than the screen; wrapping to the next line caused ghosting
    tft.setCursor((int)marqueeX, y);
    tft.print(c_text);

    const float speed = 4.0f;
    if (c_dir == 0) { // flow right-to-left
      marqueeX -= speed;
      if (marqueeX < -textW) { marqueeX = 320; marqueeNeedsReset = true; }
    } else {          // flow left-to-right
      marqueeX += speed;
      if (marqueeX > 320) { marqueeX = -textW; marqueeNeedsReset = true; }
    }
  }

  setPreview("CUSTOM TEXT\n" + c_text + "\n" + String(c_style) + "\n" + String(c_dir));
}

const ScreenDef kScreenText = {
  "text", "Text", "\xF0\x9F\x93\x9D", "TEXT",
  10,
  true, false,           // available, but off by default in the cycle (as before)
  GESTURE_NONE,
  NEED_NONE,
  500, textTick,
  drawText_, nullptr, nullptr, nullptr
};
