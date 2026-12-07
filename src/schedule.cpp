#include "schedule.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>
#include "clock.h"

Sched sched[N_FC][N_SCHED];
static Preferences sp;

static const char *MODE_TXT[4] = {"Heat", "Cool", "Fan", "Auto"};
static const char *FAN_TXT[4] = {"Auto", "Low", "Med", "High"};
static const char *DAY_TXT[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

struct OldSched {  // layout before the action got a mode, a target and a fan speed
  uint8_t h, m, days;
  bool heat, on, used;
};

void sched_init() {
  sp.begin("sched", false);
  memset(sched, 0, sizeof sched);
  for (int i = 0; i < N_FC; i++) {
    char k[4];
    snprintf(k, sizeof k, "s%d", i);
    size_t len = sp.isKey(k) ? sp.getBytesLength(k) : 0;
    if (len == sizeof sched[i]) {
      sp.getBytes(k, sched[i], sizeof sched[i]);
    } else if (len == N_SCHED * sizeof(OldSched)) {  // convert: on keeps the fancoil's own target and fan speed from now
      OldSched o[N_SCHED];
      sp.getBytes(k, o, sizeof o);
      for (int j = 0; j < N_SCHED; j++) {
        if (!o[j].used) continue;
        sched[i][j] = {o[j].h, o[j].m, o[j].days, o[j].heat, 0, (uint8_t)(fc[i].fan & 3), (uint8_t)constrain((int)(fc[i].target * 2.0f + 0.5f), 20, 60), o[j].on, true};
      }
      sched_save(i);
    }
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

bool sched_same(const Sched &a, const Sched &b) {
  if (a.h != b.h || a.m != b.m || a.days != b.days || a.pwr != b.pwr) return false;
  return !a.pwr || (a.mode == b.mode && a.fan == b.fan && a.t2 == b.t2);
}

bool sched_has(int i, const Sched &s, int skip) {
  for (int k = 0; k < N_SCHED; k++)
    if (k != skip && sched[i][k].used && sched_same(sched[i][k], s)) return true;
  return false;
}

int sched_free(int i) {
  for (int k = 0; k < N_SCHED; k++) if (!sched[i][k].used) return k;
  return -1;
}

int sched_count(int i) {
  int n = 0;
  for (int k = 0; k < N_SCHED; k++) n += sched[i][k].used;
  return n;
}

void sched_action_text(const Sched &s, char *out, size_t n) {
  if (!s.pwr) snprintf(out, n, "Off");
  else snprintf(out, n, "%s %.1f° · %s", MODE_TXT[s.mode & 3], s.t2 / 2.0f, FAN_TXT[s.fan & 3]);
}

bool sched_next(int i, char *out, size_t n) {
  struct tm t;
  if (!g_localAuto || !clock_now(&t)) return false;
  int nowMin = t.tm_hour * 60 + t.tm_min;
  int today = (t.tm_wday + 6) % 7;  // Monday = 0
  for (int d = 0; d < 8; d++) {     // today again after a week: the same weekday at an earlier time
    int day = (today + d) % 7;
    int best = -1;
    for (int k = 0; k < N_SCHED; k++) {
      const Sched &s = sched[i][k];
      if (!s.used || !s.on || !(s.days & (1 << day))) continue;
      int at = s.h * 60 + s.m;
      if (d == 0 && at <= nowMin) continue;
      if (d == 7 && at > nowMin) continue;
      if (best < 0 || at < best) best = at;
    }
    if (best < 0) continue;
    if (d == 0) snprintf(out, n, "Today %02d:%02d", best / 60, best % 60);
    else if (d == 1) snprintf(out, n, "Tomorrow %02d:%02d", best / 60, best % 60);
    else snprintf(out, n, "%s %02d:%02d", DAY_TXT[day], best / 60, best % 60);
    return true;
  }
  return false;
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
      if (s.pwr) { fc[i].on = true; fc[i].mode = s.mode & 3; fc[i].fan = s.fan & 3; fc[i].target = s.t2 / 2.0f; }
      else fc[i].on = false;
      model_touch(i);  // saves, and the mirror partner follows
      model_bump();    // tells the UI
    }
  }
}
