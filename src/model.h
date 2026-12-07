// Fancoil / node model: the single source of truth the UI reads and the radio layer (ESP-NOW) will feed.
// Saved to NVS: pairing, name, target, power, mode, fan, plus the global automation flag and broker string.
// Live only (never saved): measured temperature, RSSI, time of the last packet.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define FAN_PTS 6            // most points on a fan curve
#define N_FC 6               // fancoil slots; 6 is the most, ESP-NOW allows 6 encrypted peers and every node is one
#define FC_NAME_LEN 20
#define FC_OFFLINE_MS 35000UL  // no packet for this long = offline (nodes will beat every ~10 s)
#define FC_EXT_MS 180000UL     // an external (Home Assistant) temperature older than this is dropped: back to the node's own sensor

enum FcLink { FC_ONLINE = 0, FC_OFFLINE = 1, FC_UNPAIRED = 2 };

struct Fancoil {
  // saved
  char name[FC_NAME_LEN];
  bool paired;
  uint8_t mac[6];
  float target;
  bool on;
  uint8_t mode;  // 0 heat, 1 cool, 2 fan, 3 auto
  uint8_t fan;   // 0 auto, 1 low, 2 med, 3 high
  // per-fancoil options (More screen)
  uint8_t fanN;      // fan curve (fan speed on Auto): a line through fanN points (1..FAN_PTS), in order along the distance axis ...
  float fanX[FAN_PTS];    // ... how far from the setpoint (degrees) each point is ...
  uint8_t fanL[FAN_PTS];  // ... and which speed line it sits on (0 off, 1 low, 2 medium, 3 high). The line is flat before the first and after the last point
  float calOffset;  // added to the measured temperature (shown and used for control)
  bool relMirror;    // copy on/mode/target/fan from the fancoil in mirrorOf
  int8_t mirrorOf;   // slot that this one mirrors while relMirror is on (-1 = none)
  bool wide;         // Home card: false = auto (two cards share a page), true = the card takes a whole page
  bool relLock;      // ignore the controls while the fancoil is off
  bool extOn;        // use the temperature Home Assistant sends (when fresh) instead of the node's own sensor
  // radio link
  uint8_t key[16];   // ESP-NOW link key shared with the node (set at pairing)
  bool hasKey;
  // live
  float now;       // measured by the node; NAN until the first report
  int8_t rssi;
  uint32_t lastSeen;  // millis() of the last packet, 0 = nothing since boot
  float extT;         // temperature pushed by Home Assistant; NAN = none yet
  uint32_t extAt;     // millis() of the last push, 0 = none since boot
  bool fake;          // dev only: a fake node made with the serial command K; never saved, never published
};

extern Fancoil fc[N_FC];
#define FAN_CURVE_STEP 0.1f    // the fan curve points move in these steps ...
#define FAN_CURVE_GAP 0.5f     // ... stay at least this far apart ...
#define FAN_CURVE_MAX 6.0f     // ... and the last one can be at most this far from the setpoint

extern bool g_localAuto;   // "Local automations": false = schedules are off (the thermostats and their auto mode keep working)
extern char g_broker[40];  // MQTT "host:port"
extern char g_mqttUser[32], g_mqttPass[48];  // MQTT login (typed on the CYD, kept only in its NVS)
extern bool g_mqttDiscovery;  // publish Home Assistant discovery

void model_init();                 // load from NVS (call once at boot, before the UI)
void model_reset();                // dev: forget everything saved here (pairing, names, settings)
void model_tick();                 // call from loop(): writes changed fancoils ~2 s after the last edit
void model_touch(int i);           // a saved field of fancoil i changed
void model_save_settings();        // g_localAuto / g_broker changed
void model_bump();                 // something changed behind the UI's back: refresh it
uint32_t model_rev();              // grows whenever data changes behind the UI's back (reports, pairing)

enum TempSrc { TS_NONE = 0, TS_NODE = 1, TS_EXT = 2 };
float fc_temp(int i);              // the temperature in use: Home Assistant's when fresh, else the node's + calibration offset; NAN when there is none
int fc_temp_src(int i);            // TempSrc
bool fc_ext_lost(int i);           // Home Assistant used to send a temperature and stopped: running on the node's sensor
void fc_ext_set(int i, float t);   // Home Assistant pushed a temperature
void fc_mirror_now(int i);         // copy the other fancoil's on/mode/target/fan into i (when relMirror is switched on)

int fc_link(int i);                // FcLink
void fc_node_id(int i, char *out, size_t n);    // "fancoil-3A7F" from the MAC
void fc_seen_text(int i, char *out, size_t n);  // "seen 2 h ago" / "no data yet"
int fc_free_slot();                // first unpaired slot or -1
int fc_paired_count();
void fc_swap(int a, int b);        // two fancoils change places (order on Home); everything saved
void fc_mirror_cycle(int i);       // Relations > Mirror: off -> the next other paired fancoil -> ... -> off
void fc_fake(int slot, const char *name);  // dev: a fake paired fancoil in a free slot (never saved or published)
void fc_unfake_all();              // dev: remove all fake fancoils
void fc_pair(int i, const uint8_t mac[6]);
void fc_set_key(int i, const uint8_t key[16]);
void fc_unpair(int i);
void fc_report(int i, float now, int8_t rssi);  // a packet from the node arrived
