# ESP-NOW protocol

The hub and the nodes exchange fixed-size binary frames over ESP-NOW. The definitions are in `shared/fc_proto.h`, which both
firmwares include. This page explains the rules; the header is the reference for the exact layout.

## Frame header

Every frame starts with four bytes: `'F'`, `'C'`, the protocol version (`FC_PROTO_VER`, currently 1) and the message type.
A receiver drops a frame whose magic bytes, version or type do not match, or that is shorter than the structure for that type.
All structures are packed and little-endian.

## Messages

| Type | Name | Direction | Size | Content |
|---|---|---|---|---|
| 1 | HELLO | node to broadcast | 27 | Firmware version, flags, name. Sent while pairing, hopping over channels 1 to 13 |
| 2 | PAIR_SEEN | hub to node | 5 | "I am here" and the hub's channel. The node stops hopping |
| 3 | PAIR_ACCEPT | hub to node | 21 | 16-byte link key and channel |
| 4 | STATE | node to hub | 38 | Firmware, temperature (0.01 °C, `TEMP_NONE` = no reading), humidity (0.1 %, 0xFFFF = none), action, fan level, relay bits, flags, uptime, name |
| 5 | CMD | hub to node | 8 | Action (idle, heat, cool, fan), fan level 0 to 3, sequence number, the hub's real channel |
| 6 | UNPAIR | hub to node | 4 | The node forgets the hub and returns to pairing mode |
| 7 | SET_NAME | hub to node | 24 | The fan coil name, which the node stores |

Relay bits in `STATE.relays`: fan low (bit 0), fan medium (1), fan high (2), heat (3), cool (4).
`STATE.flags`: sensor reading is real (bit 1), fail-safe active (bit 2), node is in pairing mode (bit 3).

## Pairing

```mermaid
sequenceDiagram
  participant N as Node (pairing mode)
  participant H as Hub (Pair new fancoil screen)
  actor U as User
  loop channels 1 to 13
    N->>H: HELLO (broadcast)
  end
  H->>N: PAIR_SEEN (the hub's channel)
  Note over N: stops hopping
  H-->>U: "fancoil-XXXX found"
  U->>H: presses Add
  H->>N: PAIR_ACCEPT (16-byte link key, in clear)
  Note over H,N: every later frame is encrypted with that key
  loop every 10 s
    N->>H: STATE
    H->>N: CMD
  end
```

1. The node, in pairing mode, sends HELLO as a broadcast on every channel from 1 to 13 in turn.
2. The hub, on its Pair new fancoil screen, answers a HELLO with PAIR_SEEN, naming its own channel. The node stays on that channel
   and the hub shows "fancoil-XXXX found".
3. The user presses Add. The hub sends PAIR_ACCEPT with a random 16-byte key.
4. Both sides register each other as an encrypted ESP-NOW peer using that key as the local master key (LMK). Every later frame is encrypted.

The pairing window on the node (`PAIR_WINDOW_MS`) is 2 minutes.

**Security note.** PAIR_ACCEPT is sent unencrypted, so someone in radio range who captures the pairing exchange can read the link
key. Pair with the units close together. The protocol has no authentication beyond the shared keys (the network key `FC_PMK` set
in `platformio_local.ini`, and the link key from pairing); treat it as protection against casual snooping and accidental
interference, not as a hardened design.

## Normal operation

- The node sends STATE every 10 seconds (`STATE_PERIOD_MS`) and immediately when something changes.
- The hub answers each STATE with a CMD, and sends a new CMD at once when the thermostat output changes.
- A node with no CMD for 30 seconds (`CMD_TIMEOUT_MS`) switches everything off, raises the fail-safe flag and goes on sending STATE.
- A node that hears nothing from the hub for 30 seconds (`LOST_AFTER_MS`) searches the channels, sending STATE on each. The hub
  answers the one that reaches it, and the CMD carries the hub's real channel so a node that found it on a neighbouring channel
  moves over.

The hub is a Wi-Fi station on the router, so its channel is the router's channel and can change. This is the reason for the channel
search. The hub marks a node offline after 35 seconds without a frame (`FC_OFFLINE_MS`).

## Changing the protocol

Increase `FC_PROTO_VER` when a structure changes in a way an old firmware cannot read, and flash the hub and every node. The
`static_assert` lines after the structures fail the build when a size changes by accident.
