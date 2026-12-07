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

// Fan speed on Auto follows the fan curve of the fancoil: a line through its points (distance from the setpoint, speed line), flat
// before the first and after the last. The fan has off and three speeds, and the speed changes where the line touches a speed row:
// going up the fan keeps the row below until the line reaches the next one, going down it keeps the row above until the line touches
// the next one below.
static float curveLevel(const Fancoil &f, float err) {  // 0 = off .. 3 = high, interpolated along the line
  if (err <= f.fanX[0]) return f.fanL[0];
  for (int i = 0; i + 1 < f.fanN; i++)
    if (err <= f.fanX[i + 1]) return f.fanL[i] + (f.fanL[i + 1] - f.fanL[i]) * (err - f.fanX[i]) / (f.fanX[i + 1] - f.fanX[i]);
  return f.fanL[f.fanN - 1];
}
int thermo_curve_speed(const Fancoil &f, float err) {
  bool falling = false;
  for (int i = 0; i + 1 < f.fanN; i++)
    if (err > f.fanX[i] && err <= f.fanX[i + 1]) { falling = f.fanL[i + 1] < f.fanL[i]; break; }  // the part of the line that err is on
  float v = curveLevel(f, err);
  int s = falling ? (int)ceilf(v - 0.001f) : (int)floorf(v + 0.001f);
  return s < 0 ? 0 : s > 3 ? 3 : s;  // 0 = the fan is off (the heating or cooling valve can still be open)
}
static uint8_t pickFan(const Fancoil &f, float err) {
  if (f.fan != 0) return f.fan;  // a fixed speed was chosen
  return thermo_curve_speed(f, err);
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
      float sp = f.target, hsp = f.target;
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
      if (f.mode == 2) { o.action = ACT_FAN; o.fan = pickFan(f, 0); if (o.fan == 0) o.fan = 1; st = "Fan"; }  // fan only mode always runs the fan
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
