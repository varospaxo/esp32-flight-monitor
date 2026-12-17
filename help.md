Most commonly used PlatformIO CLI commands for this project (environment `esp32`).

## Build & Upload

```bash
pio run                        # build
pio run -j 1                   # build single-threaded (fixes Windows ar.exe)
pio run -t upload              # build + upload firmware
pio run -t uploadfs            # upload data/ folder (dashboard + config.json) to LittleFS
pio run -t clean               # clean build cache
pio run -t size                # show flash/RAM usage
pio run -t erase               # erase entire flash (also wipes saved settings and WiFi)
```

**`uploadfs` overwrites the device's saved settings.** The device keeps its settings in `/config.json` on LittleFS. Uploading `data/` replaces it with the repo copy (including WiFi credentials, `mode` and `cycle_modes`). If you only changed the dashboard files, that is fine; if you changed settings on the device or dashboard, edit `data/config.json` first or expect them to reset.

## Monitor

```bash
pio device monitor             # open serial monitor
pio device monitor -b 115200   # with baud rate
pio device monitor -p COM3     # specific port
pio run -t upload && pio device monitor   # upload then monitor
```

The firmware also logs over telnet (port 23) when `telnet_en` is true, so you can watch logs without a cable: `telnet <device-ip>`.

## Libraries

```bash
pio lib install "AuthorName/LibName"   # install library
pio lib list                           # list installed libs
pio lib update                         # update all libs
pio lib search "tft"                   # search registry
```

## Devices

```bash
pio device list                # list connected devices/ports
```

## Project

```bash
pio project init --board esp32dev    # create new project
pio run -e esp32                     # build specific env
```

## Updating the device

| Change                                                             | What to run                                                         |
| :----------------------------------------------------------------- | :------------------------------------------------------------------ |
| Firmware only (`src/`)                                           | `pio run -t upload` (or OTA from the web UI, `/update`)         |
| Dashboard only (`data/index.html`, `script.js`, `style.css`) | `pio run -t uploadfs` (resets saved settings, see above)          |
| Both                                                               | `pio run -t upload && pio run -t uploadfs`                        |
| Partition table changed                                            | USB only: `pio run -t erase`, then upload firmware and filesystem |

## Flash space

The default partition table gives each OTA app slot 1.25 MB (1,310,720 bytes). The firmware is currently about 97% of that, so check `pio run` output (`Flash:` line) after adding features. If the build fails with a "program size is greater than maximum allowed" style error, or an OTA update is rejected, the app slot is full and needs a larger partition table.

## Adding a screen

1. Create `src/ScreenXxx.cpp` that exports a `ScreenDef` (copy an existing screen).
2. Add an `extern const ScreenDef kScreenXxx;` line and one table entry in `src/Screens.cpp`.
3. Pick a new `legacyId` (never reuse an old number).
4. Optionally add a preview renderer in `data/script.js` and run `uploadfs`.

See `codebase_index.md` for the full layout.

## Useful Combos

```bash
# Clean + rebuild + upload + monitor in one line
pio run -t clean && pio run -j 1 -t upload && pio device monitor -b 115200

# Erase flash completely then re-upload everything
pio run -t erase && pio run -t uploadfs && pio run -t upload
```

The last combo is your friend when the ESP32 is in a bad state. It wipes all saved settings and WiFi credentials, so the device will start in AP mode (`ESP32-Radar`, `192.168.4.1`) unless `data/config.json` has the WiFi details.
