// Thermostat: turns mode / target / measured temperature / fan curve into what each fancoil should be doing.
// Pure logic, no hardware: the ESP-NOW layer will send fc_out[] to the nodes.
#pragma once
#include <stdint.h>
#include "model.h"

enum FcAction { ACT_IDLE = 0, ACT_HEAT, ACT_COOL, ACT_FAN };

struct FcOut {
  uint8_t action;  // FcAction
  uint8_t fan;     // 0 stopped, 1 low, 2 med, 3 high
};

extern FcOut fc_out[];

#define THERMO_HYST 0.5f  // degrees: heating starts this far below the setpoint, cooling this far above it

int thermo_curve_speed(const Fancoil &f, float err);  // the speed (0 off .. 3 high) that the fan curve gives this far from the setpoint
void thermo_swap(int a, int b);                              // the two fancoils changed places
void thermo_tick();                              // call about once a second
uint32_t thermo_rev();                           // grows when any output changes
const char *thermo_status(int i);                // "Heating", "Cooling", "Fan", "Idle", "Off", "Offline", "No data"
