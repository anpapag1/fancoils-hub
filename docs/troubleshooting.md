# Troubleshooting

## Build

**`FC_PMK is not defined` or `OTA_PASSWORD is defined in platformio.ini`.** The build flags did not reach the compiler. Check that
`platformio_local.ini` is in the repository root and has a `[secrets]` section; `pio project config` prints the values PlatformIO uses.

**The TFT_eSPI build fails on a newer Arduino core.** The project pins `espressif32@6.9.0` (Arduino core 2.0.x). Do not update the
platform without testing TFT_eSPI 2.5.x on it.

**PlatformIO chooses the wrong serial port.** It may pick a Bluetooth port on Windows. Pass the port: `--upload-port COM4`.

## Screen

**White screen or wrong colours.** Your CYD probably has a different panel controller; see the note on board variants in
[hardware.md](hardware.md).

**Touch lands off target.** Adjust `TS_X_MIN`, `TS_X_MAX`, `TS_Y_MIN`, `TS_Y_MAX` at the top of `src/main.cpp`.

**Snow or noise on the screen at power-up.** The firmware keeps the backlight off until the boot logo is drawn. If you see noise with a
modified build, check that `TFT_BL` and `TFT_BACKLIGHT_ON` are not in the build flags (TFT_eSPI would switch the light on early).

## Pairing

**The hub never shows "found".**
- The node must be in pairing mode: its log says `pairing mode`. Press BOOT briefly to open the 2-minute window again.
- Keep the two boards within a few metres. Pairing uses broadcast frames on all channels, and weak signal loses them.
- Both firmwares must be built with the same `FC_PMK` and the same `FC_PROTO_VER`.

**A node that kept an old pairing does not offer pairing.** After the hub was wiped (`Z`, or the fan coil was deleted while the node
was off), the node still thinks it is paired and searches for the hub instead of pairing. Hold BOOT for 5 seconds to forget the
pairing, or send `u` over serial.

**The node paired under the wrong slot or name.** Delete the fan coil on the hub, name the node (`n Bedroom` over serial, or tap the name
on the detail screen after pairing) and pair again.

**A board does not behave like a node.** Check what is flashed. A node prints `fancoil node fw 1.0` at boot; a hub flashed by
mistake does not. Reflash with `pio run -d node -e lolin32_lite -t upload`, preferably after `pio run -d node -t erase`.

## Wi-Fi and MQTT

**The hub does not join Wi-Fi.** Only 2.4 GHz networks work. A wrong password shows "Could not connect" for a few seconds and the hub
returns to the saved network.

**Home Assistant shows no entities.** Check the status line on Settings > Home Assistant. "Login refused" means a wrong MQTT user or
password; "Broker unreachable" means the address or port is wrong, or the broker blocks the hub. Make sure Discovery is on and that
the MQTT integration in Home Assistant uses the default discovery prefix `homeassistant`.

**Entities are unavailable.** The hub publishes `fancoil/<hub>/status` as `offline` as its last will when it drops off. A node's
entities are also unavailable while that node is offline.

**A removed entity keeps coming back.** Retained discovery messages stay on the broker. Delete the entity in Home Assistant, then clear
the retained topic `homeassistant/<component>/<id>/config` with an empty retained message.

## Updates

**An over-the-air update stalls at a few percent or fails.** Use a steady 5 V supply; see the power section in
[hardware.md](hardware.md). If `fancoil-hub.local` does not resolve, upload by IP address. USB always works as a fallback.

**The hub lost its settings after a flash.** A full flash erase (`pio run -t erase`) wipes the settings area. Normal USB uploads and
over-the-air updates keep pairings, Wi-Fi and MQTT settings, because `nvs` sits at the same address in `partitions_ota.csv`.

## LED

**The RGB LED is dim.** That is the board's hardware. At full brightness the firmware holds the pin at a steady low level, which is
the most the board can give. See [hardware.md](hardware.md).
