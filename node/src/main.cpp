// Fancoil node: reports temperature and relay states to the CYD over ESP-NOW and drives the relays on its commands.
// SIM_SENSOR (node_config.h): until a real sensor is wired, the temperature comes from a simulated room that reacts to the relays.
// Protocol: shared/fc_proto.h
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <math.h>
#include "fc_proto.h"
#include "node_config.h"

// ---------------------------------------------------------------- state
enum Mode { M_UNPAIRED, M_PAIRING, M_RUN, M_SEARCH };

static Preferences prefs;
static Mode mode = M_UNPAIRED;
static bool paired = false;
static uint8_t cydMac[6], linkKey[16];
static uint8_t channel = 1;

static uint8_t outAction = ACTION_IDLE, outFan = 0, outRelays = 0;
static uint32_t lastCmdRx = 0, lastCydRx = 0;   // millis() of the last valid command / any valid frame from the CYD
static bool failsafe = false;

static float roomT = SIM_START_TEMP;           // simulated room
static float ambientT = SIM_AMBIENT;
static bool tempForced = false;
static float forcedT = 0;
static float sensorT = NAN;                     // last reading
static float lastSentT = NAN;
static uint32_t lastStateTx = 0, fastStateUntil = 0;
static bool stateDirty = true;

// pairing
static uint32_t pairUntil = 0;
static bool pairLocked = false;                 // a CYD answered: stay on its channel
static uint8_t pairCyd[6];
static uint32_t lastHop = 0, lastHello = 0;

static char nodeName[FC_NAME_BYTES];       // the fancoil name, stored in this node

static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// receive queue (Wi-Fi task -> loop)
struct RxItem { uint8_t mac[6]; uint8_t len; uint8_t data[48]; };
static RxItem rxq[6];
static volatile uint8_t qHead = 0, qTail = 0;
static portMUX_TYPE qMux = portMUX_INITIALIZER_UNLOCKED;

static void onRecv(const uint8_t *mac, const uint8_t *data, int len) {
  if (len <= 0 || len > (int)sizeof(RxItem::data)) return;
  portENTER_CRITICAL(&qMux);
  uint8_t next = (qHead + 1) % 6;
  if (next != qTail) {
    memcpy(rxq[qHead].mac, mac, 6);
    rxq[qHead].len = (uint8_t)len;
    memcpy(rxq[qHead].data, data, len);
    qHead = next;
  }
  portEXIT_CRITICAL(&qMux);
}

static void macStr(const uint8_t *m, char *out) { snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]); }

// ---------------------------------------------------------------- radio helpers
static bool addPeer(const uint8_t *mac, const uint8_t *key) {
  if (esp_now_is_peer_exist(mac)) esp_now_del_peer(mac);
  esp_now_peer_info_t p;
  memset(&p, 0, sizeof p);
  memcpy(p.peer_addr, mac, 6);
  p.channel = 0;  // whatever channel the radio is on
  p.ifidx = WIFI_IF_STA;
  if (key) { p.encrypt = true; memcpy(p.lmk, key, 16); }
  return esp_now_add_peer(&p) == ESP_OK;
}

static void setChannel(uint8_t ch) {
  channel = ch;
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
}

static void sendRaw(const uint8_t *mac, const void *msg, size_t n) { esp_now_send(mac, (const uint8_t *)msg, n); }

// ---------------------------------------------------------------- outputs
static void applyOutputs(uint8_t action, uint8_t fan) {
  uint8_t relays = 0;
  if (action != ACTION_IDLE && fan >= 1 && fan <= 3) relays |= (fan == 1 ? RELAY_FAN_LOW : fan == 2 ? RELAY_FAN_MED : RELAY_FAN_HIGH);
  if (action == ACTION_HEAT) relays |= RELAY_HEAT;
  if (action == ACTION_COOL) relays |= RELAY_COOL;
  if (action == ACTION_IDLE) fan = 0;
  if (action != outAction || fan != outFan) stateDirty = true;
  outAction = action;
  outFan = fan;
  outRelays = relays;
#if DRIVE_OUTPUTS
  digitalWrite(PIN_FAN_LOW, (relays & RELAY_FAN_LOW) ? RELAY_ACTIVE_LEVEL : !RELAY_ACTIVE_LEVEL);
  digitalWrite(PIN_FAN_MED, (relays & RELAY_FAN_MED) ? RELAY_ACTIVE_LEVEL : !RELAY_ACTIVE_LEVEL);
  digitalWrite(PIN_FAN_HIGH, (relays & RELAY_FAN_HIGH) ? RELAY_ACTIVE_LEVEL : !RELAY_ACTIVE_LEVEL);
  digitalWrite(PIN_HEAT, (relays & RELAY_HEAT) ? RELAY_ACTIVE_LEVEL : !RELAY_ACTIVE_LEVEL);
  digitalWrite(PIN_COOL, (relays & RELAY_COOL) ? RELAY_ACTIVE_LEVEL : !RELAY_ACTIVE_LEVEL);
#endif
}

// ---------------------------------------------------------------- LED
// The LED shows what the fancoil is doing, the way the fan itself would: dark when stopped, slow blinking on low,
// faster on medium, fast on high. With the fan on auto the CYD sends the speed it picked, so the LED follows that.
static void updateLed(uint32_t now) {
  static const uint16_t HALF_PERIOD_MS[4] = {0, 700, 300, 110};
  uint8_t f = outAction == ACTION_IDLE ? 0 : outFan;
  bool on = f >= 1 && f <= 3 && ((now / HALF_PERIOD_MS[f]) & 1) == 0;
  digitalWrite(PIN_LED, on ? LED_ACTIVE_LEVEL : !LED_ACTIVE_LEVEL);
}

// ---------------------------------------------------------------- sensor
// Real unit: put the sensor driver here and return true with the temperature in degC.
static bool readSensor(float &t) {
#if SIM_SENSOR
  t = tempForced ? forcedT : roomT;
  return true;
#else
  (void)t;
  return false;  // TODO: real sensor
#endif
}

#if SIM_SENSOR
// Simple room: drifts towards the ambient temperature, the heating/cooling relays push it up/down, faster with the fan.
static void simulate(float dt) {
  static uint32_t seed = 12345;
  float rate = 0;
  float fanF = outFan == 1 ? 0.6f : outFan == 2 ? 1.0f : outFan == 3 ? 1.5f : 0;
  if (outAction == ACTION_HEAT) rate += 0.012f * fanF;   // degC per second
  if (outAction == ACTION_COOL) rate -= 0.012f * fanF;
  rate += (ambientT - roomT) * 0.0015f;
  seed = seed * 1664525u + 1013904223u;
  float noise = ((int)((seed >> 16) & 0xFF) - 128) / 128.0f * 0.002f;
  roomT += (rate + noise) * dt * SIM_SPEED;
}
#endif

// ---------------------------------------------------------------- messages out
static void sendHello() {
  MsgHello h;
  fcHdrInit(h.h, MSG_HELLO);
  h.fw = NODE_FW_VERSION;
  h.flags = STATE_F_PAIRING;
  memset(h.name, 0, sizeof h.name);
  strlcpy(h.name, nodeName, sizeof h.name);
  sendRaw(BCAST, &h, sizeof h);
}

static void sendState() {
  MsgState s;
  fcHdrInit(s.h, MSG_STATE);
  s.fw = NODE_FW_VERSION;
  s.tempX100 = isnan(sensorT) ? TEMP_NONE : (int16_t)lroundf(sensorT * 100.0f);
  s.humX10 = 0xFFFF;
  s.action = outAction;
  s.fan = outFan;
  s.relays = outRelays;
  s.flags = (isnan(sensorT) ? 0 : STATE_F_SENSOR_OK) | (failsafe ? STATE_F_FAILSAFE : 0);
  s.uptimeS = millis() / 1000;
  memset(s.name, 0, sizeof s.name);
  strlcpy(s.name, nodeName, sizeof s.name);
  sendRaw(cydMac, &s, sizeof s);
  lastStateTx = millis();
  lastSentT = sensorT;
  stateDirty = false;
}

// ---------------------------------------------------------------- pairing storage
static void savePairing() {
  prefs.putBool("paired", true);
  prefs.putBytes("mac", cydMac, 6);
  prefs.putBytes("key", linkKey, 16);
  prefs.putUChar("ch", channel);
}

static void setName(const char *n) {
  strlcpy(nodeName, n, sizeof nodeName);
  prefs.putString("name", nodeName);
  stateDirty = true;
  Serial.printf("name: %s\n", nodeName);
}

static void clearPairing() {
  prefs.clear();
  prefs.putString("name", nodeName);  // the name belongs to the unit, not to the pairing
  if (paired && esp_now_is_peer_exist(cydMac)) esp_now_del_peer(cydMac);
  paired = false;
  memset(cydMac, 0, 6);
  memset(linkKey, 0, 16);
  applyOutputs(ACTION_IDLE, 0);
  mode = M_UNPAIRED;
  Serial.println("pairing cleared");
}

static void startPairing() {
  mode = M_PAIRING;
  pairUntil = millis() + PAIR_WINDOW_MS;
  pairLocked = false;
  lastHop = 0;
  lastHello = 0;
  Serial.println("pairing mode: searching for a CYD (open 'Pair new fancoil' on it)");
}

static void startRun() {
  mode = M_RUN;
  lastCydRx = lastCmdRx = millis();
  fastStateUntil = millis() + 10000;  // answer fast for a few seconds so the hub sees us right after pairing
  stateDirty = true;
  Serial.printf("paired, running on channel %u\n", channel);
}

// ---------------------------------------------------------------- messages in
static void handleFrame(const uint8_t *mac, const uint8_t *d, int len) {
  if (len < (int)sizeof(FcHdr) || d[0] != FC_MAGIC0 || d[1] != FC_MAGIC1 || d[2] != FC_PROTO_VER) return;

  if (mode == M_PAIRING && fcHdrOk(d, len, MSG_PAIR_SEEN, sizeof(MsgPairSeen))) {
    const MsgPairSeen *ps = (const MsgPairSeen *)d;
    if (ps->channel >= 1 && ps->channel <= 13) setChannel(ps->channel);  // a frame can be heard on a neighbouring channel: go to the CYD's real one
    pairLocked = true;
    memcpy(pairCyd, mac, 6);
    Serial.printf("CYD found on channel %u, waiting for the user to accept\n", channel);
    return;
  }
  if (mode == M_PAIRING && pairLocked && fcHdrOk(d, len, MSG_PAIR_ACCEPT, sizeof(MsgPairAccept)) && !memcmp(mac, pairCyd, 6)) {
    const MsgPairAccept *a = (const MsgPairAccept *)d;
    memcpy(cydMac, mac, 6);
    memcpy(linkKey, a->key, 16);
    setChannel(a->channel ? a->channel : channel);
    paired = true;
    savePairing();
    addPeer(cydMac, linkKey);
    startRun();
    return;
  }
  if (!paired || memcmp(mac, cydMac, 6)) return;  // everything below needs the key: only the paired CYD

  if (fcHdrOk(d, len, MSG_CMD, sizeof(MsgCmd))) {
    const MsgCmd *c = (const MsgCmd *)d;
    lastCydRx = lastCmdRx = millis();
    if (c->channel >= 1 && c->channel <= 13 && c->channel != channel) { setChannel(c->channel); prefs.putUChar("ch", channel); }
    if (failsafe) { failsafe = false; stateDirty = true; }
    if (mode == M_SEARCH) { mode = M_RUN; Serial.printf("CYD found again on channel %u\n", channel); }
    applyOutputs(c->action <= ACTION_FAN ? c->action : ACTION_IDLE, c->fan <= 3 ? c->fan : 0);
    return;
  }
  if (fcHdrOk(d, len, MSG_SET_NAME, sizeof(MsgSetName))) {
    char nm[FC_NAME_BYTES];
    memcpy(nm, ((const MsgSetName *)d)->name, FC_NAME_BYTES - 1);
    nm[FC_NAME_BYTES - 1] = 0;
    if (nm[0]) { setName(nm); sendState(); }  // report it at once so the CYD sees it was stored
    return;
  }
  if (fcHdrOk(d, len, MSG_UNPAIR, sizeof(MsgUnpair))) {
    Serial.println("unpaired by the CYD");
    clearPairing();
    startPairing();
    return;
  }
}

// ---------------------------------------------------------------- setup / loop
static void printStatus() {
  char m[18];
  macStr(cydMac, m);
  const char *md = mode == M_UNPAIRED ? "unpaired" : mode == M_PAIRING ? "pairing" : mode == M_RUN ? "running" : "searching";
  Serial.printf("[%s] %s ch=%u temp=%.2f action=%u fan=%u relays=0x%02X failsafe=%d cyd=%s\n", md, nodeName, channel, sensorT, outAction, outFan, outRelays, failsafe, paired ? m : "-");
}

static void handleSerial() {
  static char buf[32];
  static uint8_t n = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c != '\n') { if (n < sizeof buf - 1) buf[n++] = c; continue; }
    buf[n] = 0;
    n = 0;
    if (buf[0] == 's') printStatus();
    else if (buf[0] == 'n') { if (buf[1] == ' ' && buf[2]) setName(buf + 2); else Serial.printf("name: %s\n", nodeName); }
    else if (buf[0] == 'p') startPairing();
    else if (buf[0] == 'u') { clearPairing(); }
    else if (buf[0] == 't') {  // "t 23.5" forces the temperature, "t" releases it
      if (buf[1]) { tempForced = true; forcedT = atof(buf + 1); roomT = forcedT; } else tempForced = false;
    } else if (buf[0] == 'a') { if (buf[1]) ambientT = atof(buf + 1); }
    else Serial.println("commands: s status | n Living room (set the fancoil name) | p pair | u unpair | t 23.5 force temp (t = release) | a 17 ambient");
  }
}

static void handleButton() {
  static uint32_t downAt = 0;
  static bool down = false;
  bool pressed = digitalRead(PIN_BUTTON) == LOW;
  if (pressed && !down) { down = true; downAt = millis(); }
  if (!pressed && down) {
    down = false;
    uint32_t held = millis() - downAt;
    if (held > 50 && held < 1500) startPairing();
  }
  if (pressed && down && millis() - downAt > 5000) {
    down = false;
    downAt = millis() + 100000;  // do not repeat
    clearPairing();
    startPairing();
  }
}

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);  // native USB: never block when nobody has the port open (unit powered from a plain supply)
#endif
  delay(300);
  Serial.println();
  Serial.printf("fancoil node fw %u.%u %s\n", NODE_FW_VERSION >> 8, NODE_FW_VERSION & 0xFF, SIM_SENSOR ? "(simulated sensor)" : "");
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, !LED_ACTIVE_LEVEL);
#if DRIVE_OUTPUTS
  const uint8_t pins[] = {PIN_FAN_LOW, PIN_FAN_MED, PIN_FAN_HIGH, PIN_HEAT, PIN_COOL};
  for (uint8_t p : pins) { pinMode(p, OUTPUT); digitalWrite(p, !RELAY_ACTIVE_LEVEL); }
#endif
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char ms[18];
  macStr(mac, ms);
  Serial.printf("my MAC %s (id fancoil-%02X%02X)\n", ms, mac[4], mac[5]);

  if (esp_now_init() != ESP_OK) { Serial.println("esp_now_init failed"); delay(2000); ESP.restart(); }
  esp_now_set_pmk((const uint8_t *)FC_PMK);
  esp_now_register_recv_cb(onRecv);
  addPeer(BCAST, NULL);

  prefs.begin("fcnode", false);
  String nm = prefs.getString("name", "");
  if (nm.length()) strlcpy(nodeName, nm.c_str(), sizeof nodeName);
  else snprintf(nodeName, sizeof nodeName, "Fancoil %02X%02X", mac[4], mac[5]);
  paired = prefs.getBool("paired", false);
  if (paired && prefs.getBytes("mac", cydMac, 6) == 6 && prefs.getBytes("key", linkKey, 16) == 16) {
    channel = prefs.getUChar("ch", 1);
    setChannel(channel);
    addPeer(cydMac, linkKey);
    mode = M_SEARCH;  // start where the CYD was; hops on if it is not there
    lastCydRx = lastCmdRx = millis();
    Serial.printf("paired with the CYD, trying channel %u\n", channel);
  } else {
    paired = false;
    setChannel(1);
    startPairing();  // a fresh unit offers itself right away
  }
  float t;
  if (readSensor(t)) sensorT = t;
}

void loop() {
  uint32_t now = millis();

  // frames
  for (;;) {
    RxItem it;
    portENTER_CRITICAL(&qMux);
    bool have = qTail != qHead;
    if (have) { it = rxq[qTail]; qTail = (qTail + 1) % 6; }
    portEXIT_CRITICAL(&qMux);
    if (!have) break;
    handleFrame(it.mac, it.data, it.len);
  }
  handleSerial();
  handleButton();
  updateLed(now);

  // once a second: simulation, sensor, fail-safe
  static uint32_t lastSec = 0;
  if (now - lastSec >= 1000) {
    float dt = (now - lastSec) / 1000.0f;
    lastSec = now;
#if SIM_SENSOR
    simulate(dt);
#endif
    float t;
    sensorT = readSensor(t) ? t : NAN;
    if (paired && now - lastCmdRx > CMD_TIMEOUT_MS && !failsafe) {
      failsafe = true;
      applyOutputs(ACTION_IDLE, 0);
      stateDirty = true;
      Serial.println("no command from the CYD: fail-safe, all outputs off");
    }
    static uint32_t lastStat = 0;
    if (now - lastStat >= 10000) { lastStat = now; printStatus(); }
  }

  // pairing mode: hop over the channels until a CYD answers, then repeat HELLO on its channel
  if (mode == M_PAIRING) {
    if (now > pairUntil) {
      Serial.println("pairing window over");
      mode = paired ? M_SEARCH : M_UNPAIRED;
    } else if (pairLocked) {
      if (now - lastHello > 1000) { lastHello = now; sendHello(); }
    } else if (now - lastHop > 250) {
      lastHop = now;
      setChannel(channel % 13 + 1);
      sendHello();
    }
  }

  // searching for the CYD after it went quiet (router channel changed, CYD rebooted...)
  if (paired && mode == M_RUN && now - lastCydRx > LOST_AFTER_MS) {
    mode = M_SEARCH;
    Serial.println("CYD silent: searching channels");
  }
  if (paired && mode == M_SEARCH) {
    static uint32_t lastTry = 0;
    if (now - lastTry > 300) {
      lastTry = now;
      if (now - lastCydRx > 1500) setChannel(channel % 13 + 1);  // first stay on the saved channel for a moment
      sendState();  // an encrypted STATE: the CYD answers it with a CMD when it hears it
    }
  }

  // running: heartbeat, and a report whenever something changed
  if (paired && mode == M_RUN) {
    bool tempMoved = !isnan(sensorT) && (isnan(lastSentT) || fabsf(sensorT - lastSentT) >= 0.2f);
    uint32_t period = now < fastStateUntil ? 1000 : STATE_PERIOD_MS;
    if (now - lastStateTx >= period || ((stateDirty || tempMoved) && now - lastStateTx >= 2000)) sendState();
  }

  delay(5);
}
