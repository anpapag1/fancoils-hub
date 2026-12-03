# Development

## Source layout (hub, `src/`)

| File | Contents |
|---|---|
| `main.cpp` | Setup and loop, boot splash, touch polling, serial development commands |
| `ui.cpp`, `ui.h` | All screens (LVGL 9), theme palettes, display dimming |
| `model.cpp`, `model.h` | Fan coils and settings, saved in NVS (flash) |
| `thermo.cpp` | Thermostat logic, no hardware access |
| `schedule.cpp` | Weekly schedules |
| `clock.cpp` | NTP and time zones |
| `espnow_hub.cpp` | Radio side: pairing, state, commands |
| `mqtt_hub.cpp` | MQTT connection, discovery, state publishing, commands from Home Assistant |
| `wifi_mgr.cpp` | Wi-Fi scan, connect, forget |
| `ota.cpp` | ArduinoOTA and the update progress overlay |
| `hw.h` | Pins and board helpers (backlight, LED, light sensor) |
| `fonts/`, `fonts.h` | Baked bitmap fonts and icon code points |
| `splash_logo.h` | Boot logo, generated |

The MQTT code runs in its own task so that a missing broker never stalls the screen. Commands from Home Assistant are queued
and applied from `loop()` in `mqtt_tick()`, so the UI is only ever touched from one thread.

Settings live in NVS under the namespaces `model` (fan coils, broker, MQTT login), `cyd` (theme, brightness, dimming, colour
tokens), `sched` (schedules), `clock` (time zone) and `wifi` (network and password). `Z` over serial wipes them, except Wi-Fi,
display and time zone (see below).

## Building

```
pio run -e cyd                      # hub
pio run -d node -e lolin32_lite     # node
```

The hub environment pins `espressif32@6.9.0` and LVGL 9.2.2. There is no `lv_conf.h`; the LVGL options are build flags
(`LV_CONF_SKIP`, `LV_COLOR_DEPTH=16`, the Montserrat sizes). The update overlay uses LVGL's built-in Montserrat font; the rest of
the UI uses the baked Roboto fonts.

## Serial commands (hub, 921600 baud)

Opening the serial port resets the board, so a session that needs a known screen starts with a reset and a wait.

| Command | Action |
|---|---|
| `s` | Stream a screenshot |
| `t x y` | Tap at screen coordinates |
| `D x y`, `U` | Touch down at a point, touch up |
| `M1`, `M0` | Live mirror on, off |
| `m l`, `m d` | Switch theme to light, dark |
| `g` | Wi-Fi and display state |
| `N` | Network self-test |
| `F slot [temp rssi]` | Fake a node report, or print the model |
| `X slot temp` | Fake a Home Assistant temperature |
| `I mac payload` | Inject an ESP-NOW frame |
| `J 1` | ESP-NOW log |
| `H [hh mm]` | Show or pretend a clock time |
| `Z` | Wipe the saved fan coils, settings and schedules, then reboot. Wi-Fi, display and time zone stay |
| `T`, `S` | Display sleep tests |
| `o`, `P`, `Q` | Colour editor and palette helpers |

## Tools (`tools/`)

The tools use serial port `COM4` by default. Set the environment variable `CYD_PORT` to your port, for example
`CYD_PORT=/dev/ttyUSB0`.

| Tool | Needs | Purpose |
|---|---|---|
| `cyd.py` | `pyserial` | Screenshots and taps over serial: `python tools/cyd.py reset wait 3 shot home.png` |
| `mirror.py` | `pyserial`, `numpy`, `Pillow`, Tk | Live screen on the PC; mouse clicks become touches. Holds the port, so `cyd.py` cannot run at the same time |
| `make_splash.py` | `Pillow` | Builds `src/splash_logo.h` from `logo_light.png` |
| `make_banner.py` | `Pillow`, a Windows font | Draws the README banner, `docs/images/banner.png`, from `logo_light.png` |
| `bake_palette.py` | `pyserial` | Reads the palettes stored on the device and bakes them into `src/ui.cpp` as defaults |
| `icons.js`, `icons.json` | | SVG path data for the icons used in the UI |
| `fontsrc/` | Node.js | Font sources, see below |

`cyd.py` is the quickest way to take screenshots of the screens for documentation.

### Splash logo

The boot logo is drawn with `tft.pushImage()` before LVGL starts, so it needs no UI code and appears quickly. `main.cpp` keeps the
backlight off from the first instruction (`initVariant()`) and does not let TFT_eSPI turn it on, so the panel's power-up noise is
never visible. It reads the theme from NVS (namespace `cyd`, key `light`) and draws the matching variant.

To change the logo, replace `tools/logo_light.png` and run `python tools/make_splash.py`. The script recolours the light logo for
the dark theme region by region, crops it and writes two RGB565 arrays. The source image is a stacked lockup on the light-theme
background; the region boundaries are found from the text rows, so a very different layout needs the script adjusted.

### Fonts

`src/fonts/*.c` are bitmap fonts made with [`lv_font_conv`](https://github.com/lvgl/lv_font_conv) from Roboto (the
`@fontsource/roboto` npm package) and the Material Icons Round font. The command that produced each file is in the header
comment of that file. To regenerate one, install the tools and run that command with your own paths:

```
cd tools/fontsrc
npm install
```

Text fonts cover ASCII plus `°` and `·`. Icon fonts contain only the code points the UI uses; adding an icon means adding its code
point to the list of the matching `font_i*` size and a `#define IC_...` in `src/fonts.h`.

## Over-the-air updates

`src/ota.cpp` starts ArduinoOTA (host name `fancoil-hub`, password `OTA_PASSWORD`) once Wi-Fi is up. During an update it opens an
overlay on `lv_layer_top()` with a progress bar, wakes the backlight and swallows touches. On an error it shows "Update failed"
for 2.5 seconds and closes. `partitions_ota.csv` defines two 1.9 MB application slots; `nvs` and `otadata` keep the addresses of the
original single-slot layout, so a hub flashed with an older build keeps its pairings and settings.

## Theme

The palettes follow the Material 3 roles from the design (surface, container levels, primary, outline and so on) in a dark and a
light variant. The values and the editor for them live in `ui.cpp`; the colour editor is hidden from the Settings screen but still
compiled in, and opens with the serial command `o`.

## Not done yet

- A temperature sensor driver and relay wiring in the node (see [hardware.md](hardware.md)).
- Over-the-air updates for the nodes.
- Support for more than two fan coils; the limit is `N_FC` in `src/model.h` and the screen layout.
- Printing instructions for the case.
