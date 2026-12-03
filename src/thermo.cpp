#include "thermo.h"
#include <Arduino.h>
#include <math.h>
#include "model.h"

FcOut fc_out[N_FC];
static uint8_t dir[N_FC];  // hysteresis memory: ACT_HEAT / ACT_COOL while a run is in progress, else ACT_IDLE
static const char *status[N_FC];
static uint32_t rev = 0;

uint32_t thermo_rev() { return rev; }
const char *thermo_status(int i) { return status[i] ? status[i] : "Off"; }

// Eco is one of the local automations: it only counts while "Local automations" is on.
static bool ecoActive(const Fancoil &f) { return g_localAuto && f.ecoOn; }
// Eco caps the heating setpoint. Cooling uses the target as set.
static float heatSetpoint(const Fancoil &f) { return ecoActive(f) ? fminf(f.target, f.ecoTarget) : f.target; }

float thermo_setpoint(int i) { return heatSetpoint(fc[i]); }

static uint8_t pickFan(const Fancoil &f, float err) {
  uint8_t s = f.fan;
  if (s == 0) s = err < 1.0f ? 1 : err < 2.0f ? 2 : 3;  // auto: the further from the setpoint, the faster
  if (ecoActive(f) && f.ecoFan > 0 && s > f.ecoFan) s = f.ecoFan;
  return s;
}

static void evaluate(int i) {
  const Fancoil &f = fc[i];
  FcOut o = {ACT_IDLE, 0};
  const char *st = "Off";

  int link = fc_link(i);
  if (link != FC_ONLINE) {
    dir[i] = ACT_IDLE;
    st = link == FC_OFFLINE ? "Offline" : "Off";
  } else if (!f.on) {
    dir[i] = ACT_IDLE;
  } else {
    float t = fc_temp(i);
    if (isnan(t)) {
      dir[i] = ACT_IDLE;
      st = "No data";
    } else {
      float sp = f.target, hsp = heatSetpoint(f);
      uint8_t d = dir[i];
      switch (f.mode) {
        case 0:  // heat
          if (d == ACT_HEAT) { if (t >= hsp) d = ACT_IDLE; } else if (t <= hsp - THERMO_HYST) d = ACT_HEAT; else d = ACT_IDLE;
          break;
        case 1:  // cool
          if (d == ACT_COOL) { if (t <= sp) d = ACT_IDLE; } else if (t >= sp + THERMO_HYST) d = ACT_COOL; else d = ACT_IDLE;
          break;
        case 3:  // auto: heat or cool, whichever the room needs
          if (d == ACT_HEAT) { if (t >= hsp) d = ACT_IDLE; }
          else if (d == ACT_COOL) { if (t <= sp) d = ACT_IDLE; }
          else if (t <= hsp - THERMO_HYST) d = ACT_HEAT;
          else if (t >= sp + THERMO_HYST) d = ACT_COOL;
          break;
        default:  // fan only
          d = ACT_IDLE;
          break;
      }
      dir[i] = d;
      if (f.mode == 2) { o.action = ACT_FAN; o.fan = pickFan(f, 0); st = "Fan"; }
      else if (d == ACT_HEAT) { o.action = ACT_HEAT; o.fan = pickFan(f, hsp - t); st = "Heating"; }
      else if (d == ACT_COOL) { o.action = ACT_COOL; o.fan = pickFan(f, t - sp); st = "Cooling"; }
      else st = "Idle";
    }
  }

  if (o.action != fc_out[i].action || o.fan != fc_out[i].fan || st != status[i]) {
    fc_out[i] = o;
    status[i] = st;
    rev++;
  }
}

void thermo_swap() {
  uint8_t d = dir[0]; dir[0] = dir[1]; dir[1] = d;
  const char *s = status[0]; status[0] = status[1]; status[1] = s;
  FcOut o = fc_out[0]; fc_out[0] = fc_out[1]; fc_out[1] = o;
  rev++;
}

void thermo_tick() {
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  for (int i = 0; i < N_FC; i++) evaluate(i);
}
