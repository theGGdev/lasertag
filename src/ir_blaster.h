#pragma once
// ================================================================
//  ir_blaster — IR shoot + single-receiver hit detection
//
//  One TSOP on PIN_IR_RX runs the IRremote NEC decoder; a frame is a
//  hit only if it carries the enemy's 32-bit raw code. Single zone
//  (ZONE_TOP). Shots are gated by the configurable cooldown.
// ================================================================
#include "lasertag_types.h"

namespace ir {

void begin();
void loop(GameContext& ctx);                   // decode -> queue HitEvent
bool fire(GameContext& ctx);                   // send my NEC code if off cooldown

bool          onCooldown(const GameContext& ctx);
unsigned long cooldownRemaining(const GameContext& ctx);

bool popHit(HitEvent& out);

// ── bench diagnostics (only used when IR_TEST_MODE == 1) ──────
void beginTest();
void testTick();

}  // namespace ir
