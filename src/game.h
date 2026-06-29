#pragma once
// ================================================================
//  game — FSM, 4 game modes, scoring. Triggers LED + sound cues.
//
//  Damage authority: each unit owns its own life count. On a local
//  IR hit it decrements, flashes, and broadcasts STATE so the peer
//  mirrors its hits-landed. Sudden death is shooter-authoritative
//  (see registerHit / MSG_FRZ).
// ================================================================
#include "lasertag_types.h"

namespace game {

void begin(GameContext& ctx);
void loop(GameContext& ctx, unsigned long now);

// debounced button edges
void onTrigger(GameContext& ctx);
void onReload(GameContext& ctx);

// dashboard controls (host)
void startMatch(GameContext& ctx, const GameSettings& s);
void stopMatch(GameContext& ctx);

}  // namespace game
