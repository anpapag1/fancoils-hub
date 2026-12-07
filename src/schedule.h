// Weekly schedules, per fancoil. A schedule turns the fancoil on in heat mode, or off, at a time of day on chosen days.
// They only run while "Local automations" is on and the clock is set.
#pragma once
#include <stdint.h>
#include "model.h"

#define N_SCHED 4

struct Sched {
  uint8_t h, m;
  uint8_t days;  // bit0 = Monday ... bit6 = Sunday
  bool heat;     // true: power on in heat mode; false: power off
  bool on;       // enabled
  bool used;
};

extern Sched sched[N_FC][N_SCHED];

void sched_init();                 // load from NVS
void sched_save(int fcIdx);        // write one fancoil's list
void sched_reset();  // dev: forget every schedule (also from NVS)
void sched_swap(int a, int b);                 // the two fancoils changed places
void sched_tick();                 // call about once a second
