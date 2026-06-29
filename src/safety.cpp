#include <Arduino.h>
#include <esp_task_wdt.h>
#include "safety.h"
#include "pins_config.h"

namespace safety {

void beginWatchdog() {
  // ESP32 Arduino core 2.0.x TWDT API: (timeout_seconds, panic).
  esp_err_t err = esp_task_wdt_init(WDT_TIMEOUT_S, true);
  (void)err;                     // INVALID_STATE if core already inited it; harmless
  esp_task_wdt_add(NULL);        // subscribe the loop task
  LOG_I("wdt armed @ %d s", WDT_TIMEOUT_S);
}

void feed() {
  esp_task_wdt_reset();
}

void safeMode(const char* reason) {
  LOG_E("SAFE MODE: %s", reason ? reason : "unknown");
  pinMode(PIN_STATUS_LED, OUTPUT);
  unsigned long lastLog = 0;
  for (;;) {
    unsigned long now = millis();
    digitalWrite(PIN_STATUS_LED, (now / 100) & 1);   // fast panic blink on onboard LED
    esp_task_wdt_reset();                        // stay alive, never freeze
    if (now - lastLog > 2000) {
      lastLog = now;
      LOG_E("SAFE MODE: %s", reason ? reason : "unknown");
    }
  }
}

}  // namespace safety
