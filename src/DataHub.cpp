#include "DataHub.h"
#include "FlightLogic.h"
#include "Globals.h"
#include "Config.h"
#include "Utils.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// ─── Snapshot storage ────────────────────────────────────────────────────────
static SemaphoreHandle_t s_lock = nullptr;
static AdsbPtr    s_adsb;
static RoutePtr   s_route;
static AirportPtr s_airport;
static WeatherPtr s_weather;
static LaunchPtr  s_launch;

static uint32_t s_adsbVer = 0, s_routeVer = 0, s_airportVer = 0, s_weatherVer = 0, s_launchVer = 0;

template <typename T>
static std::shared_ptr<const T> getSnap(const std::shared_ptr<const T>& slot) {
  xSemaphoreTake(s_lock, portMAX_DELAY);
  std::shared_ptr<const T> p = slot;
  xSemaphoreGive(s_lock);
  return p;
}

template <typename T>
static void putSnap(std::shared_ptr<const T>& slot, std::shared_ptr<T> v) {
  xSemaphoreTake(s_lock, portMAX_DELAY);
  slot = v;
  xSemaphoreGive(s_lock);
}

AdsbPtr    hubAdsb()    { return getSnap(s_adsb); }
RoutePtr   hubRoute()   { return getSnap(s_route); }
AirportPtr hubAirport() { return getSnap(s_airport); }
WeatherPtr hubWeather() { return getSnap(s_weather); }
LaunchPtr  hubLaunches() { return getSnap(s_launch); }

// ─── Control from the UI side ────────────────────────────────────────────────
static volatile uint8_t s_needs = NEED_NONE;
static volatile bool    s_force = false;
static volatile bool    s_airportReset = false;

void dataHubSetNeeds(uint8_t needs) { s_needs = needs; }
void dataHubKick()                  { s_force = true; }
void dataHubResetAirport()          { s_airportReset = true; s_force = true; }

// ─── Config snapshot ─────────────────────────────────────────────────────────
struct HubCfg { float lat; float lon; int range; bool fGround; bool fGlider; };

static HubCfg readCfg() {
  HubCfg c;
  xSemaphoreTake(configMutex, portMAX_DELAY);
  c.lat = lat; c.lon = lon; c.range = range_km;
  c.fGround = filterGround; c.fGlider = filterGliders;
  xSemaphoreGive(configMutex);
  return c;
}

// Marks the "refresh in progress" flag shown on the dashboard while a request is in flight.
struct BusyScope {
  BusyScope()  { updating = true; }
  ~BusyScope() { updating = false; }
};

struct Timer {
  unsigned long next = 0;
  bool armed = false;
  bool due(bool force) const { return force || !armed || (long)(millis() - next) >= 0; }
  void set(unsigned long ms) { next = millis() + ms; armed = true; }
};

static bool stillNeeds(uint8_t flag) { return (s_needs & flag) != 0; }

// ─── ADS-B ───────────────────────────────────────────────────────────────────
static void fetchAdsb() {
  BusyScope busy;
  HubCfg c = readCfg();
  String api = "https://opendata.adsb.fi/api/v3/lat/" + String(c.lat, 4)
             + "/lon/" + String(c.lon, 4)
             + "/dist/" + String(c.range * 0.54f, 1);
  Log.printf("ADSB.fi fetch: %s\n", api.c_str());

  std::shared_ptr<AdsbSnapshot> snap = std::make_shared<AdsbSnapshot>();
  String payload;
  {
    WiFiClientSecure client; client.setInsecure();
    HTTPClient http; http.setTimeout(10000);
    http.begin(client, api);
    http.setUserAgent("Mozilla/5.0");
    int code = http.GET();
    snap->httpCode = code;
    Log.printf("ADSB.fi status: %d\n", code);
    if (code == 200) payload = http.getString();
    http.end();
  }

  if (snap->httpCode == 200) {
    // Only keep the fields we use; a busy area is hundreds of KB otherwise.
    JsonDocument filter;
    JsonObject f = filter["ac"][0].to<JsonObject>();
    f["alt_baro"] = true; f["flight"] = true; f["dst"] = true; f["gs"] = true;
    f["track"] = true; f["baro_rate"] = true; f["r"] = true; f["t"] = true;
    f["category"] = true; f["trc"] = true; f["lat"] = true; f["lon"] = true;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload, DeserializationOption::Filter(filter));
    payload = "";
    if (err) {
      Log.printf("FLIGHT PARSE ERR: %s\n", err.c_str());
    } else {
      JsonArray ac = doc["ac"].as<JsonArray>();
      snap->total = ac.size();
      int airCount = 0, groundCount = 0;
      for (JsonObject a : ac) {
        if (a["alt_baro"].is<const char*>()) { groundCount++; continue; }
        airCount++;
        if (!a["alt_baro"].is<int>()) continue;
        Aircraft x;
        x.alt     = a["alt_baro"].as<int>();
        x.dist    = a["dst"]       | 9999.0f;
        x.spd     = a["gs"]        | 0.0f;
        x.hdg     = a["track"]     | -1.0f;
        x.vspd    = a["baro_rate"] | 0;
        String fl = a["flight"]    | "???"; fl.trim();
        x.flight  = fl;
        x.reg     = a["r"]         | "";
        x.type    = a["t"]         | "";
        x.cat     = a["category"]  | "";
        x.country = a["trc"]       | "";
        x.lat     = a["lat"]       | 0.0f;
        x.lon     = a["lon"]       | 0.0f;

        size_t pos = 0;
        while (pos < snap->ac.size() && snap->ac[pos].dist <= x.dist) pos++;
        if (pos >= ADSB_KEEP) continue;
        snap->ac.insert(snap->ac.begin() + pos, x);
        if (snap->ac.size() > ADSB_KEEP) snap->ac.pop_back();
      }
      Log.printf("ADSB flights found: %d (Air: %d, Ground: %d)\n", snap->total, airCount, groundCount);
      snap->ok = true;
    }
  }

  adsbOk = snap->ok;
  if (snap->ok) {
    lastSuccess = millis();
  } else {
    // Keep showing recent good data through a short outage instead of flashing an error.
    AdsbPtr prev = hubAdsb();
    if (prev && prev->ok && millis() - prev->fetchedAt < 30000) return;
  }
  snap->fetchedAt = millis();
  snap->version = ++s_adsbVer;
  putSnap(s_adsb, snap);
}

// ─── Route / logo / flags (progressive, cached per callsign) ────────────────
static bool httpGetBytes(const String& url, std::vector<uint8_t>& out, int timeoutMs, size_t maxBytes, const char* tag) {
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http; http.setTimeout(timeoutMs);
  http.begin(client, url);
  http.setUserAgent("Mozilla/5.0");
  int code = http.GET();
  Log.printf("%s fetch status: %d\n", tag, code);
  bool ok = false;
  if (code == 200) {
    String body = http.getString();
    if (body.length() > 0 && body.length() <= maxBytes) {
      const uint8_t* p = (const uint8_t*)body.c_str();
      out.assign(p, p + body.length());
      ok = true;
    }
  }
  http.end();
  return ok;
}

static String airlineIcao(const String& callsign) {
  String s;
  for (int i = 0; i < (int)callsign.length(); i++) {
    char ch = callsign.charAt(i);
    if (ch >= 'A' && ch <= 'Z') s += ch;
    if (s.length() == 3) break;
  }
  return s;
}

static void fetchRouteCore(RouteInfo& r) {
  WiFiClientSecure client; client.setInsecure();
  HTTPClient http; http.setTimeout(5000);
  http.begin(client, "https://api.adsbdb.com/v0/callsign/" + r.callsign);
  http.setUserAgent("Mozilla/5.0");
  int code = http.GET();
  Log.printf("adsbdb status: %d\n", code);
  if (code == 200) {
    String payload = http.getString();
    JsonDocument db;
    DeserializationError err = deserializeJson(db, payload);
    if (!err) {
      JsonObject fr = db["response"]["flightroute"];
      if (!fr.isNull()) {
        JsonObject al = fr["airline"];
        if (!al.isNull()) r.airline = al["name"] | "";
        JsonObject orig = fr["origin"];
        JsonObject dest = fr["destination"];
        if (!orig.isNull() && !dest.isNull()) {
          r.originName    = orig["name"] | "";
          r.originIcao    = orig["icao_code"] | "";
          r.originCountry = orig["country_iso_name"] | "";
          r.originCity    = orig["municipality"] | "";
          r.originIata    = (orig["iata_code"] | orig["iata"]) | "";
          r.destName      = dest["name"] | "";
          r.destIcao      = dest["icao_code"] | "";
          r.destCountry   = dest["country_iso_name"] | "";
          r.destCity      = dest["municipality"] | "";
          r.destIata      = (dest["iata_code"] | dest["iata"]) | "";
        }
      }
      JsonObject acObj = db["response"]["aircraft"];
      if (!acObj.isNull()) {
        String mfr = acObj["manufacturer"] | "";
        String typ = acObj["type"] | "";
        r.acType = (mfr.length() && typ.length()) ? (mfr + " " + typ) : typ;
      }
    }
  }
  http.end();
}

static void publishRoute(const RouteInfo& r) {
  std::shared_ptr<RouteInfo> copy = std::make_shared<RouteInfo>(r);
  copy->version = ++s_routeVer;
  putSnap(s_route, copy);
}

static String flagUrl(const String& country) {
  String c = country; c.toLowerCase(); c.trim();
  if (c.length() != 2) return "";
  return "https://flagcdn.com/w20/" + c + ".jpg";
}

static void updateRoute(const AdsbSnapshot& adsb) {
  HubCfg c = readCfg();
  int idx[1];
  if (selectNearest(adsb, c.fGround, c.fGlider, idx, 1) == 0) return;
  String callsign = adsb.ac[idx[0]].flight;
  if (callsign.length() <= 2) return;

  RoutePtr cur = hubRoute();
  if (cur && cur->callsign == callsign) {
    if (cur->complete) return;                                   // cached
    if (millis() - cur->fetchedAt < 60000) return;               // failed recently, back off
  }
  if (ESP.getFreeHeap() < 60000) return;

  BusyScope busy;
  RouteInfo r;
  r.callsign = callsign;
  fetchRouteCore(r);
  r.fetchedAt = millis();
  publishRoute(r);                       // stage 1: text appears on screen

  // Each later step is optional; skip them as soon as the user leaves the screen.
  String icao = airlineIcao(callsign);
  if (icao.length() == 3 && stillNeeds(NEED_ROUTE) && ESP.getFreeHeap() > 60000) {
    // 50x50 is exactly what the screen draws, so ask the proxy for that size.
    String logoUrl = "https://images.weserv.nl/?url=images.flightradar24.com/assets/airlines/logotypes/" + icao + "_logo0.png&output=jpg&w=50&h=50&fit=contain&bg=black";
    if (httpGetBytes(logoUrl, r.logo, 5000, 20000, "Logo")) publishRoute(r);   // stage 2
  }
  if (r.originName.length() && stillNeeds(NEED_ROUTE)) {
    String u = flagUrl(r.originCountry);
    if (u.length() && httpGetBytes(u, r.originFlag, 5000, 4000, "Flag")) publishRoute(r);
  }
  if (r.destName.length() && stillNeeds(NEED_ROUTE)) {
    String u = flagUrl(r.destCountry);
    if (u.length() && httpGetBytes(u, r.destFlag, 5000, 4000, "Flag")) publishRoute(r);
  }
  r.complete = stillNeeds(NEED_ROUTE);   // if we bailed early, allow another attempt later
  r.fetchedAt = millis();
  publishRoute(r);
}

// ─── Airport inference ───────────────────────────────────────────────────────
static unsigned long s_lastInferTry = 0;

static void inferAirportFrom(const Aircraft& a) {
  if (ESP.getFreeHeap() < 60000) {
    Log.printf("Airport inference: skip, low heap %u\n", ESP.getFreeHeap());
    return;
  }
  BusyScope busy;
  HubCfg c = readCfg();
  Log.printf("Inferring airport from flight: %s\n", a.flight.c_str());

  WiFiClientSecure client; client.setInsecure();
  HTTPClient http; http.setTimeout(5000);
  http.begin(client, "https://api.adsbdb.com/v0/callsign/" + a.flight);
  http.setUserAgent("Mozilla/5.0");
  int code = http.GET();
  Log.printf("ADS-B DB Status: %d\n", code);
  String payload;
  if (code == 200) payload = http.getString();
  http.end();
  if (payload.length() == 0) return;

  JsonDocument db;
  DeserializationError err = deserializeJson(db, payload);
  if (err) { Log.printf("JSON parse failed for ADS-B DB: %s\n", err.c_str()); return; }
  JsonObject fr = db["response"]["flightroute"];
  if (fr.isNull()) { Log.println("No flightroute in response"); return; }

  JsonObject orig = fr["origin"];
  JsonObject dest = fr["destination"];
  String destCode = (dest["iata_code"] | dest["iata"]) | "";
  String origCode = (orig["iata_code"] | orig["iata"]) | "";
  JsonObject apt;
  if (a.vspd < -150) {
    apt = dest;                      // descending: destination
  } else if (a.vspd > 150) {
    apt = orig;                      // climbing: origin
  } else {                           // level: whichever is closer to home
    float dOrig = 9999, dDest = 9999;
    if (origCode.length()) dOrig = haversine(c.lat, c.lon, (float)orig["latitude"], (float)orig["longitude"]);
    if (destCode.length()) dDest = haversine(c.lat, c.lon, (float)dest["latitude"], (float)dest["longitude"]);
    if (dDest < dOrig && destCode.length()) apt = dest;
    else if (origCode.length()) apt = orig;
  }
  if (apt.isNull()) return;

  std::shared_ptr<AirportInfo> info = std::make_shared<AirportInfo>();
  String iata = (apt["iata_code"] | apt["iata"]) | "";
  info->icao = apt["icao_code"]    | "";
  info->code = iata.length() ? iata : info->icao;
  info->name = apt["name"]         | "";
  info->city = apt["municipality"] | "";
  info->lat  = apt["latitude"]     | a.lat;
  info->lon  = apt["longitude"]    | a.lon;
  info->alt  = apt["elevation"]    | 0;
  if (info->code.length() == 0) return;

  // A stale callsign entry can point to an airport on another continent.
  float dKm = haversine(c.lat, c.lon, info->lat, info->lon);
  if (dKm > 500.0f) {
    Log.printf("Inference REJECTED: %s is %.1fkm away (> 500km)\n", info->code.c_str(), dKm);
    return;
  }
  Log.printf("Inferred: %s (%s) at %.4f, %.4f\n", info->code.c_str(), info->name.c_str(), info->lat, info->lon);
  info->valid = true;
  info->at = millis();
  info->version = ++s_airportVer;
  putSnap(s_airport, info);
}

static void updateAirport(const AdsbSnapshot& adsb) {
  if (s_airportReset) {
    s_airportReset = false;
    std::shared_ptr<AirportInfo> empty = std::make_shared<AirportInfo>();
    empty->version = ++s_airportVer;
    putSnap(s_airport, empty);
    s_lastInferTry = 0;
  }
  unsigned long now = millis();
  if (s_lastInferTry && now - s_lastInferTry < 15000) return;      // never hammer the API
  AirportPtr cur = hubAirport();
  if (cur && cur->valid && now - cur->at < 60000) return;          // fresh result
  int ci = inferenceCandidate(adsb);
  if (ci < 0) return;
  s_lastInferTry = now;
  inferAirportFrom(adsb.ac[ci]);
}

// ─── Weather ─────────────────────────────────────────────────────────────────
static bool fetchWeather() {
  BusyScope busy;
  HubCfg c = readCfg();
  std::shared_ptr<WeatherInfo> w = std::make_shared<WeatherInfo>();

  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(c.lat, 4) + "&longitude=" + String(c.lon, 4)
             + "&current=temperature_2m,relative_humidity_2m,uv_index,precipitation,wind_speed_10m,wind_direction_10m,visibility";
  Log.printf("Weather fetch: %s\n", url.c_str());
  {
    WiFiClientSecure client; client.setInsecure();
    HTTPClient http; http.setTimeout(8000);
    http.begin(client, url);
    int code = http.GET();
    Log.printf("Weather status: %d\n", code);
    if (code == 200) {
      String payload = http.getString();
      JsonDocument doc;
      if (!deserializeJson(doc, payload)) {
        JsonObject cur = doc["current"].as<JsonObject>();
        w->temp       = cur["temperature_2m"].as<float>();
        w->humidity   = cur["relative_humidity_2m"].as<int>();
        w->uv         = (int)cur["uv_index"].as<float>();
        w->rain       = cur["precipitation"].as<float>();
        w->wind       = cur["wind_speed_10m"].as<float>();
        w->windDir    = cur["wind_direction_10m"].as<float>();
        w->visibility = (int)cur["visibility"].as<float>();
        w->ok = true;
      }
    }
    http.end();
  }
  // Forecast is polled every 10 s, but air quality changes slowly and has its own call budget:
  // reuse the last value for 5 minutes. (Open-Meteo free tier: 10,000 calls/day.)
  WeatherPtr prevW = hubWeather();
  if (w->ok && prevW && prevW->aqiAt && millis() - prevW->aqiAt < 300000UL) {
    w->aqi = prevW->aqi;
    w->aqiAt = prevW->aqiAt;
  } else if (w->ok) {
    w->aqiAt = millis();
    String aqUrl = "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=" + String(c.lat, 4) + "&longitude=" + String(c.lon, 4) + "&current=us_aqi";
    WiFiClientSecure client; client.setInsecure();
    HTTPClient http; http.setTimeout(5000);
    http.begin(client, aqUrl);
    int code = http.GET();
    Log.printf("AQI status: %d\n", code);
    if (code == 200) {
      String payload = http.getString();
      JsonDocument doc;
      if (!deserializeJson(doc, payload) && !doc["current"]["us_aqi"].isNull())
        w->aqi = doc["current"]["us_aqi"].as<int>();
    }
    http.end();
  }

  weatherOk = w->ok;
  if (w->ok) lastSuccess = millis();
  else {
    WeatherPtr prev = hubWeather();
    if (prev && prev->ok && millis() - prev->at < 15UL * 60000UL) return false;  // keep last good reading
  }
  w->at = millis();
  w->version = ++s_weatherVer;
  putSnap(s_weather, w);
  return w->ok;
}

// ─── Health pings ────────────────────────────────────────────────────────────
static void checkHealth() {
  BusyScope busy;
  {
    WiFiClientSecure client; client.setInsecure();
    HTTPClient http; http.setTimeout(4000);
    http.begin(client, "https://opendata.adsb.fi/api/v3/lat/0/lon/0/dist/1");
    adsbOk = (http.GET() == 200);
    http.end();
  }
  {
    WiFiClientSecure client; client.setInsecure();
    HTTPClient http; http.setTimeout(4000);
    http.begin(client, "https://api.open-meteo.com/v1/forecast?latitude=0&longitude=0&current=temperature_2m");
    weatherOk = (http.GET() == 200);
    http.end();
  }
  if (adsbOk || weatherOk) lastSuccess = millis();
}

// ─── Space launches (Launch Library 2) ───────────────────────────────────────
// "2026-12-16T03:15:00Z" -> UTC epoch seconds (0 on parse failure). Avoids timegm(), which newlib may lack.
static time_t parseIsoUtc(const char* s) {
  int y, mo, d, h, mi, sec;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) != 6) return 0;
  y -= mo <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  long yoe = y - era * 400;
  long doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097 + doe - 719468;
  return (time_t)(days * 86400L + h * 3600L + mi * 60L + sec);
}

static bool fetchLaunches() {
  BusyScope busy;
  // The free API allows about 15 calls per hour; we call it once per 15 minutes.
  const char* url = "https://ll.thespacedevs.com/2.2.0/launch/upcoming/?limit=3&hide_recent_previous=true&ordering=net&mode=normal";
  Log.printf("Launch fetch: %s\n", url);

  String payload;
  int code;
  {
    WiFiClientSecure client; client.setInsecure();
    HTTPClient http; http.setTimeout(10000);
    http.begin(client, url);
    http.setUserAgent("Mozilla/5.0");
    code = http.GET();
    Log.printf("Launch status: %d\n", code);
    if (code == 200) payload = http.getString();
    http.end();
  }
  if (code != 200) return false;   // 429 = rate limited; keep showing the previous list

  JsonDocument filter;
  JsonObject f = filter["results"][0].to<JsonObject>();
  f["name"] = true; f["net"] = true;
  f["status"]["abbrev"] = true;
  f["launch_service_provider"]["name"] = true;
  f["rocket"]["configuration"]["name"] = true;
  f["mission"]["name"] = true;
  f["pad"]["country_code"] = true;
  f["pad"]["location"]["name"] = true;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload, DeserializationOption::Filter(filter));
  payload = "";
  if (err) { Log.printf("Launch parse err: %s\n", err.c_str()); return false; }

  std::shared_ptr<LaunchSnapshot> snap = std::make_shared<LaunchSnapshot>();
  for (JsonObject r : doc["results"].as<JsonArray>()) {
    Launch l;
    String full = r["name"] | "";                   // "Vehicle | Mission"
    int bar = full.indexOf(" | ");
    l.mission  = r["mission"]["name"] | "";
    l.vehicle  = r["rocket"]["configuration"]["name"] | "";
    if (l.vehicle.length() == 0) l.vehicle = bar > 0 ? full.substring(0, bar) : full;
    if (l.mission.length() == 0) l.mission = bar > 0 ? full.substring(bar + 3) : full;
    l.agency   = r["launch_service_provider"]["name"] | "";
    l.country  = r["pad"]["country_code"] | "";
    l.location = r["pad"]["location"]["name"] | "";
    l.status   = r["status"]["abbrev"] | "";
    l.net      = parseIsoUtc(r["net"] | "");
    if (l.net == 0) continue;
    snap->items.push_back(l);
  }
  snap->ok = !snap->items.empty();
  if (!snap->ok) return false;
  snap->at = millis();
  snap->version = ++s_launchVer;
  putSnap(s_launch, snap);
  return true;
}

// ─── Task ────────────────────────────────────────────────────────────────────
static void hubTask(void*) {
  Timer tAdsb, tWeather, tHealth, tLaunch;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) { vTaskDelay(pdMS_TO_TICKS(500)); continue; }

    bool force = s_force;
    s_force = false;
    bool worked = false;

    if (stillNeeds(NEED_ADSB) && tAdsb.due(force)) {
      fetchAdsb();
      tAdsb.set(10000);
      worked = true;
    }
    if (stillNeeds(NEED_ROUTE)) {
      AdsbPtr a = hubAdsb();
      if (a && a->ok) updateRoute(*a);
    }
    if (stillNeeds(NEED_AIRPORT)) {
      AdsbPtr a = hubAdsb();
      if (a && a->ok) updateAirport(*a);
    }
    if (stillNeeds(NEED_WEATHER) && tWeather.due(force)) {
      bool ok = fetchWeather();
      tWeather.set(30000UL);   // refresh every 30 s (also the retry delay after a failure)
      worked = true;
    }
    if (stillNeeds(NEED_LAUNCH) && tLaunch.due(false)) {   // never forced: protect the API rate limit
      bool ok = fetchLaunches();
      tLaunch.set(ok ? 15UL * 60000UL : 10UL * 60000UL);
      worked = true;
    }
    if (stillNeeds(NEED_HEALTH) && tHealth.due(force)) {
      checkHealth();
      tHealth.set(15000);
      worked = true;
    }
    vTaskDelay(pdMS_TO_TICKS(worked ? 20 : 100));
  }
}

void dataHubBegin() {
  if (!s_lock) s_lock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(hubTask, "dataHub", 12288, nullptr, 1, nullptr, 0);
}
