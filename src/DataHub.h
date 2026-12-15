#ifndef DATA_HUB_H
#define DATA_HUB_H
// ─────────────────────────────────────────────────────────────────────────────
// DataHub: all network fetching and parsing lives here, on its own FreeRTOS
// task. It never touches the TFT. The UI reads immutable snapshots through the
// hub*() accessors, so drawing and touch are never blocked by HTTP.
// ─────────────────────────────────────────────────────────────────────────────
#include <Arduino.h>
#include <time.h>
#include <memory>
#include <vector>

// Data sections a screen can ask for. The hub only fetches what the active screen needs.
enum DataNeeds : uint8_t {
  NEED_NONE    = 0,
  NEED_ADSB    = 1 << 0,  // nearby aircraft list
  NEED_ROUTE   = 1 << 1,  // route + logo + flags for the nearest aircraft
  NEED_AIRPORT = 1 << 2,  // airport inferred from local traffic
  NEED_WEATHER = 1 << 3,
  NEED_HEALTH  = 1 << 4,  // API reachability pings
  NEED_LAUNCH  = 1 << 5   // upcoming space launches
};

struct Aircraft {
  String flight;
  String reg;
  String type;
  String cat;
  String country;
  int   alt   = 0;     // ft
  int   vspd  = 0;     // ft/min
  float dist  = 9999;  // nm
  float spd   = 0;     // kt
  float hdg   = -1;    // deg, -1 unknown
  float lat   = 0;
  float lon   = 0;
};

struct AdsbSnapshot {
  uint32_t version   = 0;
  unsigned long fetchedAt = 0;
  bool  ok           = false;
  int   httpCode     = 0;
  int   total        = 0;       // aircraft reported by the API (before trimming)
  std::vector<Aircraft> ac;     // nearest first, at most ADSB_KEEP entries, numeric altitude only
};
#define ADSB_KEEP 32

struct RouteInfo {
  uint32_t version = 0;
  unsigned long fetchedAt = 0;
  String callsign;
  bool   complete = false;      // logo + flags attempted
  String airline, acType;
  String originName, originIcao, originIata, originCity, originCountry;
  String destName,   destIcao,   destIata,   destCity,   destCountry;
  std::vector<uint8_t> logo;        // JPEG, 50x50
  std::vector<uint8_t> originFlag;  // JPEG
  std::vector<uint8_t> destFlag;    // JPEG
};

struct AirportInfo {
  uint32_t version = 0;
  unsigned long at = 0;
  bool   valid = false;
  String code, name, city, icao;
  float  lat = 0, lon = 0;
  int    alt = 0;
};

struct WeatherInfo {
  uint32_t version = 0;
  unsigned long at = 0;
  bool  ok = false;
  float temp = 0, rain = 0, wind = 0, windDir = 0;
  int   humidity = 0, uv = 0, visibility = 0, aqi = -1;
  unsigned long aqiAt = 0;   // when aqi was fetched (it is refreshed less often than the rest)
};

struct Launch {
  String  mission;     // payload / mission name
  String  vehicle;     // rocket, e.g. Falcon 9
  String  agency;      // launch provider
  String  country;     // pad country code (ISO alpha-3)
  String  location;    // launch site
  String  status;     // Go / TBC / TBD / Hold ...
  time_t  net = 0;     // planned liftoff, UTC epoch seconds
};

struct LaunchSnapshot {
  uint32_t version = 0;
  unsigned long at = 0;
  bool ok = false;
  std::vector<Launch> items;   // soonest first, at most 3
};

typedef std::shared_ptr<const AdsbSnapshot> AdsbPtr;
typedef std::shared_ptr<const RouteInfo>    RoutePtr;
typedef std::shared_ptr<const AirportInfo>  AirportPtr;
typedef std::shared_ptr<const WeatherInfo>  WeatherPtr;
typedef std::shared_ptr<const LaunchSnapshot> LaunchPtr;

// Snapshot accessors: cheap, lock held only for the pointer copy. May return nullptr before the first fetch.
AdsbPtr    hubAdsb();
RoutePtr   hubRoute();
AirportPtr hubAirport();
WeatherPtr hubWeather();
LaunchPtr  hubLaunches();

void dataHubBegin();                  // create the task; call once from setup()
void dataHubSetNeeds(uint8_t needs);  // called by the UI whenever the active screen changes
void dataHubKick();                   // refetch everything needed as soon as possible
void dataHubResetAirport();           // forget inferred airport (home location changed)

#endif // DATA_HUB_H
