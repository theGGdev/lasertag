#pragma once
// ================================================================
//  web_dashboard — host-only SoftAP + control/stats dashboard
//  AP is up only during IDLE / GAME_OVER (off during play for clean
//  ESP-NOW timing). Only the unit that auto-elected itself P1/host
//  ever brings the AP up; the client compiles but never serves.
// ================================================================
#include "lasertag_types.h"

namespace web {

void begin(GameContext& ctx);                  // register routes (AP started lazily)
void loop(GameContext& ctx, unsigned long now);

}  // namespace web
