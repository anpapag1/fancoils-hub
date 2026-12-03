// ESP-NOW hub: pairing, receiving node reports into the model, sending thermostat commands to the nodes.
// Protocol: shared/fc_proto.h
#pragma once
#include <stdint.h>

struct NodeInfo {  // what the last STATE frame of a node said (besides the temperature, which goes to the model)
  uint16_t fw;
  uint8_t relays, flags, action, fan;
  uint16_t humX10;  // 0xFFFF = none
  uint32_t uptimeS;
};

void espnow_init();                     // after model_init(): starts ESP-NOW and registers the paired nodes
void espnow_tick();                     // call from loop()

// pairing (the "Pair new fancoil" screens)
void espnow_pair_start();               // listen for nodes in pairing mode
void espnow_pair_stop();
bool espnow_pair_found(uint8_t mac[6], int8_t *rssi, uint16_t *fw, uint8_t *flags);  // strongest/most recent candidate
const char *espnow_pair_name();         // the name stored in that candidate node
bool espnow_pair_accept(int slot);      // pairs the candidate into this fancoil slot; false if it vanished

void espnow_unpair(int slot);           // tells the node to forget us and drops the link (call before fc_unpair)
const NodeInfo *espnow_info(int slot);
void espnow_set_name(int slot, const char *name);  // writes the fancoil name into the node
void espnow_swap_slots();               // the two fancoils changed places (call after fc_swap())

// dev helpers (serial)
void espnow_set_log(bool on);
void espnow_inject(const uint8_t mac[6], const uint8_t *data, int len, int8_t rssi);  // pretend a frame arrived
