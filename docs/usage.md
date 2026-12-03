# Using the hub

## Screens

<p>
  <img src="images/home-light.png" alt="Home" width="23%">
  <img src="images/detail-light.png" alt="Detail" width="23%">
  <img src="images/more-light.png" alt="More" width="23%">
  <img src="images/display-light.png" alt="Display" width="23%">
</p>

- **Home**: one card per fan coil with the name, the temperature, the target, a power button and a fan speed button. An
  unpaired slot shows an outline with a hint, a node that stopped answering shows "Offline".
- **Detail** (tap a card): temperature, target, mode (heat, cool, fan, auto), fan speed (auto, low, medium, high). Tap the name
  to rename the fan coil; the name is stored in the node.
- **More** (from the detail screen): Relations, Schedule, Eco mode, Calibrate.
- **Settings**: Fan coils, Home Assistant, Display, Time, Local automations.

## Thermostat

The thermostat runs on the hub, once per second, for each fan coil. Home Assistant can change the mode, the fan speed and the target,
but it does not run the control loop.

| Mode | Behaviour |
|---|---|
| Heat | Heating starts when the temperature is 0.5 °C or more below the target and stops when it reaches the target |
| Cool | Cooling starts 0.5 °C or more above the target and stops when it falls to the target |
| Fan | Fan only, at the chosen speed |
| Auto | Heats or cools, whichever the room needs, with the same thresholds |

With the fan speed set to auto, the fan runs on low when the temperature is less than 1 °C from the target, on medium
between 1 and 2 °C, and on high beyond 2 °C. A fixed speed overrides that.

The target range is 10 to 30 °C in 0.5 °C steps. The hysteresis is `THERMO_HYST` in `src/thermo.h`.

A fan coil whose node is offline is held off. With no temperature reading at all (a new node, or a sensor failure) the
status reads "No data" and the outputs stay off.

## Temperature source

By default the hub uses the node's sensor plus a calibration offset (More > Calibrate, ±5 °C). With **External temperature**
on (More > Relations), it uses the value Home Assistant sends instead. The value counts as fresh for 3 minutes; if nothing arrives
in that time, or the switch is off, the hub goes back to the node's sensor by itself. The detail screen shows which one is in use:
"HA 21.0°", "Node 21.0°" after a fallback, or "Now 21.0°" otherwise. The calibration offset applies to the node's sensor only.
See [home-assistant.md](home-assistant.md) for how to send the value.

## Local automations

Schedules and Eco mode are the hub's local automations. The switch under Settings > Local automations turns both on or off
at once. While it is off, both are greyed out on the More screen and do nothing; the thermostats keep working.

**Schedule.** Four entries per fan coil. Each has a time, a set of weekdays and an action: power on in heat mode, or power off. Schedules
run on the hub's clock, which it sets over NTP once it is on Wi-Fi (time zone under Settings > Time).

**Eco mode.** Per fan coil. While on, it caps the heating setpoint (default 18 °C) and the fan speed (default low). Cooling uses
the target as set.

## Relations

- **Mirror the other fan coil**: copies power, mode, target and fan speed from the other one, and keeps following it.
- **External temperature**: described above.
- **Lock when off**: ignores touches on that fan coil's card while it is off.

## Display

Theme (light or dark), brightness, dimming after inactivity (never, 30 s, 1 min or 5 min) and backlight off after inactivity
(never, 1, 5 or 15 min). The first touch after the backlight went off only wakes the screen. The boot logo follows the theme.

## Fail-safe

The node sends its state every 10 seconds and the hub answers each one with a command. A node that gets no command for 30 seconds
switches all outputs off and starts searching for the hub on every Wi-Fi channel. If the hub's router changes channel, the nodes
follow within about a minute. The hub marks a node offline after 35 seconds of silence.

## Without Home Assistant

The hub works on its own. Leave the MQTT broker empty: the thermostat, schedules, Eco mode and the nodes keep running, and only the
Home Assistant integration is missing. Without Wi-Fi the clock is not set, so schedules do not run.
