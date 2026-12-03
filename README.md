<p align="center">
  <img src="docs/images/banner.png" alt="FanCoils Hub: smart fan coils without needing a smart home" width="100%">
</p>

# FanCoils Hub

**Step right up, step right up! Come and see the smallest thermostat in the whole fairground!**

Here is the story, folks. One house, two fan coils, and one man with a daily routine: wake up, walk to the living room,
switch the fan coil on, walk to the bedroom, switch that one on. Tomorrow, do it all again. And at night? The bedroom fan coil
never turns itself off, and the man underneath it slowly becomes a very small sauna. The whole thing felt clumsy, and clumsy is
no way to run a house.

I already had Home Assistant. I already had a spare touch screen. What I wanted was something that would *stay*: a controller on
the wall that does its job for years.

And here is the part that matters. The house won't always be mine, and the next owners may never have heard of Home Assistant.
So the hub does its own thinking: thermostat, weekly schedules, Eco mode and an automatic fan speed, all on a 320x240 touch screen
with an ESP32 behind it. Each fan coil gets a small ESP32 node that reports the room temperature over encrypted ESP-NOW and takes
orders from the hub. Home Assistant is welcome as a guest, and every fan coil shows up in it as a proper climate device, but if it
ever leaves the building, the show goes on. Smart fan coils without needing a smart home.

Admission is free. No cloud, no app. Soldering iron: bring your own.

Fair warning from the ticket booth: the show is still in rehearsal. The hub is finished; the nodes still pretend to read a
temperature and don't click real relays yet (see [Status](#status)).

Built with a friend: I worked on this with Claude, and treated it less like a tool and more like a colleague at the next desk.

---

## In plain words

A wall controller for fan coil units. The hub is an ESP32-2432S028 ("Cheap Yellow Display", CYD): a 320x240 touch screen
with an ESP32 on the back. Each fan coil gets a small ESP32 node that reports the room temperature and switches the unit's
fan and valves. The hub runs the thermostat, the schedules and the touch UI. It talks to the nodes over encrypted ESP-NOW
and to Home Assistant over MQTT.

<p>
  <img src="docs/images/home-light.png" alt="Home screen, light theme" width="31%">
  <img src="docs/images/home-dark.png" alt="Home screen, dark theme" width="31%">
  <img src="docs/images/detail-light.png" alt="Detail screen" width="31%">
</p>

```mermaid
flowchart TB
  S["Any Home Assistant temperature sensor"] -. blueprint .-> HA
  HA["Home Assistant and MQTT broker"] <-->|"MQTT over Wi-Fi"| HUB["Hub (CYD): touch UI, thermostat, schedules, NTP clock"]
  HUB <-->|"ESP-NOW, encrypted"| N1["Node 1"]
  HUB <-->|"ESP-NOW, encrypted"| N2["Node 2"]
  N1 -->|"relays (not wired yet)"| F1["Fan coil 1"]
  N2 -->|"relays (not wired yet)"| F2["Fan coil 2"]
```

The hub has two fan coil slots (`N_FC` in `src/model.h`). The two-slot limit comes from the screen layout, not from the radio.

## Status

This is a working prototype, not a finished product.

- The hub firmware is complete and has run against a real Home Assistant with two Lolin32 Lite boards as nodes.
- The node firmware **does not read a real sensor and does not switch relays yet**. The temperature comes from a simulated
  room (`SIM_SENSOR 1`) and the outputs are only logged (`DRIVE_OUTPUTS 0`). Wiring a sensor and relays to a real fan coil
  is the main open job; see [docs/hardware.md](docs/hardware.md).
- It has been tested on one CYD board (ILI9341 panel, see the note on board variants in the hardware guide).

## What the hub does

- Thermostat per fan coil: heat, cool, fan only and auto, with 0.5 °C hysteresis and an automatic fan speed that follows the
  distance to the setpoint.
- Weekly schedules (four per fan coil) and an Eco mode that caps the heating setpoint and the fan speed.
- Room temperature from the node, or from any Home Assistant sensor you choose. If the Home Assistant value stops arriving,
  the hub falls back to the node's own sensor after 3 minutes.
- Home Assistant integration through MQTT discovery: a `climate` entity per fan coil, signal strength, a dark mode switch,
  and the board's RGB LED as a `light`.
- Fail-safe: a node that gets no command for 30 seconds switches all its outputs off and searches for the hub again.
- Light and dark theme, brightness control, automatic dimming and backlight off, a boot logo in the active theme.
- Over-the-air firmware updates for the hub.

## Screens

<p>
  <img src="docs/images/fancoils-light.png" alt="Fan coils list" width="31%">
  <img src="docs/images/more-light.png" alt="More options for a fan coil" width="31%">
  <img src="docs/images/settings-light.png" alt="Settings" width="31%">
</p>

Left to right: the paired fan coils (Settings > Fan coils), the per-fan-coil options (More), and Settings. In the More
screenshot, Schedule and Eco mode are greyed out because Local automations is switched off. The screenshots come from a real hub,
taken with `tools/cyd.py`.

## Documentation

| Guide | Contents |
|---|---|
| [docs/setup.md](docs/setup.md) | Build, flash and configure the hub and the nodes, pair them, connect Home Assistant |
| [docs/hardware.md](docs/hardware.md) | Parts, pin use, power, what a node expects from the fan coil, case |
| [docs/usage.md](docs/usage.md) | How the thermostat, schedules, Eco mode and the other settings behave |
| [docs/home-assistant.md](docs/home-assistant.md) | Entities, MQTT topics, the external temperature blueprint |
| [docs/protocol.md](docs/protocol.md) | The ESP-NOW protocol between hub and nodes |
| [docs/development.md](docs/development.md) | Source layout, serial commands, tools, fonts, splash logo, OTA internals |
| [docs/troubleshooting.md](docs/troubleshooting.md) | Common problems and what to check |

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

## Quick start

```
git clone https://github.com/anpapag1/fancoils-hub.git
cd fancoils-hub
cp platformio_local.ini.example platformio_local.ini    # then edit: OTA password and ESP-NOW key
pio run -e cyd -t upload                                # hub, over USB
pio run -d node -e lolin32_lite -t upload               # node
```

Then pair the node on the hub (Settings > Fan coils > Pair new fancoil) and enter the MQTT broker in
Settings > Home Assistant. [docs/setup.md](docs/setup.md) has every step with the details.

## License

MIT, see [LICENSE](LICENSE). Fonts and libraries keep their own licenses, listed in [THIRD_PARTY.md](THIRD_PARTY.md).
