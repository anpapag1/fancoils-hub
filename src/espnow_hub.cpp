#include "espnow_hub.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <string.h>
#include "fc_proto.h"
#include "model.h"
#include "thermo.h"
#include "wifi_mgr.h"

// ---------------------------------------------------------------- receive queue (Wi-Fi task -> loop task)
struct RxItem {
  uint8_t mac[6];
  uint8_t len;
  uint8_t data[48];
  int8_t rssi;
};
static RxItem rxq[10];
static volatile uint8_t qHead = 0, qTail = 0;
static portMUX_TYPE qMux = portMUX_INITIALIZER_UNLOCKED;

// last RSSI seen per sender, filled by the promiscuous callback (the ESP-NOW callback of Arduino core 2.x has no RSSI)
struct RssiEnt { uint8_t mac[6]; int8_t rssi; uint32_t at; };
static RssiEnt rssiTab[6];
static volatile uint8_t rssiNext = 0;

static bool logOn = false;
static NodeInfo infos[N_FC];
static uint8_t lastAction[N_FC], lastFan[N_FC];
static uint32_t lastCmdAt[N_FC];
static uint8_t cmdSeq = 0;
static bool started = false;

// pairing
static bool pairing = false;
static struct { bool valid; uint8_t mac[6]; int8_t rssi; uint16_t fw; uint8_t flags; uint32_t at; char name[FC_NAME_BYTES]; } cand;
static uint32_t nameIgnoreUntil[N_FC];  // after a rename the old name may still be in flight
static struct { bool valid; int slot; uint32_t at; uint8_t mac[6]; } pendingEnc;     // swap the temp peer for the encrypted one
static struct { bool valid; uint32_t at; uint8_t mac[6]; } pendingDel;               // drop a peer once the last frame is out

static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

static void macStr(const uint8_t *m, char *out) { snprintf(out, 18, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]); }

// ---------------------------------------------------------------- callbacks
static void onRecv(const uint8_t *mac, const uint8_t *data, int len) {
  if (len <= 0 || len > (int)sizeof(RxItem::data)) return;
  RxItem it;
  memcpy(it.mac, mac, 6);
  it.len = (uint8_t)len;
  memcpy(it.data, data, len);
  it.rssi = 0;
  for (int i = 0; i < 6; i++)  // the promiscuous callback saw the same frame a moment ago
    if (!memcmp(rssiTab[i].mac, mac, 6) && millis() - rssiTab[i].at < 200) it.rssi = rssiTab[i].rssi;
  portENTER_CRITICAL(&qMux);
  uint8_t next = (qHead + 1) % 10;
  if (next != qTail) { rxq[qHead] = it; qHead = next; }  // full: drop
  portEXIT_CRITICAL(&qMux);
}

static void onSent(const uint8_t *mac, esp_now_send_status_t st) {
  if (logOn) { char m[18]; macStr(mac, m); Serial.printf("ENOW sent %s %s\n", m, st == ESP_NOW_SEND_SUCCESS ? "ok" : "FAIL"); }
}

// ESP-NOW frames are action frames sent by the node's MAC (encrypted ones hide the vendor header, so only the frame type is checked).
// Only the RSSI is taken from them; it is looked up by the MAC of a known node, so other action frames do no harm.
static void promiscCb(void *buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  const wifi_promiscuous_pkt_t *pkt = (const wifi_promiscuous_pkt_t *)buf;
  const uint8_t *p = pkt->payload;
  if (pkt->rx_ctrl.sig_len < 28 || p[0] != 0xD0) return;
  const uint8_t *src = p + 10;
  int slot = -1;
  for (int i = 0; i < 6; i++) if (!memcmp(rssiTab[i].mac, src, 6)) { slot = i; break; }
  if (slot < 0) { slot = rssiNext; rssiNext = (rssiNext + 1) % 6; memcpy(rssiTab[slot].mac, src, 6); }
  rssiTab[slot].rssi = (int8_t)pkt->rx_ctrl.rssi;
  rssiTab[slot].at = millis();
}

// ---------------------------------------------------------------- peers and sending
static bool addPeer(const uint8_t *mac, const uint8_t *key) {
  if (esp_now_is_peer_exist(mac)) esp_now_del_peer(mac);
  esp_now_peer_info_t p;
  memset(&p, 0, sizeof p);
  memcpy(p.peer_addr, mac, 6);
  p.channel = 0;  // the channel we are on
  p.ifidx = WIFI_IF_STA;
  if (key) { p.encrypt = true; memcpy(p.lmk, key, 16); }
  return esp_now_add_peer(&p) == ESP_OK;
}

static void send(const uint8_t *mac, const void *msg, size_t n) {
  esp_err_t e = esp_now_send(mac, (const uint8_t *)msg, n);
  if (logOn) { char m[18]; macStr(mac, m); Serial.printf("ENOW tx type=%d to %s -> %s\n", ((const uint8_t *)msg)[3], m, e == ESP_OK ? "queued" : esp_err_to_name(e)); }
}

static void sendCmd(int slot) {
  MsgCmd c;
  fcHdrInit(c.h, MSG_CMD);
  c.action = fc_out[slot].action;
  c.fan = fc_out[slot].fan;
  c.seq = ++cmdSeq;
  c.channel = (uint8_t)wifi_channel();
  if (logOn) Serial.printf("ENOW cmd slot=%d action=%d fan=%d\n", slot, c.action, c.fan);
  send(fc[slot].mac, &c, sizeof c);
  lastAction[slot] = c.action;
  lastFan[slot] = c.fan;
  lastCmdAt[slot] = millis();
}

static int slotOf(const uint8_t *mac) {
  for (int i = 0; i < N_FC; i++) if (fc[i].paired && !memcmp(fc[i].mac, mac, 6)) return i;
  return -1;
}

// ---------------------------------------------------------------- frame handling (loop task)
static void handle(const uint8_t *mac, const uint8_t *d, int len, int8_t rssi) {
  if (len < (int)sizeof(FcHdr) || d[0] != FC_MAGIC0 || d[1] != FC_MAGIC1 || d[2] != FC_PROTO_VER) return;
  if (logOn) { char m[18]; macStr(mac, m); Serial.printf("ENOW rx type=%d from %s len=%d rssi=%d\n", d[3], m, len, rssi); }

  if (d[3] == MSG_HELLO && fcHdrOk(d, len, MSG_HELLO, sizeof(MsgHello))) {
    const MsgHello *h = (const MsgHello *)d;
    if (!pairing || !(h->flags & STATE_F_PAIRING) || slotOf(mac) >= 0) return;  // only nodes in pairing mode, only while we listen
    memcpy(cand.mac, mac, 6);
    cand.rssi = rssi;
    cand.fw = h->fw;
    cand.flags = h->flags;
    memcpy(cand.name, h->name, FC_NAME_BYTES - 1);
    cand.name[FC_NAME_BYTES - 1] = 0;
    cand.at = millis();
    cand.valid = true;
    if (!esp_now_is_peer_exist(mac)) addPeer(mac, NULL);
    MsgPairSeen s;  // tells the node to stop hopping and wait for the user
    fcHdrInit(s.h, MSG_PAIR_SEEN);
    s.channel = (uint8_t)wifi_channel();
    send(mac, &s, sizeof s);
    return;
  }

  if (d[3] == MSG_STATE && fcHdrOk(d, len, MSG_STATE, sizeof(MsgState))) {
    int slot = slotOf(mac);
    if (slot < 0) return;
    const MsgState *s = (const MsgState *)d;
    NodeInfo &n = infos[slot];
    n.fw = s->fw; n.relays = s->relays; n.flags = s->flags; n.action = s->action; n.fan = s->fan; n.humX10 = s->humX10; n.uptimeS = s->uptimeS;
    float t = s->tempX100 == TEMP_NONE ? NAN : s->tempX100 / 100.0f;
    char nm[FC_NAME_BYTES];  // the name lives in the node; the CYD keeps a copy so it can show it while the node is offline
    memcpy(nm, s->name, FC_NAME_BYTES - 1);
    nm[FC_NAME_BYTES - 1] = 0;
    if (nm[0] && millis() > nameIgnoreUntil[slot] && strncmp(fc[slot].name, nm, sizeof fc[slot].name)) {
      strlcpy(fc[slot].name, nm, sizeof fc[slot].name);
      model_touch(slot);
      model_bump();
    }
    fc_report(slot, t, rssi);
    sendCmd(slot);  // the answer doubles as the node's keep-alive
    return;
  }
}

// ---------------------------------------------------------------- public
void espnow_set_log(bool on) { logOn = on; }
const NodeInfo *espnow_info(int slot) { return &infos[slot]; }
const char *espnow_pair_name() { return cand.name; }

void espnow_set_name(int slot, const char *name) {
  if (!started || slot < 0 || slot >= N_FC || !fc[slot].paired || !fc[slot].hasKey) return;
  MsgSetName m;
  fcHdrInit(m.h, MSG_SET_NAME);
  memset(m.name, 0, sizeof m.name);
  strlcpy(m.name, name, sizeof m.name);
  nameIgnoreUntil[slot] = millis() + 4000;
  send(fc[slot].mac, &m, sizeof m);
}

void espnow_swap_slots(int p, int q) {
  NodeInfo ti = infos[p]; infos[p] = infos[q]; infos[q] = ti;
  uint8_t a = lastAction[p]; lastAction[p] = lastAction[q]; lastAction[q] = a;
  uint8_t f = lastFan[p]; lastFan[p] = lastFan[q]; lastFan[q] = f;
  uint32_t c = lastCmdAt[p]; lastCmdAt[p] = lastCmdAt[q]; lastCmdAt[q] = c;
  uint32_t n = nameIgnoreUntil[p]; nameIgnoreUntil[p] = nameIgnoreUntil[q]; nameIgnoreUntil[q] = n;
  if (pendingEnc.valid) { if (pendingEnc.slot == p) pendingEnc.slot = q; else if (pendingEnc.slot == q) pendingEnc.slot = p; }
}

void espnow_inject(const uint8_t mac[6], const uint8_t *data, int len, int8_t rssi) {
  if (len <= 0 || len > (int)sizeof(RxItem::data)) return;
  RxItem it;
  memcpy(it.mac, mac, 6);
  it.len = (uint8_t)len;
  memcpy(it.data, data, len);
  it.rssi = rssi;
  portENTER_CRITICAL(&qMux);
  uint8_t next = (qHead + 1) % 10;
  if (next != qTail) { rxq[qHead] = it; qHead = next; }
  portEXIT_CRITICAL(&qMux);
}

void espnow_init() {
  if (WiFi.getMode() == WIFI_OFF) WiFi.mode(WIFI_STA);
  if (esp_now_init() != ESP_OK) { Serial.println("ENOW init failed"); return; }
  esp_now_set_pmk((const uint8_t *)FC_PMK);
  esp_now_register_recv_cb(onRecv);
  esp_now_register_send_cb(onSent);
  wifi_promiscuous_filter_t flt = {WIFI_PROMIS_FILTER_MASK_MGMT};
  esp_wifi_set_promiscuous_filter(&flt);
  esp_wifi_set_promiscuous_rx_cb(&promiscCb);
  esp_wifi_set_promiscuous(true);
  for (int i = 0; i < N_FC; i++) {
    lastAction[i] = 0xFF;
    if (fc[i].paired && fc[i].hasKey) addPeer(fc[i].mac, fc[i].key);
  }
  started = true;
  Serial.println("ENOW ready");
}

void espnow_pair_start() { pairing = true; cand.valid = false; }

void espnow_pair_stop() {
  pairing = false;
  if (cand.valid && slotOf(cand.mac) < 0 && esp_now_is_peer_exist(cand.mac)) esp_now_del_peer(cand.mac);
  cand.valid = false;
}

bool espnow_pair_found(uint8_t mac[6], int8_t *rssi, uint16_t *fw, uint8_t *flags) {
  if (!pairing || !cand.valid) return false;
  memcpy(mac, cand.mac, 6);
  *rssi = cand.rssi; *fw = cand.fw; *flags = cand.flags;
  return true;
}

bool espnow_pair_accept(int slot) {
  if (!started || !pairing || !cand.valid || slot < 0 || slot >= N_FC || fc[slot].paired) return false;
  MsgPairAccept a;
  fcHdrInit(a.h, MSG_PAIR_ACCEPT);
  esp_fill_random(a.key, 16);
  a.channel = (uint8_t)wifi_channel();
  fc_pair(slot, cand.mac);
  if (cand.name[0]) strlcpy(fc[slot].name, cand.name, sizeof fc[slot].name);  // the node brings its own name
  fc_set_key(slot, a.key);  // also saves the name
  memset(&infos[slot], 0, sizeof infos[slot]);
  lastAction[slot] = 0xFF;
  send(cand.mac, &a, sizeof a);  // still through the plain peer: the node has no key yet
  pendingEnc.valid = true;       // a moment later the plain peer is replaced by the encrypted one
  pendingEnc.slot = slot;
  pendingEnc.at = millis();
  memcpy(pendingEnc.mac, cand.mac, 6);
  pairing = false;
  cand.valid = false;
  return true;
}

void espnow_unpair(int slot) {
  if (slot < 0 || slot >= N_FC || !fc[slot].paired) return;
  if (started && fc[slot].hasKey) {
    MsgUnpair u;
    fcHdrInit(u.h, MSG_UNPAIR);
    send(fc[slot].mac, &u, sizeof u);
    pendingDel.valid = true;
    pendingDel.at = millis();
    memcpy(pendingDel.mac, fc[slot].mac, 6);
  }
}

void espnow_tick() {
  if (!started) return;
  // 1) frames from the Wi-Fi task
  for (;;) {
    RxItem it;
    portENTER_CRITICAL(&qMux);
    bool have = qTail != qHead;
    if (have) { it = rxq[qTail]; qTail = (qTail + 1) % 10; }
    portEXIT_CRITICAL(&qMux);
    if (!have) break;
    handle(it.mac, it.data, it.len, it.rssi);
  }
  uint32_t now = millis();
  // 2) a pairing candidate that stopped talking is gone (a node in pairing mode repeats HELLO every second)
  if (cand.valid && now - cand.at > 5000) cand.valid = false;
  // 3) peer housekeeping
  if (pendingEnc.valid && now - pendingEnc.at > 400) {
    pendingEnc.valid = false;
    if (fc[pendingEnc.slot].paired && fc[pendingEnc.slot].hasKey) addPeer(pendingEnc.mac, fc[pendingEnc.slot].key);
  }
  if (pendingDel.valid && now - pendingDel.at > 400) {
    pendingDel.valid = false;
    if (slotOf(pendingDel.mac) < 0 && esp_now_is_peer_exist(pendingDel.mac)) esp_now_del_peer(pendingDel.mac);
  }
  // 4) thermostat output changed, or the node does not do what we asked: push the command again
  for (int i = 0; i < N_FC; i++) {
    if (!fc[i].paired || !fc[i].hasKey || fc_link(i) != FC_ONLINE) continue;
    bool changed = fc_out[i].action != lastAction[i] || fc_out[i].fan != lastFan[i];
    bool mismatch = (infos[i].action != fc_out[i].action || infos[i].fan != fc_out[i].fan) && now - lastCmdAt[i] > 3000;
    if (changed || mismatch) sendCmd(i);
  }
}
