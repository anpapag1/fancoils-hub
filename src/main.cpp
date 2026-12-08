// Hardware + LVGL glue. UI code is in ui.cpp; board helpers are in hw.h.
#include <Arduino.h>
#include <Preferences.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include "ota.h"
#include <XPT2046_Touchscreen.h>
#include <lvgl.h>
#include "clock.h"
#include "espnow_hub.h"
#include "hw.h"
#include "model.h"
#include "mqtt_hub.h"
#include "schedule.h"
#include "splash_logo.h"
#include "thermo.h"
#include "ui.h"
#include "wifi_mgr.h"

#define TOUCH_CLK 25
#define TOUCH_MOSI 32
#define TOUCH_MISO 39
#define TOUCH_CS 33
#define TOUCH_IRQ 36

// Raw touch range -> pixels. Tune these if taps land off target (set TOUCH_DEBUG 1 to log raw values).
#define TOUCH_DEBUG 0
static const int TS_X_MIN = 200, TS_X_MAX = 3700, TS_Y_MIN = 240, TS_Y_MAX = 3800;

static const int SCREEN_W = 320, SCREEN_H = 240;
static uint8_t drawBuf[SCREEN_W * 40 * 2] __attribute__((aligned(4)));  // 40 lines, RGB565

TFT_eSPI tft;
XPT2046_Touchscreen ts(TOUCH_CS, TOUCH_IRQ);

// Dev helpers over serial (921600 baud): "s" streams the rendered screen, "t x y" injects a tap, "M1" mirrors the screen.
static volatile bool g_cap = false;
static volatile bool g_mirror = false, g_mirrorDirty = false, fakeDown = false;
static volatile int fakeX = 0, fakeY = 0;
static volatile uint32_t fakeUntil = 0;

static void flush_cb(lv_display_t *disp, const lv_area_t *a, uint8_t *px) {
  uint32_t w = lv_area_get_width(a), h = lv_area_get_height(a);
  bool send = g_cap;
  if (g_mirror && !g_cap) {
    if (lv_anim_count_running() == 0) send = true; else g_mirrorDirty = true;
  }
  if (send) {  // chunk: 'S','N', x1,y1,w,h (uint16 LE), then RGB565 pixels
    uint16_t hdr[4] = {(uint16_t)a->x1, (uint16_t)a->y1, (uint16_t)w, (uint16_t)h};
    Serial.write('S'); Serial.write('N');
    Serial.write((uint8_t *)hdr, sizeof hdr);
    Serial.write(px, w * h * 2);
  }
  tft.startWrite();
  tft.setAddrWindow(a->x1, a->y1, w, h);
  tft.pushColors((uint16_t *)px, w * h, true);  // true = swap bytes for the panel
  tft.endWrite();
  lv_display_flush_ready(disp);
}

// The XPT2046 is noisy: the first sample after a touch is often off, the contact drops out for a read or two in the middle of a drag, and the
// position jitters a few pixels. Unfiltered, a drag turns into a release (a tap on whatever was under the finger) or never starts scrolling.
static void touch_cb(lv_indev_t *indev, lv_indev_data_t *d) {
  static bool down = false;     // what LVGL was told last
  static uint8_t seen = 0;      // consecutive samples of this touch
  static uint32_t lostAt = 0;   // last time the panel really reported a touch
  static int fx = 0, fy = 0;    // filtered position
  bool raw = false, injected = false;
  int px = 0, py = 0;
  if (fakeDown || (int32_t)(fakeUntil - millis()) > 0) {  // injected tap / remote drag: already clean
    raw = injected = true; px = fakeX; py = fakeY;
  } else if (ts.tirqTouched() && ts.touched()) {
    TS_Point p = ts.getPoint();
    px = constrain(map(p.x, TS_X_MIN, TS_X_MAX, 0, SCREEN_W - 1), 0, SCREEN_W - 1);
    py = constrain(map(p.y, TS_Y_MIN, TS_Y_MAX, 0, SCREEN_H - 1), 0, SCREEN_H - 1);
    raw = true;
#if TOUCH_DEBUG
    Serial.printf("touch raw(%d,%d) -> px(%d,%d)
", p.x, p.y, px, py);
#endif
  }
  bool pressed = false;
  if (raw) {
    lostAt = millis();
    if (injected) { fx = px; fy = py; seen = 2; }
    else if (seen == 0) { fx = px; fy = py; seen = 1; }               // the first sample is not trusted: wait for the second
    else if (seen == 1) { fx = px; fy = py; seen = 2; }
    else { if (abs(px - fx) > 1) fx = (fx + px + 1) / 2; if (abs(py - fy) > 1) fy = (fy + py + 1) / 2; }  // light smoothing, no jitter
    pressed = seen >= 2;
  } else if (down && millis() - lostAt < 60) {
    pressed = true;                                                     // a short drop-out inside a touch is not a release
  } else {
    seen = 0;
  }
  if (ui_activity(pressed)) pressed = false;  // the press that wakes a dark screen is not a UI press
  static int ox = 0, oy = 0;
  static bool keep = false, cancelled = false;
  if (pressed && !down) { ox = fx; oy = fy; cancelled = false; keep = ui_touch_keeps_press(fx, fy); }
  if (pressed && !cancelled && !keep && (abs(fx - ox) > 14 || abs(fy - oy) > 14) && !lv_indev_get_scroll_obj(indev)) {
    lv_indev_wait_release(indev);  // dragged where nothing scrolls: the release is not a tap on what was under the finger at the start
    cancelled = true;
  }
  down = pressed;
  d->point.x = fx;  // the last position stays on release: LVGL reads it then (sliders!)
  d->point.y = fy;
  d->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

// Standard ILI9341 gamma tables: fixes the colour cast of mid-tones on this panel variant.
static void panelCmd(uint8_t cmd, const uint8_t *d, int n) {
  tft.writecommand(cmd);
  for (int i = 0; i < n; i++) tft.writedata(d[i]);
}
static void applyGamma() {
  static const uint8_t e0[15] = {0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00};
  static const uint8_t e1[15] = {0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F};
  uint8_t curve = 0x01;
  panelCmd(0x26, &curve, 1);
  panelCmd(0xE0, e0, 15);
  panelCmd(0xE1, e1, 15);
}

// Runs inside the Arduino core start-up, before setup(): keep the backlight off so the panel's random memory is never seen.
extern "C" void initVariant() {
  pinMode(PIN_BL, OUTPUT);
  digitalWrite(PIN_BL, LOW);
}

// Boot splash drawn straight on the panel (before LVGL exists): the logo from tools/make_splash.py, in the theme the UI will open with.
static void splash() {
  bool light = true;  // same default as the UI (ui.cpp: "light" in namespace "cyd")
  Preferences p;
  if (p.begin("cyd", true)) { light = p.getBool("light", true); p.end(); }
  tft.fillScreen(light ? tft.color565(0xFF, 0xF8, 0xF3) : tft.color565(0x0A, 0x08, 0x06));
  tft.setSwapBytes(true);
  tft.pushImage((SCREEN_W - SPLASH_W) / 2, (SCREEN_H - SPLASH_H) / 2, SPLASH_W, SPLASH_H, light ? SPLASH_LIGHT : SPLASH_DARK);
  tft.setSwapBytes(false);
}

void setup() {
  Serial.begin(921600);
  wifi_init();  // first: the radio needs a big contiguous chunk of heap before the UI takes its share
  tft.init();               // (no TFT_BL in the build flags: the library leaves the backlight alone)
  tft.invertDisplay(true);  // this panel variant needs it for correct colors
  applyGamma();
  tft.setRotation(1);       // landscape 320x240
  splash();                 // the panel is black-filled and drawn before the light comes on
  hw_init();                // backlight on
  pinMode(PIN_BOOT, INPUT_PULLUP);
  uint32_t splashAt = millis();

  SPI.begin(TOUCH_CLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);  // global SPI = VSPI; display uses HSPI
  ts.begin();
  ts.setRotation(1);

  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });

  lv_display_t *disp = lv_display_create(SCREEN_W, SCREEN_H);
  lv_display_set_flush_cb(disp, flush_cb);
  lv_display_set_buffers(disp, drawBuf, NULL, sizeof(drawBuf), LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t *indev = lv_indev_create();
  lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(indev, touch_cb);
  lv_timer_set_period(lv_indev_get_read_timer(indev), 15);   // sample the finger twice as often as the default 30 ms: drags follow better
  lv_indev_set_scroll_limit(indev, 8);   // a drag starts after 8 px (10 by default) and then cancels the tap

  model_init();
  sched_init();
  espnow_init();
  mqtt_init();
  clock_init();
  ui_init();
  while (millis() - splashAt < 1500) delay(10);  // the logo stays up for a moment; Home is drawn by the first loop()
  Serial.println("LVGL ready");
}

// ---- serial dev commands (used by tools/cyd.py, tools/mirror.py and by hand) ----
static void runCmd(const char *c) {
  if (c[0] == 's') {  // screenshot: streams the rendered screen
    g_cap = true;
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    g_cap = false;
    Serial.write("DONE", 4);
  } else if (c[0] == 'M') {  // "M1" start mirroring, "M0" stop
    g_mirror = c[1] == '1';
    if (g_mirror) g_mirrorDirty = true;
  } else if (c[0] == 'D') {  // remote touch down / move: "D x y"
    int x, y;
    if (sscanf(c + 1, "%d %d", &x, &y) == 2) { fakeX = x; fakeY = y; fakeDown = true; }
  } else if (c[0] == 'U') {  // remote touch up
    fakeDown = false;
  } else if (c[0] == 't') {  // "t x y": a tap
    int x, y;
    if (sscanf(c + 1, "%d %d", &x, &y) == 2) { fakeX = x; fakeY = y; fakeUntil = millis() + 150; }
    Serial.println("ok");
  } else if (c[0] == 'm') {  // "ml" light theme, "md" dark
    ui_set_theme(c[1] == 'l');
    Serial.println("ok");
  } else if (c[0] == 'T') {  // "T dimSeconds level offSeconds" (testing the display sleep)
    int a = 0, l = 20, o = 0;
    sscanf(c + 1, "%d %d %d", &a, &l, &o);
    ui_set_power(a, l, o);
  } else if (c[0] == 'S') {  // like T but persisted (restore settings)
    int a = 0, l = 20, o = 0;
    sscanf(c + 1, "%d %d %d", &a, &l, &o);
    ui_set_power(a, l, o);
    ui_save_power();
  } else if (c[0] == 'P') {  // "P L 7 FFB784": theme (L/D), colour token index, hex (colour editor)
    char th = 'L'; int idx = 0; unsigned hx = 0;
    if (sscanf(c + 1, " %c %d %x", &th, &idx, &hx) == 3) ui_set_token(th == 'L', idx, hx);
    Serial.println("ok");
  } else if (c[0] == 'Q') {  // dump the colour palettes
    ui_dump_palettes();
  } else if (c[0] == 'o') {  // open the colour editor (hidden from the UI)
    ui_open_colors();
  } else if (c[0] == 'B') {  // dev: press the BOOT button
    ui_screen_toggle();
    Serial.printf("POWER state=%d\n", ui_power_state());
  } else if (c[0] == 'g') {  // display power + Wi-Fi diagnostics
    Serial.printf("POWER state=%d duty=%d\n", ui_power_state(), (int)ledcRead(0));
    ui_dump_power();
    Serial.printf("WIFI mode=%d status=%d scan=%d state=%d heap=%u maxblock=%u\n", (int)WiFi.getMode(), (int)WiFi.status(), (int)WiFi.scanComplete(), wifi_state(), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    Serial.printf("WIFICH channel=%d\n", wifi_channel());
  } else if (c[0] == 'N') {  // network self-test: DNS + HTTP
    char b[220];
    wifi_probe(b, sizeof b);
    Serial.printf("NET %s\n", b);
  } else if (c[0] == 'K') {  // dev: "K slot name" makes a fake fancoil (never saved or published), "K slot -" removes it, "K" removes all fake ones
    int sl = -1;
    char nm[24] = "";
    int n = sscanf(c + 1, "%d %23[^\n]", &sl, nm);
    if (n <= 0) fc_unfake_all();
    else if (sl >= 0 && sl < N_FC) {
      if (n >= 2 && !strcmp(nm, "-")) { if (fc[sl].fake) fc_unpair(sl); }
      else if (n >= 2 && !strcmp(nm, "!")) fc_unpair(sl);  // dev: forget a slot at once, without telling the node
      else fc_fake(sl, n >= 2 ? nm : "Fake");
    }
    Serial.printf("fancoils paired: %d\n", fc_paired_count());
  } else if (c[0] == 'V') {  // dev: "V mask" hides the fancoils in these slots (bit i = slot i) on Home only, to test the layouts
    ui_debug_hide((uint8_t)strtoul(c + 1, NULL, 0));
    Serial.println("ok");
  } else if (c[0] == 'F') {  // "F slot temp rssi" fakes a packet from a node; "F slot" prints the model
    int sl = -1, rs = -50; float tp = 20.0f;
    int n = sscanf(c + 1, "%d %f %d", &sl, &tp, &rs);
    if (sl >= 0 && sl < N_FC) {
      if (n >= 2) fc_report(sl, tp, (int8_t)rs);
      Fancoil &f = fc[sl];
      char cs[80]; int cl = 0; for (int j = 0; j < f.fanN; j++) cl += snprintf(cs + cl, sizeof cs - cl, "%s%.1f:%d", j ? "/" : "", f.fanX[j], f.fanL[j]);
      Serial.printf("FC%d name=%s paired=%d link=%d now=%.1f target=%.1f on=%d mode=%d fan=%d rssi=%d auto=%d broker=%s act=%d outfan=%d status=%s cal=%.1f curve=%s rel=%d src=%d lost=%d ext=%d\n", sl, f.name, f.paired, fc_link(sl),
                    f.now, f.target, f.on, f.mode, f.fan, f.rssi, g_localAuto, g_broker,
                    fc_out[sl].action, fc_out[sl].fan, thermo_status(sl), f.calOffset, cs,
                    f.relMirror, fc_temp_src(sl), fc_ext_lost(sl), f.extOn);
    }
  } else if (c[0] == 'X') {  // "X slot temp" pretends Home Assistant pushed an external temperature
    int sl = -1; float tp = NAN;
    if (sscanf(c + 1, "%d %f", &sl, &tp) == 2 && sl >= 0 && sl < N_FC) { fc_ext_set(sl, tp); Serial.println("ok"); }
  } else if (c[0] == 'J') {  // "J 1" logs ESP-NOW traffic
    espnow_set_log(c[1] && atoi(c + 1));
  } else if (c[0] == 'I') {  // "I <mac 12 hex> <payload hex> [rssi]" injects a received ESP-NOW frame
    char mh[16] = {0}, ph[100] = {0};
    int rs = -50;
    if (sscanf(c + 1, "%12s %99s %d", mh, ph, &rs) >= 2) {
      uint8_t mac[6], pl[48];
      auto hx = [](const char *s, uint8_t *out, int n) { for (int i = 0; i < n; i++) { unsigned v = 0; sscanf(s + 2 * i, "%2x", &v); out[i] = (uint8_t)v; } };
      int pn = strlen(ph) / 2;
      if (strlen(mh) == 12 && pn > 0 && pn <= 48) { hx(mh, mac, 6); hx(ph, pl, pn); espnow_inject(mac, pl, pn, (int8_t)rs); }
    }
  } else if (c[0] == 'H') {  // "H hh mm" pretends it is hh:mm:50 today (schedule tests); "H" prints the clock
    int hh = -1, mm = 0;
    if (sscanf(c + 1, "%d %d", &hh, &mm) == 2) clock_debug_set(hh, mm);
    struct tm t;
    if (clock_now(&t)) Serial.printf("TIME %04d-%02d-%02d %02d:%02d:%02d zone=%s\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, clock_zone_name(clock_zone()));
    else Serial.printf("TIME not set\n");
  } else if (c[0] == 'Z') {  // wipe the saved fancoils, settings (incl. MQTT login) and schedules, then reboot (Wi-Fi, display and time zone stay)
    model_reset();
    sched_reset();
    ESP.restart();
  }
}

// The BOOT button (GPIO0, active low) turns the screen off and on. A touch also wakes it.
static void pollBootButton() {
  static bool was = false;
  static uint32_t at = 0;
  bool now = digitalRead(PIN_BOOT) == LOW;
  if (now == was || millis() - at < 40) return;  // 40 ms debounce
  at = millis();
  was = now;
  if (now) ui_screen_toggle();
}

static void pollSerial() {
  static char buf[128]; static int n = 0;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { buf[n] = 0; if (n) runCmd(buf); n = 0; }
    else if (n < 127) buf[n++] = ch;
  }
}

void loop() {
  pollSerial();
  if (g_mirror && g_mirrorDirty && lv_anim_count_running() == 0) {
    g_mirrorDirty = false;
    g_cap = true;                       // full refresh through the capture path
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    g_cap = false;
  }
  lv_timer_handler();
  pollBootButton();
  ui_power_tick();
  wifi_tick();
  model_tick();
  clock_tick();
  sched_tick();
  thermo_tick();
  espnow_tick();
  mqtt_tick();
  ota_tick();
  delay(5);
}
