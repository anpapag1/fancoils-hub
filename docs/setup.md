# Setup

This guide takes a fresh clone to a hub that is paired with a node and visible in Home Assistant.

## What you need

- A CYD board (ESP32-2432S028) and a USB cable. See [hardware.md](hardware.md) for the board variant this was tested on.
- One ESP32 board per fan coil for the node. The code is tested on the Lolin32 Lite; an ESP32-C3 build exists but has not
  been run on hardware.
- A 2.4 GHz Wi-Fi network. The ESP32 does not join 5 GHz networks.
- Home Assistant with an MQTT broker (for example the Mosquitto add-on) and the MQTT integration. Optional, the hub works without it.
- [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/) (or the VS Code extension).
  Python 3 is only needed for the tools in `tools/`.

## 1. Clone and set your secrets

```
git clone https://github.com/anpapag1/fancoils-hub.git
cd fancoils-hub
cp platformio_local.ini.example platformio_local.ini
```

Edit `platformio_local.ini`:

| Key | Meaning |
|---|---|
| `ota_password` | Password for over-the-air updates of the hub. Compiled into the hub and used by the `cyd_ota` upload. |
| `fc_pmk` | ESP-NOW network key, exactly 16 characters. The hub and every node must be built with the same value. |

`platformio_local.ini` is in `.gitignore`. If you skip this step the build uses the placeholders in `platformio.ini`
(`change-me`, `CHANGE-ME-16-CHR`), which everyone who reads this repository knows. Set your own values.

Changing `fc_pmk` later means re-flashing the hub and all nodes and pairing them again.

## 2. Flash the hub

Connect the CYD over USB and run:

```
pio run -e cyd -t upload
```

PlatformIO finds the port by itself. If it picks a Bluetooth port, name the right one: `pio run -e cyd -t upload --upload-port COM4`
(Windows) or `--upload-port /dev/ttyUSB0` (Linux).

The first build downloads the ESP32 platform (pinned to `espressif32@6.9.0`, Arduino core 2.0.x) and the libraries, and takes a few
minutes. TFT_eSPI 2.5.x does not build on Arduino core 3.x, which is why the platform version is pinned.

The firmware uses a custom partition table (`partitions_ota.csv`) with two 1.9 MB application slots for over-the-air
updates. The first flash over USB writes it; after that, settings and pairings survive updates.

## 3. Connect the hub to Wi-Fi and the broker

On the hub:

1. Settings > Connections > Wi-Fi. Pick your network and type the password. The hub reconnects by itself after a power cut.
2. Settings > Connections > MQTT broker. Enter `host:port`, for example `192.168.1.10:1883`.
3. MQTT user and MQTT password, if your broker needs a login. They are stored only in the hub's flash.
4. Leave **Discovery** on. It publishes the Home Assistant entities.

The subtitle of the Connections screen shows the state of the Home Assistant link: Connected, Connecting, Login refused, Broker unreachable,
No Wi-Fi or Not set up. Set the time zone under Settings > Time; schedules need a correct clock, which the hub gets over NTP.

## 4. Flash a node

```
pio run -d node -e lolin32_lite -t upload
```

Use `-e esp32c3` for an ESP32-C3 Super Mini. Open the serial monitor at 115200 baud and look for `my MAC ...` and `pairing mode`.

Every node needs the same `fc_pmk` as the hub. The node build reads it from the same `platformio_local.ini`.

A new node is named "Fancoil XXXX" after the last bytes of its MAC address. You can name it before pairing with the serial command
`n Living room`, or later on the hub by tapping the name on the detail screen.

## 5. Pair the node

1. On the hub, open Settings > Connections > Fan coils > Pair new fancoil. The button only appears while a slot is free; with all six slots used,
   remove one first (tap it in the list).
2. On the node, press the BOOT button briefly. A node with no saved pairing already starts in pairing mode; the pairing window
   lasts 2 minutes, and a short press of BOOT opens it again.
3. The hub shows "fancoil-XXXX found". Press Add.

The hub sends a random 16-byte key to the node and both sides encrypt everything from then on. Pair within a few metres of each
other: the key travels once in clear text (see [protocol.md](protocol.md)).

The node log should show `paired, running on channel N`, where N is the channel of your router. The card on the Home screen
shows the temperature and the signal strength.

To remove a fan coil, delete it on the hub. A node that is powered at that moment forgets the pairing. If it was off, hold its
BOOT button for 5 seconds.

## 6. Home Assistant

With Discovery on and the MQTT integration set up in Home Assistant, a "FanCoils Hub" device appears with one device per fan coil.
[home-assistant.md](home-assistant.md) lists the entities and explains how to feed the hub a room temperature from any
Home Assistant sensor with the blueprint in `homeassistant/`.

## 7. Updating the hub over the air

Once the hub is on Wi-Fi it listens as `fancoil-hub.local`:

```
pio run -e cyd_ota -t upload
```

The screen shows "Updating firmware..." with a progress bar, and the hub restarts. If `fancoil-hub.local` does not resolve on your
network, use the IP address: `pio run -e cyd_ota -t upload --upload-port 192.168.1.50`.

Over-the-air updates need a steady 5 V supply. A weak supply makes the transfer stall; if that happens, update over USB.
Changing the partition table always needs the cable. The nodes have no over-the-air update yet.

## 8. Power without the USB cable

The CYD can be powered from connector P5 (the 4-pin JST 1.25 mm socket, silkscreen VIN, TX, RX, GND) with 5 V. See
[hardware.md](hardware.md).

## Checking that it works

1. The node card on the Home screen shows a temperature within about 10 seconds of pairing.
2. Turn the fan coil on at a target above the room temperature in heat mode. The node log shows `action=1`.
3. In Home Assistant, the `climate` entity follows a change made on the hub and the other way round.
4. Pull the hub's power. After 30 seconds the node logs the fail-safe and switches its outputs off.
