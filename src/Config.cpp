#include "Config.h"
#include "Globals.h"
#include "Screens.h"
#include <LittleFS.h>
String ssid     = "";
String pass     = "";
float  lat      = 0;
float  lon      = 0;
int    range_km = 10;
int    mode     = 0;      // screen legacyId; loadConfig() picks the first registered screen if unset/invalid
volatile uint32_t configVersion = 0;
int    units    = 0; // 0: Imperial, 1: Metric
bool   filterGround  = false;
bool   filterGliders = false;
bool   autoCycle     = false;
int    cycleMins     = 1;
String cycleModes     = "";      // filled from the screen registry in loadConfig()
int    btnPin   = 0; // Default to GPIO 0 (often BOOT button)
String timezone = "Asia/Kolkata";
long   tzOffset = 19800;
String tzAbbr   = "IST";
String dashUser = "admin";
String dashPass = "admin";
String customText          = "";
int    customTextStyle     = 0; // 0: Static, 1: Marquee
int    customTextDirection = 0; // 0: Scroll Left, 1: Scroll Right
bool   telnetEnabled       = true; // Default ON
bool readJson(const char* path, JsonDocument& doc) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) { Log.printf("readJson: parse err in %s: %s\n", path, err.c_str()); return false; }
  return true;
}
bool saveConfig() {
  JsonDocument doc;
  doc["wifi_ssid"]  = ssid;  doc["wifi_pass"] = pass;
  doc["mode"]       = mode;
  doc["dash_user"]  = dashUser; doc["dash_pass"] = dashPass;
  doc["lat"]        = lat;
  doc["lon"]        = lon;
  doc["range_km"]   = range_km;
  doc["units"]      = units;
  doc["f_ground"]   = filterGround;
  doc["f_glider"]   = filterGliders;
  doc["auto_cycle"] = autoCycle;
  doc["cycle_mins"] = cycleMins;
  doc["cycle_modes"] = cycleModes;
  doc["btn_pin"]    = btnPin;
  doc["timezone"]   = timezone;
  doc["tzOffset"]   = tzOffset;
  doc["tzAbbr"]     = tzAbbr;
  doc["custom_text"]     = customText;
  doc["text_style"]      = customTextStyle;
  doc["text_direction"]  = customTextDirection;
  doc["telnet_en"]       = telnetEnabled;
  const char* tmpPath = "/config_tmp.json";
  const char* dstPath = "/config.json";
  File f = LittleFS.open(tmpPath, "w");
  if (!f) { Log.println("saveConfig: cannot open tmp file"); return false; }
  size_t written = serializeJson(doc, f);
  f.close();
  if (written == 0) {
    Log.println("saveConfig: 0 bytes written");
    LittleFS.remove(tmpPath);
    return false;
  }
  LittleFS.remove(dstPath);
  if (!LittleFS.rename(tmpPath, dstPath)) {
    Log.println("saveConfig: rename failed");
    LittleFS.remove(tmpPath);
    return false;
  }
  configVersion = configVersion + 1;
  Log.printf("saveConfig OK: %u bytes  mode=%d autoCycle=%d cycleMins=%d\n", written, mode, autoCycle, cycleMins);
  return true;
}
void loadConfig() {
  // Defaults come from the screen registry so no screen numbers live in this file.
  xSemaphoreTake(configMutex, portMAX_DELAY);
  if (const ScreenDef* first = screenAt(0)) mode = first->legacyId;
  cycleModes = defaultCycleModes();
  xSemaphoreGive(configMutex);

  JsonDocument doc;
  bool ok = readJson("/config.json", doc);
  if (!ok) {
    Log.println("loadConfig: no config file found, using defaults");
    return;
  }
  xSemaphoreTake(configMutex, portMAX_DELAY);
  if (doc["wifi_ssid"].is<const char*>()) ssid     = doc["wifi_ssid"].as<String>();
  if (doc["wifi_pass"].is<const char*>()) pass     = doc["wifi_pass"].as<String>();
  if (doc["mode"].is<int>())              mode     = doc["mode"].as<int>();
  if (doc["dash_user"].is<const char*>()) dashUser = doc["dash_user"].as<String>();
  if (doc["dash_pass"].is<const char*>()) dashPass = doc["dash_pass"].as<String>();
  if (doc["lat"].is<float>())             lat      = doc["lat"].as<float>();
  if (doc["lon"].is<float>())             lon      = doc["lon"].as<float>();
  if (doc["range_km"].is<int>())          range_km = doc["range_km"].as<int>();
  if (doc["units"].is<int>())             units    = doc["units"].as<int>();
  if (doc["f_ground"].is<bool>())         filterGround = doc["f_ground"].as<bool>();
  if (doc["f_glider"].is<bool>())         filterGliders = doc["f_glider"].as<bool>();
  if (doc["auto_cycle"].is<bool>())       autoCycle = doc["auto_cycle"].as<bool>();
  if (doc["cycle_mins"].is<int>())        cycleMins = doc["cycle_mins"].as<int>();
  if (doc["cycle_modes"].is<const char*>()) {
    String nm = normalizeCycleModes(doc["cycle_modes"].as<String>());
    cycleModes = nm.length() > 0 ? nm : defaultCycleModes(); // corrupted/empty config file -> sane default
  }
  if (!screenByLegacyId(mode)) {                             // saved screen no longer exists
    if (const ScreenDef* first = screenAt(0)) mode = first->legacyId;
  }
  if (doc["btn_pin"].is<int>())           btnPin   = doc["btn_pin"].as<int>();
  if (doc["timezone"].is<const char*>())  timezone = doc["timezone"].as<String>();
  if (doc["tzOffset"].is<long>())         tzOffset = doc["tzOffset"].as<long>();
  if (doc["tzAbbr"].is<const char*>())    tzAbbr = doc["tzAbbr"].as<String>();
  if (doc["custom_text"].is<const char*>())    customText = doc["custom_text"].as<String>();
  if (doc["text_style"].is<int>())             customTextStyle = doc["text_style"].as<int>();
  if (doc["text_direction"].is<int>())         customTextDirection = doc["text_direction"].as<int>();
  if (doc["telnet_en"].is<bool>())             telnetEnabled = doc["telnet_en"].as<bool>();
  xSemaphoreGive(configMutex);
  Log.printf("loadConfig: ssid=%s mode=%d autoCycle=%d cycleMins=%d cycleModes=%s telnet=%d\n", ssid.c_str(), mode, autoCycle, cycleMins, cycleModes.c_str(), (int)telnetEnabled);
}


// ─── Cycle list helpers ──────────────────────────────────────────────────────
// The list is a CSV of screen legacy ids. Which ids are valid comes from the screen registry.
#define MAX_CYCLE_ENTRIES 24

static bool isValidCycleMode(int m) {
  const ScreenDef* s = screenByLegacyId(m);
  return s && s->inCycle;
}

// Token-exact membership check — plain String::indexOf() is unsafe here since
// id "1" is a textual substring of id "10" in a comma-separated list.
bool cycleModeEnabled(const String& rawModes, int m) {
  int start = 0;
  int len = rawModes.length();
  for (int i = 0; i <= len; ++i) {
    if (i == len || rawModes.charAt(i) == ',') {
      if (rawModes.substring(start, i).toInt() == m) return true;
      start = i + 1;
    }
  }
  return false;
}

static int parseCycleList(const String& raw, int* out, int maxOut) {
  String modes = raw;
  modes.replace(" ", "");
  int count = 0;
  int start = 0;
  for (int i = 0; i <= (int)modes.length(); ++i) {
    if (i == (int)modes.length() || modes.charAt(i) == ',') {
      String token = modes.substring(start, i);
      start = i + 1;
      if (token.length() == 0) continue;
      int m = token.toInt();
      if (!isValidCycleMode(m)) continue;
      bool dup = false;
      for (int k = 0; k < count; k++) if (out[k] == m) { dup = true; break; }
      if (!dup && count < maxOut) out[count++] = m;
    }
  }
  return count;
}

String normalizeCycleModes(const String& raw) {
  int list[MAX_CYCLE_ENTRIES];
  int n = parseCycleList(raw, list, MAX_CYCLE_ENTRIES);
  String result;
  for (int i = 0; i < n; i++) {
    if (i > 0) result += ",";
    result += String(list[i]);
  }
  // Returns "" (not a hardcoded default) when no valid tokens remain — callers decide how
  // to handle an empty result, since silently re-enabling screens would surprise the user.
  return result;
}

static int firstCycleScreenId() {
  const ScreenDef* s = cycleScreenAt(0);
  return s ? s->legacyId : 0;
}

int getNextCycleMode(int currentMode, const String& rawModes) {
  int list[MAX_CYCLE_ENTRIES];
  int n = parseCycleList(rawModes, list, MAX_CYCLE_ENTRIES);
  if (n == 0) return firstCycleScreenId();
  for (int i = 0; i < n; ++i)
    if (list[i] == currentMode) return list[(i + 1) % n];
  return list[0];
}

int getPrevCycleMode(int currentMode, const String& rawModes) {
  int list[MAX_CYCLE_ENTRIES];
  int n = parseCycleList(rawModes, list, MAX_CYCLE_ENTRIES);
  if (n == 0) return firstCycleScreenId();
  for (int i = 0; i < n; ++i)
    if (list[i] == currentMode) return list[(i + n - 1) % n];
  return list[n - 1];
}
