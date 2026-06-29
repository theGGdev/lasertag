// ================================================================
//  LASER TAG — main entry (one firmware for both rifles)
//  Hardware: SSD1306 OLED + single button + IR LED + IR receiver.
//  Button: tap = shoot (or host quick-start when idle); hold = reload.
//
//  Set IR_TEST_MODE=1 in pins_config.h to bench-test IR in isolation.
// ================================================================
#include <Arduino.h>
#include "pins_config.h"
#include "lasertag_types.h"
#include "safety.h"
#include "net_espnow.h"
#include "ir_blaster.h"
#include "game.h"
#include "web_dashboard.h"
#include "display_oled.h"
#include "haptics.h"

#if IR_TEST_MODE
// ── bench IR test: no game, no ESP-NOW ────────────────────────
void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 600) {}
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  ir::beginTest();
}
void loop() {
  ir::testTick();
}

#else
// ── normal game firmware ──────────────────────────────────────
static GameContext ctx;

// single button: tap vs hold
static bool          bRaw = false, bStable = false, bReloadFired = false;
static unsigned long bChange = 0, bDownAt = 0;

static void pollButton(unsigned long now) {
  bool raw = (digitalRead(PIN_BUTTON) == LOW);          // active low
  if (raw != bRaw) { bRaw = raw; bChange = now; }
  if (now - bChange >= DEBOUNCE_MS && raw != bStable) {
    bStable = raw;
    if (raw) {                                          // press edge
      bDownAt = now; bReloadFired = false;
      game::onTrigger(ctx);                             // shoot / quick-start
    }
  }
  if (bStable && !bReloadFired && now - bDownAt >= HOLD_RELOAD_MS) {
    bReloadFired = true;
    game::onReload(ctx);                                // hold = reload
  }
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 600) { /* brief, pre-WDT */ }

  LOG_I("boot: LaserTag fw %s proto %d", FW_VERSION_STR, PROTOCOL_VERSION);

  pinMode(PIN_BUTTON, INPUT_PULLUP);

  display::begin(ctx);                  // headless if no panel
  haptic::begin();
  safety::beginWatchdog();

  if (!net::begin(ctx)) {               // ESP-NOW is essential
    display::message("ESP-NOW failed", "safe mode");
    safety::safeMode("esp_now_init failed");
  }
  ir::begin();
  web::begin(ctx);
  game::begin(ctx);

  LOG_I("ready");
}

void loop() {
  unsigned long now = millis();

  pollButton(now);

  ir::loop(ctx);
  net::loop(ctx);
  game::loop(ctx, now);
  web::loop(ctx, now);
  haptic::loop(now);
  display::render(ctx);

  safety::feed();
}
#endif  // IR_TEST_MODE
