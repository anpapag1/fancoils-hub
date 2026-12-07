#include "model.h"
#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <string.h>

Fancoil fc[N_FC];
bool g_localAuto = true;
char g_broker[40] = "";  // "host:port" of the MQTT broker, typed on the hub (Settings > Home Assistant)
char g_mqttUser[32] = "";
char g_mqttPass[48] = "";
bool g_mqttDiscovery = true;

static Preferences mp;
static uint8_t dirty = 0;      // bit i: fancoil i waits to be written
static uint32_t dirtyAt = 0;
static uint32_t rev = 0;

static void key(char *k, char c, int i) { snprintf(k, 4, "%c%d", c, i); }

// The fan curve. Default: two points, off at 0.4 degrees from the setpoint and high at 2.7. The fan runs the speed of the row at or above
// the line, so it is off up to 0.4, then takes low, medium and high on the way up: low from 0.5, medium from 1.2 and high from 2.0.
static void curveDefault(Fancoil &f) {
  const float x[2] = {0.4f, 2.7f};
  const uint8_t l[2] = {0, 3};
  f.fanN = 2;
  for (int j = 0; j < FAN_PTS; j++) { f.fanX[j] = j < 2 ? x[j] : FAN_CURVE_MAX; f.fanL[j] = j < 2 ? l[j] : 3; }
}
static void curveFix(Fancoil &f) {  // whatever was stored has to follow the rules: 1..FAN_PTS points, in order, FAN_CURVE_GAP apart
  f.fanN = constrain(f.fanN, 1, FAN_PTS);
  for (int j = 0; j < f.fanN; j++) {
    if (f.fanL[j] > 3) f.fanL[j] = 3;
    float lo = j ? f.fanX[j - 1] + FAN_CURVE_GAP : 0.0f;
    float hi = FAN_CURVE_MAX - (f.fanN - 1 - j) * FAN_CURVE_GAP;
    f.fanX[j] = constrain(f.fanX[j], lo, hi);
  }
}
static const size_t CURVE_BLOB = 1 + FAN_PTS + 4 * FAN_PTS;  // count, speed lines, distances

static void load(int i) {
  Fancoil &f = fc[i];
  char k[4];
  key(k, 'n', i); String s = mp.getString(k, i == 0 ? "Living room" : "Bedroom");
  strlcpy(f.name, s.c_str(), sizeof f.name);
  key(k, 'p', i); f.paired = mp.getBool(k, false);
  key(k, 'm', i); if (mp.getBytes(k, f.mac, 6) != 6) memset(f.mac, 0, 6);
  key(k, 't', i); f.target = constrain(mp.getFloat(k, 21.0f), 10.0f, 30.0f);
  key(k, 'o', i); f.on = mp.getBool(k, false);
  key(k, 'd', i); f.mode = mp.getUChar(k, 0) & 3;
  key(k, 'f', i); f.fan = mp.getUChar(k, 0) & 3;
  curveDefault(f);
  key(k, 'B', i);
  uint8_t blob[CURVE_BLOB];
  if (mp.getBytes(k, blob, sizeof blob) == sizeof blob) {
    f.fanN = blob[0];
    for (int j = 0; j < FAN_PTS; j++) f.fanL[j] = blob[1 + j];
    memcpy(f.fanX, blob + 1 + FAN_PTS, 4 * FAN_PTS);
  } else {
    char kv[4], kw[4], kx[4], kq[4];
    key(kv, 'v', i); key(kw, 'w', i); key(kx, 'x', i); key(kq, 'q', i);
    if (mp.isKey(kv) && mp.isKey(kw) && mp.isKey(kx)) {  // the three-point curve of the earlier firmware
      f.fanN = 3;
      f.fanX[0] = mp.getFloat(kv, 0.5f);
      f.fanX[1] = mp.getFloat(kw, 1.5f);
      f.fanX[2] = mp.getFloat(kx, 2.5f);
      uint8_t b = mp.getUChar(kq, 0x39);
      for (int j = 0; j < 3; j++) f.fanL[j] = (b >> (2 * j)) & 3;
    }
  }
  curveFix(f);
  key(k, 'c', i); f.calOffset = constrain(mp.getFloat(k, 0.0f), -5.0f, 5.0f);
  key(k, 'k', i); f.hasKey = mp.getBytes(k, f.key, 16) == 16;
  if (!f.hasKey) memset(f.key, 0, 16);
  key(k, 'r', i); { uint8_t r = mp.getUChar(k, 0); f.relMirror = r & 1; f.relLock = r & 4; f.wide = r & 8; }
  key(k, 'M', i); f.mirrorOf = mp.getChar(k, -1);
  f.fake = false;
  key(k, 'u', i); f.extOn = mp.getBool(k, true);
  f.now = NAN;
  f.rssi = 0;
  f.lastSeen = 0;
  f.extT = NAN;
  f.extAt = 0;
}

static void save(int i) {
  Fancoil &f = fc[i];
  char k[4];
  if (f.fake) {  // a fake never reaches the flash, and what it replaced must not come back as a second copy of a real one after a swap
    uint8_t none[16] = {0};
    key(k, 'p', i); mp.putBool(k, false);
    key(k, 'm', i); mp.putBytes(k, none, 6);
    key(k, 'k', i); mp.putBytes(k, none, 16);
    return;
  }
  key(k, 'n', i); mp.putString(k, f.name);
  key(k, 'p', i); mp.putBool(k, f.paired);
  key(k, 'm', i); mp.putBytes(k, f.mac, 6);
  key(k, 't', i); mp.putFloat(k, f.target);
  key(k, 'o', i); mp.putBool(k, f.on);
  key(k, 'd', i); mp.putUChar(k, f.mode);
  key(k, 'f', i); mp.putUChar(k, f.fan);
  {
    uint8_t blob[CURVE_BLOB];
    blob[0] = f.fanN;
    for (int j = 0; j < FAN_PTS; j++) blob[1 + j] = f.fanL[j];
    memcpy(blob + 1 + FAN_PTS, f.fanX, 4 * FAN_PTS);
    key(k, 'B', i); mp.putBytes(k, blob, sizeof blob);
  }
  key(k, 'c', i); mp.putFloat(k, f.calOffset);
  key(k, 'k', i); mp.putBytes(k, f.key, 16);
  key(k, 'r', i); mp.putUChar(k, (f.relMirror ? 1 : 0) | (f.relLock ? 4 : 0) | (f.wide ? 8 : 0));
  key(k, 'M', i); mp.putChar(k, f.mirrorOf);
  key(k, 'u', i); mp.putBool(k, f.extOn);
}

void model_init() {
  mp.begin("model", false);
  for (int i = 0; i < N_FC; i++) load(i);
  for (int i = 0; i < N_FC; i++) {  // mirroring from the two-slot firmware had no target: it meant the other fancoil
    Fancoil &f = fc[i];
    if (f.mirrorOf < 0 || f.mirrorOf >= N_FC || f.mirrorOf == i) f.mirrorOf = -1;
    if (f.relMirror && f.mirrorOf < 0) f.mirrorOf = i == 0 ? 1 : 0;
    if (!f.paired || f.mirrorOf < 0 || !fc[f.mirrorOf].paired) { f.relMirror = false; f.mirrorOf = -1; }
  }
  g_localAuto = mp.getBool("auto", true);
  strlcpy(g_broker, mp.getString("broker", "").c_str(), sizeof g_broker);
  strlcpy(g_mqttUser, mp.getString("muser", "").c_str(), sizeof g_mqttUser);
  strlcpy(g_mqttPass, mp.getString("mpass", "").c_str(), sizeof g_mqttPass);
  g_mqttDiscovery = mp.getBool("mdisc", true);
}

void model_reset() { mp.clear(); }

void model_touch(int i) {
  if (i < 0 || i >= N_FC) return;
  dirty |= 1 << i;
  dirtyAt = millis();
  for (int j = 0; j < N_FC; j++) {  // a fancoil that mirrors this one follows every change
    if (j == i || !fc[j].relMirror || fc[j].mirrorOf != i || !fc[j].paired || !fc[i].paired) continue;
    Fancoil &a = fc[i], &b = fc[j];
    if (b.on != a.on || b.mode != a.mode || b.fan != a.fan || b.target != a.target) {
      b.on = a.on; b.mode = a.mode; b.fan = a.fan; b.target = a.target;
      dirty |= 1 << j;
      rev++;
    }
  }
}

void fc_mirror_now(int i) {  // take over the settings of the fancoil this one mirrors
  int j = fc[i].mirrorOf;
  if (j < 0 || j >= N_FC || j == i || !fc[j].paired) return;
  fc[i].on = fc[j].on; fc[i].mode = fc[j].mode; fc[i].fan = fc[j].fan; fc[i].target = fc[j].target;
  dirty |= 1 << i;
  dirtyAt = millis();
  rev++;
}

void fc_mirror_cycle(int i) {
  Fancoil &f = fc[i];
  int from = f.relMirror ? f.mirrorOf : -1;
  for (int j = from + 1; j < N_FC; j++) {
    if (j == i || !fc[j].paired) continue;
    f.relMirror = true;
    f.mirrorOf = j;
    fc_mirror_now(i);
    return;
  }
  f.relMirror = false;  // past the last one: back to off
  f.mirrorOf = -1;
}

static bool extFresh(int i) {
  const Fancoil &f = fc[i];
  return f.extOn && f.extAt && !isnan(f.extT) && millis() - f.extAt < FC_EXT_MS;
}
int fc_temp_src(int i) { return extFresh(i) ? TS_EXT : isnan(fc[i].now) ? TS_NONE : TS_NODE; }
float fc_temp(int i) {
  if (extFresh(i)) return fc[i].extT;  // the calibration offset is for the node's sensor only
  return isnan(fc[i].now) ? NAN : fc[i].now + fc[i].calOffset;
}
bool fc_ext_lost(int i) { return fc[i].extOn && fc[i].extAt && !extFresh(i); }
void fc_ext_set(int i, float t) {
  if (i < 0 || i >= N_FC || !fc[i].paired || isnan(t)) return;
  fc[i].extT = t;
  fc[i].extAt = millis();
  if (!fc[i].extAt) fc[i].extAt = 1;
  rev++;
}

void model_tick() {
  static int lastSrc[N_FC] = {-1, -1, -1, -1, -1, -1};
  static bool lastLost[N_FC];
  for (int i = 0; i < N_FC; i++) {  // the source can change by itself (Home Assistant went quiet): tell the screen
    int s = fc_temp_src(i);
    bool l = fc_ext_lost(i);
    if (s != lastSrc[i] || l != lastLost[i]) { lastSrc[i] = s; lastLost[i] = l; rev++; }
  }
  if (dirty && millis() - dirtyAt > 2000) {  // stepping the target must not write flash on every tap
    for (int i = 0; i < N_FC; i++) if (dirty & (1 << i)) save(i);
    dirty = 0;
  }
}

void model_save_settings() {
  mp.putBool("auto", g_localAuto);
  mp.putString("broker", g_broker);
  mp.putString("muser", g_mqttUser);
  mp.putString("mpass", g_mqttPass);
  mp.putBool("mdisc", g_mqttDiscovery);
}

uint32_t model_rev() { return rev; }
void model_bump() { rev++; }

int fc_link(int i) {
  const Fancoil &f = fc[i];
  if (!f.paired) return FC_UNPAIRED;
  if (!f.lastSeen || millis() - f.lastSeen > FC_OFFLINE_MS) return FC_OFFLINE;
  return FC_ONLINE;
}

void fc_node_id(int i, char *out, size_t n) {
  snprintf(out, n, "fancoil-%02X%02X", fc[i].mac[4], fc[i].mac[5]);
}

void fc_seen_text(int i, char *out, size_t n) {
  if (!fc[i].lastSeen) { snprintf(out, n, "no data yet"); return; }
  uint32_t s = (millis() - fc[i].lastSeen) / 1000;
  if (s < 60) snprintf(out, n, "seen %u s ago", (unsigned)s);
  else if (s < 3600) snprintf(out, n, "seen %u min ago", (unsigned)(s / 60));
  else snprintf(out, n, "seen %u h ago", (unsigned)(s / 3600));
}

int fc_free_slot() {
  for (int i = 0; i < N_FC; i++) if (!fc[i].paired) return i;
  return -1;
}

int fc_paired_count() {
  int n = 0;
  for (int i = 0; i < N_FC; i++) n += fc[i].paired;
  return n;
}

void fc_pair(int i, const uint8_t mac[6]) {
  Fancoil &f = fc[i];
  f.paired = true;
  memcpy(f.mac, mac, 6);
  f.now = NAN;
  f.rssi = 0;
  f.lastSeen = 0;
  f.extT = NAN;
  f.extAt = 0;
  save(i);
  rev++;
}

void fc_swap(int a, int b) {
  if (a < 0 || b < 0 || a >= N_FC || b >= N_FC || a == b) return;
  Fancoil t = fc[a];
  fc[a] = fc[b];
  fc[b] = t;
  for (int j = 0; j < N_FC; j++) {  // a mirror points at a slot: follow the move
    if (fc[j].mirrorOf == a) fc[j].mirrorOf = b;
    else if (fc[j].mirrorOf == b) fc[j].mirrorOf = a;
    if (fc[j].mirrorOf == j) { fc[j].mirrorOf = -1; fc[j].relMirror = false; }
  }
  for (int j = 0; j < N_FC; j++) save(j);
  dirty = 0;
  rev++;
}

void fc_set_key(int i, const uint8_t key_[16]) {
  memcpy(fc[i].key, key_, 16);
  fc[i].hasKey = true;
  save(i);
}

void fc_unpair(int i) {
  Fancoil &f = fc[i];
  bool wasFake = f.fake;
  f.fake = false;
  f.wide = false;
  f.relMirror = false;
  f.mirrorOf = -1;
  for (int j = 0; j < N_FC; j++)  // nobody mirrors a fancoil that is gone
    if (j != i && fc[j].mirrorOf == i) { fc[j].mirrorOf = -1; fc[j].relMirror = false; if (!fc[j].fake) save(j); }
  f.paired = false;
  memset(f.mac, 0, 6);
  memset(f.key, 0, 16);
  f.hasKey = false;
  f.on = false;
  f.now = NAN;
  f.lastSeen = 0;
  f.extT = NAN;
  f.extAt = 0;
  if (!wasFake) save(i);
  rev++;
}

void fc_fake(int i, const char *name) {
  if (i < 0 || i >= N_FC || fc[i].paired) return;
  Fancoil &f = fc[i];
  curveDefault(f);
  f.paired = true;
  f.fake = true;
  const uint8_t mac[6] = {0x02, 0xFA, 0xCE, 0x00, 0x00, (uint8_t)(i + 1)};
  memcpy(f.mac, mac, 6);
  strlcpy(f.name, name, sizeof f.name);
  f.hasKey = false;
  f.on = false;
  f.mode = 0;
  f.fan = 0;
  f.target = 21.0f;
  f.now = NAN;
  f.rssi = 0;
  f.lastSeen = 0;
  f.extT = NAN;
  f.extAt = 0;
  rev++;
}

void fc_unfake_all() {
  for (int i = 0; i < N_FC; i++) if (fc[i].fake) fc_unpair(i);
}

void fc_report(int i, float now, int8_t rssi) {
  if (i < 0 || i >= N_FC || !fc[i].paired) return;
  fc[i].now = now;
  fc[i].rssi = rssi;
  fc[i].lastSeen = millis();
  if (!fc[i].lastSeen) fc[i].lastSeen = 1;  // 0 means "nothing yet"
  rev++;
}
