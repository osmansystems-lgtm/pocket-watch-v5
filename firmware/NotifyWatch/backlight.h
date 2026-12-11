#pragma once
// Backlight on IO21, driven directly (not through LovyanGFX's Light_PWM).
// v0.2 bug: after brightness 0 the LovyanGFX LEDC channel never came back
// on core 3.x, so the screen stayed dark even though wake() ran.
// Off = detach PWM and hold the pin LOW; on = re-attach PWM and set duty.
#include <Arduino.h>

namespace bl {
static const int PIN = 21;
static bool attached = false;

inline void set(uint8_t v) {
  if (v == 0) {
    if (attached) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
      ledcDetach(PIN);
#else
      ledcDetachPin(PIN);
#endif
      attached = false;
    }
    pinMode(PIN, OUTPUT); digitalWrite(PIN, LOW);
    return;
  }
  if (!attached) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    attached = ledcAttach(PIN, 5000, 8);
#else
    ledcSetup(7, 5000, 8); ledcAttachPin(PIN, 7); attached = true;
#endif
  }
  if (!attached) { pinMode(PIN, OUTPUT); digitalWrite(PIN, HIGH); return; }  // fallback: full on
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN, v);
#else
  ledcWrite(7, v);
#endif
}
}  // namespace bl
