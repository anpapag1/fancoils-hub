// ESP-NOW protocol between the CYD hub and the fancoil nodes. Shared by both firmwares (src/ and node/src/).
//
// Pairing (node in pairing mode, CYD on the "Pair new fancoil" screen):
//   node  --HELLO(pairing)-->  broadcast, hopping over channels 1..13
//   CYD   --PAIR_SEEN------->  node, unicast: "I am here, channel N, stay" (node stops hopping)
//   user presses Add on the CYD
//   CYD   --PAIR_ACCEPT----->  node, unicast: 16-byte link key + channel (sent in clear: pair within a few metres)
//   from here on every frame between the two is encrypted with that key (ESP-NOW LMK)
//
// Normal operation:
//   node  --STATE-->  CYD every STATE_PERIOD_MS and on every change (temperature, relay states, ...)
//   CYD   --CMD---->  node as the answer to each STATE, and at once when the thermostat output changes
//   node with no CMD for CMD_TIMEOUT_MS switches everything off (fail-safe) and searches for the CYD again
//
// The CYD sits on the router's Wi-Fi channel, which can change. A node that stops hearing the CYD hops over the
// channels sending STATE frames; the CYD answers the one that reaches it, and the node stays on that channel.
#pragma once
#include <stdint.h>

#define FC_PROTO_VER 1
#define FC_MAGIC0 'F'
#define FC_MAGIC1 'C'

// Shared network key (PMK): exactly 16 characters, equal on the hub and on every node. It comes from the build flags
// (platformio_local.ini, see docs/setup.md), so it never ends up in the repository.
#ifndef FC_PMK
#error "FC_PMK is not defined: set fc_pmk in platformio_local.ini"
#endif
static_assert(sizeof(FC_PMK) == 17, "FC_PMK must be exactly 16 characters");

#define STATE_PERIOD_MS 10000UL   // node heartbeat
#define CMD_TIMEOUT_MS 30000UL    // node: no command for this long (3 missed heartbeats) = fail-safe: all outputs off, LED dark
#define LOST_AFTER_MS 30000UL     // node: nothing heard from the CYD for this long = start searching channels
#define PAIR_WINDOW_MS 120000UL   // node stays in pairing mode this long

enum FcMsgType : uint8_t {
  MSG_HELLO = 1,        // node -> broadcast (pairing mode)
  MSG_PAIR_SEEN = 2,    // CYD -> node
  MSG_PAIR_ACCEPT = 3,  // CYD -> node
  MSG_STATE = 4,        // node -> CYD
  MSG_CMD = 5,          // CYD -> node
  MSG_UNPAIR = 6,       // CYD -> node: forget the CYD, go back to pairing mode
  MSG_SET_NAME = 7,     // CYD -> node: the name of the fancoil (the node stores it and reports it)
};

// What the fancoil should be doing (same numbers as FcAction in thermo.h)
enum FcActionCode : uint8_t { ACTION_IDLE = 0, ACTION_HEAT = 1, ACTION_COOL = 2, ACTION_FAN = 3 };

// Relay bits reported in STATE.relays
#define RELAY_FAN_LOW (1 << 0)
#define RELAY_FAN_MED (1 << 1)
#define RELAY_FAN_HIGH (1 << 2)
#define RELAY_HEAT (1 << 3)
#define RELAY_COOL (1 << 4)

// STATE.flags
#define STATE_F_RESERVED0 (1 << 0)  // unused
#define STATE_F_SENSOR_OK (1 << 1)  // temperature is a real reading
#define STATE_F_FAILSAFE (1 << 2)   // outputs forced off because commands stopped arriving
#define STATE_F_PAIRING (1 << 3)

#define TEMP_NONE ((int16_t)-32768)
#define FC_NAME_BYTES 20  // fancoil name, NUL terminated

#pragma pack(push, 1)
struct FcHdr {
  uint8_t magic0, magic1, ver, type;
};
struct MsgHello {
  FcHdr h;
  uint16_t fw;
  uint8_t flags;
  char name[FC_NAME_BYTES];
};
struct MsgPairSeen {
  FcHdr h;
  uint8_t channel;
};
struct MsgPairAccept {
  FcHdr h;
  uint8_t key[16];
  uint8_t channel;
};
struct MsgState {
  FcHdr h;
  uint16_t fw;
  int16_t tempX100;     // 0.01 degC, TEMP_NONE = no reading
  uint16_t humX10;      // 0.1 %RH, 0xFFFF = none
  uint8_t action;       // what the node is doing now (FcActionCode)
  uint8_t fan;          // 0 stopped, 1 low, 2 med, 3 high
  uint8_t relays;       // RELAY_* bits
  uint8_t flags;        // STATE_F_*
  uint32_t uptimeS;
  char name[FC_NAME_BYTES];  // the name stored in the node
};
struct MsgCmd {
  FcHdr h;
  uint8_t action;
  uint8_t fan;
  uint8_t seq;
  uint8_t channel;  // the CYD's real Wi-Fi channel: a node that found it on a neighbouring channel moves over
};
struct MsgUnpair {
  FcHdr h;
};
struct MsgSetName {
  FcHdr h;
  char name[FC_NAME_BYTES];
};
#pragma pack(pop)

static_assert(sizeof(MsgHello) == 27, "MsgHello size");
static_assert(sizeof(MsgPairSeen) == 5, "MsgPairSeen size");
static_assert(sizeof(MsgPairAccept) == 21, "MsgPairAccept size");
static_assert(sizeof(MsgState) == 38, "MsgState size");
static_assert(sizeof(MsgSetName) == 24, "MsgSetName size");
static_assert(sizeof(MsgCmd) == 8, "MsgCmd size");

static inline void fcHdrInit(FcHdr &h, uint8_t type) {
  h.magic0 = FC_MAGIC0;
  h.magic1 = FC_MAGIC1;
  h.ver = FC_PROTO_VER;
  h.type = type;
}
static inline bool fcHdrOk(const uint8_t *d, int len, uint8_t type, int minLen) {
  return len >= minLen && d[0] == FC_MAGIC0 && d[1] == FC_MAGIC1 && d[2] == FC_PROTO_VER && d[3] == type;
}
