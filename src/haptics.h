#pragma once
// ================================================================
//  haptics — coin vibration motor feedback (non-blocking)
//
//  Drives PIN_VIBRATION through an NPN low-side switch (HIGH = buzz).
//  Patterns are time-sliced in loop() so nothing blocks the main
//  loop / watchdog. A newer event preempts whatever is playing.
// ================================================================
#include <stdint.h>

namespace haptic {

void begin();
void loop(unsigned long now);     // advance the active pattern

void buzz(uint16_t ms);           // single pulse
void onShot();                    // light tick when you fire
void onHit();                     // strong jolt when you're tagged
void onDeath();                   // long buzz on death
void onWin();                     // celebratory triple
void onLose();                    // two heavy buzzes
void stop();

}  // namespace haptic
