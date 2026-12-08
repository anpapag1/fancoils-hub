// UI ported from the Figma design (Home, Detail, More, Settings), 320x240.
// Fake data for now: the model below is what ESP-NOW / Home Assistant will drive later.
#include <Arduino.h>
#include <Preferences.h>
#include <lvgl.h>
#include <stdio.h>
#include "fonts.h"
#include "hw.h"
#include "model.h"
#include "thermo.h"
#include "clock.h"
#include "schedule.h"
#include "espnow_hub.h"
#include "mqtt_hub.h"
#include "fc_proto.h"
#include "wifi_mgr.h"
#include "ui.h"

// A drag that cannot scroll anything must not end as a tap on the widget it started on. main.cpp cancels such a press (touch_cb), except on
// widgets that are dragged themselves: they carry this flag (sliders are recognised by their class).
#define KEEP_PRESS LV_OBJ_FLAG_USER_1
bool ui_touch_keeps_press(int x, int y) {
  lv_point_t p = {x, y};
  lv_obj_t *o = lv_indev_search_obj(lv_layer_top(), &p);
  if (!o) o = lv_indev_search_obj(lv_screen_active(), &p);
  for (; o; o = lv_obj_get_parent(o))
    if (lv_obj_has_flag(o, KEEP_PRESS) || lv_obj_check_type(o, &lv_slider_class)) return true;
  return false;
}

static void openColorList();

// ---- design tokens (Figma: "M3 Expressive / Dark"; light palette is the same roles, inverted) ----
struct Palette {
  uint32_t surface, cont, high, highest, onSurf, onVar, outlineV, primary, onPrimary, primCont, onPrimCont,
      secCont, onSecCont, disText, disBorder;
};
// Defaults = the colours tuned on the real panel (Settings > Colors). The Figma originals differ because this LCD
// shifts colours towards blue/pink; Figma values stay the design reference.
static const Palette DARK_DEF = {0x0A0806, 0x2B231D, 0x382E25, 0x433C34, 0xFFF4EC, 0xE2D3C6, 0x6B6056, 0xFFCC45,
                                 0x4D2600, 0xCC3F05, 0xFFFFFF, 0x5B3B2A, 0xF4C4A1, 0x7D7066, 0x3B352F};
static const Palette LIGHT_DEF = {0xFFF8F3, 0xF0EBD6, 0xE7D4C1, 0xDCC7B7, 0x1E1410, 0x4F4037, 0xB09C8D, 0xE85F2B,
                                  0xFFFFFF, 0xFFD9BF, 0x3A1B00, 0xE7C4A7, 0x3B2A1E, 0xA39485, 0xD3C4B7};
static Palette DARK_P = DARK_DEF, LIGHT_P = LIGHT_DEF;  // working copies, overridden from NVS
static const Palette *P = &LIGHT_P;
#define SURFACE (P->surface)
#define CONT (P->cont)
#define T_HIGH (P->high)
#define T_HIGHEST (P->highest)
#define ON_SURF (P->onSurf)
#define ON_VAR (P->onVar)
#define OUTLINE_V (P->outlineV)
#define PRIMARY (P->primary)
#define ON_PRIMARY (P->onPrimary)
#define PRIM_CONT (P->primCont)
#define ON_PRIM_CONT (P->onPrimCont)
#define SEC_CONT (P->secCont)
#define ON_SEC_CONT (P->onSecCont)
#define DIS_TEXT (P->disText)
#define DIS_BORDER (P->disBorder)
#define C(x) lv_color_hex(x)

// ---- model ----
static int cur = 0;

static const char *MODE_ICON[4] = {IC_FLAME, IC_SNOW, IC_FAN, IC_AUTO};
static const char *MODE_NAME[4] = {"Heat", "Cool", "Fan", "Auto"};
static const char *FAN_NAME[4] = {"Auto", "Low", "Med", "High"};
static const char *FAN_SHORT[4] = {"Auto", "Low", "Med", "High"};  // Home card fan button

static lv_obj_t *scrHome, *scrDetail, *scrMore, *scrSettings;  // core screens: always alive
// every other screen is built when it opens and deleted when it is left (heap budget); use the scrXxx names
static lv_obj_t *scrDisplay_, *scrRelations_, *scrSchedule_, *scrSchedEdit_, *scrSchedClone_, *scrCurve_, *scrCalib_, *scrEspNow_, *scrPairSearch_, *scrPairFound_, *scrHA_, *scrWifi_, *scrText_, *scrTime_;
static void buildDisplay();
static void buildRelations();
static void buildSchedule();
static void buildSchedEdit();
static void buildSchedClone();
static void buildCurve();
static void buildCalib();
static void buildEspNow();
static void buildPairSearch();
static void buildPairFound();
static void buildHA();
static void buildWifi();
static void buildText();
static void buildTime();
static lv_obj_t *getScr(lv_obj_t **slot, void (*b)()) { if (!*slot) b(); return *slot; }
#define scrDisplay getScr(&scrDisplay_, buildDisplay)
#define scrRelations getScr(&scrRelations_, buildRelations)
#define scrSchedule getScr(&scrSchedule_, buildSchedule)
#define scrSchedEdit getScr(&scrSchedEdit_, buildSchedEdit)
#define scrSchedClone getScr(&scrSchedClone_, buildSchedClone)
#define scrCurve getScr(&scrCurve_, buildCurve)
#define scrCalib getScr(&scrCalib_, buildCalib)
#define scrEspNow getScr(&scrEspNow_, buildEspNow)
#define scrPairSearch getScr(&scrPairSearch_, buildPairSearch)
#define scrPairFound getScr(&scrPairFound_, buildPairFound)
#define scrHA getScr(&scrHA_, buildHA)
#define scrWifi getScr(&scrWifi_, buildWifi)
#define scrText getScr(&scrText_, buildText)
#define scrTime getScr(&scrTime_, buildTime)
static lv_obj_t **const LAZY_SLOTS[] = {&scrDisplay_, &scrRelations_, &scrSchedule_, &scrSchedEdit_, &scrSchedClone_, &scrCurve_, &scrCalib_, &scrEspNow_, &scrPairSearch_, &scrPairFound_, &scrHA_, &scrWifi_, &scrText_, &scrTime_};
static void screenGone(lv_obj_t *s);
static void dialogShow(const char *title, const char *bodyText, const char *cancelL, const char *okL, void (*ok)(), void (*cancel)());
static lv_obj_t *homeClock = NULL, *setTimeSub = NULL, *timeList = NULL, *timeSub = NULL;  // clock labels (Home, Settings, Time screen)
static void openTile(lv_event_t *e);
static void autoDialogOpen(lv_obj_t *sw);
static lv_obj_t *setHaSub, *haBarSub, *haWifiSub, *wifiSubLbl;
static void wifiPasswordEntered(const char *pass);
static Preferences prefs;
static bool lightTheme = true;
static int brightness = 100;  // percent

// ---- small widget helpers ----
static lv_obj_t *node(lv_obj_t *p, int w, int h) {  // plain, non-clickable container
  lv_obj_t *o = lv_obj_create(p);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_set_size(o, w, h);
  return o;
}
static void flex(lv_obj_t *o, lv_flex_flow_t flow, lv_flex_align_t main, lv_flex_align_t cross, int gap = 0) {
  lv_obj_set_flex_flow(o, flow);
  lv_obj_set_flex_align(o, main, cross, cross);
  lv_obj_set_style_pad_gap(o, gap, 0);
}
static lv_obj_t *lbl(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t color = 0) {
  lv_obj_t *l = lv_label_create(p);
  lv_label_set_text(l, t);
  lv_obj_set_style_text_font(l, f, 0);
  if (color) lv_obj_set_style_text_color(l, C(color), 0);
  return l;
}
static void setState(lv_obj_t *o, lv_state_t s, bool on) { if (on) lv_obj_add_state(o, s); else lv_obj_remove_state(o, s); }
// A thin bar on the right edge of a list that does not fit: shows there is more below.
static void scrollCue(lv_obj_t *o) {
  lv_obj_set_scrollbar_mode(o, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_bg_opa(o, LV_OPA_70, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(o, C(OUTLINE_V), LV_PART_SCROLLBAR);
  lv_obj_set_style_width(o, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(o, 2, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_right(o, 0, LV_PART_SCROLLBAR);
}

// Surface: fill + optional outline. Pressed state darkens. "on*" values style the CHECKED state.
static void paint(lv_obj_t *o, uint32_t bg, uint32_t fg, int r, bool outline, uint32_t bgOn = 0, uint32_t fgOn = 0, int rOn = -1) {
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(o, C(bg), 0);
  lv_obj_set_style_radius(o, r, 0);
  lv_obj_set_style_text_color(o, C(fg), 0);
  lv_obj_set_style_border_width(o, outline ? 1 : 0, 0);
  lv_obj_set_style_border_color(o, C(OUTLINE_V), 0);
  lv_obj_set_style_bg_color(o, lv_color_darken(C(bg), LV_OPA_20), LV_STATE_PRESSED);
  if (bgOn) {
    lv_obj_set_style_bg_color(o, C(bgOn), LV_STATE_CHECKED);
    lv_obj_set_style_text_color(o, C(fgOn), LV_STATE_CHECKED);
    lv_obj_set_style_border_color(o, C(bgOn), LV_STATE_CHECKED);
    if (rOn >= 0) lv_obj_set_style_radius(o, rOn, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(o, lv_color_darken(C(bgOn), LV_OPA_20), (lv_state_t)(LV_STATE_CHECKED | LV_STATE_PRESSED));
  }
}
static lv_obj_t *button(lv_obj_t *p, int w, int h, int gap = 6) {
  lv_obj_t *b = lv_obj_create(p);
  lv_obj_remove_style_all(b);
  lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(b, w, h);
  flex(b, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, gap);
  return b;
}
static lv_obj_t *iconBtn(lv_obj_t *p, int size, const char *icon, const lv_font_t *f, uint32_t bg, uint32_t fg, bool outline = true) {
  lv_obj_t *b = button(p, size, size, 0);
  paint(b, bg, fg, size / 2, outline);
  lbl(b, icon, f);
  return b;
}
static lv_obj_t *newScreen() {
  lv_obj_t *s = lv_obj_create(NULL);
  lv_obj_remove_style_all(s);
  lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(s, C(SURFACE), 0);
  lv_obj_set_style_text_color(s, C(ON_SURF), 0);
  lv_obj_set_style_pad_all(s, 12, 0);
  flex(s, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 8);
  return s;
}
static lv_obj_t *topBar(lv_obj_t *s) {
  lv_obj_t *b = node(s, LV_PCT(100), 40);
  flex(b, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 10);
  return b;
}
static void go(lv_obj_t *scr, bool /*forward*/) {
  lv_obj_t *old = lv_screen_active();
  bool del = false;
  if (old != scr) for (lv_obj_t **p : LAZY_SLOTS) if (*p == old) { del = true; break; }
  lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_FADE_IN, 180, 0, del);  // del: free the screen we leave once the fade is done
  if (del) for (lv_obj_t **p : LAZY_SLOTS) if (*p == old) { screenGone(old); *p = NULL; }
}

// ---- Home ----
static lv_obj_t *espSub = NULL;  // Connections > Fan coils subtitle (only while that screen exists)
static lv_obj_t *homeHint = NULL;  // shown on Home while no fancoil is paired
static lv_obj_t *homePages = NULL, *homeDots = NULL;
static int homeSig = -1;           // what the pages were built for: which slots are paired and which are wide
static uint8_t homeHideMask = 0;   // dev: slots hidden from Home (serial V), to test the layouts
static bool onHome(int i) { return fc[i].paired && !((homeHideMask >> i) & 1); }
static int homeCount() { int n = 0; for (int i = 0; i < N_FC; i++) n += onHome(i); return n; }
static int homeSigNow() { int v = 0; for (int i = 0; i < N_FC; i++) v = v * 4 + (onHome(i) ? 1 : 0) + (onHome(i) && fc[i].wide ? 2 : 0); return v; }
void ui_debug_hide(uint8_t mask) { homeHideMask = mask; }
static lv_obj_t *moreTile[4], *moreNote[4];  // More tiles; Schedule goes grey while Local automations is off
static lv_obj_t *autoRowSw = NULL, *autoRowSub = NULL;  // Settings > Local automations switch and its subtitle

struct CardW { lv_obj_t *card, *name, *temp, *modeIcon, *target, *power, *fanBtn, *fanLbl; bool full; };
static CardW cw[N_FC];  // the card of each fancoil that is on Home (card = NULL otherwise)
static lv_obj_t *dName, *dNow, *dPower, *dPowerLbl, *dSet, *dMode[4], *dFan[4], *dMinus, *dPlus, *dModes, *dFans, *dSetRow, *dMoreBtn, *dTitle;
// The Fancoil screen also edits the action of a schedule: then it shows and changes dA, not the fancoil (More is hidden, the name cannot be renamed)
struct Act { bool on; uint8_t mode, fan; float target; };
static bool dDraft = false;
static Act dA = {true, 0, 0, 22.0f};
static char dDraftSub[24];  // "Schedule 06:30"
static Act actNow() { return dDraft ? dA : Act{fc[cur].on, fc[cur].mode, fc[cur].fan, fc[cur].target}; }
// Detail controls that do nothing right now (offline or unpaired) are dimmed
static bool detailLocked(int i) { return !dDraft && fc_link(i) != FC_ONLINE; }

static void espSubText(char *es, size_t n) {  // Connections > Fan coils: "2 paired · ch 7"
  int c = fc_paired_count();
  if (wifi_state() == WS_CONNECTED) snprintf(es, n, "%d paired · ch %d", c, wifi_channel());
  else snprintf(es, n, "%d paired · Wi-Fi off", c);
}
static void connSubText(char *b, size_t n) { snprintf(b, n, "%s · %d paired", mqtt_state_text(), fc_paired_count()); }  // Settings > Connections

static void refreshAll() {
  char b[32];
  if (homeHint) { if (homeCount() == 0) lv_obj_remove_flag(homeHint, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(homeHint, LV_OBJ_FLAG_HIDDEN); }
  if (autoRowSw) {  // Home Assistant can flip this too
    setState(autoRowSw, LV_STATE_CHECKED, g_localAuto);
    const char *as = g_localAuto ? "Schedules run" : "Schedules paused";
    if (autoRowSub && strcmp(lv_label_get_text(autoRowSub), as)) lv_label_set_text(autoRowSub, as);
  }
  if (moreTile[1]) {  // Schedule is a local automation: not available while they are off
    lv_obj_set_style_opa(moreTile[1], g_localAuto ? LV_OPA_COVER : LV_OPA_50, 0);
    if (g_localAuto) { lv_obj_add_flag(moreTile[1], LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(moreNote[1], LV_OBJ_FLAG_HIDDEN); }
    else { lv_obj_remove_flag(moreTile[1], LV_OBJ_FLAG_CLICKABLE); lv_obj_remove_flag(moreNote[1], LV_OBJ_FLAG_HIDDEN); }
  }
  for (int i = 0; i < N_FC; i++) {
    CardW &c = cw[i]; Fancoil &f = fc[i];
    if (!c.card) continue;  // not on Home
    int link = fc_link(i);
    bool ok = link == FC_ONLINE;
    lv_obj_add_flag(c.card, LV_OBJ_FLAG_CLICKABLE);  // always: a card that is not clickable cannot start a swipe. openDetail() ignores the ones we cannot reach
    // Three looks: online = full card; offline = dimmed card with just the name and "Offline"; not paired = empty slot,
    // only the outline on the screen background. Offline and empty cards cannot be opened (openDetail ignores them) but can still be swiped.
    lv_obj_t *info = lv_obj_get_parent(c.name), *qa = lv_obj_get_parent(c.power);
    auto hide = [](lv_obj_t *o, bool h) { if (h) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); };
    hide(info, link == FC_UNPAIRED);
    hide(qa, !ok);
    hide(c.temp, !ok);
    lv_obj_set_style_bg_opa(c.card, link == FC_UNPAIRED ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
    lv_obj_set_flex_align(c.card, link == FC_OFFLINE ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_SPACE_BETWEEN, c.full ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_label_set_text(c.name, f.name);
    if (ok && !isnan(fc_temp(i))) snprintf(b, sizeof b, "%.1f°", fc_temp(i)); else snprintf(b, sizeof b, "--");
    lv_label_set_text(c.temp, b);
    lv_obj_set_style_text_color(c.temp, C(ON_SURF), 0);
    lv_obj_set_style_bg_color(c.card, C(ok && f.on ? T_HIGH : CONT), 0);
    setState(c.power, LV_STATE_CHECKED, ok && f.on);
    setState(c.power, LV_STATE_DISABLED, !ok);
    setState(c.fanBtn, LV_STATE_DISABLED, !ok || !f.on);
    lv_label_set_text(c.fanLbl, FAN_SHORT[f.fan]);
    lv_label_set_text(c.modeIcon, MODE_ICON[f.mode]);
    lv_obj_set_style_text_color(c.modeIcon, C(f.on ? PRIMARY : ON_VAR), 0);
    lv_obj_set_style_text_color(c.target, C(f.on ? PRIMARY : ON_VAR), 0);
    if (!ok) {
      lv_label_set_text(c.target, link == FC_OFFLINE ? "Offline" : "Not paired");
      lv_obj_set_style_text_color(c.target, C(DIS_TEXT), 0);
      lv_obj_add_flag(c.modeIcon, LV_OBJ_FLAG_HIDDEN);
    } else if (f.on) {
      snprintf(b, sizeof b, "Target %.1f°", f.target);
      lv_label_set_text(c.target, b);
      lv_obj_remove_flag(c.modeIcon, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_label_set_text(c.target, "Off");
      lv_obj_add_flag(c.modeIcon, LV_OBJ_FLAG_HIDDEN);
    }
  }
  Fancoil &f = fc[cur];
  if (espSub) {
    char es[40];
    espSubText(es, sizeof es);
    if (strcmp(lv_label_get_text(espSub), es)) lv_label_set_text(espSub, es);
  }
  lv_label_set_text(dName, f.name);
  if (dDraft) lv_obj_add_flag(dMoreBtn, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(dMoreBtn, LV_OBJ_FLAG_HIDDEN);
  int dl = fc_link(cur);
  Act da = actNow();
  bool dLive = dDraft || dl == FC_ONLINE;
  if (dDraft) snprintf(b, sizeof b, "%s", dDraftSub);
  else if (dl == FC_ONLINE) {
    // "HA" = the temperature comes from Home Assistant, "Node" = it did and went quiet (own sensor again), "Now" = the node's sensor
    const char *who = fc_temp_src(cur) == TS_EXT ? "HA" : fc_ext_lost(cur) ? "Node" : "Now";
    if (isnan(fc_temp(cur))) snprintf(b, sizeof b, "Waiting for data");
    else if (f.on) snprintf(b, sizeof b, "%s %.1f° · %s", who, fc_temp(cur), thermo_status(cur));
    else snprintf(b, sizeof b, "%s %.1f°", who, fc_temp(cur));
  }
  else snprintf(b, sizeof b, dl == FC_OFFLINE ? "Offline" : "Not paired");
  lv_label_set_text(dNow, b);
  setState(dPower, LV_STATE_DISABLED, !dLive);
  setState(dPower, LV_STATE_CHECKED, da.on && dLive);
  lv_label_set_text(dPowerLbl, da.on ? "On" : "Off");
  snprintf(b, sizeof b, "%.1f°", da.target); lv_label_set_text(dSet, b);
  for (int i = 0; i < 4; i++) { setState(dMode[i], LV_STATE_CHECKED, da.mode == i); setState(dFan[i], LV_STATE_CHECKED, da.fan == i); }
  lv_opa_t op = detailLocked(cur) ? LV_OPA_40 : LV_OPA_COVER;
  lv_obj_set_style_opa(dMinus, op, 0); lv_obj_set_style_opa(dPlus, op, 0);
  lv_obj_set_style_opa(dModes, op, 0); lv_obj_set_style_opa(dFans, op, 0);
}

static void openText(const char *label, const char *initial, bool password, lv_obj_t *back, int purpose);
static int textFc = 0;  // fancoil being renamed
static void openDetail(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (fc_link(i) != FC_ONLINE) return;
  cur = i;
  dDraft = false;
  refreshAll();
  go(scrDetail, true);
}
static void togglePower(lv_event_t *e) { int i = (int)(intptr_t)lv_event_get_user_data(e); if (fc_link(i)) return; fc[i].on = !fc[i].on; model_touch(i); refreshAll(); }
static void cycleFan(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (fc_link(i)) return;
  fc[i].fan = (fc[i].fan + 1) % 4;  // auto low med high
  model_touch(i);
  refreshAll();
}
static void allOff(lv_event_t *) { for (int i = 0; i < N_FC; i++) if (fc[i].on) { fc[i].on = false; model_touch(i); } refreshAll(); }
static void toHome(lv_event_t *) { go(scrHome, false); }
static void toSettings(lv_event_t *) { go(scrSettings, true); }
static void toMore(lv_event_t *) { go(scrMore, true); }
static void toDetail(lv_event_t *) { go(scrDetail, false); }

#define HOME_GAP 10
static void homeDotsUpdate() {  // the dot of the page on view is the big one
  if (!homeDots || !homePages) return;
  int pitch = lv_obj_get_content_width(homePages) + HOME_GAP;
  int page = pitch > 0 ? (lv_obj_get_scroll_x(homePages) + pitch / 2) / pitch : 0;
  uint32_t n = lv_obj_get_child_count(homeDots);
  for (uint32_t k = 0; k < n; k++) {
    lv_obj_t *d = lv_obj_get_child(homeDots, k);
    bool on = (int)k == page;
    lv_obj_set_style_bg_color(d, C(on ? PRIMARY : OUTLINE_V), 0);
    lv_obj_set_size(d, on ? 10 : 7, on ? 10 : 7);
  }
}

// One card. In a page of two it is a column, half the width; alone (or wide) it takes the whole page: info on the left, buttons on the right.
static void buildCard(lv_obj_t *parent, int i, bool full) {
  CardW &c = cw[i];
  c.full = full;
  c.card = lv_obj_create(parent);
  lv_obj_remove_style_all(c.card);
  lv_obj_remove_flag(c.card, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(c.card, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(c.card, full ? LV_PCT(100) : 0, LV_PCT(100));
  if (!full) lv_obj_set_flex_grow(c.card, 1);
  paint(c.card, T_HIGH, ON_SURF, 28, true);
  lv_obj_set_style_pad_all(c.card, 14, 0);
  flex(c.card, full ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_SPACE_BETWEEN, full ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START);
  lv_obj_add_event_cb(c.card, openDetail, LV_EVENT_CLICKED, (void *)(intptr_t)i);

  lv_obj_t *info = node(c.card, full ? LV_SIZE_CONTENT : LV_PCT(100), LV_SIZE_CONTENT);
  flex(info, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 4);
  c.name = lbl(info, "", full ? &font_t16 : &font_t14, ON_VAR);
  c.temp = lbl(info, "", full ? &font_n48 : &font_n40, ON_SURF);
  lv_obj_set_style_margin_ver(c.temp, 3, 0);
  lv_obj_t *tr = node(info, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  flex(tr, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 4);
  c.modeIcon = lbl(tr, IC_FLAME, full ? &font_i18 : &font_i14, PRIMARY);
  c.target = lbl(tr, "", full ? &font_t15 : &font_t13, PRIMARY);

  lv_obj_t *qa = node(c.card, full ? 130 : LV_PCT(100), full ? LV_SIZE_CONTENT : 44);
  flex(qa, full ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 7);
  int bh = full ? 56 : 44;
  c.power = button(qa, full ? LV_PCT(100) : 0, bh, 0);
  if (!full) lv_obj_set_flex_grow(c.power, 4);
  paint(c.power, T_HIGHEST, ON_VAR, bh / 2, true, PRIMARY, ON_PRIMARY);
  lv_obj_set_style_bg_color(c.power, C(CONT), LV_STATE_DISABLED);
  lv_obj_set_style_text_color(c.power, C(DIS_TEXT), LV_STATE_DISABLED);
  lv_obj_set_style_border_color(c.power, C(DIS_BORDER), LV_STATE_DISABLED);
  lbl(c.power, IC_POWER, &font_i20);
  lv_obj_add_event_cb(c.power, togglePower, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  c.fanBtn = button(qa, full ? LV_PCT(100) : 0, bh, 4);
  if (!full) lv_obj_set_flex_grow(c.fanBtn, 5);  // wider than the power button: it carries the word Auto / Low / Med / High
  paint(c.fanBtn, SEC_CONT, ON_SEC_CONT, 14, true);
  lv_obj_set_style_bg_color(c.fanBtn, C(CONT), LV_STATE_DISABLED);
  lv_obj_set_style_text_color(c.fanBtn, C(DIS_TEXT), LV_STATE_DISABLED);
  lv_obj_set_style_border_color(c.fanBtn, C(DIS_BORDER), LV_STATE_DISABLED);
  lbl(c.fanBtn, IC_FAN, &font_i18);
  c.fanLbl = lbl(c.fanBtn, "", &font_t14);
  lv_obj_add_event_cb(c.fanBtn, cycleFan, LV_EVENT_CLICKED, (void *)(intptr_t)i);
}

// The pages: the fancoils in slot order. A card that is wide, or that has no partner, takes a page alone; two cards that are not wide
// share a page. Pages are swiped; the dots under them show which one is on view.
static void rebuildHomePages() {
  lv_obj_clean(homePages);
  lv_obj_clean(homeDots);
  memset(cw, 0, sizeof cw);
  homeHint = NULL;
  int slots[N_FC], n = 0;
  for (int i = 0; i < N_FC; i++) if (onHome(i)) slots[n++] = i;
  int pages = 0;
  for (int k = 0; k < n; pages++) k += (k + 1 < n && !fc[slots[k]].wide && !fc[slots[k + 1]].wide) ? 2 : 1;
  if (pages < 1) pages = 1;
  if (pages > 1) lv_obj_remove_flag(homeDots, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(homeDots, LV_OBJ_FLAG_HIDDEN);
  lv_obj_update_layout(scrHome);  // the pages take the height that is left
  int pw = lv_obj_get_content_width(homePages), ph = lv_obj_get_content_height(homePages);
  auto newPage = [&]() {
    lv_obj_t *pg = node(homePages, pw, ph);
    lv_obj_add_flag(pg, LV_OBJ_FLAG_SNAPPABLE);
    flex(pg, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, HOME_GAP);
    return pg;
  };
  if (n == 0) {
    lv_obj_t *ec = node(newPage(), LV_PCT(100), LV_PCT(100));  // an empty outline with the hint
    paint(ec, T_HIGH, ON_SURF, 28, true);
    lv_obj_set_style_bg_opa(ec, LV_OPA_TRANSP, 0);
    homeHint = lbl(ec, "No fancoils yet.\nSettings > Connections > Fan coils", &font_t14, ON_VAR);
    lv_obj_set_width(homeHint, 200);
    lv_obj_set_style_text_align(homeHint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(homeHint);
  }
  for (int k = 0; k < n;) {
    bool two = k + 1 < n && !fc[slots[k]].wide && !fc[slots[k + 1]].wide;
    lv_obj_t *pg = newPage();
    buildCard(pg, slots[k], !two);
    if (two) buildCard(pg, slots[k + 1], false);
    k += two ? 2 : 1;
  }
  for (int k = 0; k < pages && pages > 1; k++) {
    lv_obj_t *d = node(homeDots, 7, 7);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
  }
  lv_obj_scroll_to_x(homePages, 0, LV_ANIM_OFF);
  homeSig = homeSigNow();
  homeDotsUpdate();
  if (dName) refreshAll();  // at start the Detail screen does not exist yet: buildAll() refreshes everything at the end
}

static void buildHome() {
  scrHome = newScreen();
  lv_obj_t *bar = node(scrHome, LV_PCT(100), 40);
  flex(bar, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *tt = node(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  flex(tt, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, 8);
  lbl(tt, "FanCoils", &font_t22);
  homeClock = lbl(tt, "", &font_t15, ON_VAR);
  lv_obj_t *act = node(bar, LV_SIZE_CONTENT, 40);
  flex(act, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 8);
  lv_obj_t *off = button(act, LV_SIZE_CONTENT, 40, 6);
  lv_obj_set_style_pad_hor(off, 14, 0);
  paint(off, T_HIGH, ON_VAR, 20, true);
  lbl(off, IC_POWER, &font_i18); lbl(off, "All off", &font_t14);
  lv_obj_add_event_cb(off, allOff, LV_EVENT_CLICKED, NULL);
  lv_obj_t *set = iconBtn(act, 40, IC_TUNE, &font_i20, T_HIGH, ON_VAR);
  lv_obj_add_event_cb(set, toSettings, LV_EVENT_CLICKED, NULL);

  homePages = node(scrHome, LV_PCT(100), 0);
  lv_obj_set_flex_grow(homePages, 1);
  flex(homePages, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, HOME_GAP);
  lv_obj_add_flag(homePages, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(homePages, LV_DIR_HOR);
  lv_obj_set_scroll_snap_x(homePages, LV_SCROLL_SNAP_START);
  lv_obj_add_flag(homePages, LV_OBJ_FLAG_SCROLL_ONE);
  lv_obj_set_scrollbar_mode(homePages, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(homePages, [](lv_event_t *) { homeDotsUpdate(); }, LV_EVENT_SCROLL, NULL);
  homeDots = node(scrHome, LV_PCT(100), 10);
  flex(homeDots, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, 7);
  homeSig = -1;
  rebuildHomePages();
}

// ---- Detail ----
static void schedActionBack();  // the Fancoil screen in schedule mode: back to the editor
static void onPower(lv_event_t *) {
  if (dDraft) { dA.on = !dA.on; refreshAll(); return; }
  if (fc_link(cur)) return;
  fc[cur].on = !fc[cur].on; model_touch(cur); refreshAll();
}
static void stepTarget(lv_event_t *e) {
  if (detailLocked(cur)) return;  // offline / unpaired
  float d = (float)(intptr_t)lv_event_get_user_data(e) * 0.5f;
  if (dDraft) { dA.target = constrain(dA.target + d, 10.0f, 30.0f); refreshAll(); return; }
  fc[cur].target = constrain(fc[cur].target + d, 10.0f, 30.0f);
  model_touch(cur);
  refreshAll();
}
static void setMode(lv_event_t *e) {
  if (detailLocked(cur)) return;
  int m = (int)(intptr_t)lv_event_get_user_data(e);
  if (dDraft) { dA.mode = m; refreshAll(); return; }
  fc[cur].mode = m; model_touch(cur); refreshAll();
}
static void setFan(lv_event_t *e) {
  if (detailLocked(cur)) return;
  int s = (int)(intptr_t)lv_event_get_user_data(e);
  if (dDraft) { dA.fan = s; refreshAll(); return; }
  fc[cur].fan = s; model_touch(cur); refreshAll();
}
static void detailBack(lv_event_t *) { if (dDraft) schedActionBack(); else go(scrHome, false); }

static void buildDetail() {
  scrDetail = newScreen();
  lv_obj_t *bar = topBar(scrDetail);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), detailBack, LV_EVENT_CLICKED, NULL);
  lv_obj_t *tt = dTitle = node(bar, 0, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(tt, 1);
  flex(tt, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lv_obj_add_flag(tt, LV_OBJ_FLAG_CLICKABLE);  // tap the name to rename the fancoil
  lv_obj_add_event_cb(tt, [](lv_event_t *) { if (dDraft) return; textFc = cur; openText("Fancoil name", fc[cur].name, false, scrDetail, 2); }, LV_EVENT_CLICKED, NULL);
  dName = lbl(tt, "", &font_t16, ON_SURF);
  dNow = lbl(tt, "", &font_t12, ON_VAR);
  dPower = button(bar, LV_SIZE_CONTENT, 40, 6);
  lv_obj_set_style_pad_hor(dPower, 12, 0);
  paint(dPower, T_HIGHEST, ON_VAR, 20, true, PRIMARY, ON_PRIMARY);
  lv_obj_set_style_bg_color(dPower, C(CONT), LV_STATE_DISABLED);
  lv_obj_set_style_text_color(dPower, C(DIS_TEXT), LV_STATE_DISABLED);
  lv_obj_set_style_border_color(dPower, C(DIS_BORDER), LV_STATE_DISABLED);
  lbl(dPower, IC_POWER, &font_i18);
  dPowerLbl = lbl(dPower, "", &font_t15);
  lv_obj_add_event_cb(dPower, onPower, LV_EVENT_CLICKED, NULL);
  dMoreBtn = iconBtn(bar, 40, IC_TUNE, &font_i20, T_HIGH, ON_SURF);
  lv_obj_add_event_cb(dMoreBtn, toMore, LV_EVENT_CLICKED, NULL);

  lv_obj_t *sp = dSetRow = node(scrDetail, LV_PCT(100), 56);
  flex(sp, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *minus = dMinus = button(sp, 72, 56, 0);
  paint(minus, T_HIGHEST, ON_SURF, 20, true);
  lbl(minus, IC_MINUS, &font_i28);
  lv_obj_add_event_cb(minus, stepTarget, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
  dSet = lbl(sp, "", &font_n48, ON_SURF);
  lv_obj_t *plus = dPlus = button(sp, 72, 56, 0);
  paint(plus, PRIMARY, ON_PRIMARY, 28, false);
  lbl(plus, IC_PLUS, &font_i28);
  lv_obj_add_event_cb(plus, stepTarget, LV_EVENT_CLICKED, (void *)(intptr_t)1);

  lv_obj_t *modes = dModes = node(scrDetail, LV_PCT(100), 46);
  flex(modes, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 4);
  for (int i = 0; i < 4; i++) {
    dMode[i] = button(modes, 0, 46, 4);
    lv_obj_set_flex_grow(dMode[i], 1);
    paint(dMode[i], SEC_CONT, ON_SEC_CONT, 12, true, PRIMARY, ON_PRIMARY, 23);
    lbl(dMode[i], MODE_ICON[i], &font_i16);
    lbl(dMode[i], MODE_NAME[i], &font_t13);
    lv_obj_add_event_cb(dMode[i], setMode, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
  lv_obj_t *fans = dFans = node(scrDetail, LV_PCT(100), 46);
  flex(fans, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 4);
  for (int i = 0; i < 4; i++) {
    dFan[i] = button(fans, 0, 46, 0);
    lv_obj_set_flex_grow(dFan[i], 1);
    paint(dFan[i], T_HIGH, ON_VAR, 12, true, PRIMARY, ON_PRIMARY, 23);
    lbl(dFan[i], FAN_NAME[i], &font_t14);
    lv_obj_add_event_cb(dFan[i], setFan, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
}

// ---- More ----
static void buildMore() {
  scrMore = newScreen();
  lv_obj_t *bar = topBar(scrMore);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), toDetail, LV_EVENT_CLICKED, NULL);
  lv_obj_t *tt = node(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  flex(tt, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lbl(tt, "More", &font_t16, ON_SURF);
  lbl(tt, "Options", &font_t12, ON_VAR);

  const char *names[4] = {"Relations", "Schedule", "Fan curve", "Calibrate"};
  const char *icons[4] = {IC_LINK, IC_CLOCK, IC_FAN, IC_THERMO};
  for (int r = 0; r < 2; r++) {
    lv_obj_t *row = node(scrMore, LV_PCT(100), 0);
    lv_obj_set_flex_grow(row, 1);
    flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 8);
    for (int k = 0; k < 2; k++) {
      int i = r * 2 + k;
      lv_obj_t *t = lv_obj_create(row);
      lv_obj_remove_style_all(t);
      lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_add_flag(t, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_size(t, 0, LV_PCT(100));
      lv_obj_set_flex_grow(t, 1);
      paint(t, T_HIGH, ON_SURF, 28, true);
      lv_obj_set_style_pad_hor(t, 14, 0);
      lv_obj_set_style_pad_ver(t, 9, 0);
      flex(t, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START);
      iconBtn(t, 32, icons[i], &font_i18, SEC_CONT, ON_SEC_CONT, false);
      lv_obj_remove_flag(lv_obj_get_child(t, 0), LV_OBJ_FLAG_CLICKABLE);
      lv_obj_t *col = node(t, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
      flex(col, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
      lbl(col, names[i], &font_t15, ON_SURF);
      moreTile[i] = t;
      moreNote[i] = lbl(col, "Automations off", &font_t12, ON_VAR);
      lv_obj_add_flag(moreNote[i], LV_OBJ_FLAG_HIDDEN);
      lv_obj_add_event_cb(t, openTile, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
  }
}

// ---- Settings ----
static void onLocalAuto(lv_event_t *e) {
  lv_obj_t *sw = (lv_obj_t *)lv_event_get_target(e);
  if (lv_obj_has_state(sw, LV_STATE_CHECKED)) { g_localAuto = true; model_save_settings(); refreshAll(); }
  else autoDialogOpen(sw);  // turning automations off needs a confirmation
}

static lv_obj_t *settingRow(lv_obj_t *p, const char *icon, const char *title, const char *sub) {
  lv_obj_t *r = lv_obj_create(p);
  lv_obj_remove_style_all(r);
  lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(r, LV_PCT(100), 52);
  paint(r, T_HIGH, ON_SURF, 22, true);
  lv_obj_set_style_pad_hor(r, 14, 0);
  flex(r, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 10);
  lv_obj_t *ic = iconBtn(r, 36, icon, &font_i20, SEC_CONT, ON_SEC_CONT, false);
  lv_obj_remove_flag(ic, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *col = node(r, 0, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(col, 1);
  flex(col, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lbl(col, title, &font_t15, ON_SURF);
  lbl(col, sub, &font_t12, ON_VAR);
  return r;
}

static void toDisplay(lv_event_t *) { go(scrDisplay, true); }

static void buildSettings() {
  scrSettings = newScreen();
  lv_obj_set_style_pad_row(scrSettings, 6, 0);
  lv_obj_t *bar = topBar(scrSettings);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), toHome, LV_EVENT_CLICKED, NULL);
  lbl(bar, "Settings", &font_t22, ON_SURF);

  lv_obj_t *list = node(scrSettings, LV_PCT(100), 0);  // scrolls: more rows than fit
  lv_obj_set_flex_grow(list, 1);
  flex(list, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
  lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  scrollCue(list);

  lv_obj_t *r2 = settingRow(list, IC_LAN, "Connections", "");
  setHaSub = lv_obj_get_child(lv_obj_get_child(r2, 1), 1);
  char cs[48];
  connSubText(cs, sizeof cs);
  lv_label_set_text(setHaSub, cs);
  lbl(r2, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(r2, [](lv_event_t *) { go(scrHA, true); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *r4 = settingRow(list, IC_LIGHT, "Display", "Theme · Brightness");
  lbl(r4, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(r4, toDisplay, LV_EVENT_CLICKED, NULL);
  lv_obj_t *rt = settingRow(list, IC_CLOCK, "Time", "");
  setTimeSub = lv_obj_get_child(lv_obj_get_child(rt, 1), 1);
  lbl(rt, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(rt, [](lv_event_t *) { go(scrTime, true); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *r3 = settingRow(list, IC_BOLT, "Local automations", g_localAuto ? "Schedules run" : "Schedules paused");
  autoRowSub = lv_obj_get_child(lv_obj_get_child(r3, 1), 1);
  lv_obj_t *sw = lv_switch_create(r3);
  autoRowSw = sw;
  lv_obj_remove_style_all(sw);
  lv_obj_set_size(sw, 52, 32);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(sw, C(T_HIGHEST), 0);
  lv_obj_set_style_bg_color(sw, C(PRIMARY), LV_STATE_CHECKED);
  lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(sw, 2, 0);
  lv_obj_set_style_border_color(sw, C(OUTLINE_V), 0);
  lv_obj_set_style_border_color(sw, C(PRIMARY), LV_STATE_CHECKED);
  lv_obj_set_style_bg_opa(sw, LV_OPA_TRANSP, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_bg_color(sw, C(ON_VAR), LV_PART_KNOB);
  lv_obj_set_style_bg_color(sw, C(ON_PRIMARY), (lv_style_selector_t)(LV_PART_KNOB | LV_STATE_CHECKED));
  lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(sw, -4, LV_PART_KNOB);
  if (g_localAuto) lv_obj_add_state(sw, LV_STATE_CHECKED);
  lv_obj_add_event_cb(sw, onLocalAuto, LV_EVENT_VALUE_CHANGED, NULL);
  // Debug only, hidden from the UI: the colour editor (list + picker) is still compiled in and opens with the serial command 'o'.
  // To show it in Settings again, uncomment:
  // lv_obj_t *r5 = settingRow(list, IC_TUNE, "Colors", "Edit theme colors");
  // lbl(r5, IC_CHEV, &font_i22, ON_VAR);
  // lv_obj_add_event_cb(r5, [](lv_event_t *) { openColorList(); }, LV_EVENT_CLICKED, NULL);
}

// ---- Display (theme + brightness) ----
static void applyThemeAsync(void *arg) { ui_set_theme((intptr_t)arg != 0, 1); }
static void onTheme(lv_event_t *e) {
  bool light = (intptr_t)lv_event_get_user_data(e) != 0;
  if (light != lightTheme) lv_async_call(applyThemeAsync, (void *)(intptr_t)light);  // rebuild outside this event
}
static void onBrightness(lv_event_t *e) {
  brightness = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
  hw_backlight((uint8_t)map(brightness, 0, 100, 20, 255));
}
static void onBrightnessDone(lv_event_t *) { prefs.putUChar("bri", brightness); }

// ---- display automations: dim, then backlight off, after inactivity ----
static int dimAfterS = 60, dimLevel = 20, offAfterS = 300;  // seconds (0 = never), percent
static uint32_t lastActivity = 0;
enum PowerState { PS_ACTIVE, PS_DIM, PS_OFF };
static PowerState psState = PS_ACTIVE;
static lv_obj_t *dimBtns[4], *offBtns[4];
static const int DIM_OPTS[4] = {0, 30, 60, 300};
static const char *DIM_LBL[4] = {"Off", "30 s", "1 min", "5 min"};
static const int OFF_OPTS[4] = {0, 60, 300, 900};
static const char *OFF_LBL[4] = {"Off", "1 min", "5 min", "15 min"};

static uint8_t pwmFor(int pct) { return (uint8_t)map(constrain(pct, 0, 100), 0, 100, 20, 255); }
static void wakeNow() {
  psState = PS_ACTIVE;
  lastActivity = millis();
  hw_backlight(pwmFor(brightness));
}
bool ui_activity(bool pressed) {  // called on every touch poll; true = swallow this press (it only woke the screen)
  static bool swallow = false;
  if (pressed) {
    lastActivity = millis();
    if (psState == PS_OFF) { wakeNow(); swallow = true; }
    else if (psState == PS_DIM) wakeNow();
  } else {
    swallow = false;
  }
  return swallow;
}
static void screenOff() {  // backlight off, and the next wake-up starts on Home
  psState = PS_OFF;
  hw_backlight(0);
  if (lv_screen_active() != scrHome) go(scrHome, false);
}
void ui_power_tick() {
  uint32_t idle = millis() - lastActivity;
  if (offAfterS && idle >= (uint32_t)offAfterS * 1000UL) {
    if (psState != PS_OFF) screenOff();
  } else if (dimAfterS && idle >= (uint32_t)dimAfterS * 1000UL) {
    if (psState == PS_ACTIVE) { psState = PS_DIM; hw_backlight(pwmFor(min(dimLevel, brightness))); }
  }
}
void ui_screen_toggle() {  // the BOOT button: backlight off now (it stays off until the next touch or press), or back on
  if (psState == PS_OFF) wakeNow(); else screenOff();
}
void ui_set_power(int dimS, int level, int offS) {  // serial/dev helper
  dimAfterS = dimS; dimLevel = level; offAfterS = offS;
  lastActivity = millis();
}
void ui_save_power() { prefs.putUInt("dimS", dimAfterS); prefs.putUChar("dimL", dimLevel); prefs.putUInt("offS", offAfterS); }
int ui_power_state() { return (int)psState; }
void ui_dump_power() { Serial.printf("SETTINGS dimAfter=%d dimLevel=%d offAfter=%d brightness=%d\n", dimAfterS, dimLevel, offAfterS, brightness); }
static void syncAutoButtons() {
  for (int i = 0; i < 4; i++) {
    setState(dimBtns[i], LV_STATE_CHECKED, DIM_OPTS[i] == dimAfterS);
    setState(offBtns[i], LV_STATE_CHECKED, OFF_OPTS[i] == offAfterS);
  }
}
static void onDimAfter(lv_event_t *e) { dimAfterS = DIM_OPTS[(int)(intptr_t)lv_event_get_user_data(e)]; prefs.putUInt("dimS", dimAfterS); syncAutoButtons(); }
static void onOffAfter(lv_event_t *e) { offAfterS = OFF_OPTS[(int)(intptr_t)lv_event_get_user_data(e)]; prefs.putUInt("offS", offAfterS); syncAutoButtons(); }
static void onDimLevel(lv_event_t *e) {  // live preview of the dimmed brightness while dragging
  dimLevel = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
  hw_backlight(pwmFor(min(dimLevel, brightness)));
}
static void onDimLevelDone(lv_event_t *) {
  prefs.putUChar("dimL", dimLevel);
  hw_backlight(pwmFor(brightness));
}

static void styleLevelSlider(lv_obj_t *sl) {
  lv_obj_remove_style_all(sl);
  lv_obj_set_size(sl, LV_PCT(94), 16);
  lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(sl, C(T_HIGHEST), 0);
  lv_obj_set_style_radius(sl, 8, 0);
  lv_obj_set_style_border_width(sl, 1, 0);
  lv_obj_set_style_border_color(sl, C(OUTLINE_V), 0);
  lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(sl, C(PRIMARY), LV_PART_INDICATOR);
  lv_obj_set_style_radius(sl, 8, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_bg_color(sl, C(PRIMARY), LV_PART_KNOB);
  lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(sl, 5, LV_PART_KNOB);
}
static lv_obj_t *sliderRow(lv_obj_t *parent) {
  lv_obj_t *wrap = node(parent, LV_PCT(100), 40);
  flex(wrap, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  return wrap;
}
static void segRow(lv_obj_t *parent, const char **labels, lv_obj_t **btns, lv_event_cb_t cb) {
  lv_obj_t *row = node(parent, LV_PCT(100), 40);
  flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 6);
  for (int i = 0; i < 4; i++) {
    btns[i] = button(row, 0, 40, 0);
    lv_obj_set_flex_grow(btns[i], 1);
    paint(btns[i], SEC_CONT, ON_SEC_CONT, 12, true, PRIMARY, ON_PRIMARY, 20);
    lbl(btns[i], labels[i], &font_t13);
    lv_obj_add_event_cb(btns[i], cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
}

static void buildDisplay() {
  scrDisplay_ = newScreen();
  lv_obj_t *bar = topBar(scrDisplay);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), toSettings, LV_EVENT_CLICKED, NULL);
  lv_obj_t *tt = node(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  flex(tt, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lbl(tt, "Display", &font_t16, ON_SURF);
  lbl(tt, "Theme, brightness, sleep", &font_t12, ON_VAR);

  lv_obj_t *list = node(scrDisplay, LV_PCT(100), 0);  // scrolls: more sections than fit
  lv_obj_set_flex_grow(list, 1);
  flex(list, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
  lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  scrollCue(list);

  lv_obj_t *row = node(list, LV_PCT(100), 46);
  flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 6);
  const char *icons[2] = {IC_LIGHT, IC_DARK};
  const char *names[2] = {"Light", "Dark"};
  for (int i = 0; i < 2; i++) {
    lv_obj_t *b = button(row, 0, 46, 6);
    lv_obj_set_flex_grow(b, 1);
    paint(b, SEC_CONT, ON_SEC_CONT, 12, true, PRIMARY, ON_PRIMARY, 23);
    lbl(b, icons[i], &font_i18);
    lbl(b, names[i], &font_t14);
    setState(b, LV_STATE_CHECKED, (i == 0) == lightTheme);
    lv_obj_add_event_cb(b, onTheme, LV_EVENT_CLICKED, (void *)(intptr_t)(i == 0));
  }

  lbl(list, "BRIGHTNESS", &font_t12, ON_VAR);
  lv_obj_t *sl = lv_slider_create(sliderRow(list));
  styleLevelSlider(sl);
  lv_slider_set_range(sl, 5, 100);
  lv_slider_set_value(sl, brightness, LV_ANIM_OFF);
  lv_obj_add_event_cb(sl, onBrightness, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(sl, onBrightnessDone, LV_EVENT_RELEASED, NULL);

  lbl(list, "DIM AFTER", &font_t12, ON_VAR);
  segRow(list, DIM_LBL, dimBtns, onDimAfter);

  lbl(list, "DIM LEVEL", &font_t12, ON_VAR);
  lv_obj_t *dl = lv_slider_create(sliderRow(list));
  styleLevelSlider(dl);
  lv_slider_set_range(dl, 5, 100);
  lv_slider_set_value(dl, dimLevel, LV_ANIM_OFF);
  lv_obj_add_event_cb(dl, onDimLevel, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_add_event_cb(dl, onDimLevelDone, LV_EVENT_RELEASED, NULL);

  lbl(list, "SCREEN OFF AFTER", &font_t12, ON_VAR);
  segRow(list, OFF_LBL, offBtns, onOffAfter);
  syncAutoButtons();
  node(list, 10, 8);  // bottom breathing room when scrolled
}

// ---- Colors: edit every stored theme colour (per theme, saved in NVS) ----
static const char *TOKEN_NAME[15] = {"Background", "Surface", "Card", "Button", "Text", "Text secondary", "Outline", "Accent",
                                     "On accent", "Accent container", "On accent container", "Tonal button", "On tonal button",
                                     "Disabled text", "Disabled outline"};
static lv_obj_t *scrColorList = NULL, *scrColorEdit = NULL;
static lv_obj_t *listSw[15], *listHex[15];
static lv_obj_t *edPrev, *edHexLbl, *edSl[3], *edVal[3];
static int editIdx = 0;

static uint32_t *tokOf(Palette &p) { return (uint32_t *)&p; }
static Palette &curPal() { return lightTheme ? LIGHT_P : DARK_P; }
static const Palette &curDef() { return lightTheme ? LIGHT_DEF : DARK_DEF; }
static void saveTok(int i) {
  char k[8];
  snprintf(k, sizeof k, "%c%d", lightTheme ? 'L' : 'D', i);
  prefs.putUInt(k, tokOf(curPal())[i]);
}
static void loadTokens() {
  for (int i = 0; i < 15; i++) {
    char k[8];
    snprintf(k, sizeof k, "L%d", i); tokOf(LIGHT_P)[i] = prefs.getUInt(k, tokOf((Palette &)LIGHT_DEF)[i]);
    snprintf(k, sizeof k, "D%d", i); tokOf(DARK_P)[i] = prefs.getUInt(k, tokOf((Palette &)DARK_DEF)[i]);
  }
}
static void edShow() {
  uint32_t c = tokOf(curPal())[editIdx];
  char b[12], hx[12];
  snprintf(hx, sizeof hx, "#%06X", (unsigned)c);
  lv_obj_set_style_bg_color(edPrev, C(c), 0);
  lv_label_set_text(edHexLbl, hx);
  for (int ch = 0; ch < 3; ch++) {
    snprintf(b, sizeof b, "%d", (int)((c >> (16 - 8 * ch)) & 255));
    lv_label_set_text(edVal[ch], b);
  }
  if (listSw[editIdx]) {
    lv_obj_set_style_bg_color(listSw[editIdx], C(c), 0);
    lv_label_set_text(listHex[editIdx], hx);
  }
}
static void onEdSlider(lv_event_t *e) {
  int ch = (int)(intptr_t)lv_event_get_user_data(e);
  int v = lv_slider_get_value((lv_obj_t *)lv_event_get_target(e));
  int sh = 16 - 8 * ch;
  uint32_t &c = tokOf(curPal())[editIdx];
  c = (c & ~(0xFFu << sh)) | ((uint32_t)v << sh);
  edShow();
}
static void onEdRelease(lv_event_t *) { saveTok(editIdx); }
static void onEdReset(lv_event_t *) {
  uint32_t c = tokOf((Palette &)curDef())[editIdx];
  tokOf(curPal())[editIdx] = c;
  for (int ch = 0; ch < 3; ch++) lv_slider_set_value(edSl[ch], (c >> (16 - 8 * ch)) & 255, LV_ANIM_OFF);
  edShow();
  saveTok(editIdx);
}
static void closeEditor(lv_event_t *) {
  saveTok(editIdx);
  lv_screen_load_anim(scrColorList, LV_SCR_LOAD_ANIM_FADE_IN, 180, 0, true);  // true: delete the editor screen
  scrColorEdit = NULL;
}
static void styleChannelSlider(lv_obj_t *sl, uint32_t accent) {
  lv_obj_remove_style_all(sl);
  lv_obj_set_height(sl, 14);
  lv_obj_set_flex_grow(sl, 1);
  lv_slider_set_range(sl, 0, 255);
  lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(sl, C(T_HIGHEST), 0);
  lv_obj_set_style_radius(sl, 7, 0);
  lv_obj_set_style_border_width(sl, 1, 0);
  lv_obj_set_style_border_color(sl, C(OUTLINE_V), 0);
  lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(sl, C(accent), LV_PART_INDICATOR);
  lv_obj_set_style_radius(sl, 7, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_bg_color(sl, C(ON_SURF), LV_PART_KNOB);
  lv_obj_set_style_border_width(sl, 2, LV_PART_KNOB);
  lv_obj_set_style_border_color(sl, C(OUTLINE_V), LV_PART_KNOB);
  lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(sl, 6, LV_PART_KNOB);
}
static void showEditor(int idx, bool delPrev) {
  editIdx = idx;
  scrColorEdit = newScreen();
  lv_obj_set_style_pad_row(scrColorEdit, 6, 0);
  lv_obj_t *bar = topBar(scrColorEdit);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), closeEditor, LV_EVENT_CLICKED, NULL);
  lv_obj_t *tt = node(bar, 0, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(tt, 1);
  flex(tt, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lbl(tt, TOKEN_NAME[editIdx], &font_t16, ON_SURF);
  edHexLbl = lbl(tt, "", &font_t12, ON_VAR);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_REFRESH, &font_i20, T_HIGH, ON_SURF), onEdReset, LV_EVENT_CLICKED, NULL);

  edPrev = node(scrColorEdit, LV_PCT(100), 40);
  lv_obj_set_style_bg_opa(edPrev, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(edPrev, 16, 0);
  lv_obj_set_style_border_width(edPrev, 1, 0);
  lv_obj_set_style_border_color(edPrev, C(OUTLINE_V), 0);

  const char *names[3] = {"R", "G", "B"};
  const uint32_t accents[3] = {0xE53935, 0x43A047, 0x1E88E5};
  uint32_t c = tokOf(curPal())[editIdx];
  for (int ch = 0; ch < 3; ch++) {
    lv_obj_t *row = node(scrColorEdit, LV_PCT(100), 32);
    flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 8);
    lv_obj_t *l = lbl(row, names[ch], &font_t14, ON_VAR);
    lv_obj_set_width(l, 14);
    edSl[ch] = lv_slider_create(row);
    styleChannelSlider(edSl[ch], accents[ch]);
    lv_slider_set_value(edSl[ch], (c >> (16 - 8 * ch)) & 255, LV_ANIM_OFF);
    lv_obj_add_event_cb(edSl[ch], onEdSlider, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)ch);
    lv_obj_add_event_cb(edSl[ch], onEdRelease, LV_EVENT_RELEASED, NULL);
    edVal[ch] = lbl(row, "", &font_t14, ON_SURF);
    lv_obj_set_width(edVal[ch], 34);
    lv_obj_set_style_text_align(edVal[ch], LV_TEXT_ALIGN_RIGHT, 0);
  }
  edShow();
  lv_screen_load_anim(scrColorEdit, LV_SCR_LOAD_ANIM_FADE_IN, 180, 0, delPrev);
}
// ---- HSV picker: saturation/value square + hue bar (touch friendly) ----
static const int SVW = 140, SVH = 140, HUW = 26;
static uint8_t *svBuf = NULL;   // canvas buffers live on the heap only while the picker is open (static DRAM is full)
static uint8_t *hueBuf = NULL;
static lv_obj_t *scrColorPick = NULL, *pkSV, *pkHue, *pkCurSV, *pkCurHue, *pkNew, *pkOld, *pkHexLbl, *pkRgbLbl;
static int pkH, pkS, pkV;
static uint32_t pkOldColor;

static uint32_t hsv2rgb(int h, int s, int v) {  // h 0..359, s,v 0..100
  int V = v * 255 / 100, S = s * 255 / 100;
  int region = h / 60, rem = (h % 60) * 255 / 60;
  int p = V * (255 - S) / 255, q = V * (255 - S * rem / 255) / 255, t = V * (255 - S * (255 - rem) / 255) / 255;
  int r, g, b;
  switch (region) {
    case 0: r = V; g = t; b = p; break;
    case 1: r = q; g = V; b = p; break;
    case 2: r = p; g = V; b = t; break;
    case 3: r = p; g = q; b = V; break;
    case 4: r = t; g = p; b = V; break;
    default: r = V; g = p; b = q; break;
  }
  return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
static void rgb2hsv(uint32_t c, int &h, int &s, int &v) {
  int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  int mx = max(r, max(g, b)), mn = min(r, min(g, b)), d = mx - mn;
  v = mx * 100 / 255;
  s = mx ? d * 100 / mx : 0;
  if (!d) h = 0;
  else if (mx == r) h = 60 * (g - b) / d;
  else if (mx == g) h = 120 + 60 * (b - r) / d;
  else h = 240 + 60 * (r - g) / d;
  if (h < 0) h += 360;
}
static inline uint16_t c565(uint32_t c) { return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F); }

static void pkDrawSV() {
  uint16_t *b = (uint16_t *)svBuf;
  for (int y = 0; y < SVH; y++)
    for (int x = 0; x < SVW; x++) b[y * SVW + x] = c565(hsv2rgb(pkH, x * 100 / (SVW - 1), 100 - y * 100 / (SVH - 1)));
  lv_obj_invalidate(pkSV);
}
static void pkDrawHue() {
  uint16_t *b = (uint16_t *)hueBuf;
  for (int y = 0; y < SVH; y++) {
    uint16_t c = c565(hsv2rgb(y * 359 / (SVH - 1), 100, 100));
    for (int x = 0; x < HUW; x++) b[y * HUW + x] = c;
  }
}
static void pkApply(bool commit) {
  if (commit) tokOf(curPal())[editIdx] = hsv2rgb(pkH, pkS, pkV);
  uint32_t c = tokOf(curPal())[editIdx];
  char hx[12], rg[32];
  snprintf(hx, sizeof hx, "#%06X", (unsigned)c);
  snprintf(rg, sizeof rg, "R %d   G %d   B %d", (int)((c >> 16) & 255), (int)((c >> 8) & 255), (int)(c & 255));
  lv_obj_set_style_bg_color(pkNew, C(c), 0);
  lv_label_set_text(pkHexLbl, hx);
  lv_label_set_text(pkRgbLbl, rg);
  lv_obj_set_pos(pkCurSV, pkS * (SVW - 1) / 100 - 8, (100 - pkV) * (SVH - 1) / 100 - 8);
  lv_obj_set_pos(pkCurHue, 0, pkH * (SVH - 1) / 359 - 2);
  if (listSw[editIdx]) {
    lv_obj_set_style_bg_color(listSw[editIdx], C(c), 0);
    lv_label_set_text(listHex[editIdx], hx);
  }
}
static void pkPoint(lv_obj_t *obj, int &x, int &y) {
  lv_point_t pt;
  lv_indev_get_point(lv_indev_active(), &pt);
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  x = pt.x - a.x1;
  y = pt.y - a.y1;
}
static void onPickSV(lv_event_t *) {
  int x, y;
  pkPoint(pkSV, x, y);
  pkS = constrain(x, 0, SVW - 1) * 100 / (SVW - 1);
  pkV = 100 - constrain(y, 0, SVH - 1) * 100 / (SVH - 1);
  pkApply(true);
}
static void onPickHue(lv_event_t *) {
  int x, y;
  pkPoint(pkHue, x, y);
  pkH = constrain(y, 0, SVH - 1) * 359 / (SVH - 1);
  pkDrawSV();
  pkApply(true);
}
static void onPickRelease(lv_event_t *) { saveTok(editIdx); }
static void onPickOld(lv_event_t *) {  // tap the old swatch to go back to the previous colour
  tokOf(curPal())[editIdx] = pkOldColor;
  rgb2hsv(pkOldColor, pkH, pkS, pkV);
  pkDrawSV();
  pkApply(false);
  saveTok(editIdx);
}
static void onPickReset(lv_event_t *) {
  uint32_t c = tokOf((Palette &)curDef())[editIdx];
  tokOf(curPal())[editIdx] = c;
  rgb2hsv(c, pkH, pkS, pkV);
  pkDrawSV();
  pkApply(false);
  saveTok(editIdx);
}
static void closePicker(lv_event_t *) {
  saveTok(editIdx);
  lv_screen_load_anim(scrColorList, LV_SCR_LOAD_ANIM_FADE_IN, 180, 0, true);
  scrColorPick = NULL;
}
static void pickerToSliders(lv_event_t *) {
  saveTok(editIdx);
  scrColorPick = NULL;
  showEditor(editIdx, true);
}
static lv_obj_t *cursorRing(lv_obj_t *parent, int d) {
  lv_obj_t *c = node(parent, d, d);
  lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(c, 2, 0);
  lv_obj_set_style_border_color(c, lv_color_white(), 0);
  lv_obj_set_style_outline_width(c, 1, 0);
  lv_obj_set_style_outline_color(c, lv_color_black(), 0);
  return c;
}
static void openPicker(lv_event_t *e) {
  editIdx = (int)(intptr_t)lv_event_get_user_data(e);
  free(svBuf); free(hueBuf);
  svBuf = (uint8_t *)malloc(SVW * SVH * 2);
  hueBuf = (uint8_t *)malloc(HUW * SVH * 2);
  if (!svBuf || !hueBuf) { free(svBuf); free(hueBuf); svBuf = hueBuf = NULL; return; }  // not enough heap: stay on the list
  pkOldColor = tokOf(curPal())[editIdx];
  rgb2hsv(pkOldColor, pkH, pkS, pkV);
  scrColorPick = newScreen();
  lv_obj_add_event_cb(scrColorPick, [](lv_event_t *) { free(svBuf); free(hueBuf); svBuf = hueBuf = NULL; }, LV_EVENT_DELETE, NULL);
  lv_obj_set_style_pad_row(scrColorPick, 6, 0);
  lv_obj_t *bar = topBar(scrColorPick);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), closePicker, LV_EVENT_CLICKED, NULL);
  lv_obj_t *tt = node(bar, 0, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(tt, 1);
  flex(tt, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lbl(tt, TOKEN_NAME[editIdx], &font_t16, ON_SURF);
  pkHexLbl = lbl(tt, "", &font_t12, ON_VAR);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_REFRESH, &font_i20, T_HIGH, ON_SURF), onPickReset, LV_EVENT_CLICKED, NULL);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_TUNE, &font_i20, T_HIGH, ON_SURF), pickerToSliders, LV_EVENT_CLICKED, NULL);

  lv_obj_t *row = node(scrColorPick, LV_PCT(100), SVH);
  flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 8);
  pkSV = lv_canvas_create(row);
  lv_canvas_set_buffer(pkSV, svBuf, SVW, SVH, LV_COLOR_FORMAT_RGB565);
  lv_obj_add_flag(pkSV, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | KEEP_PRESS));
  lv_obj_remove_flag(pkSV, LV_OBJ_FLAG_SCROLLABLE);
  pkCurSV = cursorRing(pkSV, 16);
  lv_obj_add_event_cb(pkSV, onPickSV, LV_EVENT_PRESSING, NULL);
  lv_obj_add_event_cb(pkSV, onPickSV, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(pkSV, onPickRelease, LV_EVENT_RELEASED, NULL);

  pkHue = lv_canvas_create(row);
  lv_canvas_set_buffer(pkHue, hueBuf, HUW, SVH, LV_COLOR_FORMAT_RGB565);
  lv_obj_add_flag(pkHue, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | KEEP_PRESS));
  lv_obj_remove_flag(pkHue, LV_OBJ_FLAG_SCROLLABLE);
  pkCurHue = node(pkHue, HUW, 4);
  lv_obj_set_style_bg_opa(pkCurHue, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(pkCurHue, lv_color_white(), 0);
  lv_obj_set_style_outline_width(pkCurHue, 1, 0);
  lv_obj_set_style_outline_color(pkCurHue, lv_color_black(), 0);
  lv_obj_add_event_cb(pkHue, onPickHue, LV_EVENT_PRESSING, NULL);
  lv_obj_add_event_cb(pkHue, onPickHue, LV_EVENT_PRESSED, NULL);
  lv_obj_add_event_cb(pkHue, onPickRelease, LV_EVENT_RELEASED, NULL);

  lv_obj_t *col = node(row, 0, SVH);
  lv_obj_set_flex_grow(col, 1);
  flex(col, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 3);
  lbl(col, "NEW", &font_t12, ON_VAR);
  pkNew = node(col, LV_PCT(100), 48);
  lv_obj_set_style_bg_opa(pkNew, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(pkNew, 14, 0);
  lv_obj_set_style_border_width(pkNew, 1, 0);
  lv_obj_set_style_border_color(pkNew, C(OUTLINE_V), 0);
  lbl(col, "OLD (tap)", &font_t12, ON_VAR);
  pkOld = node(col, LV_PCT(100), 48);
  lv_obj_add_flag(pkOld, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_opa(pkOld, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(pkOld, C(pkOldColor), 0);
  lv_obj_set_style_radius(pkOld, 14, 0);
  lv_obj_set_style_border_width(pkOld, 1, 0);
  lv_obj_set_style_border_color(pkOld, C(OUTLINE_V), 0);
  lv_obj_add_event_cb(pkOld, onPickOld, LV_EVENT_CLICKED, NULL);

  pkRgbLbl = lbl(scrColorPick, "", &font_t14, ON_VAR);
  pkDrawSV();
  pkDrawHue();
  pkApply(false);
  lv_screen_load_anim(scrColorPick, LV_SCR_LOAD_ANIM_FADE_IN, 180, 0, false);
}
static void colorsDoneAsync(void *) { ui_set_theme(lightTheme, 2); }  // rebuild every screen with the edited palette
static void colorsDone(lv_event_t *) { lv_async_call(colorsDoneAsync, NULL); }
static void openColorList() {
  if (!scrColorList) {
    scrColorList = newScreen();
    lv_obj_set_style_pad_row(scrColorList, 6, 0);
    lv_obj_t *bar = topBar(scrColorList);
    lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), colorsDone, LV_EVENT_CLICKED, NULL);
    lv_obj_t *tt = node(bar, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    flex(tt, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lbl(tt, "Colors", &font_t16, ON_SURF);
    lbl(tt, lightTheme ? "Light theme" : "Dark theme", &font_t12, ON_VAR);
    lv_obj_t *list = node(scrColorList, LV_PCT(100), 0);
    lv_obj_set_flex_grow(list, 1);
    flex(list, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    scrollCue(list);
    for (int i = 0; i < 15; i++) {
      lv_obj_t *r = lv_obj_create(list);
      lv_obj_remove_style_all(r);
      lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
      lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_size(r, LV_PCT(100), 44);
      paint(r, T_HIGH, ON_SURF, 18, true);
      lv_obj_set_style_pad_hor(r, 12, 0);
      flex(r, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 10);
      listSw[i] = node(r, 26, 26);
      lv_obj_set_style_bg_opa(listSw[i], LV_OPA_COVER, 0);
      lv_obj_set_style_bg_color(listSw[i], C(tokOf(curPal())[i]), 0);
      lv_obj_set_style_radius(listSw[i], LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_border_width(listSw[i], 1, 0);
      lv_obj_set_style_border_color(listSw[i], C(OUTLINE_V), 0);
      lv_obj_t *nm = lbl(r, TOKEN_NAME[i], &font_t14);
      lv_obj_set_flex_grow(nm, 1);
      char b[12];
      snprintf(b, sizeof b, "#%06X", (unsigned)tokOf(curPal())[i]);
      listHex[i] = lbl(r, b, &font_t12, ON_VAR);
      lv_obj_add_event_cb(r, openPicker, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
  }
  go(scrColorList, true);
}
void ui_set_token(bool light, int idx, uint32_t hex) {  // serial helper: set one colour, persist, rebuild
  if (idx < 0 || idx > 14) return;
  bool was = lightTheme;
  lightTheme = light;
  tokOf(curPal())[idx] = hex;
  saveTok(idx);
  lightTheme = was;
  ui_set_theme(lightTheme, 0);
}
void ui_open_colors() { openColorList(); }  // serial helper (dev)
void ui_dump_palettes() {
  for (int t = 0; t < 2; t++) {
    Palette &pl = t ? LIGHT_P : DARK_P;
    Serial.print(t ? "LIGHT" : "DARK ");
    for (int i = 0; i < 15; i++) Serial.printf(" 0x%06X", (unsigned)tokOf(pl)[i]);
    Serial.println();
  }
}

// =================== remaining screens (Figma: Relations ... Dialog) ===================
static lv_obj_t *backBar(lv_obj_t *scr, const char *title, const char *sub, lv_event_cb_t backCb) {
  lv_obj_t *bar = topBar(scr);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_BACK, &font_i20, T_HIGH, ON_SURF), backCb, LV_EVENT_CLICKED, NULL);
  lv_obj_t *tt = node(bar, 0, LV_SIZE_CONTENT);
  lv_obj_set_flex_grow(tt, 1);
  flex(tt, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
  lbl(tt, title, &font_t16, ON_SURF);
  if (sub) lbl(tt, sub, &font_t12, ON_VAR);
  return bar;
}
static lv_obj_t *makeSwitch(lv_obj_t *parent, bool on, lv_event_cb_t cb) {
  lv_obj_t *sw = lv_switch_create(parent);
  lv_obj_remove_style_all(sw);
  lv_obj_set_size(sw, 52, 32);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(sw, C(T_HIGHEST), 0);
  lv_obj_set_style_bg_color(sw, C(PRIMARY), LV_STATE_CHECKED);
  lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(sw, 2, 0);
  lv_obj_set_style_border_color(sw, C(OUTLINE_V), 0);
  lv_obj_set_style_border_color(sw, C(PRIMARY), LV_STATE_CHECKED);
  lv_obj_set_style_bg_opa(sw, LV_OPA_TRANSP, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_bg_color(sw, C(ON_VAR), LV_PART_KNOB);
  lv_obj_set_style_bg_color(sw, C(ON_PRIMARY), (lv_style_selector_t)(LV_PART_KNOB | LV_STATE_CHECKED));
  lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_pad_all(sw, -4, LV_PART_KNOB);
  if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
  if (cb) lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
  return sw;
}
static void extSubText(int i, char *out, size_t n) {  // what the External temperature row says about the source in use
  if (!fc[i].extOn) snprintf(out, n, "Using the node's sensor");
  else if (fc_temp_src(i) == TS_EXT) snprintf(out, n, "Using the HA sensor");
  else snprintf(out, n, "No HA data: node sensor");
}
static lv_obj_t *switchRow(lv_obj_t *parent, const char *icon, const char *title, const char *sub, bool on, lv_event_cb_t cb) {
  lv_obj_t *r = settingRow(parent, icon, title, sub);
  lv_obj_t *sw = makeSwitch(r, on, cb);
  lv_obj_add_event_cb(r, [](lv_event_t *e) {  // tapping the row toggles its switch (bigger touch target)
    lv_obj_t *s = (lv_obj_t *)lv_event_get_user_data(e);
    setState(s, LV_STATE_CHECKED, !lv_obj_has_state(s, LV_STATE_CHECKED));
    lv_obj_send_event(s, LV_EVENT_VALUE_CHANGED, NULL);
  }, LV_EVENT_CLICKED, sw);
  return sw;
}
static lv_obj_t *wideButton(lv_obj_t *parent, const char *icon, const char *text, bool filled, lv_event_cb_t cb) {
  lv_obj_t *b = button(parent, LV_PCT(100), 48, 8);
  paint(b, filled ? PRIMARY : SEC_CONT, filled ? ON_PRIMARY : ON_SEC_CONT, 24, !filled);
  if (icon) lbl(b, icon, &font_i20);
  lbl(b, text, &font_t15);
  lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
  return b;
}
static lv_obj_t *stepper(lv_obj_t *parent, lv_event_cb_t minusCb, lv_event_cb_t plusCb, lv_obj_t **val) {
  lv_obj_t *sp = node(parent, LV_PCT(100), 56);
  flex(sp, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER);
  lv_obj_t *m = button(sp, 72, 56, 0);
  paint(m, T_HIGHEST, ON_SURF, 20, true);
  lbl(m, IC_MINUS, &font_i28);
  lv_obj_add_event_cb(m, minusCb, LV_EVENT_CLICKED, NULL);
  *val = lbl(sp, "", &font_n48, ON_SURF);
  lv_obj_t *pl = button(sp, 72, 56, 0);
  paint(pl, PRIMARY, ON_PRIMARY, 28, false);
  lbl(pl, IC_PLUS, &font_i28);
  lv_obj_add_event_cb(pl, plusCb, LV_EVENT_CLICKED, NULL);
  return sp;
}
static lv_obj_t *captionLbl(lv_obj_t *p, const char *t) { return lbl(p, t, &font_t12, ON_VAR); }

// ---- tiles on More ----
static void openTile(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (i == 0) go(scrRelations, true);
  else if (i == 1) go(scrSchedule, true);
  else if (i == 2) go(scrCurve, true);
  else go(scrCalib, true);
}
static void toMoreBack(lv_event_t *) { go(scrMore, false); }

// ---- Relations ----
static void mirrorText(int i, char *t, size_t n) {
  if (fc[i].relMirror && fc[i].mirrorOf >= 0) snprintf(t, n, "Follows %s", fc[fc[i].mirrorOf].name);
  else if (fc_paired_count() < 2) snprintf(t, n, "Needs a second fancoil");
  else snprintf(t, n, "Off · tap to choose");
}
static void buildRelations() {
  scrRelations_ = newScreen();
  backBar(scrRelations, "Relations", fc[cur].name, toMoreBack);
  char mt[48];
  mirrorText(cur, mt, sizeof mt);
  lv_obj_t *mr = settingRow(scrRelations, IC_LINK, "Mirror a fancoil", mt);  // copies power, mode, setpoint and fan; each tap picks the next one
  lv_obj_add_event_cb(mr, [](lv_event_t *e) {
    fc_mirror_cycle(cur);
    model_touch(cur);
    char t[48];
    mirrorText(cur, t, sizeof t);
    lv_label_set_text(lv_obj_get_child(lv_obj_get_child((lv_obj_t *)lv_event_get_target(e), 1), 1), t);
    refreshAll();
  }, LV_EVENT_CLICKED, NULL);
  char xs[34];
  extSubText(cur, xs, sizeof xs);
  switchRow(scrRelations, IC_THERMO, "External temperature", xs, fc[cur].extOn, [](lv_event_t *e) {
    fc[cur].extOn = lv_obj_has_state((lv_obj_t *)lv_event_get_target(e), LV_STATE_CHECKED);
    char t[34];
    extSubText(cur, t, sizeof t);
    lv_label_set_text(lv_obj_get_child(lv_obj_get_child(lv_obj_get_parent((lv_obj_t *)lv_event_get_target(e)), 1), 1), t);
    model_touch(cur);
    model_bump();
    refreshAll();
  });
}

// ---- Schedule: list, editor, the action (the Fancoil screen in schedule mode) and Copy to ----
// The editor works on a draft (the ed* values) and Save writes it. Opening the action or Copy to leaves the editor, which is deleted like every
// lazy screen and built again on the way back, so the draft lives in these statics.
static int schedIdx = -1;                       // entry being edited (-1 = new)
static int edH = 7, edM = 0, edDays = 0x1F, edMode = 0, edFan = 0, edT2 = 44;
static bool edPwr = true, edOn = true;
static lv_obj_t *schedList, *schedAddBtn, *schedSubLbl;
static lv_obj_t *edHourR, *edMinR, *edActIcon, *edActName, *edActDetail, *edDayBtn[7], *edSave, *edSaveLbl, *edCloneBtn, *edDelBtn;
static lv_obj_t *cloneList, *cloneRow[N_FC];
static uint8_t cloneDone = 0;                   // fancoils the draft was copied to since Copy to opened
static const char *DAY_SHORT[7] = {"M", "T", "W", "T", "F", "S", "S"};
static const char *DAY_NAME[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

static void daysText(uint8_t m, char *out, size_t n) {
  if (m == 0x7F) { snprintf(out, n, "Every day"); return; }
  if (m == 0x1F) { snprintf(out, n, "Mon-Fri"); return; }
  if (m == 0x60) { snprintf(out, n, "Weekend"); return; }
  if (!m) { snprintf(out, n, "Never"); return; }
  out[0] = 0;
  for (int i = 0; i < 7; i++) if (m & (1 << i)) { if (out[0]) strlcat(out, ",", n); strlcat(out, DAY_NAME[i], n); }
}
static Sched edSched() { return {(uint8_t)edH, (uint8_t)edM, (uint8_t)edDays, edPwr, (uint8_t)edMode, (uint8_t)edFan, (uint8_t)edT2, edOn, true}; }

static void openSchedEditor(int idx);
static void showEditor();

// -- list --
static void schedSubText() {
  if (!schedSubLbl) return;
  char nx[24], t[48];
  if (sched_next(cur, nx, sizeof nx)) snprintf(t, sizeof t, "%s · next %s", fc[cur].name, nx);
  else snprintf(t, sizeof t, "%s", fc[cur].name);
  lv_label_set_text(schedSubLbl, t);
}
static void refreshSchedList() {
  lv_obj_clean(schedList);
  int order[N_SCHED], cnt = 0;
  for (int i = 0; i < N_SCHED; i++) if (sched[cur][i].used) order[cnt++] = i;
  for (int a = 1; a < cnt; a++) {  // by time of day
    int k = order[a], b = a - 1;
    while (b >= 0 && sched[cur][order[b]].h * 60 + sched[cur][order[b]].m > sched[cur][k].h * 60 + sched[cur][k].m) { order[b + 1] = order[b]; b--; }
    order[b + 1] = k;
  }
  for (int a = 0; a < cnt; a++) {
    int i = order[a];
    char t[40], sub[40], d[24];
    daysText(sched[cur][i].days, d, sizeof d);
    snprintf(t, sizeof t, "%02d:%02d · %s", sched[cur][i].h, sched[cur][i].m, d);
    sched_action_text(sched[cur][i], sub, sizeof sub);
    lv_obj_t *r = settingRow(schedList, IC_CLOCK, t, sub);
    lv_obj_t *sw = makeSwitch(r, sched[cur][i].on, NULL);
    lv_obj_add_event_cb(sw, [](lv_event_t *e) {
      lv_obj_t *s = (lv_obj_t *)lv_event_get_target(e);
      sched[cur][(int)(intptr_t)lv_event_get_user_data(e)].on = lv_obj_has_state(s, LV_STATE_CHECKED);
      sched_save(cur);
      schedSubText();
    }, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
    lv_obj_add_event_cb(r, [](lv_event_t *e) { openSchedEditor((int)(intptr_t)lv_event_get_user_data(e)); }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
  if (!cnt) {
    lv_obj_t *e = lbl(schedList, "No schedules yet. Tap + to set this fancoil to turn on, change or turn off at a set time.", &font_t14, ON_VAR);
    lv_label_set_long_mode(e, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(e, LV_PCT(100));
  }
  bool full = cnt >= N_SCHED;  // + stays visible but does nothing when the four entries are used
  lv_obj_set_style_opa(schedAddBtn, full ? LV_OPA_40 : LV_OPA_COVER, 0);
  schedSubText();
}
static void buildSchedule() {
  scrSchedule_ = newScreen();
  lv_obj_t *bar = backBar(scrSchedule, "Schedule", "", toMoreBack);
  schedSubLbl = lv_obj_get_child(lv_obj_get_child(bar, 1), 1);
  schedAddBtn = iconBtn(bar, 40, IC_PLUS, &font_i20, PRIMARY, ON_PRIMARY, false);
  lv_obj_add_event_cb(schedAddBtn, [](lv_event_t *) { if (sched_free(cur) >= 0) openSchedEditor(-1); }, LV_EVENT_CLICKED, NULL);
  schedList = node(scrSchedule, LV_PCT(100), 0);
  lv_obj_set_flex_grow(schedList, 1);
  flex(schedList, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
  lv_obj_add_flag(schedList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(schedList, LV_DIR_VER);
  scrollCue(schedList);
  refreshSchedList();
}

// -- editor --
static int edProblem() {  // 0 = can be saved, 1 = no day chosen, 2 = the fancoil already has this schedule
  if (!edDays) return 1;
  if (sched_has(cur, edSched(), schedIdx)) return 2;
  return 0;
}
static void schedEdShow() {
  for (int i = 0; i < 7; i++) setState(edDayBtn[i], LV_STATE_CHECKED, edDays & (1 << i));
  char b[40];
  lv_label_set_text(edActIcon, edPwr ? MODE_ICON[edMode] : IC_POWER);
  lv_label_set_text(edActName, edPwr ? MODE_NAME[edMode] : "Off");
  if (edPwr) snprintf(b, sizeof b, "%.1f° · %s", edT2 / 2.0f, FAN_NAME[edFan]); else snprintf(b, sizeof b, "Turn off");
  lv_label_set_text(edActDetail, b);
  int p = edProblem();
  lv_label_set_text(edSaveLbl, p == 1 ? "Pick a day" : p == 2 ? "Already exists" : "Save");
  setState(edSave, LV_STATE_DISABLED, p != 0);
  lv_obj_set_style_opa(edCloneBtn, edDays ? LV_OPA_COVER : LV_OPA_40, 0);
}
static lv_obj_t *makeRoller(lv_obj_t *p, const char *opts, int w) {
  lv_obj_t *r = lv_roller_create(p);
  lv_obj_remove_style_all(r);
  lv_roller_set_options(r, opts, LV_ROLLER_MODE_INFINITE);
  lv_roller_set_visible_row_count(r, 3);
  lv_obj_set_size(r, w, 72);
  lv_obj_set_style_text_font(r, &font_t22, 0);
  lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(r, C(ON_VAR), 0);
  lv_obj_set_style_text_opa(r, LV_OPA_60, 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(r, C(T_HIGH), 0);
  lv_obj_set_style_radius(r, 16, 0);
  lv_obj_set_style_border_width(r, 1, 0);
  lv_obj_set_style_border_color(r, C(OUTLINE_V), 0);
  lv_obj_set_style_pad_hor(r, 4, 0);
  lv_obj_set_style_anim_duration(r, 200, 0);
  lv_obj_set_style_text_font(r, &font_t22, LV_PART_SELECTED);
  lv_obj_set_style_text_color(r, C(ON_SEC_CONT), LV_PART_SELECTED);
  lv_obj_set_style_text_opa(r, LV_OPA_COVER, LV_PART_SELECTED);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_PART_SELECTED);
  lv_obj_set_style_bg_color(r, C(SEC_CONT), LV_PART_SELECTED);
  lv_obj_set_style_radius(r, 10, LV_PART_SELECTED);
  lv_obj_add_flag(r, KEEP_PRESS);  // a drag on the roller is its own scroll: it must not be cancelled as a stray touch
  return r;
}
static void schedActionOpen() {
  dA = {edPwr, (uint8_t)edMode, (uint8_t)edFan, edT2 / 2.0f};
  dDraft = true;
  snprintf(dDraftSub, sizeof dDraftSub, "Schedule %02d:%02d", edH, edM);
  refreshAll();
  go(scrDetail, true);
}
static void schedActionBack() {
  dDraft = false;
  edPwr = dA.on; edMode = dA.mode & 3; edFan = dA.fan & 3; edT2 = constrain((int)(dA.target * 2.0f + 0.5f), 20, 60);
  showEditor();
}
static void buildSchedEdit() {
  scrSchedEdit_ = newScreen();
  lv_obj_set_style_pad_row(scrSchedEdit, 6, 0);  // header 40 + rollers 72 + days 34 + save 44 + gaps fit the 216 px
  lv_obj_t *bar = backBar(scrSchedEdit, schedIdx < 0 ? "New schedule" : "Edit schedule", fc[cur].name, [](lv_event_t *) { go(scrSchedule, false); });
  edCloneBtn = iconBtn(bar, 40, IC_COPY, &font_i20, T_HIGH, ON_SURF);  // copy this schedule to other fancoils
  lv_obj_add_event_cb(edCloneBtn, [](lv_event_t *) { if (edDays) { cloneDone = 0; go(scrSchedClone, true); } }, LV_EVENT_CLICKED, NULL);
  edDelBtn = iconBtn(bar, 40, IC_DELETE, &font_i20, T_HIGH, ON_SURF);
  lv_obj_set_style_opa(edDelBtn, schedIdx < 0 ? LV_OPA_40 : LV_OPA_COVER, 0);  // nothing to delete in a new schedule
  lv_obj_add_event_cb(edDelBtn, [](lv_event_t *) {
    if (schedIdx < 0) return;
    dialogShow("Delete schedule?", "It will stop running. This cannot be undone.", "Cancel", "Delete", []() {
      if (schedIdx >= 0) { sched[cur][schedIdx].used = false; sched_save(cur); }
      go(scrSchedule, false);
    }, NULL);
  }, LV_EVENT_CLICKED, NULL);

  lv_obj_t *mid = node(scrSchedEdit, LV_PCT(100), 72);
  flex(mid, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 6);
  static char hourOpts[24 * 3 + 1];
  if (!hourOpts[0]) for (int h = 0; h < 24; h++) snprintf(hourOpts + h * 3, 4, h < 23 ? "%02d\n" : "%02d", h);
  edHourR = makeRoller(mid, hourOpts, 56);
  lv_obj_add_event_cb(edHourR, [](lv_event_t *e) { edH = lv_roller_get_selected((lv_obj_t *)lv_event_get_target(e)); schedEdShow(); }, LV_EVENT_VALUE_CHANGED, NULL);
  lbl(mid, ":", &font_t22, ON_SURF);
  edMinR = makeRoller(mid, "00\n15\n30\n45", 56);
  lv_obj_add_event_cb(edMinR, [](lv_event_t *e) { edM = lv_roller_get_selected((lv_obj_t *)lv_event_get_target(e)) * 15; schedEdShow(); }, LV_EVENT_VALUE_CHANGED, NULL);
  lv_obj_t *card = button(mid, 0, 72, 4);  // what the schedule does: tap to set it on the Fancoil screen
  lv_obj_set_flex_grow(card, 1);
  paint(card, T_HIGH, ON_SURF, 22, true);
  lv_obj_set_style_pad_hor(card, 12, 0);
  flex(card, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, 4);
  lv_obj_t *top = node(card, LV_PCT(100), LV_SIZE_CONTENT);
  flex(top, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 8);
  lv_obj_t *circ = iconBtn(top, 28, IC_FLAME, &font_i16, SEC_CONT, ON_SEC_CONT, false);
  lv_obj_remove_flag(circ, LV_OBJ_FLAG_CLICKABLE);
  edActIcon = lv_obj_get_child(circ, 0);
  edActName = lbl(top, "", &font_t18, ON_SURF);
  lv_obj_set_flex_grow(edActName, 1);
  lbl(top, IC_CHEV, &font_i18, ON_VAR);
  edActDetail = lbl(card, "", &font_t14, ON_VAR);
  lv_obj_add_event_cb(card, [](lv_event_t *) { schedActionOpen(); }, LV_EVENT_CLICKED, NULL);

  lv_obj_t *days = node(scrSchedEdit, LV_PCT(100), 34);
  flex(days, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 4);
  for (int i = 0; i < 7; i++) {
    edDayBtn[i] = button(days, 0, 34, 0);
    lv_obj_set_flex_grow(edDayBtn[i], 1);
    paint(edDayBtn[i], T_HIGH, ON_VAR, 12, true, PRIMARY, ON_PRIMARY, 17);
    lbl(edDayBtn[i], DAY_SHORT[i], &font_t13);
    lv_obj_add_event_cb(edDayBtn[i], [](lv_event_t *e) { edDays ^= 1 << (int)(intptr_t)lv_event_get_user_data(e); schedEdShow(); }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
  edSave = button(scrSchedEdit, LV_PCT(100), 44, 8);
  paint(edSave, PRIMARY, ON_PRIMARY, 22, false);
  lv_obj_set_style_bg_color(edSave, C(CONT), LV_STATE_DISABLED);
  lv_obj_set_style_text_color(edSave, C(DIS_TEXT), LV_STATE_DISABLED);
  lv_obj_set_style_border_width(edSave, 1, LV_STATE_DISABLED);
  lv_obj_set_style_border_color(edSave, C(DIS_BORDER), LV_STATE_DISABLED);
  lbl(edSave, IC_CHECK, &font_i20);
  edSaveLbl = lbl(edSave, "Save", &font_t15);
  lv_obj_add_event_cb(edSave, [](lv_event_t *) {
    if (edProblem()) return;
    int i = schedIdx >= 0 ? schedIdx : sched_free(cur);
    if (i >= 0) { sched[cur][i] = edSched(); sched_save(cur); }
    go(scrSchedule, false);  // rebuilt from the model when it opens
  }, LV_EVENT_CLICKED, NULL);
}
static void showEditor() {
  lv_obj_t *s = scrSchedEdit;  // build first: schedEdShow() touches its widgets
  lv_roller_set_selected(edHourR, edH, LV_ANIM_OFF);
  lv_roller_set_selected(edMinR, edM / 15, LV_ANIM_OFF);
  schedEdShow();
  go(s, true);
}
static void openSchedEditor(int idx) {
  schedIdx = idx;
  if (idx >= 0) {
    const Sched &s = sched[cur][idx];
    edH = s.h; edM = s.m / 15 * 15; edDays = s.days; edPwr = s.pwr; edMode = s.mode & 3; edFan = s.fan & 3; edT2 = s.t2; edOn = s.on;
  } else {  // a new schedule starts from what the fancoil is doing now
    edH = 7; edM = 0; edDays = 0x1F; edPwr = true; edOn = true;
    edMode = fc[cur].mode & 3; edFan = fc[cur].fan & 3; edT2 = constrain((int)(fc[cur].target * 2.0f + 0.5f), 20, 60);
  }
  showEditor();
}

// -- Copy to: the draft goes to the fancoils you tap (not the same schedule twice, not into a full list) --
static int cloneState(int j) {  // 0 can copy, 1 this fancoil, 2 already has it, 3 full, 4 copied just now
  if (j == cur) return 1;
  if (cloneDone & (1 << j)) return 4;
  if (sched_has(j, edSched(), -1)) return 2;
  if (sched_free(j) < 0) return 3;
  return 0;
}
static void cloneRowShow(int j) {
  static const char *TXT[5] = {"Copy here", "This fan coil", "Already has this schedule", "Full · 4 of 4", "Copied"};
  int st = cloneState(j);
  lv_obj_t *r = cloneRow[j];
  lv_label_set_text(lv_obj_get_child(lv_obj_get_child(r, 1), 1), TXT[st]);
  lv_label_set_text(lv_obj_get_child(lv_obj_get_child(r, 0), 0), st == 4 ? IC_CHECK : IC_FAN);
  lv_obj_set_style_opa(r, st == 0 || st == 4 ? LV_OPA_COVER : LV_OPA_50, 0);
}
static void buildSchedClone() {
  scrSchedClone_ = newScreen();
  Sched s = edSched();
  char d[24], a[40], sub[72];
  daysText(s.days, d, sizeof d);
  sched_action_text(s, a, sizeof a);
  snprintf(sub, sizeof sub, "%02d:%02d · %s · %s", s.h, s.m, d, a);
  backBar(scrSchedClone, "Copy to", sub, [](lv_event_t *) { showEditor(); });
  cloneList = node(scrSchedClone, LV_PCT(100), 0);
  lv_obj_set_flex_grow(cloneList, 1);
  flex(cloneList, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
  lv_obj_add_flag(cloneList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(cloneList, LV_DIR_VER);
  scrollCue(cloneList);
  memset(cloneRow, 0, sizeof cloneRow);
  for (int j = 0; j < N_FC; j++) {
    if (!fc[j].paired) continue;
    lv_obj_t *r = cloneRow[j] = settingRow(cloneList, IC_FAN, fc[j].name, "");
    lv_obj_add_event_cb(r, [](lv_event_t *e) {  // rows stay clickable when they cannot take the copy: a row that is not clickable cannot start a swipe
      int j = (int)(intptr_t)lv_event_get_user_data(e);
      if (cloneState(j)) return;
      sched[j][sched_free(j)] = edSched();
      sched_save(j);
      cloneDone |= 1 << j;
      for (int k = 0; k < N_FC; k++) if (cloneRow[k]) cloneRowShow(k);
    }, LV_EVENT_CLICKED, (void *)(intptr_t)j);
    cloneRowShow(j);
  }
}

// ---- Fan curve: fan speed on Auto by distance from the target, drawn as a line through draggable dots ----
// Drag a dot along the axis and between the rows; tap an empty spot to add a dot; hold a dot to remove it.
#define CURVE_X0 40      // plot area inside the graph box
#define CURVE_W 250
#define CURVE_H 107
#define CURVE_AXIS 6.0f  // the x axis runs from 0 to this many degrees
static int CURVE_Y[4] = {81, 60, 38, 17};  // the rows of off, low, medium and high (set in buildCurve from the space the graph gets)
#define CURVE_ZONES 16   // the most speed zones a curve can have: 6 dots zig-zagging between Off and High give 16
static lv_obj_t *curvePlot, *curveLine, *curveDot[FAN_PTS], *curveBand[CURVE_ZONES];
static lv_point_precise_t curvePts[FAN_PTS + 2];
static int curveSel = 0;            // the dot touched last: its values are in the readout
static uint32_t curveHoldAt = 0;    // when the finger came down on a dot
static lv_point_t curveDown;        // and where
static bool curveMoved = false, curveGone = false;
static int curveX(float d) { return CURVE_X0 + (int)lroundf(d * CURVE_W / CURVE_AXIS); }
static void curveShow() {
  Fancoil &f = fc[cur];
  const int n = f.fanN;
  if (curveSel >= n) curveSel = n - 1;
  curvePts[0] = {(lv_value_precise_t)curveX(0), (lv_value_precise_t)CURVE_Y[f.fanL[0]]};  // flat, then through the dots, then flat
  for (int i = 0; i < n; i++) curvePts[i + 1] = {(lv_value_precise_t)curveX(f.fanX[i]), (lv_value_precise_t)CURVE_Y[f.fanL[i]]};
  curvePts[n + 1] = {(lv_value_precise_t)curveX(CURVE_AXIS), (lv_value_precise_t)CURVE_Y[f.fanL[n - 1]]};
  lv_line_set_points(curveLine, curvePts, n + 2);
  for (int i = 0; i < FAN_PTS; i++) {
    if (i >= n) { lv_obj_add_flag(curveDot[i], LV_OBJ_FLAG_HIDDEN); continue; }
    lv_obj_remove_flag(curveDot[i], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(curveDot[i], curveX(f.fanX[i]) - 9, CURVE_Y[f.fanL[i]] - 9);
    lv_obj_set_style_border_width(curveDot[i], i == curveSel ? 5 : 3, 0);
  }
  // the zones: which speed the fan runs on, how far from the setpoint, as a tint behind the line (darker = faster)
  struct Zone { float a, b; int sp; } zs[CURVE_ZONES];
  int nz = 0;
  for (int i = 0; i <= 60; i++) {
    float e = i / 10.0f;
    int sp = thermo_curve_speed(f, e);
    if (nz && zs[nz - 1].sp == sp) zs[nz - 1].b = e;
    else if (nz < CURVE_ZONES) zs[nz++] = {e, e, sp};
    else zs[nz - 1].b = e;
  }
  for (int z = 0; z < CURVE_ZONES; z++) {
    if (z >= nz) { lv_obj_add_flag(curveBand[z], LV_OBJ_FLAG_HIDDEN); continue; }
    float x1 = z + 1 < nz ? zs[z + 1].a : CURVE_AXIS;
    lv_obj_set_pos(curveBand[z], curveX(zs[z].a), CURVE_Y[3]);
    lv_obj_set_size(curveBand[z], curveX(x1) - curveX(zs[z].a), CURVE_Y[0] - CURVE_Y[3]);
    lv_obj_set_style_bg_opa(curveBand[z], zs[z].sp == 0 ? LV_OPA_TRANSP : zs[z].sp == 1 ? LV_OPA_20 : zs[z].sp == 2 ? LV_OPA_40 : LV_OPA_60, 0);
    lv_obj_remove_flag(curveBand[z], LV_OBJ_FLAG_HIDDEN);
  }
}
static bool curveTouch(float *d, int *lvl, lv_point_t *p) {  // where the finger is: distance on the axis and the nearest speed row
  lv_indev_t *in = lv_indev_active();
  if (!in) return false;
  lv_indev_get_point(in, p);
  lv_area_t a;
  lv_obj_get_coords(curvePlot, &a);
  *d = roundf((p->x - a.x1 - CURVE_X0) * CURVE_AXIS / CURVE_W / FAN_CURVE_STEP) * FAN_CURVE_STEP;  // snaps to the steps
  int py = p->y - a.y1;
  *lvl = 0;
  for (int k = 1; k < 4; k++) if (abs(py - CURVE_Y[k]) < abs(py - CURVE_Y[*lvl])) *lvl = k;
  return true;
}
static void curveSet(int i, float v, int lvl) {  // dot i moves to distance v on speed line lvl; the dots keep their order
  Fancoil &f = fc[cur];
  float lo = i == 0 ? 0.0f : f.fanX[i - 1] + FAN_CURVE_GAP;
  float hi = i == f.fanN - 1 ? FAN_CURVE_MAX : f.fanX[i + 1] - FAN_CURVE_GAP;
  v = constrain(v, lo, hi);
  if (fabsf(v - f.fanX[i]) < 0.001f && lvl == f.fanL[i]) return;
  f.fanX[i] = v;
  f.fanL[i] = lvl;
  model_touch(cur);
  curveShow();
}
static void curveAdd(float v, int lvl) {  // a new dot, in its place along the axis; not too close to the others
  Fancoil &f = fc[cur];
  if (f.fanN >= FAN_PTS || v < 0 || v > FAN_CURVE_MAX) return;
  int at = 0;
  while (at < f.fanN && f.fanX[at] < v) at++;
  if (at > 0 && v - f.fanX[at - 1] < FAN_CURVE_GAP - 0.001f) return;
  if (at < f.fanN && f.fanX[at] - v < FAN_CURVE_GAP - 0.001f) return;
  for (int j = f.fanN; j > at; j--) { f.fanX[j] = f.fanX[j - 1]; f.fanL[j] = f.fanL[j - 1]; }
  f.fanX[at] = v;
  f.fanL[at] = lvl;
  f.fanN++;
  curveSel = at;
  model_touch(cur);
  curveShow();
}
static void curveRemove(int i) {
  Fancoil &f = fc[cur];
  if (f.fanN <= 1) return;  // a curve keeps at least one dot
  for (int j = i; j < f.fanN - 1; j++) { f.fanX[j] = f.fanX[j + 1]; f.fanL[j] = f.fanL[j + 1]; }
  f.fanN--;
  curveSel = i < f.fanN ? i : f.fanN - 1;
  model_touch(cur);
  curveShow();
}
static void curveDotEvent(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  lv_event_code_t code = lv_event_get_code(e);
  float d;
  int lvl;
  lv_point_t p;
  if (code == LV_EVENT_PRESSED) {
    curveMoved = curveGone = false;
    curveHoldAt = millis();
    curveSel = i;
    if (curveTouch(&d, &lvl, &p)) curveDown = p;
    curveShow();
  } else if (code == LV_EVENT_PRESSING) {
    if (curveGone || !curveTouch(&d, &lvl, &p)) return;
    if (!curveMoved && abs(p.x - curveDown.x) < 7 && abs(p.y - curveDown.y) < 7) {  // still held: after a moment the dot goes
      if (millis() - curveHoldAt > 900) { curveGone = true; curveRemove(i); }
      return;
    }
    curveMoved = true;
    curveSet(i, d, lvl);
  }
}
static void curveTap(lv_event_t *) {  // a tap on the empty graph adds a dot there
  float d;
  int lvl;
  lv_point_t p;
  if (curveTouch(&d, &lvl, &p)) curveAdd(d, lvl);
}
static void buildCurve() {
  scrCurve_ = newScreen();
  lv_obj_set_style_pad_row(scrCurve, 6, 0);
  backBar(scrCurve, "Fan curve", fc[cur].name, toMoreBack);
  curvePlot = node(scrCurve, LV_PCT(100), 0);
  lv_obj_set_flex_grow(curvePlot, 1);  // the graph takes all the space between the bar and the caption
  lv_obj_t *cap = captionLbl(scrCurve, "Tap the graph to add a dot. Hold a dot to remove it.");
  lv_obj_set_width(cap, LV_PCT(100));
  lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_update_layout(scrCurve);
  const int curveH = lv_obj_get_height(curvePlot);
  const int rowTop = 8, rowBase = curveH - 24;  // room for the degrees under the lowest row
  for (int k = 0; k < 4; k++) CURVE_Y[k] = rowBase - (int)lroundf(k * (rowBase - rowTop) / 3.0f);
  lv_obj_add_flag(curvePlot, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(curvePlot, curveTap, LV_EVENT_CLICKED, NULL);
  for (int z = 0; z < CURVE_ZONES; z++) {  // zone tints, behind everything else
    curveBand[z] = node(curvePlot, 0, 0);
    lv_obj_set_style_bg_color(curveBand[z], C(PRIMARY), 0);
    lv_obj_add_flag(curveBand[z], LV_OBJ_FLAG_HIDDEN);
  }
  for (int d = 0; d <= (int)CURVE_AXIS; d++) {  // one vertical grid line per degree
    lv_obj_t *g = node(curvePlot, 1, CURVE_Y[0] - CURVE_Y[3] + 10);
    lv_obj_set_pos(g, curveX((float)d), CURVE_Y[3] - 5);
    lv_obj_set_style_bg_color(g, C(OUTLINE_V), 0);
    lv_obj_set_style_bg_opa(g, LV_OPA_50, 0);
  }
  for (int k = 0; k < 4; k++) {  // one horizontal grid line per speed
    lv_obj_t *g = node(curvePlot, CURVE_W, 1);
    lv_obj_set_pos(g, CURVE_X0, CURVE_Y[k]);
    lv_obj_set_style_bg_color(g, C(OUTLINE_V), 0);
    lv_obj_set_style_bg_opa(g, LV_OPA_COVER, 0);
  }
  static const char *lvl[4] = {"Off", "Low", "Med", "High"};
  for (int k = 0; k < 4; k++) {
    lv_obj_t *l = lbl(curvePlot, lvl[k], &font_t12, ON_VAR);
    lv_obj_set_width(l, 34);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(l, 0, CURVE_Y[k] - 7);
  }
  for (int d = 0; d <= (int)CURVE_AXIS; d++) {  // degrees from the target
    char t[6];
    snprintf(t, sizeof t, "%d°", d);
    lv_obj_t *l = lbl(curvePlot, t, &font_t12, ON_VAR);
    lv_obj_set_width(l, 28);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(l, curveX((float)d) - 14, CURVE_Y[0] + 11);
  }
  curveLine = lv_line_create(curvePlot);
  lv_obj_remove_style_all(curveLine);
  lv_obj_set_pos(curveLine, 0, 0);
  lv_obj_set_size(curveLine, 296, curveH);
  lv_obj_set_style_line_width(curveLine, 6, 0);
  lv_obj_set_style_line_color(curveLine, C(PRIMARY), 0);
  lv_obj_set_style_line_rounded(curveLine, true, 0);
  for (int i = 0; i < FAN_PTS; i++) {  // the dots on the line (the ones past the count stay hidden)
    lv_obj_t *dot = lv_obj_create(curvePlot);
    lv_obj_remove_style_all(dot);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(dot, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | KEEP_PRESS));
    lv_obj_set_size(dot, 18, 18);
    lv_obj_set_ext_click_area(dot, 9);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dot, C(ON_SURF), 0);
    lv_obj_set_style_bg_color(dot, C(ON_VAR), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(dot, 3, 0);
    lv_obj_set_style_border_color(dot, C(PRIMARY), 0);
    lv_obj_add_event_cb(dot, curveDotEvent, LV_EVENT_PRESSED, (void *)(intptr_t)i);
    lv_obj_add_event_cb(dot, curveDotEvent, LV_EVENT_PRESSING, (void *)(intptr_t)i);
    curveDot[i] = dot;
  }
  curveSel = 0;
  curveShow();
}

// ---- Calibrate ----
static lv_obj_t *calVal, *calSub, *calShown;
static void calShow() {
  char b[28];
  snprintf(b, sizeof b, "%+.1f°", fc[cur].calOffset);
  lv_label_set_text(calVal, b);
  bool ext = fc_temp_src(cur) == TS_EXT;
  if (ext) snprintf(b, sizeof b, "Home Assistant sensor");  // the offset applies to the node's sensor only
  else if (isnan(fc[cur].now)) snprintf(b, sizeof b, "Measured --");
  else snprintf(b, sizeof b, "Measured %.1f°", fc[cur].now);
  lv_label_set_text(calSub, b);
  if (isnan(fc_temp(cur))) snprintf(b, sizeof b, "--"); else snprintf(b, sizeof b, "%.1f°", fc_temp(cur));
  lv_label_set_text(calShown, b);
}
static void buildCalib() {
  scrCalib_ = newScreen();
  lv_obj_set_style_pad_row(scrCalib, 6, 0);
  backBar(scrCalib, "Calibrate", fc[cur].name, toMoreBack);
  stepper(scrCalib, [](lv_event_t *) { fc[cur].calOffset = constrain(fc[cur].calOffset - 0.1f, -5.0f, 5.0f); model_touch(cur); calShow(); refreshAll(); },
          [](lv_event_t *) { fc[cur].calOffset = constrain(fc[cur].calOffset + 0.1f, -5.0f, 5.0f); model_touch(cur); calShow(); refreshAll(); }, &calVal);
  lv_obj_t *r = settingRow(scrCalib, IC_THERMO, "Shown temperature", "");
  lv_obj_t *col = lv_obj_get_child(r, 1);
  calSub = lv_obj_get_child(col, 1);
  calShown = lbl(r, "", &font_t14, ON_VAR);
  wideButton(scrCalib, IC_REFRESH, "Reset offset", false, [](lv_event_t *) { fc[cur].calOffset = 0; model_touch(cur); calShow(); refreshAll(); });
  calShow();
}

// ---- Time: clock labels + time zone ----
static void clockTexts(char *hm, size_t n, char *settings, size_t sn) {
  struct tm t;
  if (clock_now(&t)) {
    snprintf(hm, n, "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(settings, sn, "%s · %s", hm, clock_zone_name(clock_zone()));
  } else {
    hm[0] = 0;
    snprintf(settings, sn, wifi_state() == WS_CONNECTED ? "Waiting for network time" : "Needs Wi-Fi · %s", clock_zone_name(clock_zone()));
  }
}
static void updateClockLabels() {
  char hm[8], st[40];
  clockTexts(hm, sizeof hm, st, sizeof st);
  if (homeClock && strcmp(lv_label_get_text(homeClock), hm)) lv_label_set_text(homeClock, hm);
  if (setTimeSub && strcmp(lv_label_get_text(setTimeSub), st)) lv_label_set_text(setTimeSub, st);
  if (timeSub && strcmp(lv_label_get_text(timeSub), st)) lv_label_set_text(timeSub, st);
}
static void refreshTimeList() {
  lv_obj_clean(timeList);
  for (int i = 0; i < N_ZONES; i++) {
    lv_obj_t *r = settingRow(timeList, IC_CLOCK, clock_zone_name(i), clock_zone_offset(i));
    if (i == clock_zone()) lbl(r, IC_CHECK, &font_i22, PRIMARY);
    lv_obj_add_event_cb(r, [](lv_event_t *e) {
      clock_set_zone((int)(intptr_t)lv_event_get_user_data(e));
      refreshTimeList();
      updateClockLabels();
    }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
}
static void buildTime() {
  scrTime_ = newScreen();
  lv_obj_t *bar = backBar(scrTime, "Time", "", [](lv_event_t *) { go(scrSettings, false); });
  timeSub = lv_obj_get_child(lv_obj_get_child(bar, 1), 1);
  timeList = node(scrTime, LV_PCT(100), 0);
  lv_obj_set_flex_grow(timeList, 1);
  flex(timeList, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
  lv_obj_add_flag(timeList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(timeList, LV_DIR_VER);
  scrollCue(timeList);
  refreshTimeList();
  updateClockLabels();
}

// ---- ESP-NOW + pairing ----
static lv_obj_t *nodeList, *nodeScroll, *pairBtn, *pairNote, *reorderBtn, *espSubLbl, *spinArc;
static lv_obj_t *nodeRow[N_FC];            // row of each paired fancoil (by slot)
static bool reorderMode = false;           // drag handles shown
static int dragSlot = -1, dragDy = 0, dragPitch = 60;
static lv_timer_t *spinTimer = NULL, *pairTimer = NULL;
static int spinAngle = 0;
static int delSlot = -1;
static uint32_t pairSince = 0;  // when the pairing search started
static void dialogShow(const char *title, const char *bodyText, const char *cancelL, const char *okL, void (*ok)(), void (*cancel)());

static void refreshNodes();

// Reordering: drag a handle up or down; the rows it passes make room, and past half a row it takes that place.
static void swapSlots(int a, int b) { fc_swap(a, b); sched_swap(a, b); thermo_swap(a, b); espnow_swap_slots(a, b); }
static void compactSlots() {  // the paired fancoils sit in the first slots: the ones after a gap move up
  for (int i = 0; i < N_FC; i++) {
    if (fc[i].paired) continue;
    for (int j = i + 1; j < N_FC; j++) if (fc[j].paired) { swapSlots(i, j); break; }
  }
}
static int reorderFrom = -1, reorderTo = -1;
static void applyReorder(void *) {
  int step = reorderTo > reorderFrom ? 1 : -1;
  for (int k = reorderFrom; k != reorderTo; k += step) swapSlots(k, k + step);
  reorderFrom = reorderTo = -1;
  if (nodeList) refreshNodes();
  refreshAll();
}
static int dragPlace(int slot, int n) {  // where the dragged row would land; the rows in between shift by one place
  int target = constrain(slot + (int)lroundf((float)dragDy / dragPitch), 0, n - 1);
  for (int j = 0; j < N_FC; j++) {
    if (!nodeRow[j] || j == slot) continue;
    int t = 0;
    if (target > slot && j > slot && j <= target) t = -dragPitch;
    else if (target < slot && j < slot && j >= target) t = dragPitch;
    lv_obj_set_style_translate_y(nodeRow[j], t, 0);
  }
  return target;
}
static void dragEvent(lv_event_t *e) {
  lv_event_code_t code = lv_event_get_code(e);
  int slot = (int)(intptr_t)lv_event_get_user_data(e);
  int n = fc_paired_count();
  if (!nodeRow[slot]) return;
  if (code == LV_EVENT_PRESSED) {
    dragSlot = slot;
    dragDy = 0;
    lv_obj_update_layout(nodeList);
    int first = -1, second = -1;
    for (int j = 0; j < N_FC; j++) if (nodeRow[j]) { if (first < 0) first = j; else if (second < 0) second = j; }
    dragPitch = second >= 0 ? abs((int)lv_obj_get_y(nodeRow[second]) - (int)lv_obj_get_y(nodeRow[first])) : 60;
    if (dragPitch < 20) dragPitch = 60;
    lv_obj_set_style_border_color(nodeRow[slot], C(PRIMARY), 0);
    lv_obj_set_style_border_width(nodeRow[slot], 2, 0);
  } else if (code == LV_EVENT_PRESSING && dragSlot == slot) {
    lv_point_t v;
    lv_indev_get_vect(lv_indev_active(), &v);
    dragDy = constrain(dragDy + v.y, -slot * dragPitch, (n - 1 - slot) * dragPitch);
    lv_obj_set_style_translate_y(nodeRow[slot], dragDy, 0);
    dragPlace(slot, n);
  } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && dragSlot == slot) {
    int target = dragPlace(slot, n);
    dragSlot = -1;
    if (target != slot) {
      reorderFrom = slot;
      reorderTo = target;
      lv_async_call(applyReorder, NULL);  // rebuilds the list: not from inside this event
    } else {  // not far enough: snap back
      for (int j = 0; j < N_FC; j++) if (nodeRow[j]) lv_obj_set_style_translate_y(nodeRow[j], 0, 0);
      lv_obj_set_style_border_width(nodeRow[slot], 1, 0);
      lv_obj_set_style_border_color(nodeRow[slot], C(OUTLINE_V), 0);
    }
  }
}

static bool nodesDirty = false;  // a rebuild was held back while the list was being touched
static bool nodesTouched() {     // a finger is down, or the list is still scrolling
  lv_indev_t *in = lv_indev_get_next(NULL);
  return (in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) || (nodeScroll && lv_obj_is_scrolling(nodeScroll));
}
static void refreshNodes() {
  if (dragSlot >= 0) return;  // a handle is being dragged: the rows must not be rebuilt under the finger
  if (nodesTouched()) { nodesDirty = true; return; }  // a report must not cancel a scroll: it is rebuilt right after
  nodesDirty = false;
  int keepY = nodeScroll ? (int)lv_obj_get_scroll_y(nodeScroll) : 0;  // reports rebuild the list often: stay where the user scrolled to
  lv_obj_clean(nodeList);
  memset(nodeRow, 0, sizeof nodeRow);
  int paired = fc_paired_count();
  if (paired < 2) reorderMode = false;  // nothing to reorder with a single fancoil
  for (int i = 0; i < N_FC; i++) {
    if (!fc[i].paired) continue;
    int link = fc_link(i);
    char id[20], sub[48], title[32];
    fc_node_id(i, id, sizeof id);
    snprintf(sub, sizeof sub, "%s · %s", id, link == FC_ONLINE ? "online" : "offline");
    snprintf(title, sizeof title, "%d · %s", i + 1, fc[i].name);  // the number is the position on Home
    lv_obj_t *r = settingRow(nodeList, IC_RADIO, title, sub);
    nodeRow[i] = r;
    if (link != FC_ONLINE) {  // dimmed icon
      lv_obj_t *ic = lv_obj_get_child(r, 0);
      lv_obj_set_style_bg_color(ic, C(CONT), 0);
      lv_obj_set_style_text_color(ic, C(DIS_TEXT), 0);
    }
    if (reorderMode) {
      // no tap-to-remove while reordering: the row gets no click handler here. It stays clickable, so a finger on it still scrolls the list
      lv_obj_t *col = lv_obj_get_child(r, 1);  // the name and the id get "..." instead of running under the buttons
      for (int k = 0; k < 2; k++) {
        lv_obj_t *t = lv_obj_get_child(col, k);
        lv_obj_set_width(t, LV_PCT(100));
        lv_obj_set_height(t, lv_font_get_line_height(lv_obj_get_style_text_font(t, 0)));  // one line, so the text is cut with dots and does not wrap
        lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
      }
      lv_obj_t *wb = button(r, 58, 34, 0);  // Auto: two cards share a page. Wide: this card takes a whole page
      paint(wb, T_HIGHEST, ON_VAR, 17, true, PRIMARY, ON_PRIMARY);
      lbl(wb, fc[i].wide ? "Wide" : "Auto", &font_t13);
      setState(wb, LV_STATE_CHECKED, fc[i].wide);
      lv_obj_add_event_cb(wb, [](lv_event_t *e) {
        lv_obj_t *b = (lv_obj_t *)lv_event_get_target(e);
        int sl = (int)(intptr_t)lv_event_get_user_data(e);
        fc[sl].wide = !fc[sl].wide;
        model_touch(sl);
        lv_label_set_text(lv_obj_get_child(b, 0), fc[sl].wide ? "Wide" : "Auto");
        setState(b, LV_STATE_CHECKED, fc[sl].wide);
      }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
      lv_obj_t *h = button(r, 48, 44, 0);              // the grab area
      lv_obj_remove_flag(h, LV_OBJ_FLAG_SCROLL_CHAIN);  // dragging the handle must not scroll the list
      lv_obj_add_flag(h, KEEP_PRESS);
      lbl(h, IC_DRAG, &font_i22, ON_VAR);
      lv_obj_add_event_cb(h, dragEvent, LV_EVENT_ALL, (void *)(intptr_t)i);
      continue;
    }
    if (link == FC_ONLINE) {
      char rs[16];
      if (fc[i].rssi) snprintf(rs, sizeof rs, "%d dBm", (int)fc[i].rssi); else rs[0] = 0;
      lbl(r, rs, &font_t14, ON_VAR);
    } else {
      char last[24];
      fc_seen_text(i, last, sizeof last);
      lbl(r, last, &font_t13, DIS_TEXT);
    }
    lv_obj_add_event_cb(r, [](lv_event_t *e) {
      delSlot = (int)(intptr_t)lv_event_get_user_data(e);
      char id2[20], body[96];
      fc_node_id(delSlot, id2, sizeof id2);
      snprintf(body, sizeof body, "%s (%s) will stop following this controller. Pair it again to bring it back.", fc[delSlot].name, id2);
      dialogShow("Remove fancoil?", body, "Cancel", "Remove", []() {
        if (delSlot < 0) return;
        espnow_unpair(delSlot);  // tells the node to go back to pairing mode
        fc_unpair(delSlot);
        compactSlots();  // the fancoils after it move up
        delSlot = -1;
        if (nodeList) refreshNodes();  // the dialog closes right after this
        refreshAll();
      }, []() { delSlot = -1; });
    }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
  // pair button: not while reordering, not when both slots are used
  bool full = fc_free_slot() < 0;
  if (reorderMode || full) lv_obj_add_flag(pairBtn, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(pairBtn, LV_OBJ_FLAG_HIDDEN);
  if (reorderMode || !full) lv_obj_add_flag(pairNote, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(pairNote, LV_OBJ_FLAG_HIDDEN);
  // header button: only with more than one fancoil; becomes a tick while reordering
  if (paired < 2) lv_obj_add_flag(reorderBtn, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(reorderBtn, LV_OBJ_FLAG_HIDDEN);
  lv_label_set_text(lv_obj_get_child(reorderBtn, 0), reorderMode ? IC_CHECK : IC_REORDER);
  lv_obj_set_style_bg_color(reorderBtn, C(reorderMode ? PRIMARY : T_HIGH), 0);
  lv_obj_set_style_text_color(reorderBtn, C(reorderMode ? ON_PRIMARY : ON_SURF), 0);
  if (espSubLbl) {
    char sub[48];
    if (reorderMode) snprintf(sub, sizeof sub, "Drag to reorder · Auto / Wide size");
    else if (wifi_state() == WS_CONNECTED) snprintf(sub, sizeof sub, paired ? "Channel %d · tap one to remove" : "Channel %d · nothing paired yet", wifi_channel());
    else snprintf(sub, sizeof sub, paired ? "Wi-Fi off · tap one to remove" : "Wi-Fi off · nothing paired yet");
    lv_label_set_text(espSubLbl, sub);
  }
  if (nodeScroll) {  // back to where the list was scrolled to
    lv_obj_update_layout(nodeScroll);
    lv_obj_scroll_to_y(nodeScroll, keepY, LV_ANIM_OFF);
  }
}
static void pairStop() {
  if (spinTimer) { lv_timer_delete(spinTimer); spinTimer = NULL; }
  if (pairTimer) { lv_timer_delete(pairTimer); pairTimer = NULL; }
}
static void pairStart() {
  pairStop();
  espnow_pair_start();
  pairSince = millis();
  spinTimer = lv_timer_create([](lv_timer_t *) { spinAngle = (spinAngle + 28) % 360; lv_arc_set_rotation(spinArc, spinAngle); }, 70, NULL);
  pairTimer = lv_timer_create([](lv_timer_t *) {  // polls the hub for a node that answered
    uint8_t m[6]; int8_t r; uint16_t fw; uint8_t fl;
    if (espnow_pair_found(m, &r, &fw, &fl)) { pairStop(); go(scrPairFound, true); }
    else if (millis() - pairSince > 60000) { pairStop(); go(scrEspNow, false); }  // nothing in a minute
  }, 300, NULL);  // pairStop deletes it
  go(scrPairSearch, true);
}
static void buildEspNow() {
  scrEspNow_ = newScreen();
  espnow_pair_stop();  // any pairing attempt ends when this list is shown again
  reorderMode = false;
  lv_obj_t *bar = backBar(scrEspNow, "Fan coils", "", [](lv_event_t *) { go(scrHA, false); });
  espSubLbl = lv_obj_get_child(lv_obj_get_child(bar, 1), 1);
  reorderBtn = iconBtn(bar, 40, IC_REORDER, &font_i20, T_HIGH, ON_SURF);  // top right: change the order
  lv_obj_add_event_cb(reorderBtn, [](lv_event_t *) {
    reorderMode = !reorderMode;
    if (nodeList) refreshNodes();
  }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *scroll = nodeScroll = node(scrEspNow, LV_PCT(100), 0);  // up to 6 rows and the pair button: scrolls
  lv_obj_set_flex_grow(scroll, 1);
  flex(scroll, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 8);
  lv_obj_add_flag(scroll, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(scroll, LV_DIR_VER);
  scrollCue(scroll);
  nodeList = node(scroll, LV_PCT(100), LV_SIZE_CONTENT);
  flex(nodeList, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 8);
  pairBtn = wideButton(scroll, IC_PLUS, "Pair new fancoil", true, [](lv_event_t *) { pairStart(); });
  char full[72];
  snprintf(full, sizeof full, "All %d fancoil slots are in use. Remove one to pair another.", N_FC);
  pairNote = lbl(scroll, full, &font_t14, ON_VAR);
  lv_label_set_long_mode(pairNote, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(pairNote, LV_PCT(100));
  refreshNodes();
}
static lv_obj_t *centerBox(lv_obj_t *scr) {
  lv_obj_t *c = node(scr, LV_PCT(100), 0);
  lv_obj_set_flex_grow(c, 1);
  flex(c, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, 6);
  return c;
}
static void buildPairSearch() {
  scrPairSearch_ = newScreen();
  backBar(scrPairSearch, "Pairing", "Hold the button on the node", [](lv_event_t *) { pairStop(); go(scrEspNow, false); });
  lv_obj_t *c = centerBox(scrPairSearch);
  spinArc = lv_arc_create(c);
  lv_obj_remove_style_all(spinArc);
  lv_obj_remove_flag(spinArc, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(spinArc, 64, 64);
  lv_arc_set_bg_angles(spinArc, 0, 360);
  lv_arc_set_range(spinArc, 0, 100);
  lv_arc_set_value(spinArc, 28);
  lv_obj_set_style_arc_width(spinArc, 6, LV_PART_MAIN);
  lv_obj_set_style_arc_color(spinArc, C(T_HIGHEST), LV_PART_MAIN);
  lv_obj_set_style_arc_width(spinArc, 6, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(spinArc, C(PRIMARY), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(spinArc, true, LV_PART_INDICATOR);
  lbl(c, "Searching for fancoils...", &font_t15, ON_SURF);
  lbl(c, "Keep the node within 2 m", &font_t12, ON_VAR);
  wideButton(scrPairSearch, IC_CLOSE, "Cancel", false, [](lv_event_t *) { pairStop(); go(scrEspNow, false); });
}
static void buildPairFound() {
  scrPairFound_ = newScreen();
  backBar(scrPairFound, "Pairing", "Node found", [](lv_event_t *) { go(scrEspNow, false); });
  lv_obj_t *c = centerBox(scrPairFound);
  lv_obj_t *ic = lv_obj_create(c);
  lv_obj_remove_style_all(ic);
  lv_obj_remove_flag(ic, (lv_obj_flag_t)(LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE));
  lv_obj_set_size(ic, 52, 52);
  lv_obj_set_style_bg_opa(ic, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(ic, C(PRIMARY), 0);
  lv_obj_set_style_radius(ic, LV_RADIUS_CIRCLE, 0);
  flex(ic, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lbl(ic, IC_CHECK, &font_i28, ON_PRIMARY);
  char fid[32], fsig[56];
  uint8_t fm[6] = {0}; int8_t fr = 0; uint16_t ffw = 0; uint8_t ffl = 0;
  espnow_pair_found(fm, &fr, &ffw, &ffl);
  (void)ffl;
  snprintf(fid, sizeof fid, "%s found", espnow_pair_name()[0] ? espnow_pair_name() : "Fancoil");
  if (fr) snprintf(fsig, sizeof fsig, "fancoil-%02X%02X · %d dBm · fw %u.%u", fm[4], fm[5], (int)fr, ffw >> 8, ffw & 0xFF);
  else snprintf(fsig, sizeof fsig, "fancoil-%02X%02X · fw %u.%u", fm[4], fm[5], ffw >> 8, ffw & 0xFF);
  lbl(c, fid, &font_t16, ON_SURF);
  lbl(c, fsig, &font_t12, ON_VAR);
  lv_obj_t *row = node(scrPairFound, LV_PCT(100), 48);
  flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, 8);
  lv_obj_t *cancel = button(row, 0, 48, 0);
  lv_obj_set_flex_grow(cancel, 1);
  paint(cancel, SEC_CONT, ON_SEC_CONT, 24, true);
  lbl(cancel, "Cancel", &font_t15);
  lv_obj_add_event_cb(cancel, [](lv_event_t *) { go(scrEspNow, false); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *add = button(row, 0, 48, 6);
  lv_obj_set_flex_grow(add, 1);
  paint(add, PRIMARY, ON_PRIMARY, 24, false);
  lbl(add, IC_CHECK, &font_i20);
  lbl(add, "Add", &font_t15);
  lv_obj_add_event_cb(add, [](lv_event_t *) {
    int i = fc_free_slot();
    if (i >= 0) espnow_pair_accept(i);  // pairs, stores the key and sends it to the node
    refreshAll();
    go(scrEspNow, false);
  }, LV_EVENT_CLICKED, NULL);
}

// ---- text input with keyboard ----
static lv_obj_t *textTa, *textTitle, *kbObj;
static int textBackId = 1;  // 0 Wi-Fi, 1 Home Assistant, 2 fancoil detail
static int textPurpose = 0;               // 0 wifi password, 1 MQTT broker, 2 fancoil name, 3 MQTT user, 4 MQTT password
static lv_obj_t *haBrokerSub = NULL, *haUserSub = NULL, *haPassSub = NULL;
static bool kbUpper = false;

static const char *KB_LOWER[] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n", "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                                 "Aa", "z", "x", "c", "v", "b", "n", "m", "DEL", "\n", "12#", "space", ".", "OK", ""};
static const char *KB_UPPER[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n", "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
                                 "Aa", "Z", "X", "C", "V", "B", "N", "M", "DEL", "\n", "12#", "space", ".", "OK", ""};
static const char *KB_SYM[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n", "-", "/", ":", ";", "(", ")", "$", "&", "@", "\n",
                               "a-z", ".", ",", "?", "!", "_", "+", "DEL", "\n", "space", "OK", ""};
#define KW(n) ((lv_buttonmatrix_ctrl_t)(n))
#define KC (LV_BUTTONMATRIX_CTRL_CHECKED)
static const lv_buttonmatrix_ctrl_t KB_CTRL_LETTERS[] = {
    KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4),
    KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4),
    (lv_buttonmatrix_ctrl_t)(6 | KC), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), (lv_buttonmatrix_ctrl_t)(6 | KC),
    (lv_buttonmatrix_ctrl_t)(6 | KC), KW(12), KW(4), (lv_buttonmatrix_ctrl_t)(8 | KC)};
static const lv_buttonmatrix_ctrl_t KB_CTRL_SYM[] = {
    KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4),
    KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4),
    (lv_buttonmatrix_ctrl_t)(6 | KC), KW(4), KW(4), KW(4), KW(4), KW(4), KW(4), (lv_buttonmatrix_ctrl_t)(6 | KC),
    KW(12), (lv_buttonmatrix_ctrl_t)(8 | KC)};

static void textAccept() {
  const char *t = lv_textarea_get_text(textTa);
  if (textPurpose == 0) { wifiPasswordEntered(t); return; }
  if (textPurpose == 1 && t[0]) {
    strlcpy(g_broker, t, sizeof g_broker);
    model_save_settings();
    if (haBrokerSub) lv_label_set_text(haBrokerSub, g_broker);
    mqtt_config_changed();
  }
  if (textPurpose == 3) {  // an empty user is allowed (broker without login)
    strlcpy(g_mqttUser, t, sizeof g_mqttUser);
    model_save_settings();
    if (haUserSub) lv_label_set_text(haUserSub, g_mqttUser[0] ? g_mqttUser : "Not set");
    mqtt_config_changed();
  }
  if (textPurpose == 4) {
    strlcpy(g_mqttPass, t, sizeof g_mqttPass);
    model_save_settings();
    if (haPassSub) lv_label_set_text(haPassSub, g_mqttPass[0] ? "Set" : "Not set");
    mqtt_config_changed();
  }
  if (textPurpose == 2 && t[0]) {
    strlcpy(fc[textFc].name, t, sizeof fc[textFc].name);
    model_touch(textFc);
    espnow_set_name(textFc, fc[textFc].name);  // the name is stored in the node
    refreshAll();
  }
  go(textBackId == 0 ? scrWifi : textBackId == 2 ? scrDetail : scrHA, false);
}
static void kbEvent(lv_event_t *e) {
  lv_obj_t *kb = (lv_obj_t *)lv_event_get_target(e);
  uint32_t id = lv_keyboard_get_selected_button(kb);
  if (id == LV_BUTTONMATRIX_BUTTON_NONE) return;
  const char *t = lv_keyboard_get_button_text(kb, id);
  if (!t) return;
  if (!strcmp(t, "Aa")) { kbUpper = !kbUpper; lv_keyboard_set_mode(kb, kbUpper ? LV_KEYBOARD_MODE_USER_2 : LV_KEYBOARD_MODE_USER_1); }
  else if (!strcmp(t, "12#")) lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_USER_3);
  else if (!strcmp(t, "a-z")) lv_keyboard_set_mode(kb, kbUpper ? LV_KEYBOARD_MODE_USER_2 : LV_KEYBOARD_MODE_USER_1);
  else if (!strcmp(t, "DEL")) lv_textarea_delete_char(textTa);
  else if (!strcmp(t, "space")) lv_textarea_add_text(textTa, " ");
  else if (!strcmp(t, "OK")) textAccept();
  else lv_textarea_add_text(textTa, t);
}
static void buildText() {
  scrText_ = newScreen();
  lv_obj_set_style_pad_all(scrText, 8, 0);
  lv_obj_set_style_pad_row(scrText, 4, 0);
  lv_obj_t *top = node(scrText, LV_PCT(100), 28);
  flex(top, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER);
  textTitle = lbl(top, "", &font_t13, ON_VAR);
  lv_obj_add_event_cb(iconBtn(top, 28, IC_CLOSE, &font_i18, T_HIGH, ON_SURF), [](lv_event_t *) { go(textBackId == 0 ? scrWifi : textBackId == 2 ? scrDetail : scrHA, false); }, LV_EVENT_CLICKED, NULL);
  textTa = lv_textarea_create(scrText);
  lv_obj_remove_style_all(textTa);
  lv_obj_set_size(textTa, LV_PCT(100), 40);
  lv_textarea_set_one_line(textTa, true);
  lv_obj_set_style_bg_opa(textTa, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(textTa, C(T_HIGH), 0);
  lv_obj_set_style_radius(textTa, 16, 0);
  lv_obj_set_style_border_width(textTa, 2, 0);
  lv_obj_set_style_border_color(textTa, C(PRIMARY), 0);
  lv_obj_set_style_pad_hor(textTa, 14, 0);
  lv_obj_set_style_pad_ver(textTa, 9, 0);
  lv_obj_set_style_text_font(textTa, &font_t16, 0);
  lv_obj_set_style_text_color(textTa, C(ON_SURF), 0);
  lv_obj_set_style_border_side(textTa, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
  lv_obj_set_style_border_width(textTa, 2, LV_PART_CURSOR);
  lv_obj_set_style_border_color(textTa, C(PRIMARY), LV_PART_CURSOR);
  lv_obj_set_style_border_opa(textTa, LV_OPA_COVER, LV_PART_CURSOR);
  lv_obj_add_state(textTa, LV_STATE_FOCUSED);

  kbObj = lv_keyboard_create(scrText);
  lv_obj_set_size(kbObj, LV_PCT(100), 0);
  lv_obj_set_flex_grow(kbObj, 1);
  lv_keyboard_set_map(kbObj, LV_KEYBOARD_MODE_USER_1, KB_LOWER, KB_CTRL_LETTERS);
  lv_keyboard_set_map(kbObj, LV_KEYBOARD_MODE_USER_2, KB_UPPER, KB_CTRL_LETTERS);
  lv_keyboard_set_map(kbObj, LV_KEYBOARD_MODE_USER_3, KB_SYM, KB_CTRL_SYM);
  lv_keyboard_set_mode(kbObj, LV_KEYBOARD_MODE_USER_1);
  lv_obj_set_style_bg_opa(kbObj, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(kbObj, 0, 0);
  lv_obj_set_style_pad_all(kbObj, 0, 0);
  lv_obj_set_style_pad_gap(kbObj, 3, 0);
  lv_obj_set_style_bg_opa(kbObj, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(kbObj, C(T_HIGH), LV_PART_ITEMS);
  lv_obj_set_style_radius(kbObj, 10, LV_PART_ITEMS);
  lv_obj_set_style_border_width(kbObj, 1, LV_PART_ITEMS);
  lv_obj_set_style_border_color(kbObj, C(OUTLINE_V), LV_PART_ITEMS);
  lv_obj_set_style_text_color(kbObj, C(ON_SURF), LV_PART_ITEMS);
  lv_obj_set_style_text_font(kbObj, &font_t14, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(kbObj, C(SEC_CONT), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED));
  lv_obj_set_style_text_color(kbObj, C(ON_SEC_CONT), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_CHECKED));
  lv_obj_set_style_bg_color(kbObj, C(PRIMARY), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_PRESSED));
  lv_obj_set_style_text_color(kbObj, C(ON_PRIMARY), (lv_style_selector_t)(LV_PART_ITEMS | LV_STATE_PRESSED));
  lv_obj_add_event_cb(kbObj, kbEvent, LV_EVENT_VALUE_CHANGED, NULL);
}
static void openText(const char *label, const char *initial, bool password, lv_obj_t *back, int purpose) {
  textBackId = (back == scrHA_) ? 1 : (back == scrDetail) ? 2 : 0;
  (void)scrText;  // build the screen first: the widgets below only exist once it is built
  textPurpose = purpose;
  lv_label_set_text(textTitle, label);
  lv_textarea_set_password_mode(textTa, password);
  lv_textarea_set_text(textTa, initial);
  kbUpper = false;
  lv_keyboard_set_mode(kbObj, LV_KEYBOARD_MODE_USER_1);
  go(scrText, true);
}

// ---- dialogs (generic) ----
static lv_obj_t *autoSw = NULL;
static void (*dlgOk)() = NULL;
static void (*dlgCancel)() = NULL;
static void dialogClose() { lv_obj_clean(lv_layer_top()); }
static void dialogShow(const char *title, const char *bodyText, const char *cancelL, const char *okL, void (*ok)(), void (*cancel)()) {
  dlgOk = ok;
  dlgCancel = cancel;
  lv_obj_t *top = lv_layer_top();
  lv_obj_clean(top);
  lv_obj_t *scrim = lv_obj_create(top);
  lv_obj_remove_style_all(scrim);
  lv_obj_set_size(scrim, 320, 240);
  lv_obj_add_flag(scrim, LV_OBJ_FLAG_CLICKABLE);  // blocks touches to the screen below
  lv_obj_set_style_bg_opa(scrim, LV_OPA_50, 0);
  lv_obj_set_style_bg_color(scrim, lv_color_black(), 0);
  lv_obj_t *card = node(scrim, 264, LV_SIZE_CONTENT);
  lv_obj_center(card);
  paint(card, T_HIGHEST, ON_SURF, 28, true);
  lv_obj_set_style_pad_all(card, 20, 0);
  flex(card, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 12);
  lbl(card, title, &font_t18, ON_SURF);
  lv_obj_t *body = lbl(card, bodyText, &font_t13, ON_VAR);
  lv_label_set_long_mode(body, LV_LABEL_LONG_WRAP);
  lv_obj_set_width(body, LV_PCT(100));
  lv_obj_t *row = node(card, LV_PCT(100), 44);
  flex(row, LV_FLEX_FLOW_ROW, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, 8);
  lv_obj_t *c = button(row, LV_SIZE_CONTENT, 40, 0);
  lv_obj_set_style_pad_hor(c, 16, 0);
  paint(c, SEC_CONT, ON_SEC_CONT, 20, false);
  lbl(c, cancelL, &font_t14);
  lv_obj_add_event_cb(c, [](lv_event_t *) { void (*f)() = dlgCancel; if (f) f(); dialogClose(); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *o = button(row, LV_SIZE_CONTENT, 40, 0);
  lv_obj_set_style_pad_hor(o, 16, 0);
  paint(o, PRIMARY, ON_PRIMARY, 20, false);
  lbl(o, okL, &font_t14);
  lv_obj_add_event_cb(o, [](lv_event_t *) { void (*f)() = dlgOk; if (f) f(); dialogClose(); }, LV_EVENT_CLICKED, NULL);
}
static void autoDialogOpen(lv_obj_t *sw) {
  autoSw = sw;
  dialogShow("Pause local automations?", "Schedules stop and become unavailable. The thermostats keep working, auto mode included.", "Cancel", "Pause",
             []() { g_localAuto = false; model_save_settings(); refreshAll(); },
             []() { if (autoSw) lv_obj_add_state(autoSw, LV_STATE_CHECKED); g_localAuto = true; model_save_settings(); refreshAll(); });
}

// ---- Wi-Fi (real): scan, pick, password, connect, forget ----
static lv_obj_t *wifiList = NULL;
static lv_timer_t *wifiScanTimer = NULL;
static char wifiPending[34] = "";
static char wifiNames[10][34];
static bool wifiSecure[10];

static void wifiStatusLine(char *b, size_t n) {
  switch (wifi_state()) {
    case WS_CONNECTED: snprintf(b, n, wifi_internet() == 2 ? "Connected, no internet" : "Connected · %s", wifi_ssid()); break;
    case WS_CONNECTING: snprintf(b, n, "Connecting to %s...", wifi_ssid()); break;
    case WS_FAILED: snprintf(b, n, "Could not connect"); break;
    default: snprintf(b, n, "Not connected");
  }
}
static void wifiPick(lv_event_t *e);
static void wifiBuildList(WifiNet *nets, int n) {
  lv_obj_clean(wifiList);
  if (n <= 0) { lbl(wifiList, "No networks found", &font_t14, ON_VAR); return; }
  for (int i = 0; i < n; i++) {
    strlcpy(wifiNames[i], nets[i].ssid, sizeof wifiNames[i]);
    wifiSecure[i] = nets[i].secure;
    bool conn = wifi_state() == WS_CONNECTED && !strcmp(nets[i].ssid, wifi_ssid());
    char sub[48];
    if (conn) snprintf(sub, sizeof sub, "Connected · %s", wifi_ip());
    else snprintf(sub, sizeof sub, "%s", nets[i].secure ? "Secured" : "Open");
    lv_obj_t *r = settingRow(wifiList, IC_WIFI, nets[i].ssid, sub);
    char d[16];
    snprintf(d, sizeof d, "%d dBm", nets[i].rssi);
    lbl(r, d, &font_t14, ON_VAR);
    lv_obj_add_event_cb(r, wifiPick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
  }
}
static void wifiScanTick(lv_timer_t *t) {
  WifiNet nets[10];
  int n = wifi_scan_poll(nets, 10);
  if (n == -1) return;
  lv_timer_delete(t);
  wifiScanTimer = NULL;
  if (!wifiList) return;  // the Wi-Fi screen was closed meanwhile
  wifiBuildList(nets, n);
  char b[48];
  wifiStatusLine(b, sizeof b);
  if (wifiSubLbl) lv_label_set_text(wifiSubLbl, b);
}
static void wifiStartScan() {
  if (wifiSubLbl) lv_label_set_text(wifiSubLbl, "Scanning...");
  if (wifiList) lv_obj_clean(wifiList);
  wifi_scan_start();
  if (wifiScanTimer) lv_timer_delete(wifiScanTimer);
  wifiScanTimer = lv_timer_create(wifiScanTick, 400, NULL);
}
static void wifiPick(lv_event_t *e) {
  int i = (int)(intptr_t)lv_event_get_user_data(e);
  strlcpy(wifiPending, wifiNames[i], sizeof wifiPending);
  if (wifi_state() == WS_CONNECTED && !strcmp(wifiPending, wifi_ssid())) {
    dialogShow("Forget this network?", "The CYD will disconnect and will not reconnect on its own.", "Cancel", "Forget",
               []() { wifi_forget(); wifiStartScan(); }, NULL);
    return;
  }
  if (wifiSecure[i]) {
    static char label[48];
    snprintf(label, sizeof label, "Password for %s", wifiPending);
    openText(label, "", true, scrWifi, 0);
  } else {
    wifi_connect(wifiPending, "");
    if (wifiSubLbl) lv_label_set_text(wifiSubLbl, "Connecting...");
  }
}
static void wifiPasswordEntered(const char *pass) {
  wifi_connect(wifiPending, pass);
  go(scrWifi, false);
}
static void wifiUiTick(lv_timer_t *) {  // keeps the status lines on Settings / Home Assistant / Wi-Fi up to date
  int st = wifi_state();
  char b[64];
  if (haWifiSub) {
    if (st == WS_CONNECTED) snprintf(b, sizeof b, "%s · %d dBm", wifi_ssid(), wifi_rssi());
    else wifiStatusLine(b, sizeof b);
    if (strcmp(lv_label_get_text(haWifiSub), b)) lv_label_set_text(haWifiSub, b);
  }
  char hb[40], cb[48];
  snprintf(hb, sizeof hb, "Home Assistant · %s", mqtt_state_text());  // the state of the MQTT link
  connSubText(cb, sizeof cb);
  if (haBarSub && strcmp(lv_label_get_text(haBarSub), hb)) lv_label_set_text(haBarSub, hb);
  if (setHaSub && strcmp(lv_label_get_text(setHaSub), cb)) lv_label_set_text(setHaSub, cb);
  if (wifiSubLbl && !wifiScanTimer) {
    wifiStatusLine(b, sizeof b);
    if (strcmp(lv_label_get_text(wifiSubLbl), b)) lv_label_set_text(wifiSubLbl, b);
  }
  static int lastSt = -1;
  if (st != lastSt) {  // when the connection state changes, refresh the list so "Connected" moves to the right row
    if (lastSt != -1 && wifiList && lv_screen_active() == scrWifi_ && !wifiScanTimer) wifiStartScan();
    lastSt = st;
  }
}

// ---- Home Assistant + Wi-Fi screens ----
static void buildHA() {
  scrHA_ = newScreen();
  lv_obj_set_style_pad_row(scrHA, 6, 0);
  char hb0[40];
  snprintf(hb0, sizeof hb0, "Home Assistant · %s", mqtt_state_text());
  lv_obj_t *bar = backBar(scrHA, "Connections", hb0, [](lv_event_t *) { go(scrSettings, false); });
  haBarSub = lv_obj_get_child(lv_obj_get_child(bar, 1), 1);
  lv_obj_t *list = node(scrHA, LV_PCT(100), 0);  // five rows do not fit: scrollable like Settings
  lv_obj_set_flex_grow(list, 1);
  flex(list, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
  lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  scrollCue(list);
  lv_obj_t *fcRow = settingRow(list, IC_RADIO, "Fan coils", "");
  espSub = lv_obj_get_child(lv_obj_get_child(fcRow, 1), 1);
  char es0[40];
  espSubText(es0, sizeof es0);
  lv_label_set_text(espSub, es0);
  lbl(fcRow, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(fcRow, [](lv_event_t *) { go(scrEspNow, true); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *w = settingRow(list, IC_WIFI, "Wi-Fi", "Not connected");
  haWifiSub = lv_obj_get_child(lv_obj_get_child(w, 1), 1);
  lbl(w, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(w, [](lv_event_t *) { go(scrWifi, true); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *m = settingRow(list, IC_LAN, "MQTT broker", g_broker);
  haBrokerSub = lv_obj_get_child(lv_obj_get_child(m, 1), 1);
  lbl(m, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(m, [](lv_event_t *) { openText("MQTT broker (host:port)", g_broker, false, scrHA, 1); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *u = settingRow(list, IC_HOME, "MQTT user", g_mqttUser[0] ? g_mqttUser : "Not set");
  haUserSub = lv_obj_get_child(lv_obj_get_child(u, 1), 1);
  lbl(u, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(u, [](lv_event_t *) { openText("MQTT user", g_mqttUser, false, scrHA, 3); }, LV_EVENT_CLICKED, NULL);
  lv_obj_t *pw = settingRow(list, IC_LINK, "MQTT password", g_mqttPass[0] ? "Set" : "Not set");
  haPassSub = lv_obj_get_child(lv_obj_get_child(pw, 1), 1);
  lbl(pw, IC_CHEV, &font_i22, ON_VAR);
  lv_obj_add_event_cb(pw, [](lv_event_t *) { openText("MQTT password", "", true, scrHA, 4); }, LV_EVENT_CLICKED, NULL);  // never shown again
  switchRow(list, IC_HOME, "Discovery", "Fan coils appear in HA", g_mqttDiscovery, [](lv_event_t *e) {
    g_mqttDiscovery = lv_obj_has_state((lv_obj_t *)lv_event_get_target(e), LV_STATE_CHECKED);
    model_save_settings();
  });
}
static void buildWifi() {
  scrWifi_ = newScreen();
  lv_obj_set_style_pad_row(scrWifi, 6, 0);
  lv_obj_t *bar = backBar(scrWifi, "Wi-Fi", "Scanning...", [](lv_event_t *) { go(scrHA, false); });
  wifiSubLbl = lv_obj_get_child(lv_obj_get_child(bar, 1), 1);
  lv_obj_add_event_cb(iconBtn(bar, 40, IC_REFRESH, &font_i20, T_HIGH, ON_SURF), [](lv_event_t *) { wifiStartScan(); }, LV_EVENT_CLICKED, NULL);
  wifiList = node(scrWifi, LV_PCT(100), 0);
  lv_obj_set_flex_grow(wifiList, 1);
  flex(wifiList, LV_FLEX_FLOW_COLUMN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, 6);
  lv_obj_add_flag(wifiList, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(wifiList, LV_DIR_VER);
  scrollCue(wifiList);
  lv_obj_add_event_cb(scrWifi, [](lv_event_t *) { wifiStartScan(); }, LV_EVENT_SCREEN_LOADED, NULL);  // scan whenever it opens
}

static void screenGone(lv_obj_t *s) {  // forget pointers into a screen that is being deleted
  if (s == scrHA_) { haBarSub = haWifiSub = haBrokerSub = haUserSub = haPassSub = espSub = NULL; }
  if (s == scrWifi_) { wifiSubLbl = NULL; wifiList = NULL; }
  if (s == scrText_) { textTa = textTitle = kbObj = NULL; }
  if (s == scrTime_) { timeList = timeSub = NULL; }
  if (s == scrSchedule_) schedList = schedAddBtn = schedSubLbl = NULL;
  if (s == scrSchedEdit_) edHourR = edMinR = edActIcon = edActName = edActDetail = edSave = edSaveLbl = edCloneBtn = edDelBtn = NULL;
  if (s == scrSchedClone_) { cloneList = NULL; memset(cloneRow, 0, sizeof cloneRow); }
  if (s == scrEspNow_) { nodeScroll = NULL; nodeList = pairBtn = pairNote = reorderBtn = espSubLbl = NULL; memset(nodeRow, 0, sizeof nodeRow); reorderMode = false; dragSlot = -1; }
  if (s == scrPairSearch_) { pairStop(); spinArc = NULL; }
}

static void buildAll() {  // core screens only; the rest is built on demand
  buildHome();
  buildDetail();
  buildMore();
  buildSettings();
  refreshAll();
  lv_screen_load(scrHome);
}

static void modelUiTick(lv_timer_t *) {
  if (homePages && homeSigNow() != homeSig) rebuildHomePages();  // pairing, removing, wide or narrow
  updateClockLabels();  // reports, pairing and online/offline transitions happen behind the UI's back
  static uint32_t lastRev = 0xFFFFFFFF;
  static uint16_t lastLinks = 0xFFFF;
  static int lastWifi = -1;
  int ws = wifi_state();
  if (ws != lastWifi) { lastWifi = ws; lastLinks = 0xFFFF; }  // "Wi-Fi off" / channel in the ESP-NOW texts
  uint16_t links = 0;
  for (int i = 0; i < N_FC; i++) links |= fc_link(i) << (2 * i);
  static uint32_t lastList = 0;
  bool espOpen = scrEspNow_ && lv_screen_active() == scrEspNow_ && nodeList;
  uint32_t revNow = model_rev() + thermo_rev();
  if (revNow != lastRev || links != lastLinks) {
    lastRev = revNow;
    lastLinks = links;
    refreshAll();
    if (espOpen) refreshNodes();
    lastList = millis();
  } else if (espOpen && (nodesDirty || millis() - lastList > 15000)) {  // keeps "seen 5 min ago" current; also the rebuild held back by a touch
    refreshNodes();
    lastList = millis();
  }
}

void ui_init() {
  prefs.begin("cyd", false);
  lightTheme = prefs.getBool("light", true);
  brightness = prefs.getUChar("bri", 100);
  dimAfterS = prefs.getUInt("dimS", 60);
  dimLevel = prefs.getUChar("dimL", 20);
  offAfterS = prefs.getUInt("offS", 300);
  lastActivity = millis();
  loadTokens();
  P = lightTheme ? &LIGHT_P : &DARK_P;
  hw_backlight((uint8_t)map(brightness, 0, 100, 20, 255));
  buildAll();
  lv_timer_create(wifiUiTick, 1000, NULL);
  lv_timer_create(modelUiTick, 1000, NULL);
}

bool ui_is_light() { return lightTheme; }

void ui_set_theme(bool light, int showScreen) {  // rebuilds the UI with the other palette; 0 Home, 1 Display, 2 Settings
  lv_obj_t *old[7 + sizeof(LAZY_SLOTS) / sizeof(LAZY_SLOTS[0])];
  int n = 0;
  old[n++] = scrHome; old[n++] = scrDetail; old[n++] = scrMore; old[n++] = scrSettings;
  old[n++] = scrColorList; old[n++] = scrColorEdit; old[n++] = scrColorPick;
  for (lv_obj_t **p : LAZY_SLOTS) { if (*p) { screenGone(*p); old[n++] = *p; *p = NULL; } }
  pairStop();
  lv_obj_clean(lv_layer_top());
  if (wifiScanTimer) { lv_timer_delete(wifiScanTimer); wifiScanTimer = NULL; }
  setHaSub = haBarSub = haWifiSub = wifiSubLbl = wifiList = espSub = NULL;
  scrColorList = scrColorEdit = scrColorPick = NULL;
  for (int i = 0; i < 15; i++) listSw[i] = listHex[i] = NULL;
  lightTheme = light;
  prefs.putBool("light", light);
  P = light ? &LIGHT_P : &DARK_P;
  buildAll();
  if (showScreen == 1) lv_screen_load(scrDisplay);
  else if (showScreen == 2) lv_screen_load(scrSettings);
  for (int i = 0; i < n; i++) if (old[i]) lv_obj_delete(old[i]);
}
