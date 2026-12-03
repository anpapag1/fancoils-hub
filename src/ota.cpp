#include "ota.h"
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>
#include <lvgl.h>
#include "hw.h"

#ifndef OTA_PASSWORD
#error "OTA_PASSWORD is defined in platformio.ini"
#endif

static bool started = false;
static lv_obj_t *ov = nullptr, *bar = nullptr, *title = nullptr;
static uint32_t lastDraw = 0;

static void overlayOpen() {
  hw_backlight(255);  // the screen may be dimmed or off
  ov = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(ov);
  lv_obj_set_size(ov, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(ov, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
  lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);  // swallow touches while updating
  title = lv_label_create(ov);
  lv_label_set_text(title, "Updating firmware...");
  lv_obj_set_style_text_color(title, lv_color_white(), 0);
  lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
  lv_obj_align(title, LV_ALIGN_CENTER, 0, -24);
  bar = lv_bar_create(ov);
  lv_obj_set_size(bar, 220, 14);
  lv_obj_align(bar, LV_ALIGN_CENTER, 0, 16);
  lv_bar_set_range(bar, 0, 100);
  lv_bar_set_value(bar, 0, LV_ANIM_OFF);
  lv_refr_now(NULL);
}

static void overlayDraw(const char *text, int pct) {
  if (!ov) return;
  if (text) lv_label_set_text(title, text);
  if (pct >= 0) lv_bar_set_value(bar, pct, LV_ANIM_OFF);
  lv_timer_handler();
  lv_refr_now(NULL);
}

static void overlayClose() {
  if (ov) lv_obj_delete(ov);
  ov = bar = title = nullptr;
}

void ota_tick() {
  if (!started) {
    if (WiFi.status() != WL_CONNECTED) return;
    ArduinoOTA.setHostname("fancoil-hub");
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.onStart([]() { Serial.println("OTA start"); overlayOpen(); });
    ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
      if (millis() - lastDraw < 150) return;  // the transfer is faster than the panel
      lastDraw = millis();
      overlayDraw(nullptr, total ? (int)((uint64_t)done * 100 / total) : 0);
    });
    ArduinoOTA.onEnd([]() { Serial.println("OTA done"); overlayDraw("Restarting...", 100); });
    ArduinoOTA.onError([](ota_error_t e) {
      Serial.printf("OTA error %d\n", (int)e);
      overlayDraw("Update failed", -1);
      delay(2500);
      overlayClose();
    });
    ArduinoOTA.begin();
    started = true;
    Serial.println("OTA ready (fancoil-hub)");
  }
  ArduinoOTA.handle();
}
