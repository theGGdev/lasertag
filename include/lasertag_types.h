#pragma once
// ================================================================
//  LASER TAG — Type Definitions
//  All structs/enums used across modules. Network structs are
//  __attribute__((packed)) and size-checked below.
// ================================================================
#ifndef LASERTAG_TYPES_H
#define LASERTAG_TYPES_H

#include <stdint.h>

// ── Enums ─────────────────────────────────────────────────────
enum GameState {
  IDLE, COUNTDOWN, PLAYING, FROZEN,
  RELOADING, DEAD, GAME_OVER, DISCONNECTED
};

enum GameMode {
  MODE_CLASSIC      = 1,
  MODE_TIMED        = 2,
  MODE_SUDDEN_DEATH = 3,
  MODE_SCARCITY     = 5
};

enum MsgType {
  MSG_CONFIG    = 1,
  MSG_START     = 2,
  MSG_FRZ       = 3,
  MSG_DEAD      = 4,
  MSG_STATS     = 5,
  MSG_PING      = 6,
  MSG_ACK       = 7,
  MSG_RECONNECT = 8,
  MSG_STATE     = 9
};

enum HitZone {
  ZONE_TOP   = 0,
  ZONE_LEFT  = 1,
  ZONE_RIGHT = 2
};

enum DisconnectReason {
  DISC_NONE             = 0,
  DISC_TIMEOUT          = 1,
  DISC_VERSION_MISMATCH = 2,
  DISC_CHANNEL_SYNC     = 3,
  DISC_PEER_NOT_FOUND   = 4
};

// ── Game settings (runtime, not a wire struct) ────────────────
struct GameSettings {
  GameMode mode        = MODE_CLASSIC;
  uint8_t  lives       = 3;
  uint8_t  ammo        = 10;
  uint8_t  freezeSecs  = 10;
  uint8_t  reloadSecs  = 3;
  uint16_t roundSecs   = 180;
  uint16_t cooldownMs  = 500;
};

// ── Packet protocol (packed wire structs) ─────────────────────
struct __attribute__((packed)) StatsData {
  uint16_t shots;
  uint16_t hits;
};

struct __attribute__((packed)) ConfigData {
  uint8_t  protocolVersion;
  uint8_t  mode;
  uint8_t  lives;
  uint8_t  ammo;
  uint8_t  freezeSecs;
  uint8_t  reloadSecs;
  uint16_t roundSecs;
  uint16_t cooldownMs;
};

struct __attribute__((packed)) HitData {
  uint8_t zone;
};

struct __attribute__((packed)) ReconnectData {
  uint16_t shots;
  uint16_t hits;
  uint8_t  lives;
  uint8_t  ammo;
  uint8_t  reserve;
};

struct __attribute__((packed)) StateData {
  uint8_t  lives;
  uint8_t  ammo;
  uint8_t  reserve;
  uint8_t  gameState;
  uint16_t shots;
  uint16_t hits;        // hits the sender has TAKEN (authoritative for own damage)
};

struct __attribute__((packed)) Packet {
  uint8_t  senderID;
  uint8_t  receiverID;
  uint8_t  type;
  uint16_t seq;
  uint32_t timestamp;
  union {
    StatsData     stats;
    ConfigData    config;
    HitData       hit;
    ReconnectData reconnect;
    StateData     state;
  } data;
};

// ── Static assertions ─────────────────────────────────────────
static_assert(sizeof(Packet)        <= 250, "Packet exceeds ESP-NOW limit!");
static_assert(sizeof(StatsData)     == 4,   "Unexpected StatsData size");
static_assert(sizeof(HitData)       == 1,   "Unexpected HitData size");
static_assert(sizeof(ReconnectData) == 7,   "Unexpected ReconnectData size");
static_assert(sizeof(StateData)     == 8,   "Unexpected StateData size");

// ── ISR hit queue ─────────────────────────────────────────────
#define HIT_QUEUE_SIZE 8        // power of two: index wrap via & (SIZE-1)

struct HitEvent {
  uint8_t  zone;
  uint32_t timestamp;
};

// ── Sound scheduler ───────────────────────────────────────────
#define SOUND_MAX_STEPS 8

struct SoundStep {
  int freq;     // Hz (0 = silent rest)
  int dur;      // ms
};

struct SoundSequence {
  SoundStep     steps[SOUND_MAX_STEPS];
  int           count    = 0;
  int           current  = 0;
  int           priority = 0;
  unsigned long stepAt   = 0;
  bool          active   = false;
};

// ── ACK tracking ──────────────────────────────────────────────
struct PendingACK {
  bool          active  = false;
  uint16_t      seq     = 0;
  uint8_t       type    = 0;
  uint8_t       retries = 0;
  unsigned long sentAt  = 0;
  Packet        pkt;
};

// ── Runtime game context (one aggregate shared between modules) ─
struct GameContext {
  // identity / role (auto-assigned by MAC)
  uint8_t  playerID    = 0;        // 1 = host (lower MAC), 2 = client
  bool     isHost      = false;
  uint32_t myIRCode    = 0;
  uint32_t enemyIRCode = 0;
  uint8_t  myMac[6]    = {0};
  uint8_t  peerMac[6]  = {0};
  bool     peerKnown     = false;
  bool     peerConnected = false;

  // settings + FSM
  GameSettings  settings;
  GameState     state          = IDLE;
  GameState     prevState      = IDLE;     // for resume after FROZEN/RELOADING/DISCONNECTED
  unsigned long stateEnteredAt = 0;

  // my vitals
  uint8_t  lives   = 0;
  uint8_t  ammo    = 0;
  uint8_t  reserve = 0;
  uint16_t shots   = 0;
  uint16_t hits    = 0;            // hits I have LANDED (= enemy "taken", mirrored)
  uint16_t taken   = 0;            // hits I have received (authoritative locally)

  // enemy mirror (from its STATE/DEAD/RECONNECT)
  uint8_t  enemyLives = 0;
  uint16_t enemyShots = 0;
  uint16_t enemyHits  = 0;         // enemy hits landed (= my taken)

  // timers (millis)
  unsigned long freezeUntil     = 0;
  unsigned long reloadUntil     = 0;
  unsigned long roundEndsAt     = 0;
  unsigned long countdownEndsAt = 0;
  unsigned long lastShotAt      = 0;
  unsigned long lastHitAt       = 0;       // for the OLED hit flash
  unsigned long lastStateTx     = 0;
  unsigned long survivalUntil   = 0;       // scarcity last-chance window
  bool          inSurvival      = false;
  GameState     reloadReturn    = PLAYING; // state to return to after reload

  // net reliability
  uint16_t      txSeq               = 1;
  uint16_t      lastProcessedSeq[3] = {0, 0, 0};   // indexed by senderID (1..2)
  uint8_t       pingMisses          = 0;
  unsigned long lastPingTx          = 0;
  unsigned long lastRxFromPeer      = 0;

  // diagnostics
  uint16_t      pktDropped = 0;
  uint16_t      hitDropped = 0;

  // outcome
  DisconnectReason discReason = DISC_NONE;
  bool     iWon = false;
  bool     draw = false;
};

#endif // LASERTAG_TYPES_H
