# 🗂️ ESP32 Flight Monitor: Codebase Index

High-level guide to the repository: architecture, modules, and data flow.

---

## 🏗️ Architecture Overview

The ESP32 Flight Monitor fetches flight and weather data from public APIs and shows it on a 320x240 SPI TFT (ST7789 driver, XPT2046 touch). It also hosts an asynchronous web server for remote monitoring and configuration.

The firmware is split into three layers that never reach into each other's job:

| Layer | Runs on | Does | Never does |
| :--- | :--- | :--- | :--- |
| **Data** (`DataHub`) | FreeRTOS task, core 0 | All HTTP, JSON parsing, caching. Publishes immutable snapshots. | Touch the TFT. |
| **UI** (`Screens`, `Screen*.cpp`) | Arduino `loop()`, core 1 | Touch, buttons, drawing from snapshots. | Make network calls. |
| **Web** (`WebServerHelper`) | Async server task | REST API, dashboard, config edits. | Touch the TFT. |

Because the UI never waits on HTTP, touch stays responsive while a refresh runs.

### Core Technologies
- **Framework**: Arduino on ESP32 (PlatformIO, `esp32dev`)
- **UI**: TFT_eSPI (display + touch), TJpg_Decoder (logos/flags), AnimatedGIF
- **Networking**: ESPAsyncWebServer, HTTPClient + WiFiClientSecure, ElegantOTA
- **Data**: ArduinoJson 7
- **Storage**: LittleFS (JSON configuration, uploaded GIF, dashboard files)

---

## 📂 Directory Structure

### `src/`: Core
| File | Purpose | Key Responsibilities |
| :--- | :--- | :--- |
| [`main.cpp`](src/main.cpp) | Entry point | Setup (display first, then WiFi), loop: hardware button, non-blocking touch/swipe tracking, auto-cycle, calls `screensSync()`. |
| [`Globals.h`](src/Globals.h) | Global state | Mutexes (`configMutex`, `previewMutex`), runtime flags (`adsbOk`, `weatherOk`, `updating`, ...). |
| [`Config.cpp/.h`](src/Config.h) | Configuration | LittleFS load/save, `configVersion` counter, cycle-list helpers (`getNextCycleMode`, `getPrevCycleMode`, `normalizeCycleModes`). Valid screens come from the registry. |
| [`WiFiHelper.cpp/.h`](src/WiFiHelper.h) | Connectivity | Connection management, AP fallback, captive-portal DNS. |
| [`WebServerHelper.cpp/.h`](src/WebServerHelper.h) | Web interface | REST endpoints, static files, dashboard auth, GIF upload. |
| [`Utils.cpp/.h`](src/Utils.h) | Helpers | Haversine distance, AQI labels, DMS formatting, category names, `setPreview()`. |
| [`TelnetLog.cpp/.h`](src/TelnetLog.h) | Logging | Serial + optional telnet log server (port 23). |

### `src/`: Data layer
| File | Purpose |
| :--- | :--- |
| [`DataHub.cpp/.h`](src/DataHub.h) | Fetch task. Owns ADS-B, route/logo/flags, airport inference, weather, health pings and space launches. Publishes snapshots (`hubAdsb()`, `hubRoute()`, `hubAirport()`, `hubWeather()`, `hubLaunches()`). Fetches only what the active screen asks for via `DataNeeds` flags. |
| [`FlightLogic.cpp/.h`](src/FlightLogic.h) | Pure functions on snapshots: nearest-aircraft selection with filters, arrivals/departures board, inference candidate. No network, no drawing. |

### `src/`: UI layer
| File | Purpose |
| :--- | :--- |
| [`Screens.cpp/.h`](src/Screens.h) | **Screen registry** (the only list of screens) and screen manager (enter/leave, tick, tap dispatch). |
| [`ScreenCommon.cpp/.h`](src/ScreenCommon.h) | Shared helpers: `requireWifi()`, `showStatus()`, `isFresh()`, `readUiCfg()`, `clockTzOffset()` / `clockTzLabel()` (the clock screen's timezone). |
| [`Display.cpp/.h`](src/Display.h) | TFT helpers: header, buttons, swipe detection, screen ownership (`screenOwned/Claim/Release`), JPEG callback. |
| `ScreenFlight.cpp` | Flight radar. In-place refresh; route/logo/flags appear as they arrive. |
| `ScreenAirport.cpp` | Arrivals/departures board plus inferred airport. |
| `ScreenMap.cpp` | Radar map; erases and redraws markers instead of clearing the screen. |
| `ScreenWeather.cpp` | Weather grid. |
| `ScreenClock.cpp` | NTP clock. |
| `ScreenSystem.cpp` | WiFi/API/heap monitor; updates values in place. |
| `ScreenGif.cpp` | Non-blocking GIF player. |
| `ScreenText.cpp` | Custom static or marquee text. |
| `ScreenFace.cpp` | Touch-driven face with moods. A brain (touch, idle time, rain/UV/air quality, time of day, nearby planes; temperature is ignored) picks the mood. The renderer draws eyes, mouth and extras into a small 8-bit sprite one horizontal band at a time and pushes each band, so it needs little free RAM and does not flicker. Mood name (top-left) and a short weather note (top-right) are drawn as plain text, no bar. Uses the raw `onTouch` stream. |
| `ScreenSpace.cpp` | Next space launch: countdown, mission, vehicle, agency, country, local launch time (clock timezone), plus the next two in brief. |
| `ScreenSettings.cpp` | On-device settings (auto-cycle, one cycle toggle per cycle-able screen, up to 12). Swipe up. |
| `ScreenNetwork.cpp` | Network info, Forget WiFi, Factory Reset with confirm. Swipe down. |

### `data/`: Web assets
| File | Purpose |
| :--- | :--- |
| [`index.html`](data/index.html) | Dashboard structure: Live View and settings. Mode buttons and cycle checkboxes are built at runtime. |
| [`script.js`](data/script.js) | TFT mirroring (canvas), status polling, loads `/api/modes`, saves config. Preview renderers are keyed by screen id. |
| [`style.css`](data/style.css) | Dashboard styling. |
| [`config.json`](data/config.json) | Default/fallback configuration values. |

---

## 🧩 Screen Registry

Current screens (`legacyId` is what `config.json` and the web API use):

| id | legacyId | In cycle | Needs |
| :--- | :--- | :--- | :--- |
| `flight` | 1 | yes | ADS-B, route |
| `airport` | 2 | yes | ADS-B, airport |
| `map` | 3 | yes | ADS-B, airport |
| `weather` | 4 | yes | weather |
| `clock` | 5 | yes | none |
| `system` | 6 | yes | health |
| `gif` | 7 | yes | none |
| `settings` | 8 | no (swipe up) | none |
| `network` | 9 | no (swipe down) | none |
| `text` | 10 | yes (off by default) | none |
| `face` | 11 | yes | weather, ADS-B |
| `space` | 12 | yes | launches |

Each screen file exports one `ScreenDef` (see [`Screens.h`](src/Screens.h)):

| Field | Meaning |
| :--- | :--- |
| `id`, `label`, `icon`, `shortLabel` | String id, dashboard label/icon, on-device button text. |
| `legacyId` | Number stored in `config.json` and used by the web API. Never reuse a retired number. |
| `inCycle`, `cycleDefault` | Eligible for cycling/settings/dashboard lists; enabled on a fresh config. |
| `gesture` | Swipe that jumps straight to the screen (`GESTURE_SWIPE_UP/DOWN`). |
| `needs` | `DataNeeds` flags the hub must fetch while the screen is active. |
| `tickMs` / `tickFn` | How often `draw()` runs. |
| `onTouch`, `swipeMinPx` | Optional. Raw finger down/move/up stream, and a longer swipe threshold for screens people touch a lot (the face uses 70 px). |
| `draw`, `onEnter`, `onLeave`, `onTap` | Screen hooks. `draw()` reads snapshots and must never block on the network. |

**Adding a screen:** create `ScreenXxx.cpp` with a `ScreenDef`, then add an `extern` line and one table entry in [`Screens.cpp`](src/Screens.cpp). Cycling, settings buttons, dashboard buttons/checkboxes, swipes and config validation pick it up automatically. Add a preview renderer in `script.js` if you want a live canvas preview.

---

## 📡 External APIs & Dependencies

- **Flight data**: [opendata.adsb.fi](https://opendata.adsb.fi) (ADS-B, every 10 s while needed)
- **Aircraft/route metadata**: [adsbdb.com](https://api.adsbdb.com) (callsign lookup)
- **Airline logos**: flightradar24 logo assets via the [weserv.nl](https://images.weserv.nl) image proxy (resized to 50x50)
- **Flags**: [FlagCDN](https://flagcdn.com)
- **Weather / AQI**: [Open-Meteo](https://open-meteo.com) (every 5 min while needed)
- **Space launches**: [Launch Library 2](https://ll.thespacedevs.com) (every 15 min while the Space screen is active; free tier allows about 15 calls/hour)
- **Time**: NTP (`pool.ntp.org`, `time.nist.gov`)

---

## 🔄 Key Data Flows

### 1. Fetch → snapshot → draw
1. The active screen's `needs` flags are passed to the hub when the screen changes.
2. The hub task fetches due sections (ADS-B 10 s, weather 5 min, health 15 s, launches 15 min, airport inference at most every 60 s) and publishes each as an immutable `shared_ptr` snapshot with a version number.
3. `loop()` calls `screensSync()`, which runs the active screen's `draw()` when its tick is due. The screen compares snapshot versions and repaints only when something changed.
4. Switching screens bumps the needs flags; the hub skips remaining optional steps (route, logo, flags) if they are no longer needed.

### 2. Flight screen progressive load
ADS-B arrives and the screen paints. Route text, then logo, then flags are published separately and drawn as they land. Route data is cached per callsign and only refetched when the nearest callsign changes.

### 3. Repaint strategy (no flashing)
Full-screen clears happen only on screen entry or a layout change. Flight, Airport, Map and System rewrite just the changed regions. A screen tracks "do these pixels still belong to me" with `screenOwned()/screenClaim()`; `tftClear()` and `drawText()` release ownership.

### 4. State mirroring (Live View)
After drawing, a screen calls `setPreview(String)`, which updates a global string guarded by `previewMutex`. The dashboard polls `/api/status` and renders it.

### 5. Touch input
`main.cpp` samples the touch controller once per loop pass (no blocking). It forwards raw down/move/up events to the active screen's `onTouch` (used by the face), and on release decides tap vs swipe using the screen's `swipeMinPx`. Swipe left/right/up/down change screen; a tap goes to `onTap`.

### 6. Switching screens
Everything (touch, button, auto-cycle, web) only sets the `mode` config value. The screen manager sees it change and does leave/enter/draw on the UI task, so the TFT is only touched from `loop()`.

### 7. Thread safety
- All variables in `Config.h` must be accessed under `configMutex`.
- Snapshots are immutable; the hub swaps a pointer under a short lock, the UI copies the pointer and draws with no lock held.
- Web handlers never draw. They change config or call `dataHubKick()` / `dataHubResetAirport()`.

---

## 🧠 Core Logic & Algorithms

### Airport inference (`DataHub.cpp`, `FlightLogic.cpp`)
- **Candidate**: the aircraft with the lowest altitude above 0 and below 5000 ft (`inferenceCandidate`).
- **Lookup**: its callsign is queried on `adsbdb.com`.
- **Direction**: descending (`baro_rate < -150`) uses the destination; climbing (`> 150`) uses the origin; otherwise the airport closer to home.
- **Sanity check**: results more than 500 km from home are rejected.
- **Throttle**: tried at most every 15 s; a valid result is refreshed after 60 s and kept if a refresh fails. Failure shows "LOCAL".

### Nearest aircraft and filters (`FlightLogic.cpp`)
The hub keeps the 32 nearest aircraft with numeric altitude. `selectNearest()` applies the ground and glider filters. The glider filter currently matches categories `A4`/`C0`; ADS-B's glider code is `B1`, so this is likely a bug and is left unchanged on purpose.

### Cycle modes (`Config.cpp`)
`cycle_modes` is a CSV of `legacyId`s. Only screens with `inCycle = true` are accepted. Next/previous, button, swipes and auto-cycle walk only the selected list. If the current screen is not in the list, the next step goes to the first (or last) selected screen. Auto-cycle never leaves a non-cycle screen such as Settings.

### Space launches (`DataHub.cpp`, `ScreenSpace.cpp`)
Launch Library 2 returns the next three launches (`hide_recent_previous`, ordered by time). The hub parses only the fields it needs and converts the ISO time to UTC epoch itself. The screen shows the countdown against the NTP clock, and the launch time in the clock screen's timezone (`tzOffset`). Failures and rate limiting (HTTP 429) keep the previous list.

### Distance & navigation (`Utils.cpp`)
Haversine distance, heading arrows, AQI labels, DMS formatting.

---

## 🌐 Web API

| Endpoint | Purpose |
| :--- | :--- |
| `GET /api/status` | Preview text, WiFi, heap, API health, current `mode`, `updating`. |
| `GET /api/modes` | Cycle-able screens: `id`, `m` (legacy id), `label`, `icon`. Dashboard builds its buttons from this. |
| `GET /api/mode?m=<legacyId>` | Switch screen (cycle-able screens only). |
| `GET /api/config`, `POST /api/config/save` | Read / write settings. |
| `POST /api/upload-gif` | Upload `/custom.gif` (max 512 KB). |
| `GET /api/wifi`, forget-wifi, factory-reset | Network and reset actions. |

---

## 💾 Flash & Memory
- **Partitions**: the project uses the framework default (`default.csv`, 4 MB): two 1.25 MB OTA app slots (`app0` / `app1`) and a 1.375 MB LittleFS partition. The firmware is about 1.27 MB, so the app slot is roughly 97% full. Anything that grows the firmware will need a larger app slot (custom partition table; first flash then has to be over USB).
- **RAM**: static use is about 78 KB. HTTPS needs roughly 40-50 KB at a time, so the hub skips optional fetches when free heap drops below 60 KB. The face renders in bands to avoid one large contiguous allocation.

---

## ⚙️ Global Configuration Parameters
| Parameter | Type | Description |
| :--- | :--- | :--- |
| `lat`, `lon` | float | Home coordinates. |
| `range_km` | int | Search radius. |
| `units` | int | 0: Imperial, 1: Metric. |
| `f_ground`, `f_glider` | bool | Radar filters. |
| `mode` | int | Current screen's `legacyId`. Falls back to the first registered screen if unknown. |
| `auto_cycle`, `cycle_mins` | bool, int | Auto-cycle switch and interval. |
| `cycle_modes` | string | CSV of `legacyId`s to cycle. Defaults to every `cycleDefault` screen. |
| `btn_pin` | int | GPIO for the physical next-screen button. |
| `timezone`, `tzOffset`, `tzAbbr` | string, long, string | Clock settings. |
| `custom_text`, `text_style`, `text_direction` | string, int, int | Text screen (static/marquee, direction). |
| `telnet_en` | bool | Telnet log server on port 23. |
| `wifi_ssid`, `wifi_pass`, `dash_user`, `dash_pass` | string | Credentials. Keep `config.json` out of version control. |
