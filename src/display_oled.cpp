#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "display_oled.h"
#include "ir_blaster.h"
#include "pins_config.h"

namespace display {

static Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
static bool          ok = false;
static unsigned long lastDraw = 0;

static uint8_t totalLives(const GameContext& c) {
  return (c.settings.mode == MODE_SUDDEN_DEATH) ? 1 : c.settings.lives;
}
static void pips(int x, int y, int total, int have) {
  for (int i = 0; i < total; i++) {
    int px = x + i * 11;
    if (i < have) oled.fillRoundRect(px, y, 9, 9, 2, SSD1306_WHITE);
    else          oled.drawRoundRect(px, y, 9, 9, 2, SSD1306_WHITE);
  }
}
static void centerText(const char* s, int y, int size) {
  oled.setTextSize(size);
  int w = (int)strlen(s) * 6 * size;
  oled.setCursor((OLED_WIDTH - w) / 2, y);
  oled.print(s);
}
static const char* modeName(GameMode m) {
  switch (m) {
    case MODE_CLASSIC: return "CLASSIC"; case MODE_TIMED: return "TIMED";
    case MODE_SUDDEN_DEATH: return "SUDDEN"; case MODE_SCARCITY: return "SCARCITY";
  }
  return "?";
}
static const char* discName(DisconnectReason r) {
  switch (r) {
    case DISC_TIMEOUT: return "peer timeout";
    case DISC_VERSION_MISMATCH: return "version diff";
    default: return "";
  }
}

bool begin(GameContext& ctx) {
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  ok = oled.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR);
  (void)ctx;
  if (!ok) { LOG_W("oled not found - headless"); return false; }
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  centerText("LASER TAG", 24, 2);
  oled.display();
  LOG_I("oled ready");
  return true;
}

void message(const char* l1, const char* l2) {
  if (!ok) return;
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  if (l1) centerText(l1, 20, 1);
  if (l2) centerText(l2, 36, 1);
  oled.display();
}

static void hud(GameContext& ctx, unsigned long now) {
  oled.setTextSize(1);
  oled.setCursor(0, 0);  oled.print("YOU");
  oled.setCursor(98, 0); oled.print("ENEMY");
  int tot = totalLives(ctx);
  pips(0, 10, tot, ctx.lives);
  pips(OLED_WIDTH - tot * 11, 10, tot, ctx.enemyLives);

  // cooldown bar
  unsigned long cd  = ctx.settings.cooldownMs ? ctx.settings.cooldownMs : 1;
  unsigned long rem = ir::cooldownRemaining(ctx);
  int fill = (int)(((cd - rem) * (OLED_WIDTH - 2)) / cd);
  oled.drawRect(0, 21, OLED_WIDTH, 4, SSD1306_WHITE);
  if (fill > 0) oled.fillRect(1, 22, fill, 2, SSD1306_WHITE);

  // ammo + round timer
  bool unlimited = (ctx.settings.mode == MODE_TIMED) && ctx.roundEndsAt &&
                   (ctx.roundEndsAt > now) &&
                   (ctx.roundEndsAt - now <= (unsigned long)TIMED_ENDGAME_SECS * 1000UL);
  oled.setCursor(0, 28);
  if (unlimited) oled.print("AMMO INF");
  else {
    oled.printf("AMMO %u", ctx.ammo);
    if (ctx.settings.mode == MODE_SCARCITY) oled.printf("+%u", ctx.reserve);
  }
  if (ctx.roundEndsAt > now) {
    unsigned long s = (ctx.roundEndsAt - now) / 1000;
    oled.setCursor(96, 28);
    oled.printf("%lu:%02lu", s / 60, s % 60);
  }

  // state banner
  if (ctx.state == FROZEN) {
    unsigned long s = ctx.freezeUntil > now ? (ctx.freezeUntil - now + 999) / 1000 : 0;
    oled.setTextSize(2); oled.setCursor(0, 38); oled.printf("FROZEN %lu", s);
  } else if (ctx.state == RELOADING) {
    oled.setTextSize(2); oled.setCursor(0, 38); oled.print("RELOAD");
    unsigned long span = (unsigned long)ctx.settings.reloadSecs * 1000UL; if (!span) span = 1;
    unsigned long el = now - ctx.stateEnteredAt;
    int w = (int)(el * OLED_WIDTH / span); if (w > OLED_WIDTH) w = OLED_WIDTH;
    oled.fillRect(0, 54, w, 3, SSD1306_WHITE);
  } else {
    oled.setTextSize(2); oled.setCursor(0, 38); oled.print(ir::onCooldown(ctx) ? "..." : "READY");
  }

  // score line
  oled.setTextSize(1);
  int acc = ctx.shots ? (int)((ctx.hits * 100.0f) / ctx.shots) : 0;
  oled.setCursor(0, 56);
  oled.printf("H%u T%u %d%%", ctx.hits, ctx.taken, acc);
}

void render(GameContext& ctx) {
  if (!ok) return;
  unsigned long now = millis();
  if (now - lastDraw < 50) return;
  lastDraw = now;

  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);

  switch (ctx.state) {
    case IDLE:
      centerText("LASER TAG", 4, 2);
      oled.setTextSize(1);
      oled.setCursor(0, 28); oled.printf("Role: %s", ctx.peerKnown ? (ctx.isHost ? "P1 HOST" : "P2") : "?");
      oled.setCursor(0, 40); oled.print(ctx.peerConnected ? "Linked" : "Searching...");
      oled.setCursor(0, 52);
      oled.print(ctx.isHost ? "Tap=Start / WiFi LaserTag_P1" : "Waiting for host");
      break;

    case COUNTDOWN: {
      int sec = (int)((ctx.countdownEndsAt > now ? ctx.countdownEndsAt - now : 0) / 1000) + 1;
      centerText("GET READY", 4, 1);
      char b[4]; snprintf(b, sizeof(b), "%d", sec);
      centerText(b, 20, 5);
      break;
    }

    case PLAYING:
    case FROZEN:
    case RELOADING:
      hud(ctx, now);
      break;

    case DEAD:
    case GAME_OVER: {
      if (ctx.draw)      centerText("DRAW", 6, 3);
      else if (ctx.iWon) centerText("YOU WIN", 10, 2);
      else               centerText("YOU LOSE", 10, 2);
      oled.setTextSize(1);
      int acc = ctx.shots ? (int)((ctx.hits * 100.0f) / ctx.shots) : 0;
      oled.setCursor(0, 40); oled.printf("Hits %u  Taken %u", ctx.hits, ctx.taken);
      oled.setCursor(0, 52);
      if (ctx.isHost) oled.printf("Acc %d%%  Tap=rematch", acc);   // only host can restart
      else            oled.printf("Acc %d%%  Wait host", acc);
      break;
    }

    case DISCONNECTED:
      centerText("LINK LOST", 8, 2);
      oled.setTextSize(1);
      oled.setCursor(0, 40); oled.print(discName(ctx.discReason));
      oled.setCursor(0, 52); oled.print("reconnecting...");
      break;
  }

  // brief hit flash (border)
  if (now - ctx.lastHitAt < 250) {
    oled.drawRect(0, 0, OLED_WIDTH, OLED_HEIGHT, SSD1306_WHITE);
    oled.drawRect(1, 1, OLED_WIDTH - 2, OLED_HEIGHT - 2, SSD1306_WHITE);
    oled.drawRect(2, 2, OLED_WIDTH - 4, OLED_HEIGHT - 4, SSD1306_WHITE);
  }

  oled.display();
}

}  // namespace display
