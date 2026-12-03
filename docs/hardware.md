# Hardware

## Parts

| Part | Used for | Notes |
|---|---|---|
| ESP32-2432S028 ("CYD") | Hub | 2.8" 320x240 resistive touch screen, ESP32-WROOM-32, RGB LED, light sensor, microSD slot |
| ESP32 board, one per fan coil | Node | Tested: Lolin32 Lite. Also in the build: ESP32-C3 Super Mini (not run on hardware) |
| Relay module, 5 channels per node | Fan speeds, valves | Not wired in this prototype, see below |
| Temperature sensor per node | Room temperature | Not wired in this prototype, see below |
| 5 V power supply for the hub | Hub power | Steady supply recommended, see "Power" |

## Hub: the CYD

### Board variants

The firmware was written and tested on a CYD with an ILI9341 panel and a single USB connector. The build flags in `platformio.ini`
select TFT_eSPI's `ILI9341_2_DRIVER`, and `src/main.cpp` inverts the display (`tft.invertDisplay(true)`) because this panel
needs it for correct colours. Other revisions of this board use a different panel controller (an ST7789 panel is common on
boards with two USB connectors). On those, the screen stays white or shows wrong colours until you change the TFT_eSPI driver flag
and, possibly, the inversion. That has not been tried here.

Touch calibration constants (`TS_X_MIN`, `TS_X_MAX`, `TS_Y_MIN`, `TS_Y_MAX`) are at the top of `src/main.cpp`. They are tuned to one
panel; adjust them if touches land away from your finger.

### Pins used

| Function | GPIO | Notes |
|---|---|---|
| Display SPI (HSPI) | MISO 12, MOSI 13, SCLK 14, CS 15, DC 2 | RST is not connected (`TFT_RST=-1`) |
| Backlight | 21 | PWM, LEDC channel 0 |
| Touch (XPT2046, own SPI bus) | CLK 25, MOSI 32, MISO 39, CS 33, IRQ 36 | |
| RGB LED | R 4, G 16, B 17 | Active low |
| Light sensor (LDR) | 34 | Analog, 0 to 4095 |

The board's RGB LED is small and driven through series resistors, so it is dim even at full level. Use it as a status
indicator for someone standing next to the hub, not as a notification that has to be seen across a room.

### Power

The CYD runs from 5 V. Besides the USB socket, connector P5 (4-pin JST 1.25 mm, silkscreen VIN, TX, RX, GND) accepts 5 V on VIN
and ground on GND. Do not feed it more than 5 V.

Use a supply that holds 5 V under load. With a weak supply the Wi-Fi transmit bursts pull the rail down; over-the-air updates then
stall and the USB serial connection becomes unreliable.

## Node

### What the firmware assumes about the fan coil

Five outputs, as in a typical three-speed fan coil with two valves:

| Output | Meaning |
|---|---|
| `PIN_FAN_LOW`, `PIN_FAN_MED`, `PIN_FAN_HIGH` | Fan speed, one active at a time |
| `PIN_HEAT` | Heating valve, or heat mode of a heat pump |
| `PIN_COOL` | Cooling valve, or cool mode of a heat pump |

The default pins are in `node/src/node_config.h`:

| Output | Classic ESP32 (Lolin32 Lite) | ESP32-C3 |
|---|---|---|
| Fan low | 16 | 0 |
| Fan medium | 17 | 1 |
| Fan high | 18 | 3 |
| Heat | 19 | 4 |
| Cool | 23 | 5 |
| Button (BOOT) | 0 | 9 |
| LED | 22 | 8 |

Relays are active high (`RELAY_ACTIVE_LEVEL`). The node LED blinks with the fan speed: dark when stopped, slow on low, faster on
medium, fast on high.

### Turning the prototype into a real node

Two defines in `node_config.h` keep the node safe on a bench:

- `SIM_SENSOR 1` reports a simulated room. It heats up with the fan in heat mode, cools down in cool mode and drifts towards
  `SIM_AMBIENT` otherwise. The hub cannot tell it from a real sensor.
- `DRIVE_OUTPUTS 0` leaves the relay pins untouched. The relay states are still reported and logged.

For a real installation:

1. Set `SIM_SENSOR 0` and implement `readSensor()` in `node/src/main.cpp` for your sensor (a DS18B20 or an SHT31 are the obvious
   choices; neither driver is written yet). Return the temperature in °C.
2. Set the five pins to your wiring and `DRIVE_OUTPUTS 1`.
3. If your unit is wired differently (one changeover valve, a two-pipe unit, a 0 to 10 V fan), change only `applyOutputs()` and the
   relay bits. The radio protocol stays the same: the hub sends an action (idle, heat, cool, fan) and a fan level (0 to 3).
4. Check minimum on and off times of the fan coil. The firmware does not enforce any.

Mains-voltage relays and fan coil wiring are a job for someone qualified to do it. Test the node with the outputs unconnected
first and read the relay states in the serial log.

## Case

`cad/` holds a wall case for the CYD, designed in Fusion with parametric scripts: a tub, a bezel and two button sliders.
The ready-to-print files are in `cad/export/` (`tub.stl`, `bezel.stl`, `slider_a.stl`, `slider_b.stl`) and renders are in `cad/shots/`.
The scripts in `cad/case/` need Fusion and a local MCP bridge on port 27182 (see `cad/fusion_mcp.py`); you only need them to change
the design. Print settings and the order of assembly are not documented yet.
