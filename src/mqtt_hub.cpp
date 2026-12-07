#include "mqtt_hub.h"
#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <math.h>
#include <string.h>
#include "model.h"
#include "thermo.h"
#include "ui.h"
#include "hw.h"

static WiFiClient net;
static PubSubClient mq(net);
static volatile int g_state = MQTT_UNSET;
static volatile bool cfgDirty = true;
static char hub[8];       // "d78f14"
static char base[24];     // "fancoil/d78f14"

static const char *MODE_STR[4] = {"heat", "cool", "fan_only", "auto"};
static const char *FAN_STR[4] = {"auto", "low", "medium", "high"};

// ---------------------------------------------------------------- commands from HA (callback task -> loop)
struct Cmd { char uid[16]; char what[12]; char val[16]; };
static Cmd cq[6];
static volatile uint8_t cqHead = 0, cqTail = 0;
static portMUX_TYPE cqMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool restoring = false;  // just (re)connected: our own retained external temperatures are read back once
static volatile bool resendAll = false;  // HA restarted ("online" on homeassistant/status): publish discovery again

static void onMessage(char *topic, byte *payload, unsigned int len) {
  char val[16];
  unsigned n = len < sizeof val - 1 ? len : sizeof val - 1;
  memcpy(val, payload, n);
  val[n] = 0;
  if (!strcmp(topic, "homeassistant/status")) { if (!strcmp(val, "online")) resendAll = true; return; }
  // <base>/<uid>/<what>/set   or   <base>/auto/set
  size_t bl = strlen(base);
  if (strncmp(topic, base, bl) || topic[bl] != '/') return;
  const char *rest = topic + bl + 1;
  Cmd c;
  memset(&c, 0, sizeof c);
  strlcpy(c.val, val, sizeof c.val);
  if (!strcmp(rest, "auto/set") || !strcmp(rest, "dark/set") || !strcmp(rest, "led/set") || !strcmp(rest, "led/bri/set") || !strcmp(rest, "led/rgb/set")) {
    strlcpy(c.uid, "hub", sizeof c.uid);
    strlcpy(c.what, rest[0] == 'a' ? "auto" : rest[0] == 'd' ? "dark" : rest[4] == 'b' ? "led_bri" : rest[4] == 'r' ? "led_rgb" : "led", sizeof c.what);
  } else {
    const char *s1 = strchr(rest, '/');
    if (!s1) return;
    size_t ul = s1 - rest;
    if (ul >= sizeof c.uid) return;
    memcpy(c.uid, rest, ul);
    const char *s2 = strchr(s1 + 1, '/');
    if (!s2) {  // <base>/<uid>/ext: our own retained value, so a reboot does not lose the external temperature for a minute
      if (!restoring || strcmp(s1 + 1, "ext")) return;
      strlcpy(c.what, "ext", sizeof c.what);
    } else {
      if (strcmp(s2, "/set")) return;
      size_t wl = s2 - (s1 + 1);
      if (wl >= sizeof c.what) return;
      memcpy(c.what, s1 + 1, wl);
    }
  }
  portENTER_CRITICAL(&cqMux);
  uint8_t next = (cqHead + 1) % 6;
  if (next != cqTail) { cq[cqHead] = c; cqHead = next; }
  portEXIT_CRITICAL(&cqMux);
}

static void uidOf(int i, char *out, size_t n) {
  snprintf(out, n, "fc_%02x%02x%02x%02x%02x%02x", fc[i].mac[0], fc[i].mac[1], fc[i].mac[2], fc[i].mac[3], fc[i].mac[4], fc[i].mac[5]);
}
static int slotOfUid(const char *uid) {
  for (int i = 0; i < N_FC; i++) {
    if (!fc[i].paired) continue;
    char u[16];
    uidOf(i, u, sizeof u);
    if (!strcmp(u, uid)) return i;
  }
  return -1;
}

static volatile uint32_t republishToken = 0;  // bumped when something was changed by a command, so the task publishes at once

// The board LED belongs to Home Assistant: off at every boot, and off whenever discovery is off (nothing could switch it).
static volatile bool ledOn = false;
static volatile int ledBri = 255;
static volatile int ledRgb[3] = {255, 255, 255};
static void ledApply() {
  for (int k = 0; k < 3; k++) hw_led(k, ledOn ? (uint8_t)(ledRgb[k] * ledBri / 255) : 0);
}

void mqtt_tick() {
  if (!g_mqttDiscovery && ledOn) { ledOn = false; ledApply(); }
  for (;;) {
    Cmd c;
    portENTER_CRITICAL(&cqMux);
    bool have = cqTail != cqHead;
    if (have) { c = cq[cqTail]; cqTail = (cqTail + 1) % 6; }
    portEXIT_CRITICAL(&cqMux);
    if (!have) break;
    if (!strcmp(c.uid, "hub")) {
      if (!strcmp(c.what, "dark")) {  // the screen theme: ON = dark
        bool light = strcmp(c.val, "ON") != 0;
        if (light != ui_is_light()) ui_set_theme(light);
      } else if (!strncmp(c.what, "led", 3)) {
        if (!strcmp(c.what, "led")) ledOn = !strcmp(c.val, "ON");
        else if (!strcmp(c.what, "led_bri")) ledBri = constrain(atoi(c.val), 0, 255);
        else {  // "r,g,b"
          int r, g, b;
          if (sscanf(c.val, "%d,%d,%d", &r, &g, &b) == 3) { ledRgb[0] = constrain(r, 0, 255); ledRgb[1] = constrain(g, 0, 255); ledRgb[2] = constrain(b, 0, 255); }
        }
        ledApply();
        republishToken++;
      } else {
        g_localAuto = !strcmp(c.val, "ON");
        model_save_settings();
        model_bump();
      }
      continue;
    }
    int i = slotOfUid(c.uid);
    if (i < 0) continue;
    if (!strcmp(c.what, "mode")) {
      if (!strcmp(c.val, "off")) fc[i].on = false;
      else for (int m = 0; m < 4; m++) if (!strcmp(c.val, MODE_STR[m])) { fc[i].on = true; fc[i].mode = m; }
    } else if (!strcmp(c.what, "target")) {
      float t = atof(c.val);
      if (t >= 5 && t <= 35) fc[i].target = constrain(roundf(t * 2) / 2, 10.0f, 30.0f);
    } else if (!strcmp(c.what, "fan_mode")) {
      for (int f = 0; f < 4; f++) if (!strcmp(c.val, FAN_STR[f])) fc[i].fan = f;
    } else if (!strcmp(c.what, "ext")) {  // a temperature from Home Assistant (blueprint): replaces the node's sensor while it keeps coming
      char *end;
      float t = strtof(c.val, &end);
      if (end != c.val && t > -30 && t < 70) fc_ext_set(i, t);
      continue;
    } else if (!strcmp(c.what, "ext_on")) {
      fc[i].extOn = !strcmp(c.val, "ON");
    } else {
      continue;
    }
    model_touch(i);
    model_bump();
    republishToken++;
  }
}

// ---------------------------------------------------------------- publishing (task)
struct Pub {  // what Home Assistant has been told about one fancoil
  bool used;
  char uid[16];
  char name[FC_NAME_LEN];
  bool discovered;
  char mode[10], fan[8], action[10];
  float target, current;
  int rssi;
  int online;
  bool extras;  // the Thermostat / external temperature entities are announced
  int extOn;
  char ext[8], src[16], speed[8];
};
static Pub pub[N_FC];
static bool hubDiscovered = false;
static int hubAuto = -1, hubDark = -1;
static int64_t hubLed = -1;  // on / brightness / colour that HA was last told, packed

static void clean(const char *in, char *out, size_t n) {  // names go into JSON: no quotes or backslashes
  size_t k = 0;
  for (size_t i = 0; in[i] && k < n - 1; i++) out[k++] = (in[i] == '"' || in[i] == '\\') ? ' ' : in[i];
  out[k] = 0;
}

static void put(const char *topic, const char *payload, bool retain = true) { mq.publish(topic, payload, retain); }
static void putf(const char *uid, const char *what, const char *payload) {
  char t[80];
  snprintf(t, sizeof t, "%s/%s/%s", base, uid, what);
  put(t, payload);
}

static void discoveryHub(bool on) {
  char t[96];
  static char js[900];
  snprintf(t, sizeof t, "homeassistant/switch/cyd_%s_auto/config", hub);
  if (!on) {
    mq.publish(t, "", true);
    snprintf(t, sizeof t, "homeassistant/switch/cyd_%s_dark/config", hub);
    mq.publish(t, "", true);
    snprintf(t, sizeof t, "homeassistant/light/cyd_%s_led/config", hub);
    mq.publish(t, "", true);
    return;
  }
  snprintf(js, sizeof js,
           "{\"name\":\"Local automations\",\"unique_id\":\"cyd_%s_auto\",\"state_topic\":\"%s/auto\",\"command_topic\":\"%s/auto/set\","
           "\"availability_topic\":\"%s/status\",\"icon\":\"mdi:robot\",\"device\":{\"identifiers\":[\"cyd_%s\"],\"name\":\"FanCoils Hub\","
           "\"manufacturer\":\"FanCoils\",\"model\":\"ESP32-2432S028\"}}",
           hub, base, base, base, hub);
  mq.publish(t, js, true);
  snprintf(t, sizeof t, "homeassistant/switch/cyd_%s_dark/config", hub);
  snprintf(js, sizeof js,
           "{\"name\":\"Dark mode\",\"unique_id\":\"cyd_%s_dark\",\"state_topic\":\"%s/dark\",\"command_topic\":\"%s/dark/set\","
           "\"availability_topic\":\"%s/status\",\"icon\":\"mdi:theme-light-dark\",\"entity_category\":\"config\","
           "\"device\":{\"identifiers\":[\"cyd_%s\"]}}",
           hub, base, base, base, hub);
  mq.publish(t, js, true);
  snprintf(t, sizeof t, "homeassistant/light/cyd_%s_led/config", hub);
  snprintf(js, sizeof js,
           "{\"name\":\"LED\",\"unique_id\":\"cyd_%s_led\",\"state_topic\":\"%s/led\",\"command_topic\":\"%s/led/set\","
           "\"brightness_state_topic\":\"%s/led/bri\",\"brightness_command_topic\":\"%s/led/bri/set\","
           "\"rgb_state_topic\":\"%s/led/rgb\",\"rgb_command_topic\":\"%s/led/rgb/set\",\"supported_color_modes\":[\"rgb\"],"
           "\"availability_topic\":\"%s/status\",\"icon\":\"mdi:led-on\",\"device\":{\"identifiers\":[\"cyd_%s\"]}}",
           hub, base, base, base, base, base, base, base, hub);
  mq.publish(t, js, true);
}

static void discoveryFancoil(int i, bool on) {
  char uid[16], t[96];
  uidOf(i, uid, sizeof uid);
  snprintf(t, sizeof t, "homeassistant/climate/%s/config", uid);
  char ts[96];
  snprintf(ts, sizeof ts, "homeassistant/sensor/%s_rssi/config", uid);
  if (!on) { mq.publish(t, "", true); mq.publish(ts, "", true); return; }
  char nm[FC_NAME_LEN];
  clean(fc[i].name, nm, sizeof nm);
  static char js[1500];
  int n = snprintf(js, sizeof js,
                   "{\"name\":null,\"unique_id\":\"%s\",\"device\":{\"identifiers\":[\"%s\"],\"name\":\"%s\",\"manufacturer\":\"FanCoils\","
                   "\"model\":\"Fancoil node\",\"via_device\":\"cyd_%s\"},"
                   "\"availability\":[{\"topic\":\"%s/status\"},{\"topic\":\"%s/%s/online\"}],\"availability_mode\":\"all\","
                   "\"modes\":%s,\"mode_state_topic\":\"%s/%s/mode\",\"mode_command_topic\":\"%s/%s/mode/set\","
                   "\"fan_modes\":%s,\"fan_mode_state_topic\":\"%s/%s/fan_mode\",\"fan_mode_command_topic\":\"%s/%s/fan_mode/set\","
                   "\"action_topic\":\"%s/%s/action\"",
                   uid, uid, nm, hub, base, base, uid,
                   "[\"off\",\"heat\",\"cool\",\"fan_only\",\"auto\"]", base, uid, base, uid,
                   "[\"auto\",\"low\",\"medium\",\"high\"]", base, uid, base, uid,
                   base, uid);
  n += snprintf(js + n, sizeof js - n,
                ",\"temperature_state_topic\":\"%s/%s/target\",\"temperature_command_topic\":\"%s/%s/target/set\","
                "\"current_temperature_topic\":\"%s/%s/current\","
                "\"min_temp\":10,\"max_temp\":30,\"temp_step\":0.5,\"precision\":0.1,\"temperature_unit\":\"C\"",
                base, uid, base, uid, base, uid);
  snprintf(js + n, sizeof js - n, "}");
  mq.publish(t, js, true);
  snprintf(js, sizeof js,
           "{\"name\":\"Signal\",\"unique_id\":\"%s_rssi\",\"device_class\":\"signal_strength\",\"unit_of_measurement\":\"dBm\","
           "\"entity_category\":\"diagnostic\",\"state_topic\":\"%s/%s/rssi\","
           "\"availability\":[{\"topic\":\"%s/status\"},{\"topic\":\"%s/%s/online\"}],\"availability_mode\":\"all\","
           "\"device\":{\"identifiers\":[\"%s\"]}}",
           uid, base, uid, base, base, uid, uid);
  mq.publish(ts, js, true);
}

// Entities next to the climate: external temperature (number, written by the blueprint), its on/off, and which sensor is in use.
static void discoveryExtras(int i, bool on) {
  char uid[16], t[5][96];
  uidOf(i, uid, sizeof uid);
  snprintf(t[0], sizeof t[0], "homeassistant/switch/%s_thermo/config", uid);
  snprintf(t[1], sizeof t[1], "homeassistant/switch/%s_ext_on/config", uid);
  snprintf(t[2], sizeof t[2], "homeassistant/number/%s_ext/config", uid);
  snprintf(t[3], sizeof t[3], "homeassistant/sensor/%s_src/config", uid);
  snprintf(t[4], sizeof t[4], "homeassistant/sensor/%s_speed/config", uid);
  for (int k = 0; k < 5; k += (on ? 5 : 1)) mq.publish(t[k], "", true);  // the old Thermostat switch (t[0]) is always cleared; the rest only when removing
  if (!on) return;
  static char js[900];
  char av[200], dev[64];
  snprintf(av, sizeof av, "\"availability\":[{\"topic\":\"%s/status\"},{\"topic\":\"%s/%s/online\"}],\"availability_mode\":\"all\"", base, base, uid);
  snprintf(dev, sizeof dev, "\"device\":{\"identifiers\":[\"%s\"]}", uid);
  snprintf(js, sizeof js, "{\"name\":\"Use external temperature\",\"unique_id\":\"%s_ext_on\",\"icon\":\"mdi:home-thermometer\",\"entity_category\":\"config\",\"state_topic\":\"%s/%s/ext_on\",\"command_topic\":\"%s/%s/ext_on/set\",%s,%s}",
           uid, base, uid, base, uid, av, dev);
  mq.publish(t[1], js, true);
  snprintf(js, sizeof js, "{\"name\":\"External temperature\",\"unique_id\":\"%s_ext\",\"device_class\":\"temperature\",\"unit_of_measurement\":\"\u00b0C\",\"entity_category\":\"config\","
           "\"mode\":\"box\",\"min\":-30,\"max\":70,\"step\":0.1,\"payload_reset\":\"None\",\"state_topic\":\"%s/%s/ext\",\"command_topic\":\"%s/%s/ext/set\",%s,%s}",
           uid, base, uid, base, uid, av, dev);
  mq.publish(t[2], js, true);
  snprintf(js, sizeof js, "{\"name\":\"Temperature source\",\"unique_id\":\"%s_src\",\"icon\":\"mdi:thermometer-check\",\"entity_category\":\"diagnostic\",\"state_topic\":\"%s/%s/src\",%s,%s}",
           uid, base, uid, av, dev);
  mq.publish(t[3], js, true);
  // the speed the fan coil is running right now, also when its fan is on Auto: off, low, medium or high
  snprintf(js, sizeof js, "{\"name\":\"Fan speed\",\"unique_id\":\"%s_speed\",\"icon\":\"mdi:fan\",\"device_class\":\"enum\",\"options\":[\"off\",\"low\",\"medium\",\"high\"],\"state_topic\":\"%s/%s/speed\",%s,%s}",
           uid, base, uid, av, dev);
  mq.publish(t[4], js, true);
}

static void actionOf(int i, char *out, size_t n) {
  if (!fc[i].on) { strlcpy(out, "off", n); return; }
  switch (fc_out[i].action) {
    case ACT_HEAT: strlcpy(out, "heating", n); break;
    case ACT_COOL: strlcpy(out, "cooling", n); break;
    case ACT_FAN: strlcpy(out, "fan", n); break;
    default: strlcpy(out, "idle", n);
  }
}

static void forgetAll() {  // after a (re)connect or when HA restarted: everything is published again
  memset(pub, 0, sizeof pub);
  hubDiscovered = false;
  hubAuto = hubDark = hubLed = -1;
}

static void publishChanges() {
  char b[24];
  // hub
  if (g_mqttDiscovery && !hubDiscovered) { discoveryHub(true); hubDiscovered = true; }
  if (!g_mqttDiscovery && hubDiscovered) { discoveryHub(false); hubDiscovered = false; }
  if (hubAuto != (int)g_localAuto) {
    hubAuto = g_localAuto;
    char t[40];
    snprintf(t, sizeof t, "%s/auto", base);
    put(t, g_localAuto ? "ON" : "OFF");
  }
  int dark = !ui_is_light();  // changed on the screen or from HA: ON = dark
  if (hubDark != dark) {
    hubDark = dark;
    char t[40];
    snprintf(t, sizeof t, "%s/dark", base);
    put(t, dark ? "ON" : "OFF");
  }
  int64_t ledSig = ((int64_t)(ledOn ? 1 : 0) << 32) | ((int64_t)ledBri << 24) | ((int64_t)ledRgb[0] << 16) | ((int64_t)ledRgb[1] << 8) | ledRgb[2];
  if (hubLed != ledSig) {  // the LED: state, brightness, colour
    hubLed = ledSig;
    char t[40], v[16];
    snprintf(t, sizeof t, "%s/led", base);
    put(t, ledOn ? "ON" : "OFF");
    snprintf(t, sizeof t, "%s/led/bri", base);
    snprintf(v, sizeof v, "%d", ledBri);
    put(t, v);
    snprintf(t, sizeof t, "%s/led/rgb", base);
    snprintf(v, sizeof v, "%d,%d,%d", ledRgb[0], ledRgb[1], ledRgb[2]);
    put(t, v);
  }
  // fancoils that were removed
  for (int k = 0; k < N_FC; k++) {
    if (!pub[k].used) continue;
    bool still = false;
    for (int i = 0; i < N_FC; i++) {
      char u[16];
      if (!fc[i].paired) continue;
      uidOf(i, u, sizeof u);
      if (!strcmp(u, pub[k].uid)) still = true;
    }
    if (still) continue;
    char t[96];
    snprintf(t, sizeof t, "homeassistant/climate/%s/config", pub[k].uid);
    mq.publish(t, "", true);
    snprintf(t, sizeof t, "homeassistant/sensor/%s_rssi/config", pub[k].uid);
    mq.publish(t, "", true);
    {
      static const char *x[5][2] = {{"switch", "thermo"}, {"switch", "ext_on"}, {"number", "ext"}, {"sensor", "src"}, {"sensor", "speed"}};
      for (int q = 0; q < 5; q++) { snprintf(t, sizeof t, "homeassistant/%s/%s_%s/config", x[q][0], pub[k].uid, x[q][1]); mq.publish(t, "", true); }
    }
    snprintf(t, sizeof t, "%s/%s/online", base, pub[k].uid);
    mq.publish(t, "offline", true);
    memset(&pub[k], 0, sizeof pub[k]);
  }
  // fancoils that exist (a fake one made for tests is never published)
  for (int i = 0; i < N_FC; i++) {
    if (!fc[i].paired || fc[i].fake) continue;
    char uid[16];
    uidOf(i, uid, sizeof uid);
    Pub *p = NULL;
    for (int k = 0; k < N_FC; k++) if (pub[k].used && !strcmp(pub[k].uid, uid)) p = &pub[k];
    if (!p) {
      for (int k = 0; k < N_FC; k++) if (!pub[k].used) { p = &pub[k]; break; }
      if (!p) continue;
      memset(p, 0, sizeof *p);
      p->used = true;
      strlcpy(p->uid, uid, sizeof p->uid);
      p->current = NAN;
      p->target = -1;
      p->rssi = 1;
      p->online = -1;
    }
    if (g_mqttDiscovery && (!p->discovered || strcmp(p->name, fc[i].name))) {  // new or renamed
      discoveryFancoil(i, true);
      p->discovered = true;
      strlcpy(p->name, fc[i].name, sizeof p->name);
    }
    if (!g_mqttDiscovery && p->discovered) { discoveryFancoil(i, false); p->discovered = false; }
    if (g_mqttDiscovery && !p->extras) { discoveryExtras(i, true); p->extras = true; }
    if (!g_mqttDiscovery && p->extras) { discoveryExtras(i, false); p->extras = false; }
    const char *mode = fc[i].on ? MODE_STR[fc[i].mode & 3] : "off";
    if (strcmp(p->mode, mode)) { strlcpy(p->mode, mode, sizeof p->mode); putf(uid, "mode", mode); }
    const char *fan = FAN_STR[fc[i].fan & 3];
    if (strcmp(p->fan, fan)) { strlcpy(p->fan, fan, sizeof p->fan); putf(uid, "fan_mode", fan); }
    if (fabsf(p->target - fc[i].target) > 0.01f) { p->target = fc[i].target; snprintf(b, sizeof b, "%.1f", p->target); putf(uid, "target", b); }
    float cur = fc_temp(i);
    if (!isnan(cur) && (isnan(p->current) || fabsf(p->current - cur) >= 0.1f)) { p->current = cur; snprintf(b, sizeof b, "%.1f", cur); putf(uid, "current", b); }
    char act[10];
    actionOf(i, act, sizeof act);
    if (strcmp(p->action, act)) { strlcpy(p->action, act, sizeof p->action); putf(uid, "action", act); }
    if (fc[i].rssi && abs(p->rssi - fc[i].rssi) >= 3) { p->rssi = fc[i].rssi; snprintf(b, sizeof b, "%d", p->rssi); putf(uid, "rssi", b); }
    if (p->extOn != fc[i].extOn + 1) { p->extOn = fc[i].extOn + 1; putf(uid, "ext_on", fc[i].extOn ? "ON" : "OFF"); }
    int src = fc_temp_src(i);
    char ex[8];
    if (src == TS_EXT) snprintf(ex, sizeof ex, "%.1f", fc[i].extT); else strlcpy(ex, "None", sizeof ex);  // "None" = no value: Home Assistant shows it as unknown
    if (!restoring && strcmp(p->ext, ex)) { strlcpy(p->ext, ex, sizeof p->ext); putf(uid, "ext", ex); }  // not while the retained value is being read back
    const char *sr = src == TS_EXT ? "Home Assistant" : fc_ext_lost(i) ? "Node (fallback)" : src == TS_NODE ? "Node" : "None";
    if (strcmp(p->src, sr)) { strlcpy(p->src, sr, sizeof p->src); putf(uid, "src", sr); }
    static const char *SPEED[4] = {"off", "low", "medium", "high"};  // what the fan is doing: the speed the thermostat asked the node for
    const char *sp = fc[i].on ? SPEED[fc_out[i].fan & 3] : "off";
    if (strcmp(p->speed, sp)) { strlcpy(p->speed, sp, sizeof p->speed); putf(uid, "speed", sp); }
    int on = fc_link(i) == FC_ONLINE;
    if (p->online != on) { p->online = on; putf(uid, "online", on ? "online" : "offline"); }
  }
}

// ---------------------------------------------------------------- connection task
static void parseBroker(char *host, size_t hn, uint16_t *port) {
  char tmp[40];
  strlcpy(tmp, g_broker, sizeof tmp);
  *port = 1883;
  char *c = strrchr(tmp, ':');
  if (c) { *c = 0; int p = atoi(c + 1); if (p > 0 && p < 65536) *port = (uint16_t)p; }
  strlcpy(host, tmp, hn);
}

static void mqttTask(void *) {
  uint32_t lastTry = 0, lastFull = 0, lastPub = 0, lastOnline = 0;
  uint32_t seenToken = 0, restoreUntil = 0;
  for (;;) {
    if (cfgDirty) {
      cfgDirty = false;
      if (mq.connected()) {  // the settings changed: leave cleanly, then connect again with the new ones
        char t[40];
        snprintf(t, sizeof t, "%s/status", base);
        mq.publish(t, "offline", true);
        mq.disconnect();
      }
      lastTry = 0;
    }
    char host[40];
    uint16_t port;
    parseBroker(host, sizeof host, &port);
    if (!host[0]) { g_state = MQTT_UNSET; vTaskDelay(pdMS_TO_TICKS(500)); continue; }
    if (WiFi.status() != WL_CONNECTED) {
      g_state = MQTT_NO_WIFI;
      if (mq.connected()) mq.disconnect();
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    if (!mq.connected()) {
      if (g_state == MQTT_CONNECTED) g_state = MQTT_CONNECTING;
      if (millis() - lastTry < 6000 && lastTry) { vTaskDelay(pdMS_TO_TICKS(200)); continue; }
      lastTry = millis();
      if (g_state != MQTT_AUTH && g_state != MQTT_UNREACHABLE) g_state = MQTT_CONNECTING;
      mq.setServer(host, port);
      char cid[24], will[40];
      snprintf(cid, sizeof cid, "cyd-%s", hub);
      snprintf(will, sizeof will, "%s/status", base);
      bool ok = g_mqttUser[0] ? mq.connect(cid, g_mqttUser, g_mqttPass, will, 0, true, "offline")
                              : mq.connect(cid, NULL, NULL, will, 0, true, "offline");
      if (!ok) {
        int rc = mq.state();
        g_state = (rc == 4 || rc == 5) ? MQTT_AUTH : MQTT_UNREACHABLE;
        Serial.printf("MQTT connect failed rc=%d\n", rc);
        continue;
      }
      g_state = MQTT_CONNECTED;
      Serial.println("MQTT connected");
      char t[48];
      snprintf(t, sizeof t, "%s/+/+/set", base);
      mq.subscribe(t);
      snprintf(t, sizeof t, "%s/+/set", base);
      mq.subscribe(t);
      mq.subscribe("homeassistant/status");
      snprintf(t, sizeof t, "%s/+/ext", base);
      mq.subscribe(t);  // our own retained external temperatures: read back once, below
      restoring = true;
      restoreUntil = millis() + 2500;
      snprintf(t, sizeof t, "%s/status", base);
      mq.publish(t, "online", true);
      forgetAll();
      lastFull = millis();
      lastOnline = millis();
    }
    mq.loop();
    if (millis() - lastOnline > 30000) {  // after a quick reboot the broker may publish the old session's "offline" will late: say "online" again
      lastOnline = millis();
      char t[40];
      snprintf(t, sizeof t, "%s/status", base);
      mq.publish(t, "online", true);
    }
    if (restoring && (int32_t)(millis() - restoreUntil) > 0) {
      restoring = false;
      char t[48];
      snprintf(t, sizeof t, "%s/+/ext", base);
      mq.unsubscribe(t);
    }
    if (resendAll) { resendAll = false; forgetAll(); }
    if (millis() - lastFull > 600000UL) { lastFull = millis(); forgetAll(); }  // refresh everything now and then
    if (millis() - lastPub > 700 || seenToken != republishToken) {
      lastPub = millis();
      seenToken = republishToken;
      publishChanges();
    }
    vTaskDelay(pdMS_TO_TICKS(40));
  }
}

// ---------------------------------------------------------------- public
int mqtt_state() { return g_state; }

const char *mqtt_state_text() {
  switch (g_state) {
    case MQTT_CONNECTED: return "Connected";
    case MQTT_CONNECTING: return "Connecting...";
    case MQTT_AUTH: return "Login refused";
    case MQTT_UNREACHABLE: return "Broker unreachable";
    case MQTT_NO_WIFI: return "No Wi-Fi";
    default: return "Not set up";
  }
}

void mqtt_config_changed() { cfgDirty = true; }

void mqtt_init() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  snprintf(hub, sizeof hub, "%02x%02x%02x", mac[3], mac[4], mac[5]);
  snprintf(base, sizeof base, "fancoil/%s", hub);
  mq.setBufferSize(1500);
  mq.setKeepAlive(30);
  mq.setSocketTimeout(4);
  mq.setCallback(onMessage);
  xTaskCreatePinnedToCore(mqttTask, "mqtt", 8192, NULL, 1, NULL, 0);
}
