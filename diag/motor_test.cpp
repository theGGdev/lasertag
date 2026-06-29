// ================================================================
//  Vibration motor test — diagnostic only. Build/flash with:
//     pio run -e motortest -t upload -t monitor --upload-port COMx
//  Buzzes PIN_VIBRATION every 2s and on every button press, so you
//  can confirm the transistor/MOSFET wiring works. Not the game.
// ================================================================
#include <Arduino.h>
#include "pins_config.h"   // PIN_VIBRATION, PIN_BUTTON

static void buzz(uint16_t ms) {
  digitalWrite(PIN_VIBRATION, HIGH);
  delay(ms);
  digitalWrite(PIN_VIBRATION, LOW);
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 800) {}
  pinMode(PIN_VIBRATION, OUTPUT);
  digitalWrite(PIN_VIBRATION, LOW);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Serial.printf("\n[MOTOR TEST] vibration on GPIO%d, button on GPIO%d\n",
                PIN_VIBRATION, PIN_BUTTON);
  Serial.println("[MOTOR TEST] auto-buzz every 2s + on button press.");
}

void loop() {
  static unsigned long lastAuto = 0;
  static bool lastBtn = false;

  if (millis() - lastAuto >= 2000) {
    lastAuto = millis();
    Serial.println("[MOTOR TEST] buzz (auto)");
    buzz(300);
  }

  bool btn = (digitalRead(PIN_BUTTON) == LOW);   // active-low
  if (btn && !lastBtn) {
    Serial.println("[MOTOR TEST] buzz (button)");
    buzz(150);
  }
  lastBtn = btn;
}
