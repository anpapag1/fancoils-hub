# Fancoil node

Firmware for the unit that sits next to a fancoil: it reports temperature and relay states to the CYD over ESP-NOW and
switches the relays when the CYD tells it to. The protocol is in `../shared/fc_proto.h` (also compiled into the CYD).

Build / flash from the repo root: `pio run -d node -e esp32c3 -t upload` (ESP32-C3 Super Mini) or `-e lolin32_lite` (classic ESP32, pins in `node_config.h`), serial monitor 115200. Add `--upload-port COMx` if needed.

## Behaviour on the CYD: a normal node

The CYD cannot tell this firmware from a real unit. Until a real sensor is wired, `SIM_SENSOR 1` in `src/node_config.h`
gives it a simulated room (it reacts to the relays: heating with the fan raises the temperature, cooling lowers it,
otherwise it drifts towards the ambient value). `DRIVE_OUTPUTS 0` means the relay pins are not touched, the states are only
reported and logged.

The fancoil name is stored in the node. The CYD shows it, and renaming on the CYD (Detail > tap the name) writes it into the
node. A fresh node is called "Fancoil XXXX" (last bytes of its MAC).

Serial commands: `s` status, `n Living room` set the name (`n` shows it), `p` pairing mode, `u` forget the CYD,
`t 23.5` force the temperature (`t` releases it), `a 17` ambient temperature of the simulated room.
BOOT button: short press = pairing mode, hold 5 s = forget the CYD.

## What the node assumes about the fancoil (change in `node_config.h` / `applyOutputs()`)

- 5 outputs: fan low / medium / high (one at a time), heating valve, cooling valve.
- Temperature from one sensor, humidity optional (reported as "none" for now).
- With no command for 30 s all outputs go off (fail-safe) and the node starts searching for the CYD again.

For the real unit: set `SIM_SENSOR 0`, write `readSensor()`, set the pins, `DRIVE_OUTPUTS 1`. If the fancoil is wired
differently (e.g. one changeover valve, a 2-pipe unit, a 0-10 V fan), only `applyOutputs()` and the relay bits change; the
radio protocol stays as it is (action = idle/heat/cool/fan, fan = 0..3).

## How the link works

1. **Pairing.** A new node (or after BOOT press) hops over channels 1..13 sending HELLO. On the CYD open
   Settings > Connections > Fan coils > Pair new fancoil: it answers with PAIR_SEEN, the node stops hopping, the CYD shows
   "fancoil-XXXX found", Add sends a random 16-byte key (PAIR_ACCEPT, in clear; pair within a few metres).
   From then on every frame is encrypted (ESP-NOW CCMP with that key).
2. **Running.** The node sends STATE every 10 s (and on changes). The CYD answers every STATE with a CMD, and sends a new
   CMD at once when the thermostat output changes.
3. **Channel.** The CYD is a Wi-Fi station on the router, so its channel can change. A node that hears nothing for 30 s
   hops over the channels sending STATE; the CYD answers the one that reaches it and the node stays there.
4. **Remove.** Removing the fancoil on the CYD sends UNPAIR: the node forgets the key and goes back to pairing mode. If the
   node was off at that moment, hold BOOT for 5 s.

`FC_PMK` is the network key shared by all units: 16 characters, the same in the hub and in every node. It is set as `fc_pmk` in
`platformio_local.ini` in the repository root (see `../docs/setup.md`), not in the source.

## First test with real hardware (checklist)

1. Flash the node, open the serial monitor: expect `my MAC ...`, `pairing mode`.
2. CYD: Settings > Connections > Fan coils > Pair new fancoil. Expect "found" within a few seconds, then Add.
3. Node log: `paired, running on channel N` (N = the router channel shown on the CYD). The Home card shows the
   (simulated) temperature and signal strength.
4. Turn the fancoil on at 25 degC target: the node log shows `action=1` (heat) and the simulated temperature climbs.
5. Power-cycle the CYD: the node keeps its pairing and the card comes back online within about 10 s.
6. Change the router channel (or join another network): the node should search and reconnect within a minute.
7. Unplug the CYD: after 30 s the node logs fail-safe.
