// Weekly schedules, per fancoil. A schedule sets a fancoil at a time of day on chosen days: off, or on with a mode, a target and a fan speed.
// They only run while "Local automations" is on and the clock is set.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "model.h"

#define N_SCHED 4

struct Sched {
  uint8_t h, m;
  uint8_t days;  // bit0 = Monday ... bit6 = Sunday
  bool pwr;      // true: power on with mode / fan / target below; false: power off (those three are ignored)
  uint8_t mode;  // 0 heat, 1 cool, 2 fan, 3 auto (same as Fancoil::mode)
  uint8_t fan;   // 0 auto, 1 low, 2 med, 3 high
  uint8_t t2;    // target in half degrees (44 = 22.0)
  bool on;       // enabled
  bool used;
};

extern Sched sched[N_FC][N_SCHED];

void sched_init();                 // load from NVS (older layouts are converted)
void sched_save(int fcIdx);        // write one fancoil's list
void sched_reset();  // dev: forget every schedule (also from NVS)
void sched_swap(int a, int b);                 // the two fancoils changed places
void sched_tick();                 // call about once a second

bool sched_same(const Sched &a, const Sched &b);          // same time, days and action (the enabled switch does not count)
bool sched_has(int fcIdx, const Sched &s, int skip = -1);  // fancoil already has an entry like s (apart from slot skip)
int sched_free(int fcIdx);                                // first free slot or -1
int sched_count(int fcIdx);
void sched_action_text(const Sched &s, char *out, size_t n);  // "Off" or "Heat 22.5° · Low"
bool sched_next(int fcIdx, char *out, size_t n);          // "Today 18:00", "Tomorrow 06:30", "Tue 06:30"; false when nothing is due or the clock is not set
