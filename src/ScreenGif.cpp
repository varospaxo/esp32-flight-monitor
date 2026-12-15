#include "Screens.h"
#include "ScreenCommon.h"
#include "Globals.h"
#include "Display.h"
#include "Utils.h"
#include <AnimatedGIF.h>
#include <LittleFS.h>

extern const ScreenDef kScreenGif;

static AnimatedGIF gif;
static File gifFile;
static int gifXOffset = 0;
static int gifYOffset = 0;
static bool gifOpen = false;

static void * GIFOpenFile(const char *fname, int32_t *pSize) {
  if (gifFile) gifFile.close();
  gifFile = LittleFS.open(fname, "r");
  if (gifFile) {
    *pSize = gifFile.size();
    return (void *)&gifFile;
  }
  return NULL;
}

static void GIFCloseFile(void *pHandle) {
  File *f = (File *)pHandle;
  if (f && *f) f->close();
}

static int32_t GIFReadFile(GIFFILE *pFile, uint8_t *pBuf, int32_t iLen) {
  int32_t iBytesRead = iLen;
  File *f = (File *)pFile->fHandle;
  if (f && *f) {
    if ((pFile->iSize - pFile->iPos) < iLen)
      iBytesRead = pFile->iSize - pFile->iPos;
    if (iBytesRead <= 0) return 0;
    iBytesRead = f->read(pBuf, iBytesRead);
    pFile->iPos += iBytesRead;
    return iBytesRead;
  }
  return 0;
}

static int32_t GIFSeekFile(GIFFILE *pFile, int32_t iPosition) {
  File *f = (File *)pFile->fHandle;
  if (f && *f) {
    f->seek(iPosition);
    pFile->iPos = (int32_t)f->position();
    return pFile->iPos;
  }
  return 0;
}

static float s_scale = 1.0f;   // < 1 when the GIF canvas is larger than the 320x240 screen

// Nearest-neighbour downscale of one source line. Source rows that land on a destination row
// already drawn are skipped, so a big GIF costs little more than a small one.
static void GIFDrawScaled(GIFDRAW *pDraw) {
  const float sc = s_scale;
  int srcY = pDraw->iY + pDraw->y;
  int dy = (int)(srcY * sc);
  int prevDy = srcY > 0 ? (int)((srcY - 1) * sc) : -1;
  if (dy == prevDy) return;                       // same destination row as the previous source row
  dy += gifYOffset;
  if (dy < 0 || dy >= 240) return;

  uint8_t *s = pDraw->pPixels;
  uint16_t *palette = pDraw->pPalette;
  int xd0 = (int)ceilf(pDraw->iX * sc);
  int xd1 = (int)ceilf((pDraw->iX + pDraw->iWidth) * sc);
  uint16_t line[324];
  int start = -1;                                 // start of the current opaque run
  tft.setSwapBytes(true);
  for (int xd = xd0; xd <= xd1; xd++) {
    bool opaque = false;
    if (xd < xd1 && xd + gifXOffset >= 0 && xd + gifXOffset < 320) {
      int sx = (int)(xd / sc) - pDraw->iX;
      if (sx < 0) sx = 0;
      if (sx >= pDraw->iWidth) sx = pDraw->iWidth - 1;
      uint8_t px = s[sx];
      if (!(pDraw->ucHasTransparency && px == pDraw->ucTransparent)) {
        line[xd + gifXOffset - (xd0 + gifXOffset)] = palette[px];
        opaque = true;
      }
    }
    if (opaque) { if (start < 0) start = xd; }
    else if (start >= 0) {
      tft.pushImage(start + gifXOffset, dy, xd - start, 1, &line[start - xd0]);
      start = -1;
    }
  }
  tft.setSwapBytes(false);
}

static void GIFDraw(GIFDRAW *pDraw) {
  if (s_scale < 0.999f) { GIFDrawScaled(pDraw); return; }
  uint8_t *s;
  uint16_t *palette;
  int x, y, iWidth;

  iWidth = pDraw->iWidth;
  if (iWidth + pDraw->iX + gifXOffset > 320)
    iWidth = 320 - (pDraw->iX + gifXOffset);
  y = pDraw->iY + pDraw->y + gifYOffset;
  if (y >= 240 || pDraw->iX + gifXOffset >= 320 || iWidth <= 0)
    return;

  palette = pDraw->pPalette;
  s = pDraw->pPixels;

  tft.setSwapBytes(true);

  if (pDraw->ucHasTransparency) {
    uint8_t ucTransparent = pDraw->ucTransparent;
    int drawX = pDraw->iX + gifXOffset;
    uint16_t usLine[320];
    int startX = -1;
    for (x = 0; x < iWidth; x++) {
      if (s[x] != ucTransparent) {
        usLine[x] = palette[s[x]];
        if (startX == -1) startX = x;
      } else {
        if (startX != -1) {
          tft.pushImage(drawX + startX, y, x - startX, 1, &usLine[startX]);
          startX = -1;
        }
      }
    }
    if (startX != -1) {
      tft.pushImage(drawX + startX, y, iWidth - startX, 1, &usLine[startX]);
    }
  } else {
    uint16_t usLine[320];
    for (x = 0; x < iWidth; x++) {
      usLine[x] = palette[s[x]];
    }
    tft.pushImage(pDraw->iX + gifXOffset, y, iWidth, 1, usLine);
  }

  tft.setSwapBytes(false); // Reset to default
}

static int s_delayMs = 100;

static void closeGif() {
  if (gifOpen) {
    gif.close();
    gifOpen = false;
  }
  if (gifFile) gifFile.close();
  screenRelease(&kScreenGif);
}

// Human-readable reason for a failed open, from the AnimatedGIF error code.
static const char* gifErrorText(int code) {
  switch (code) {
    case GIF_DECODE_ERROR:        return "decode error (corrupt GIF?)";
    case GIF_TOO_WIDE:            return "too wide (max 1024 px)";
    case GIF_INVALID_PARAMETER:   return "invalid parameter";
    case GIF_UNSUPPORTED_FEATURE: return "unsupported feature";
    case GIF_FILE_NOT_OPEN:       return "cannot open file";
    case GIF_EARLY_EOF:           return "file truncated";
    case GIF_EMPTY_FRAME:         return "empty frame";
    case GIF_BAD_FILE:            return "not a valid GIF";
    case GIF_ERROR_MEMORY:        return "out of memory";
    default:                      return "unknown error";
  }
}

static unsigned long s_failedAt = 0;   // retry a failed open only every few seconds, not every tick

static uint32_t gifTick() { return (uint32_t)max(10, s_delayMs); }

static void drawGif() {
  if (gifUploadPending) {
    s_failedAt = 0;   // a new file is coming: try again straight after the upload
    if (gifOpen) {
      closeGif();
      setPreview("GIF PLAYER\nUploading...");
    }
    return;
  }

  if (!LittleFS.exists("/custom.gif")) {
    if (!screenOwned(&kScreenGif)) {
      tftClear();
      tftHeader(" GIF PLAYER", TFT_MAGENTA);
      tft.setTextDatum(MC_DATUM);
      tft.setTextColor(TFT_YELLOW, TFT_BLACK);
      tft.setTextSize(2);
      tft.drawString("NO GIF UPLOADED", 160, 100);
      tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      tft.setTextSize(1);
      tft.drawString("Upload a GIF (<=100KB)", 160, 140);
      tft.drawString("via Web Dashboard Settings", 160, 160);
      tft.setTextDatum(TL_DATUM);
      screenClaim(&kScreenGif);
      setPreview("GIF PLAYER\nNO GIF UPLOADED\nUpload via Web Dashboard");
    }
    return;
  }

  if (!gifOpen || !screenOwned(&kScreenGif)) {
    if (gifOpen) closeGif();
    if (s_failedAt && millis() - s_failedAt < 5000) return;   // keep the error on screen
    tftClear();
    gif.begin(GIF_PALETTE_RGB565_LE);
    if (gif.open("/custom.gif", GIFOpenFile, GIFCloseFile, GIFReadFile, GIFSeekFile, GIFDraw)) {
      gifOpen = true;
      int cw = gif.getCanvasWidth(), ch = gif.getCanvasHeight();
      s_scale = 1.0f;
      if (cw > 320 || ch > 240) s_scale = min(320.0f / cw, 240.0f / ch);   // fit the screen, keep aspect ratio
      gifXOffset = max(0, (320 - (int)(cw * s_scale)) / 2);
      gifYOffset = max(0, (240 - (int)(ch * s_scale)) / 2);
      s_failedAt = 0;
      screenClaim(&kScreenGif);
      setPreview("GIF PLAYER\nPlaying /custom.gif\nResolution: " + String(cw) + "x" + String(ch) + (s_scale < 0.999f ? " (scaled down)" : ""));
    } else {
      int err = gif.getLastError();
      File f = LittleFS.open("/custom.gif", "r");
      size_t sz = f ? f.size() : 0;
      if (f) f.close();
      Log.printf("GIF open failed: code %d (%s), file size %u bytes\n", err, gifErrorText(err), (unsigned)sz);
      showStatus(String("GIF OPEN ERR\n") + gifErrorText(err) + "\n" + String((unsigned)sz) + " bytes. Re-upload the GIF.");
      s_failedAt = millis();
      return;
    }
  }

  // false = decode one frame and return; the screen tick provides the frame delay (keeps touch responsive)
  int delayMs = 100;
  int res = gif.playFrame(false, &delayMs);
  if (res == 0) gif.reset();
  s_delayMs = delayMs;
}

static void onLeaveGif() { closeGif(); s_failedAt = 0; }

const ScreenDef kScreenGif = {
  "gif", "GIF", "\xF0\x9F\x8E\xA8", "GIF",
  7,
  true, true,
  GESTURE_NONE,
  NEED_NONE,
  100, gifTick,
  drawGif, nullptr, onLeaveGif, nullptr
};
