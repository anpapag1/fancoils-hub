// Board-level helpers for the CYD (ESP32-2432S028). Pins are fixed by the PCB.
#pragma once
#include <Arduino.h>

constexpr int PIN_LED[3] = {4, 16, 17};  // R, G, B (active LOW)
constexpr int PIN_LDR = 34;              // light sensor, analog 0..4095
constexpr int PIN_BL = 21;               // backlight (PWM via ledc channel 0)
constexpr int PIN_BOOT = 0;              // BOOT button, active low

inline void hw_init() {
  for (int k = 0; k < 3; k++) {  // LED off; PWM on ledc channels 1..3 (0 is the backlight), active LOW so the duty is inverted
    ledcSetup(1 + k, 5000, 8);
    ledcAttachPin(PIN_LED[k], 1 + k);
    ledcWrite(1 + k, 255);
  }
  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_BL, 0);
  ledcWrite(0, 255);
}

inline void hw_backlight(uint8_t level) { ledcWrite(0, level); }       // 0..255
// ch 0=R 1=G 2=B, level 0..255 (0 = off). Fully off / fully on is a plain digital level (like the CYD "LEDTest" example); PWM only in between.
inline void hw_led(int ch, uint8_t level) {
  static bool pwm[3] = {true, true, true};
  int p = PIN_LED[ch];
  if (level == 0 || level == 255) {
    if (pwm[ch]) { ledcDetachPin(p); pinMode(p, OUTPUT); pwm[ch] = false; }
    digitalWrite(p, level ? LOW : HIGH);
  } else {
    if (!pwm[ch]) { ledcAttachPin(p, 1 + ch); pwm[ch] = true; }
    ledcWrite(1 + ch, 255 - level);
  }
}
inline int hw_light() { return analogRead(PIN_LDR); }                  // raw ADC
