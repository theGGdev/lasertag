#pragma once
// ================================================================
//  net_espnow — ESP-NOW link: auto-pair, roles, reliability
//
//  One firmware, both rifles. Fixed channel + broadcast discovery;
//  the lower MAC becomes P1 (host) and gets IR_CODE_P1. Critical
//  packets are ACK'd + retried; duplicates are filtered per sender.
// ================================================================
#include "lasertag_types.h"

namespace net {

bool begin(GameContext& ctx);                  // WiFi STA + ESP-NOW (host AP added later by web)
void loop(GameContext& ctx);                   // discovery, ACKs, ping/miss, retransmit
bool popApp(Packet& out);                      // next application packet for the game

void send(GameContext& ctx, uint8_t type, const void* payload, uint8_t len);          // unreliable
bool sendReliable(GameContext& ctx, uint8_t type, const void* payload, uint8_t len);  // ACK + retry
bool reliablePending();

}  // namespace net
