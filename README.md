# FanCoils Hub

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
flowchart LR
  S["Any Home Assistant<br/>temperature sensor"] -. blueprint .-> HA
  HA["Home Assistant<br/>and MQTT broker"] <-->|"MQTT over Wi-Fi"| HUB["Hub (CYD)<br/>touch UI, thermostat,<br/>schedules, NTP clock"]
  HUB <-->|"ESP-NOW, encrypted"| N1["Node 1"]
  HUB <-->|"ESP-NOW, encrypted"| N2["Node 2"]
  N1 -->|"fan speeds, valves<br/>(relays not wired yet)"| F1["Fan coil 1"]
  N2 -->|"fan speeds, valves<br/>(relays not wired yet)"| F2["Fan coil 2"]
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
