# Home Assistant

The hub talks to Home Assistant through an MQTT broker and announces its entities with
[MQTT discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery) on the default `homeassistant/` prefix.
Home Assistant needs the MQTT integration; the hub connects to the same broker.

Set the broker, user and password on the hub (Settings > Home Assistant), see [setup.md](setup.md). Credentials stay in the
hub's flash and are not part of the firmware.

## Entities

### Device "FanCoils Hub"

| Entity | Type | Meaning |
|---|---|---|
| Local automations | `switch` | Schedules on or off (same as Settings > Local automations) |
| Dark mode | `switch` | ON = dark theme, OFF = light theme. Follows the setting on the hub in both directions. Category: configuration |
| LED | `light` | The board's RGB LED: on or off, brightness and RGB colour |

The LED is off after every boot and its state is not saved, so it can only be on while something in Home Assistant switched it on.
If you turn Discovery off on the hub, the entity disappears from Home Assistant and the LED goes dark. The LED is dim by design
of the board; see [hardware.md](hardware.md).

### One device per fan coil

Each paired node appears as a device named after the fan coil, connected through the hub.

| Entity | Type | Meaning |
|---|---|---|
| (the device itself) | `climate` | Modes off, heat, cool, fan only, auto; fan modes auto, low, medium, high; target 10 to 30 °C in 0.5 °C steps; current temperature; action (heating, cooling, fan, idle, off) |
| Signal | `sensor` | ESP-NOW signal strength in dBm. Diagnostic |
| Use external temperature | `switch` | Use the temperature Home Assistant sends. Category: configuration |
| External temperature | `number` | The temperature sent by Home Assistant, °C. Shows unknown while it is not in use. Category: configuration |
| Fan speed | `sensor` | The speed the fan coil is running now: `off`, `low`, `medium` or `high`. It shows the real speed also when the fan is on Auto, where the climate entity only says "auto". `off` also while the fan coil is switched off or the room needs nothing |
| Temperature source | `sensor` | "Home Assistant", "Node", "Node (fallback)" or "None". Diagnostic |

Entities become unavailable when the hub is offline or when that node is offline. If you rename a fan coil on the hub, the
device name in Home Assistant follows; the entity IDs stay what Home Assistant assigned when it first saw the device.

## Sending a room temperature from any sensor

The blueprint `homeassistant/fancoil_external_temperature.yaml` copies the value of a temperature sensor into a fan coil's
"External temperature" entity, on every change and again every minute.

Import it in Home Assistant: Settings > Automations & Scenes > Blueprints > Import Blueprint, and paste

```
https://raw.githubusercontent.com/anpapag1/fancoils-hub/main/homeassistant/fancoil_external_temperature.yaml
```

Or copy the file into `config/blueprints/automation/fancoils/` and reload.

Then create one automation per fan coil from the blueprint: pick the temperature sensor and that fan coil's "External temperature"
entity. Finally, switch on "Use external temperature" for the fan coil, either in Home Assistant or on the hub under More >
Relations.

The sensor must report °C. If the sensor stops (unavailable, or Home Assistant is down), the hub falls back to the node's own
sensor after 3 minutes, and the Temperature source entity reads "Node (fallback)".

## Topics

For people who want to use the data without discovery. Everything is retained unless noted.

`<hub>` is the last three bytes of the hub's MAC address in lowercase hex, for example `d78f14`. `<uid>` is `fc_` plus the node's MAC
address in lowercase hex without separators.

| Topic | Direction | Payload |
|---|---|---|
| `fancoil/<hub>/status` | hub to broker | `online`, or `offline` (last will) |
| `fancoil/<hub>/auto` | state | `ON` or `OFF` |
| `fancoil/<hub>/auto/set` | command | `ON` or `OFF` |
| `fancoil/<hub>/dark` | state | `ON` (dark) or `OFF` |
| `fancoil/<hub>/dark/set` | command | `ON` or `OFF` |
| `fancoil/<hub>/led` | state | `ON` or `OFF` |
| `fancoil/<hub>/led/bri` | state | 0 to 255 |
| `fancoil/<hub>/led/rgb` | state | `r,g,b`, each 0 to 255 |
| `fancoil/<hub>/led/set`, `.../led/bri/set`, `.../led/rgb/set` | command | same formats |
| `fancoil/<hub>/<uid>/mode` | state | `off`, `heat`, `cool`, `fan_only`, `auto` |
| `fancoil/<hub>/<uid>/fan_mode` | state | `auto`, `low`, `medium`, `high` |
| `fancoil/<hub>/<uid>/target` | state | °C, one decimal |
| `fancoil/<hub>/<uid>/current` | state | °C, one decimal |
| `fancoil/<hub>/<uid>/action` | state | `off`, `idle`, `heating`, `cooling`, `fan` |
| `fancoil/<hub>/<uid>/rssi` | state | dBm |
| `fancoil/<hub>/<uid>/online` | state | `online` or `offline` |
| `fancoil/<hub>/<uid>/ext` | state | external temperature in use, or `None` |
| `fancoil/<hub>/<uid>/ext_on` | state | `ON` or `OFF` |
| `fancoil/<hub>/<uid>/src` | state | temperature source text |
| `fancoil/<hub>/<uid>/speed` | state | `off`, `low`, `medium` or `high`: the speed the fan runs now |
| `fancoil/<hub>/<uid>/{mode,fan_mode,target,ext_on}/set` | command | same formats as the state topics |
| `fancoil/<hub>/<uid>/ext/set` | command | temperature in °C |

Discovery configs go to `homeassistant/<component>/<object id>/config`. The hub republishes them when Home Assistant announces
`online` on `homeassistant/status`, after every reconnect and every 10 minutes. The last external temperature is read back from the
broker for 2.5 seconds after the hub connects, so a hub reboot does not lose it.
