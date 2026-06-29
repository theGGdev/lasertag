#pragma once
// ================================================================
//  safety — hardware watchdog, status LED, and safe-mode fallback
// ================================================================
#include "lasertag_types.h"

namespace safety {

// Arm the Task Watchdog Timer and subscribe the loop task.
void beginWatchdog();

// Feed the watchdog — call once per loop().
void feed();

// Critical-failure fallback: never returns, blinks fast and keeps
// feeding the watchdog so the unit is diagnosable but never frozen.
[[noreturn]] void safeMode(const char* reason);

}  // namespace safety
