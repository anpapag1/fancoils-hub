#include <stdint.h>
#pragma once
void ui_init();  // build the whole UI; called once from setup()
void ui_set_theme(bool light, int showScreen = 0);  // true = light; showScreen: 0 Home, 1 Display, 2 Settings
void ui_debug_hide(uint8_t mask);  // dev: hide the fancoils in these slots on Home (bit i = slot i)
bool ui_is_light();  // current theme (also read by the MQTT task)
void ui_set_token(bool light, int idx, uint32_t hex);  // set one theme colour (persisted) and rebuild
void ui_dump_palettes();
void ui_open_colors();
bool ui_touch_keeps_press(int x, int y);  // touch hook: does the widget under this point want the press to continue while dragged (sliders, colour picker, dots, drag handles)
bool ui_activity(bool pressed);  // touch poll hook: true = swallow this press (it only woke the screen)
void ui_screen_toggle();           // BOOT button: screen off, or back on
void ui_power_tick();            // call every loop: dim / backlight off after inactivity
void ui_set_power(int dimS, int level, int offS);  // dev helper
int ui_power_state();                              // 0 active, 1 dim, 2 backlight off
void ui_dump_power();
void ui_save_power();
