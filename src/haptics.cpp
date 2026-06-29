#include <Arduino.h>
#include "haptics.h"
#include "pins_config.h"

namespace haptic {

// A pattern is a list of (on?, duration) steps played back to back.
struct Step { bool on; uint16_t ms; };
static const uint8_t MAX_STEPS = 8;

static Step          steps[MAX_STEPS];
static uint8_t       count     = 0;
static uint8_t       idx       = 0;
static unsigned long stepUntil = 0;
static bool          playing   = false;

static inline void drive(bool on) { digitalWrite(PIN_VIBRATION, on ? HIGH : LOW); }

// Load + start a pattern, preempting anything currently playing.
static void load(const Step* s, uint8_t n) {
  if (n == 0) return;
  if (n > MAX_STEPS) n = MAX_STEPS;
  for (uint8_t i = 0; i < n; i++) steps[i] = s[i];
  count     = n;
  idx       = 0;
  playing   = true;
  drive(steps[0].on);
  stepUntil = millis() + steps[0].ms;
}

void begin() {
  pinMode(PIN_VIBRATION, OUTPUT);
  drive(false);
}

void stop() {
  playing = false;
  count   = 0;
  drive(false);
}

void loop(unsigned long now) {
  if (!playing) return;
  if ((long)(now - stepUntil) < 0) return;        // current step still running
  if (++idx >= count) { stop(); return; }         // pattern finished
  drive(steps[idx].on);
  stepUntil = now + steps[idx].ms;
}

// ── event patterns ────────────────────────────────────────────
void buzz(uint16_t ms) { Step s[] = {{true, ms}}; load(s, 1); }

void onShot()  { Step s[] = {{true, 20}};                                    load(s, 1); }
void onHit()   { Step s[] = {{true, 180}};                                   load(s, 1); }
void onDeath() { Step s[] = {{true, 550}};                                   load(s, 1); }
void onWin()   { Step s[] = {{true, 70},{false, 70},{true, 70},
                             {false, 70},{true, 220}};                       load(s, 5); }
void onLose()  { Step s[] = {{true, 350},{false, 140},{true, 350}};          load(s, 3); }

}  // namespace haptic
