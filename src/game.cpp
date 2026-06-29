#include <Arduino.h>
#include <string.h>
#include "game.h"
#include "net_espnow.h"
#include "ir_blaster.h"
#include "haptics.h"
#include "pins_config.h"

namespace game {

// start sequencer (host initiates from dashboard or idle button-tap)
enum StartPhase { SP_NONE, SP_CONFIG, SP_START };
static StartPhase startPhase  = SP_NONE;
static bool       wantStart    = false;
static bool       suddenTagged = false;   // sudden-death: I detected a local hit, sent FRZ

// ── enum string helper ────────────────────────────────────────
static const char* stateName(GameState s) {
  switch (s) {
    case IDLE: return "IDLE"; case COUNTDOWN: return "COUNTDOWN";
    case PLAYING: return "PLAYING"; case FROZEN: return "FROZEN";
    case RELOADING: return "RELOADING"; case DEAD: return "DEAD";
    case GAME_OVER: return "GAME_OVER"; case DISCONNECTED: return "DISCONNECTED";
  }
  return "?";
}

// ── small helpers ─────────────────────────────────────────────
static bool live(const GameContext& c) {
  return c.state == COUNTDOWN || c.state == PLAYING ||
         c.state == FROZEN    || c.state == RELOADING;
}
static uint8_t maxMag(const GameContext& c) {
  return (c.settings.mode == MODE_SCARCITY) ? SCARCITY_MAG : c.settings.ammo;
}
static bool unlimitedAmmoNow(const GameContext& c, unsigned long now) {
  return c.settings.mode == MODE_TIMED && c.roundEndsAt &&
         (c.roundEndsAt > now) &&
         (c.roundEndsAt - now <= (unsigned long)TIMED_ENDGAME_SECS * 1000UL);
}

static void transitionTo(GameContext& ctx, GameState ns) {
  if (ctx.state == ns) return;
  LOG_I("FSM: %s -> %s", stateName(ctx.state), stateName(ns));
  ctx.state = ns;
  ctx.stateEnteredAt = millis();
  if (ns == COUNTDOWN) ctx.countdownEndsAt = ctx.stateEnteredAt + COUNTDOWN_MS;
}

static void sendState(GameContext& ctx) {
  StateData sd;
  sd.lives     = ctx.lives;
  sd.ammo      = ctx.ammo;
  sd.reserve   = ctx.reserve;
  sd.gameState = (uint8_t)ctx.state;
  sd.shots     = ctx.shots;
  sd.hits      = ctx.taken;        // peer reads this as its hits-landed
  net::send(ctx, MSG_STATE, &sd, sizeof(sd));
}

static ConfigData makeConfig(const GameContext& ctx) {
  ConfigData cd;
  cd.protocolVersion = PROTOCOL_VERSION;
  cd.mode       = (uint8_t)ctx.settings.mode;
  cd.lives      = ctx.settings.lives;
  cd.ammo       = ctx.settings.ammo;
  cd.freezeSecs = ctx.settings.freezeSecs;
  cd.reloadSecs = ctx.settings.reloadSecs;
  cd.roundSecs  = ctx.settings.roundSecs;
  cd.cooldownMs = ctx.settings.cooldownMs;
  return cd;
}

static void applyConfig(GameContext& ctx, const ConfigData& cd) {
  if (cd.protocolVersion != PROTOCOL_VERSION) {
    LOG_E("proto mismatch me=%d peer=%d", PROTOCOL_VERSION, cd.protocolVersion);
    ctx.discReason = DISC_VERSION_MISMATCH;
    transitionTo(ctx, DISCONNECTED);
    return;
  }
  ctx.settings.mode       = (GameMode)cd.mode;
  ctx.settings.lives      = cd.lives;
  ctx.settings.ammo       = cd.ammo;
  ctx.settings.freezeSecs = cd.freezeSecs;
  ctx.settings.reloadSecs = cd.reloadSecs;
  ctx.settings.roundSecs  = cd.roundSecs;
  ctx.settings.cooldownMs = cd.cooldownMs;
}

static void startPlay(GameContext& ctx, unsigned long now) {
  GameMode m = ctx.settings.mode;
  ctx.lives = (m == MODE_SUDDEN_DEATH) ? 1 : ctx.settings.lives;
  if (m == MODE_SCARCITY) { ctx.ammo = SCARCITY_MAG; ctx.reserve = SCARCITY_RESERVE; }
  else                    { ctx.ammo = ctx.settings.ammo; ctx.reserve = 0; }
  ctx.shots = ctx.hits = ctx.taken = 0;
  ctx.enemyLives = ctx.lives;
  ctx.enemyShots = ctx.enemyHits = 0;
  ctx.roundEndsAt = now + (unsigned long)ctx.settings.roundSecs * 1000UL;
  ctx.inSurvival = false; ctx.survivalUntil = 0;
  ctx.iWon = ctx.draw = false;
  suddenTagged = false;
}

static void finishGame(GameContext& ctx, bool won, bool draw) {
  if (ctx.state == GAME_OVER) return;
  ctx.iWon = won; ctx.draw = draw;
  transitionTo(ctx, GAME_OVER);
  if (won) haptic::onWin(); else haptic::onLose();
  sendState(ctx);                       // propagate GAME_OVER so peer also ends
  LOG_I("GAME OVER: %s (you %u / enemy %u lives)", won ? "WIN" : draw ? "DRAW" : "LOSE",
        ctx.lives, ctx.enemyLives);
}

static void die(GameContext& ctx) {
  ctx.lives = 0;
  sendState(ctx);
  StatsData st; st.shots = ctx.shots; st.hits = ctx.taken;
  net::sendReliable(ctx, MSG_DEAD, &st, sizeof(st));
  finishGame(ctx, false, false);
}

static void reloadComplete(GameContext& ctx) {
  uint8_t cap = maxMag(ctx);
  if (ctx.settings.mode == MODE_SCARCITY) {
    uint8_t need = (cap > ctx.ammo) ? (cap - ctx.ammo) : 0;
    uint8_t take = (need < ctx.reserve) ? need : ctx.reserve;
    ctx.ammo += take; ctx.reserve -= take;
  } else {
    ctx.ammo = cap;
  }
  transitionTo(ctx, ctx.reloadReturn);
}

static void registerHit(GameContext& ctx, unsigned long now) {
  GameMode m = ctx.settings.mode;
  ctx.lastHitAt = now;                  // OLED hit flash
  haptic::onHit();                      // jolt: you were tagged
  LOG_I("registerHit: processing incoming hit (lives %u -> %u)", ctx.lives,
        (uint8_t)(ctx.lives > 0 ? ctx.lives - 1 : 0));

  if (m == MODE_SUDDEN_DEATH) {
    // shooter-authoritative: report being hit, do NOT self-resolve death
    if (!suddenTagged) {
      suddenTagged = true;
      net::sendReliable(ctx, MSG_FRZ, nullptr, 0);
      LOG_I("sudden-death: tagged, sent FRZ");
    }
    return;
  }

  ctx.taken++;
  if (ctx.lives > 0) ctx.lives--;
  sendState(ctx);

  if (ctx.lives == 0) { die(ctx); return; }

  bool freezeDisabled = (m == MODE_TIMED && unlimitedAmmoNow(ctx, now));
  if (!freezeDisabled) {
    transitionTo(ctx, FROZEN);
    ctx.freezeUntil = now + (unsigned long)ctx.settings.freezeSecs * 1000UL;
  }
}

static void resetForRematch(GameContext& ctx) {
  ctx.lives = ctx.ammo = ctx.reserve = 0;
  ctx.shots = ctx.hits = ctx.taken = 0;
  ctx.enemyLives = ctx.enemyShots = ctx.enemyHits = 0;
  ctx.iWon = ctx.draw = false;
  ctx.inSurvival = false;
  suddenTagged = false;
  startPhase = SP_NONE;
  wantStart = false;
  transitionTo(ctx, IDLE);
}

// ── public control ────────────────────────────────────────────
void startMatch(GameContext& ctx, const GameSettings& s) {
  if (live(ctx)) return;
  ctx.settings = s;
  resetForRematch(ctx);
  wantStart = true;
  LOG_I("startMatch requested (mode=%d)", (int)s.mode);
}

void stopMatch(GameContext& ctx) {
  resetForRematch(ctx);
}

static void endRound(GameContext& ctx) {
  if (!live(ctx) || ctx.state == COUNTDOWN) return;
  if (ctx.lives > ctx.enemyLives)      finishGame(ctx, true,  false);
  else if (ctx.lives < ctx.enemyLives) finishGame(ctx, false, false);
  else {                                // tie
    if (ctx.settings.mode == MODE_TIMED && ctx.isHost) {
      GameSettings sd = ctx.settings;   // tiebreak: sudden-death round
      sd.mode = MODE_SUDDEN_DEATH; sd.lives = 1;
      transitionTo(ctx, IDLE);          // leave the live state so startMatch isn't no-op'd
      startMatch(ctx, sd);
    } else {
      finishGame(ctx, false, true);     // draw (non-host waits for host restart)
    }
  }
}

static void scarcitySurvival(GameContext& ctx, unsigned long now) {
  if (ctx.settings.mode != MODE_SCARCITY || ctx.state != PLAYING) return;
  if (!ctx.inSurvival && ctx.ammo == 0 && ctx.reserve == 0 && ctx.lives > 0) {
    ctx.inSurvival = true;
    ctx.survivalUntil = now + SCARCITY_SURVIVAL_MS;
    LOG_I("scarcity: survival window (%dms)", SCARCITY_SURVIVAL_MS);
  }
  if (ctx.inSurvival && now >= ctx.survivalUntil) die(ctx);
}

// ── incoming packets ──────────────────────────────────────────
static void handlePacket(GameContext& ctx, const Packet& p) {
  switch (p.type) {
    case MSG_CONFIG:
      applyConfig(ctx, p.data.config);
      break;
    case MSG_START:
      transitionTo(ctx, COUNTDOWN);
      break;
    case MSG_STATE: {
      const StateData& s = p.data.state;
      ctx.enemyLives = s.lives;
      ctx.enemyShots = s.shots;
      ctx.hits       = s.hits;           // enemy taken == my hits landed
      if (s.gameState == GAME_OVER && live(ctx)) endRound(ctx);
      break;
    }
    case MSG_DEAD:
      if (ctx.state != GAME_OVER) { ctx.enemyLives = 0; finishGame(ctx, true, false); }
      break;
    case MSG_FRZ:                        // sudden-death: peer was hit by me -> I win
      if (ctx.state != GAME_OVER) {
        net::sendReliable(ctx, MSG_DEAD, nullptr, 0);
        finishGame(ctx, true, false);
      }
      break;
    case MSG_STATS:
      ctx.enemyShots = p.data.stats.shots;
      break;
    case MSG_RECONNECT: {
      const ReconnectData& r = p.data.reconnect;
      ctx.enemyLives = r.lives;
      ctx.enemyShots = r.shots;
      ctx.hits       = r.hits;
      break;
    }
    default: break;
  }
}

// ── public ────────────────────────────────────────────────────
void begin(GameContext& ctx) {
  transitionTo(ctx, IDLE);
}

void onTrigger(GameContext& ctx) {
  // during play: shoot
  if (ctx.state == PLAYING) {
    if (ir::onCooldown(ctx)) return;
    bool unlimited = unlimitedAmmoNow(ctx, millis());
    if (!unlimited && ctx.ammo == 0) return;          // empty (reload via hold)
    if (ir::fire(ctx)) {
      if (!unlimited && ctx.ammo > 0) ctx.ammo--;
      ctx.shots++;
      ctx.lastShotAt = millis();
      haptic::onShot();                 // light recoil tick
    }
    return;
  }
  // idle/over: host quick-start with current settings (no phone needed)
  if ((ctx.state == IDLE || ctx.state == GAME_OVER) && ctx.isHost && ctx.peerConnected) {
    startMatch(ctx, ctx.settings);
  }
}

void onReload(GameContext& ctx) {
  if (ctx.state != PLAYING && ctx.state != FROZEN) return;
  uint8_t cap = maxMag(ctx);
  if (ctx.ammo >= cap) return;
  if (ctx.settings.mode == MODE_SCARCITY && ctx.reserve == 0) return;
  ctx.reloadReturn = ctx.state;
  transitionTo(ctx, RELOADING);
  ctx.reloadUntil = millis() + (unsigned long)ctx.settings.reloadSecs * 1000UL;
}

void loop(GameContext& ctx, unsigned long now) {
  // 1) incoming packets
  Packet p;
  while (net::popApp(p)) handlePacket(ctx, p);

  // 2) disconnect detection
  bool inGame = live(ctx);
  if (inGame && ctx.peerKnown && !ctx.peerConnected) {
    ctx.prevState = ctx.state;
    transitionTo(ctx, DISCONNECTED);
    inGame = false;
  }

  // 3) local IR hits (only while actively PLAYING)
  HitEvent h;
  while (ir::popHit(h)) {
    if (ctx.state == PLAYING) registerHit(ctx, now);
  }

  // 4) host start/rematch sequencer
  if (ctx.state == IDLE && wantStart && ctx.peerConnected && !net::reliablePending()) {
    if (startPhase == SP_NONE) {
      ConfigData cd = makeConfig(ctx);
      if (net::sendReliable(ctx, MSG_CONFIG, &cd, sizeof(cd))) startPhase = SP_CONFIG;
    } else if (startPhase == SP_CONFIG) {
      if (net::sendReliable(ctx, MSG_START, nullptr, 0)) {
        startPhase = SP_START; wantStart = false;
        transitionTo(ctx, COUNTDOWN);
      }
    }
  }

  // 5) per-state timed transitions
  switch (ctx.state) {
    case COUNTDOWN:
      if (now >= ctx.countdownEndsAt) {
        startPlay(ctx, now);
        transitionTo(ctx, PLAYING);
      }
      break;
    case PLAYING:
      if (ctx.roundEndsAt && now >= ctx.roundEndsAt) endRound(ctx);
      else scarcitySurvival(ctx, now);
      break;
    case FROZEN:
      if (now >= ctx.freezeUntil) transitionTo(ctx, PLAYING);
      else if (ctx.roundEndsAt && now >= ctx.roundEndsAt) endRound(ctx);
      break;
    case RELOADING:
      if (now >= ctx.reloadUntil) reloadComplete(ctx);
      else if (ctx.roundEndsAt && now >= ctx.roundEndsAt) endRound(ctx);
      break;
    case DISCONNECTED:
      if (ctx.peerConnected) {
        ReconnectData rd;
        rd.shots = ctx.shots; rd.hits = ctx.taken; rd.lives = ctx.lives;
        rd.ammo = ctx.ammo;   rd.reserve = ctx.reserve;
        net::sendReliable(ctx, MSG_RECONNECT, &rd, sizeof(rd));
        GameState r = (ctx.prevState == DISCONNECTED) ? PLAYING : ctx.prevState;
        transitionTo(ctx, r);
      } else if (now - ctx.stateEnteredAt > 60000UL) {
        stopMatch(ctx);
      }
      break;
    default: break;
  }

  // 6) periodic STATE sync during active play
  if ((ctx.state == PLAYING || ctx.state == FROZEN) && now - ctx.lastStateTx >= STATE_SYNC_MS) {
    ctx.lastStateTx = now;
    sendState(ctx);
  }
}

}  // namespace game
