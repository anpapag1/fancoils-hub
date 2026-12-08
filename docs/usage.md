# Using the hub

## Screens

<p>
  <img src="images/home-light.png" alt="Home" width="23%">
  <img src="images/detail-light.png" alt="Detail" width="23%">
  <img src="images/more-light.png" alt="More" width="23%">
  <img src="images/display-light.png" alt="Display" width="23%">
</p>

- **Home**: one card per fan coil with the name, the temperature, the target, a power button and a fan speed button. A node that
  stopped answering shows "Offline"; its card can still be swiped past, it just does not open. With three or more fan coils
  Home becomes pages: swipe sideways, the dots under the cards show where you are (see [Several fan coils](#several-fan-coils)).
- **Detail** (tap a card): temperature, target, mode (heat, cool, fan, auto), fan speed (auto, low, medium, high). Tap the name
  to rename the fan coil; the name is stored in the node.
- **More** (from the detail screen): Relations, Schedule, Fan curve, Calibrate.
- **Settings**: Connections (Fan coils, Wi-Fi and the MQTT link to Home Assistant), Display, Time, Local automations.

## Several fan coils

The hub holds up to six fan coils. How Home lays them out:

- **One fan coil**: its card fills the screen.
- **Two**: the cards sit side by side.
- **Three or more**: the cards are grouped in pages, two cards per page by default. Swipe left and right; the dots under the cards
  show the page. A single page shows no dots.

Settings > Connections > Fan coils lists them. Tap a row to remove that fan coil (the node goes back to pairing mode and the ones
after it move up). The button at the top right switches the list to reorder mode:

- **Drag the handle** (the two bars on the right of a row) up or down to change the order. The number in front of the name is the
  position on Home.
- **Auto / Wide** (the pill next to the handle): Auto lets two cards share a page, Wide gives that card a whole page with the
  controls laid out in a row.

The Pair new fancoil button hides while all six slots are in use. Remove one to pair another.

## Thermostat

The thermostat runs on the hub, once per second, for each fan coil. Home Assistant can change the mode, the fan speed and the target,
but it does not run the control loop.

| Mode | Behaviour |
|---|---|
| Heat | Heating starts when the temperature is 0.5 °C or more below the target and stops when it reaches the target |
| Cool | Cooling starts 0.5 °C or more above the target and stops when it falls to the target |
| Fan | Fan only, at the chosen speed |
| Auto | Heats or cools, whichever the room needs, with the same thresholds |

With the fan speed set to auto, the fan follows the fan curve (below). A fixed speed (low, medium or high) overrides it.

The target range is 10 to 30 °C in 0.5 °C steps. The hysteresis is `THERMO_HYST` in `src/thermo.h`.

A fan coil whose node is offline is held off. With no temperature reading at all (a new node, or a sensor failure) the
status reads "No data" and the outputs stay off.

## Fan curve

<p>
  <img src="images/fancurve-light.png" alt="Fan curve" width="31%">
</p>

The fan curve decides the fan speed while the fan is on Auto. It is a line graph, one per fan coil. The horizontal axis is the
distance from the target (heating: target minus room temperature; cooling: room temperature minus target), from 0 to 6 °C. The
vertical axis has four rows: Off, Low, Med and High.

Open More > Fan curve. The line runs through the dots; it is flat before the first dot and after the last one. A new fan coil has two
dots: Off at 0.4 °C and High at 2.7 °C, a straight rise between them.

- **Move a dot.** Drag it. Sideways sets the distance from the target at which the dot sits: dots snap to 0.1 °C, stay at least 0.5 °C
  apart and keep their order. Up or down puts it on the nearest of the four rows, so you can put two dots on the same row, make the
  line jump from Low to High, or drop it to Off.
- **Add a dot.** Tap an empty spot on the graph. The dot appears there, on the nearest row. A curve holds up to 6 dots, and a tap too
  close to an existing dot does nothing.
- **Remove a dot.** Press it and hold it still for about a second. A curve keeps at least one dot.

**Speed zones.** The fan has only Off and three speeds, and it runs the speed of the row at or above the line. The moment the line leaves
a row, the fan takes the next row up; going down, it keeps a row until the line touches the next one below. So on a rise from Off to High
the fan runs Off until the first dot, then Low until the line touches the Low row, Med until it touches the Med row, and High after that.
The graph tints each zone behind the line, darker for a faster fan, so the edges of the tint show where the speed changes. The default
curve keeps the fan off up to 0.4 °C from the target, on Low up to about 1.1 °C, on Med up to about 1.9 °C and on High beyond that.
Heating and cooling still start once the room is 0.5 °C from the target, and a dot on Off means the fan stays stopped at that distance
while the valve can be open.

In Fan mode with the speed on Auto the distance is zero, and the fan always runs, on at least low. The curve is saved in the hub and
survives updates. It decides in steps, with no smoothing: a room that sits right on a switch point can make the speed change back and
forth.

## Temperature source

By default the hub uses the node's sensor plus a calibration offset (More > Calibrate, ±5 °C). With **External temperature**
on (More > Relations), it uses the value Home Assistant sends instead. The value counts as fresh for 3 minutes; if nothing arrives
in that time, or the switch is off, the hub goes back to the node's sensor by itself. The detail screen shows which one is in use:
"HA 21.0°", "Node 21.0°" after a fallback, or "Now 21.0°" otherwise. The calibration offset applies to the node's sensor only.
See [home-assistant.md](home-assistant.md) for how to send the value.

## Local automations

Schedules are the hub's local automation. The switch under Settings > Local automations turns them on or off. While it is off, the
Schedule tile on the More screen is greyed out and no schedule runs; the thermostats and the fan curve keep working.

**Schedule.** Four entries per fan coil, listed by time of day. The subtitle shows when the next one runs ("next Tue 06:30"). The **+**
in the header adds one; tapping an entry edits it, and its switch turns just that entry on or off.

An entry has a time (hours and minutes in steps of 15, set with the two rollers), a set of weekdays and an action. Tap the action card to
set it on the normal Fancoil screen: power (Off, or On), mode, target and fan speed. Those changes belong to the schedule; the fan coil
itself does not move. When the entry runs it sets exactly those values, or only turns the fan coil off for Off. Save needs at least one
weekday, and a fan coil cannot have the same entry twice (same time, days and action): the button says "Pick a day" or "Already exists".

The copy button in the header of the editor opens **Copy to**, a list of the other fan coils. Tap one to give it the schedule on screen.
A row is greyed out if that fan coil already has the same entry or its four slots are used. Delete (also in the header) asks first.

Schedules run on the hub's clock, which it sets over NTP once it is on Wi-Fi (time zone under Settings > Time). If the hub is off or
has no clock at the moment an entry is due, that run is skipped; nothing is caught up later. Schedules saved by earlier versions keep
their time and days: Heat becomes On with the fan coil's target and fan speed at the time of the update.

## Relations

- **Mirror the other fan coil**: copies power, mode, target and fan speed from the other one, and keeps following it.
- **External temperature**: described above.

## Display

Theme (light or dark), brightness, dimming after inactivity (never, 30 s, 1 min or 5 min) and backlight off after inactivity
(never, 1, 5 or 15 min). Whenever the backlight goes off the display returns to Home, so it wakes up there. The first touch after
the backlight went off only wakes the screen. The **BOOT** button on the back of the
board turns the screen off at once and back on with the next press; a touch wakes it too, and the timers start over. The boot logo
follows the theme.

## Fail-safe

The node sends its state every 10 seconds and the hub answers each one with a command. A node that gets no command for 30 seconds
switches all outputs off and starts searching for the hub on every Wi-Fi channel. If the hub's router changes channel, the nodes
follow within about a minute. The hub marks a node offline after 35 seconds of silence.

## Without Home Assistant

The hub works on its own. Leave the MQTT broker empty: the thermostat, fan curve, schedules and the nodes keep running, and only the
Home Assistant integration is missing. Without Wi-Fi the clock is not set, so schedules do not run.
