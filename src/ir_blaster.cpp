#include <Arduino.h>

// IRremote v4: used for TRANSMIT (IrSender) and for the bench self-test only.
// Receive is done with the ESP32 RMT peripheral below, which captures in
// hardware and is immune to WiFi-induced ISR jitter (the timer-based IRremote
// receiver drops frames once WiFi/ESP-NOW is running).
#include <IRremote.hpp>
#include "driver/rmt.h"
#include "freertos/ringbuf.h"

#include "ir_blaster.h"
#include "pins_config.h"

namespace ir {

static HitEvent      hitBuf[HIT_QUEUE_SIZE];
static uint8_t       hitHead = 0, hitTail = 0;
static unsigned long lastFireMs = 0;

// ── RMT receive ───────────────────────────────────────────────
static const rmt_channel_t RMT_RX_CH = RMT_CHANNEL_4;   // away from any IrSender channel
static RingbufHandle_t      rmtRb     = nullptr;

static void pushHit(uint8_t zone) {
  uint8_t next = (hitHead + 1) & (HIT_QUEUE_SIZE - 1);
  if (next == hitTail) return;                  // full -> drop
  hitBuf[hitHead].zone      = zone;
  hitBuf[hitHead].timestamp = millis();
  hitHead = next;
}

static void rmtRxBegin() {
  rmt_config_t cfg = {};
  cfg.rmt_mode      = RMT_MODE_RX;
  cfg.channel       = RMT_RX_CH;
  cfg.gpio_num      = (gpio_num_t)PIN_IR_RX;
  cfg.clk_div       = 80;                        // 80MHz/80 -> 1 tick = 1 us
  cfg.mem_block_num = 1;                          // 64 items (a NEC frame is ~34)
  cfg.rx_config.filter_en          = true;
  cfg.rx_config.filter_ticks_thresh = 100;        // ignore <~1.25us glitches
  cfg.rx_config.idle_threshold      = 12000;      // 12 ms gap ends a frame
  if (rmt_config(&cfg) != ESP_OK)        { LOG_E("ir: rmt_config failed");  return; }
  if (rmt_driver_install(RMT_RX_CH, 1024, 0) != ESP_OK) { LOG_E("ir: rmt_install failed"); return; }
  rmt_get_ringbuf_handle(RMT_RX_CH, &rmtRb);
  rmt_rx_start(RMT_RX_CH, true);
}

// Decode an NEC/Onkyo frame (same timing) from RMT items into a 32-bit LSB-first
// raw code — matching what IrSender.sendNECRaw() emits.
static bool decodeNEC(const rmt_item32_t* it, size_t n, uint32_t& out) {
  if (n < 33) return false;                                   // need header + 32 bits
  if (it[0].duration0 < 7000 || it[0].duration0 > 11000) return false;  // ~9ms mark
  if (it[0].duration1 < 3000 || it[0].duration1 > 6000)  return false;  // ~4.5ms space
  uint32_t v = 0;
  for (int i = 0; i < 32; i++) {
    uint32_t mark  = it[1 + i].duration0;
    uint32_t space = it[1 + i].duration1;
    if (mark < 200 || mark > 900) return false;               // ~560us bit mark
    if (space > 1000) v |= (1UL << i);                        // ~1690us='1', ~560us='0'
  }
  out = v;
  return true;
}

void begin() {
  IrSender.begin(PIN_IR_EMITTER);     // transmit via IRremote
  rmtRxBegin();                       // receive via RMT (WiFi-immune)
  LOG_I("ir: rx(RMT ch%d)=GPIO%d emitter=GPIO%d", (int)RMT_RX_CH, PIN_IR_RX, PIN_IR_EMITTER);
}

void loop(GameContext& ctx) {
  if (!rmtRb) return;
  size_t len = 0;
  void* p;
  while ((p = xRingbufferReceive(rmtRb, &len, 0)) != nullptr) {
    const rmt_item32_t* items = (const rmt_item32_t*)p;
    size_t n = len / sizeof(rmt_item32_t);
    uint32_t raw = 0;
    bool ok = decodeNEC(items, n, raw);
    vRingbufferReturnItem(rmtRb, p);              // MUST return the item
    if (ok) {
      LOG_D("ir RX raw=%08lX want=%08lX", (unsigned long)raw, (unsigned long)ctx.enemyIRCode);
      if (raw == ctx.enemyIRCode) { pushHit(ZONE_TOP); LOG_D("ir: HIT"); }
    }
  }
}

bool fire(GameContext& ctx) {
  unsigned long now = millis();
  if (now - lastFireMs < ctx.settings.cooldownMs) return false;
  lastFireMs = now;
  LOG_D("ir TX code=%08lX", (unsigned long)ctx.myIRCode);
  IrSender.sendNECRaw(ctx.myIRCode, 0);           // RMT RX keeps capturing during the send
  return true;
}

bool onCooldown(const GameContext& ctx) {
  return (millis() - lastFireMs) < ctx.settings.cooldownMs;
}

unsigned long cooldownRemaining(const GameContext& ctx) {
  unsigned long cd = ctx.settings.cooldownMs;
  unsigned long since = millis() - lastFireMs;
  return since >= cd ? 0UL : (cd - since);
}

bool popHit(HitEvent& out) {
  if (hitTail == hitHead) return false;
  out = hitBuf[hitTail];
  hitTail = (hitTail + 1) & (HIT_QUEUE_SIZE - 1);
  return true;
}

// ── bench diagnostics (IR_TEST_MODE; no WiFi, so IRremote RX is fine here) ──
void beginTest() {
  IrReceiver.begin(PIN_IR_RX, DISABLE_LED_FEEDBACK);
  IrSender.begin(PIN_IR_EMITTER);
  Serial.printf("\n[IR TEST] emitter=GPIO%d  receiver=GPIO%d\n", PIN_IR_EMITTER, PIN_IR_RX);
  Serial.println("[IR TEST] auto-TX 0xAB12CD34 every 1s + on button; prints any RX frame.");
  Serial.println("[IR TEST] tip: point emitter at a phone camera to confirm it flashes.");
}

void testTick() {
  unsigned long now = millis();
  static unsigned long lastTx = 0;
  static bool lastBtn = false;
  bool btn = (digitalRead(PIN_BUTTON) == LOW);

  bool doTx = false;
  if (now - lastTx >= 1000) { lastTx = now; doTx = true; }
  if (btn && !lastBtn)      { doTx = true; }
  lastBtn = btn;

  if (doTx) {
    IrSender.sendNECRaw(0xAB12CD34UL, 0);
    IrReceiver.restartAfterSend();
    Serial.println("[IR TEST] TX 0xAB12CD34");
  }
  if (IrReceiver.decode()) {
    auto& d = IrReceiver.decodedIRData;
    Serial.printf("[IR TEST] RX proto=%s raw=%08lX addr=%04X cmd=%02X flags=%02X\n",
                  getProtocolString(d.protocol), (unsigned long)d.decodedRawData,
                  d.address, d.command, d.flags);
    IrReceiver.resume();
  }
}

}  // namespace ir
