<p align="center">
  <img src="docs/images/banner.png" alt="FanCoils Hub" width="100%">
</p>

# FanCoils Hub — Smart fan coils without a smart home

![PlatformIO](https://img.shields.io/badge/PlatformIO-ESP32-F5822A?style=flat&logo=platformio&logoColor=white)
![Arduino core](https://img.shields.io/badge/Arduino_core-2.0.x-00979D?style=flat&logo=arduino&logoColor=white)
![LVGL](https://img.shields.io/badge/LVGL-9.2-343839?style=flat)
![Home Assistant](https://img.shields.io/badge/Home_Assistant-MQTT-18BCF2?style=flat&logo=homeassistant&logoColor=white)
![License](https://img.shields.io/badge/License-MIT-purple?style=flat)
![Status](https://img.shields.io/badge/Status-Prototype-E85F2B?style=flat)

---

Every morning it was the same walk. Get up, go to the living room, switch the fan coil on, go to the bedroom, switch that one on,
and do the same again tomorrow. Nights were worse: the bedroom fan coil never turned itself off, and I would wake up sweating under
a unit that had been running for hours. None of it was a real problem, just a clumsy one, and clumsy things are the ones that
wear you down.

I already ran Home Assistant and I had a touch screen lying around, so the obvious fix was a dashboard. But the house will not
always be mine, and the next owners may never have heard of Home Assistant. A control system that stops working without a smart
home is a poor thing to leave behind in a wall. I wanted something that stays: it does its job on its own, and Home Assistant is a
bonus when it is there.

---

## Overview

FanCoils Hub is a wall controller for fan coil units. The hub is an ESP32-2432S028 ("Cheap Yellow Display", CYD): a 320x240 touch
screen with an ESP32 on the back. It runs the thermostat, the schedules and the touch UI. Each fan coil gets a small ESP32 node
that reports the room temperature and switches the unit's fan and valves. Hub and nodes talk over encrypted ESP-NOW, so the nodes
need no Wi-Fi of their own.

Everything that matters runs on the hub. There is no cloud, no app and no account. Home Assistant connects over MQTT and every fan
coil shows up there as a normal `climate` device, but the thermostat does not depend on it. The hub has six fan coil slots
(`N_FC` in `src/model.h`). Six is the most ESP-NOW can hold as encrypted peers, and the Home screen pages through the cards.

> **Note on the nodes:** this is a working prototype. The hub firmware is complete and has run against a real Home Assistant with
> two Lolin32 Lite boards as nodes. The node firmware does not read a real sensor or switch real relays yet: the temperature comes
> from a simulated room and the outputs are only logged. See [Status](#status).

---

## Features

**Thermostat:** heat, cool, fan only and auto for each fan coil, with 0.5 °C hysteresis.

**Fan curve:** on the Auto fan speed, the fan goes from low to medium to high as the room gets further from the target. Each fan
coil has its own curve, drawn as a line graph on the hub. You drag, add and remove its dots, and the graph shows which speed applies where.

**Schedules:** four weekly schedules per fan coil. Each one sets the fan coil at a time of day on chosen days: off, or on with a mode, a target and a fan speed. A schedule can be copied to other fan coils.

**External temperature:** use any Home Assistant sensor as the room temperature through a blueprint. If the value stops arriving,
the hub goes back to the node's own sensor after 3 minutes.

**Home Assistant:** MQTT discovery creates a device per fan coil with mode, fan speed, target and signal strength, plus a dark mode
switch and the board's RGB LED as a light.

**Fail-safe:** a node that gets no command for 30 seconds switches all its outputs off and searches for the hub again.

**Display:** light and dark theme, brightness, automatic dimming and backlight off, and a boot logo that follows the theme.

**Over the air:** the hub updates its own firmware over Wi-Fi, with a progress bar on the screen.

---

## Screenshots

| Home | Home, dark | Detail |
|---|---|---|
| ![Home](docs/images/home-light.png) | ![Home, dark](docs/images/home-dark.png) | ![Detail](docs/images/detail-light.png) |

| Fan coils | More | Fan curve |
|---|---|---|
| ![Fan coils](docs/images/fancoils-light.png) | ![More](docs/images/more-light.png) | ![Fan curve](docs/images/fancurve-light.png) |

*The screenshots come from a real hub, taken with `tools/cyd.py`.*

---

## How it works

```mermaid
flowchart TB
  S["Any Home Assistant temperature sensor"] -. blueprint .-> HA
  HA["Home Assistant and MQTT broker"] <-->|"MQTT over Wi-Fi"| HUB["Hub (CYD): touch UI, thermostat, schedules, NTP clock"]
  HUB <-->|"ESP-NOW, encrypted"| N1["Node 1"]
  HUB <-->|"ESP-NOW, encrypted"| N2["Node 2"]
  N1 -->|"relays (not wired yet)"| F1["Fan coil 1"]
  N2 -->|"relays (not wired yet)"| F2["Fan coil 2"]
```

The thermostat runs on the hub once a second for each fan coil. It compares the temperature in use with the target, applies the
hysteresis and the fan curve, and decides what the unit should do: idle, heat, cool or fan, at a given speed. That decision goes to
the node as a command.

The node sends its state every 10 seconds and the hub answers each report with a command. A new node is paired from the hub's
screen: the node broadcasts on every Wi-Fi channel, the hub finds it, and pressing Add sends a random 16-byte key. From then on
every frame is encrypted. Because the hub sits on the router's Wi-Fi channel, a node that loses it searches the channels until it
hears the hub again, so a router channel change heals itself within about a minute.

Home Assistant sees the hub through MQTT discovery. Commands from Home Assistant are queued and applied on the main loop, so the
screen and the radio are only ever touched from one place. The [protocol](docs/protocol.md) and [Home Assistant](docs/home-assistant.md)
guides have the details.

---

## Status

This is a working prototype, not a finished product.

- The hub firmware is complete and has run against a real Home Assistant with two Lolin32 Lite boards as nodes.
- The node firmware **does not read a real sensor and does not switch relays yet**. The temperature comes from a simulated room
  (`SIM_SENSOR 1`) and the outputs are only logged (`DRIVE_OUTPUTS 0`). Wiring a sensor and relays to a real fan coil is the main
  open job; see [docs/hardware.md](docs/hardware.md).
- It has been tested on one CYD board (ILI9341 panel, see the note on board variants in the hardware guide).

---

## Quick start

```
git clone https://github.com/anpapag1/fancoils-hub.git
cd fancoils-hub
cp platformio_local.ini.example platformio_local.ini    # then edit: OTA password and ESP-NOW key
pio run -e cyd -t upload                                # hub, over USB
pio run -d node -e lolin32_lite -t upload               # node
```

Then pair the node on the hub (Settings > Connections > Fan coils > Pair new fancoil) and enter the MQTT broker in Settings > Connections.
[docs/setup.md](docs/setup.md) has every step with the details.

---

## Documentation

| Guide | Contents |
|---|---|
| [docs/setup.md](docs/setup.md) | Build, flash and configure the hub and the nodes, pair them, connect Home Assistant |
| [docs/hardware.md](docs/hardware.md) | Parts, pin use, power, what a node expects from the fan coil, case |
| [docs/usage.md](docs/usage.md) | How the thermostat, fan curve, schedules and the other settings behave |
| [docs/home-assistant.md](docs/home-assistant.md) | Entities, MQTT topics, the external temperature blueprint |
| [docs/protocol.md](docs/protocol.md) | The ESP-NOW protocol between hub and nodes |
| [docs/development.md](docs/development.md) | Source layout, serial commands, tools, fonts, splash logo, OTA internals |
| [docs/troubleshooting.md](docs/troubleshooting.md) | Common problems and what to check |

---

## Repository layout

| Path | Contents |
|---|---|
| `src/` | Hub firmware (PlatformIO environment `cyd`) |
| `node/` | Node firmware (environments `lolin32_lite` and `esp32c3`) |
| `shared/fc_proto.h` | ESP-NOW message definitions, compiled into both firmwares |
| `homeassistant/` | Blueprint for the external temperature |
| `tools/` | Screenshot and touch injection over serial, live screen mirror, splash logo and palette generators |
| `cad/` | Wall case: Fusion scripts, STL files, renders |
| `docs/` | Guides |
| `probes/` | Hardware probe sketch used to check the CYD pins (display, touch, LED, light sensor) |

---

## Tech stack

| Library | Role |
|---|---|
| PlatformIO, `espressif32@6.9.0` | Build system, pinned to Arduino core 2.0.x |
| Arduino core for ESP32 | Framework for the hub and the nodes |
| LVGL 9.2.2 | UI toolkit on the hub |
| TFT_eSPI | Display driver for the ILI9341 panel |
| XPT2046_Touchscreen | Resistive touch controller |
| PubSubClient | MQTT client |
| ESP-NOW | Encrypted radio link between hub and nodes |
| ArduinoOTA | Over-the-air updates of the hub |
| Roboto, Material Icons Round | Fonts, baked into bitmap fonts with `lv_font_conv` |

---

## Architecture

The hub keeps its state in one model of fan coils and settings, saved to the ESP32's NVS flash, so pairings and settings survive
power cuts and firmware updates. The thermostat is plain logic with no hardware access: it reads the model and produces the
command for each node. The UI reads the same model and writes user changes back into it.

MQTT runs in its own task, so a missing or slow broker never stalls the screen. Commands that arrive from Home Assistant go into a
small queue and are applied from `loop()`, the same place the UI and the radio run. The flash has two 1.9 MB application slots for
over-the-air updates, and the NVS area keeps its address across them.

The node firmware is small on purpose. Everything that depends on the actual fan coil lives in `node_config.h` and one function,
`applyOutputs()`, so supporting a different unit (a two-pipe model, a single changeover valve, a 0 to 10 V fan) means changing the
outputs and nothing in the radio protocol.

---

## Future ideas

- **Real sensor and relays:** a temperature sensor driver (DS18B20 or SHT31) and the relay wiring on the node, with minimum on and
  off times if the fan coil needs them.
- **Node updates over the air:** the hub can update itself, the nodes cannot yet.
- **Wiring guide and print notes:** a diagram for the node and settings for the wall case.

---

## About

I built FanCoils Hub because the options I found either needed a cloud account or needed a whole smart home to stand on. This is a
small tool for one job: keep the fan coils at the right temperature and turn them off at night, whoever lives in the house. If it
saves you the morning walk around the house, it worked.

I built it together with Claude, and used it the way you would use a friend who happens to be good at firmware: to think out loud
with, and to write the boring parts.

## License

MIT, see [LICENSE](LICENSE). Fonts and libraries keep their own licenses, listed in [THIRD_PARTY.md](THIRD_PARTY.md).
