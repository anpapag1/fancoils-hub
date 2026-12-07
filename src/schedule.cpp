#include "schedule.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "clock.h"

Sched sched[N_FC][N_SCHED];
static Preferences sp;

void sched_init() {
  sp.begin("sched", false);
  memset(sched, 0, sizeof sched);
  for (int i = 0; i < N_FC; i++) {
    char k[4];
    snprintf(k, sizeof k, "s%d", i);
    if (sp.isKey(k) && sp.getBytesLength(k) == sizeof sched[i]) sp.getBytes(k, sched[i], sizeof sched[i]);
  }
}

void sched_save(int i) {
  char k[4];
  snprintf(k, sizeof k, "s%d", i);
  sp.putBytes(k, sched[i], sizeof sched[i]);
}

void sched_reset() {
  memset(sched, 0, sizeof sched);
  sp.clear();
}

void sched_swap(int a, int b) {
  for (int k = 0; k < N_SCHED; k++) { Sched t = sched[a][k]; sched[a][k] = sched[b][k]; sched[b][k] = t; }
  sched_save(a);
  sched_save(b);
}

void sched_tick() {
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  struct tm t;
  if (!clock_now(&t)) return;
  static int lastKey = -1;  // day * 1440 + minute: every schedule fires once per minute
  int key = t.tm_yday * 1440 + t.tm_hour * 60 + t.tm_min;
  if (key == lastKey) return;
  lastKey = key;
  if (!g_localAuto) return;  // "Local automations" off: schedules do not run (the thermostats are not affected)
  int day = (t.tm_wday + 6) % 7;  // tm: Sunday = 0; ours: Monday = 0
  for (int i = 0; i < N_FC; i++) {
    if (!fc[i].paired) continue;
    for (int k = 0; k < N_SCHED; k++) {
      const Sched &s = sched[i][k];
      if (!s.used || !s.on || s.h != t.tm_hour || s.m != t.tm_min || !(s.days & (1 << day))) continue;
      if (s.heat) { fc[i].on = true; fc[i].mode = 0; } else fc[i].on = false;
      model_touch(i);  // saves, and the mirror partner follows
      model_bump();    // tells the UI
    }
  }
}
