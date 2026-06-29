#pragma once
// ================================================================
//  display_oled — 0.96" SSD1306 status UI (replaces all LEDs)
//  Per-state HUD: health pips, enemy health, cooldown bar, ammo,
//  mode + round timer, countdown, win/lose, disconnect, hit flash.
//  Degrades gracefully (headless) if the panel is absent.
// ================================================================
#include "lasertag_types.h"

namespace display {

bool begin(GameContext& ctx);                  // false + headless if no panel
void render(GameContext& ctx);                 // throttled redraw
void message(const char* line1, const char* line2);

}  // namespace display
