#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <string.h>
#include "net_espnow.h"
#include "pins_config.h"

namespace net {

static const uint8_t BROADCAST[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};

// raw rx ring (producer = recv cb in WiFi task; consumer = loop)
struct RawMsg { uint8_t mac[6]; Packet pkt; };
static const int     RAW_RING = 8;
static RawMsg        rawBuf[RAW_RING];
static volatile int  rawHead = 0, rawTail = 0;
static portMUX_TYPE  rawMux  = portMUX_INITIALIZER_UNLOCKED;

// app ring (loop -> game)
static const int APP_RING = 8;
static Packet    appBuf[APP_RING];
static int       appHead = 0, appTail = 0;

static PendingACK    pending;
static unsigned long lastPingTx = 0;

// ── helpers ───────────────────────────────────────────────────
static inline bool isCritical(uint8_t t) {
  return t == MSG_CONFIG || t == MSG_START || t == MSG_FRZ ||
         t == MSG_DEAD   || t == MSG_RECONNECT;
}
static const uint8_t* dest(const GameContext& ctx) {
  return ctx.peerKnown ? ctx.peerMac : BROADCAST;
}

static void addPeer(const uint8_t* mac) {
  esp_now_peer_info_t p;
  memset(&p, 0, sizeof(p));
  memcpy(p.peer_addr, mac, 6);
  p.channel = WIFI_CHANNEL;
  p.ifidx   = WIFI_IF_STA;
  p.encrypt = false;
  esp_now_add_peer(&p);                          // ESP_OK or already-exists
}

static void rawSend(const GameContext& ctx, const uint8_t* mac, uint8_t type,
                    uint16_t seq, const void* payload, uint8_t len) {
  Packet pkt;
  memset(&pkt, 0, sizeof(pkt));
  pkt.senderID   = ctx.playerID;
  pkt.receiverID = ctx.peerKnown ? (ctx.isHost ? 2 : 1) : 0;
  pkt.type       = type;
  pkt.seq        = seq;
  pkt.timestamp  = millis();
  if (payload && len) memcpy(&pkt.data, payload, len);
  esp_now_send(mac, (const uint8_t*)&pkt, sizeof(pkt));
}

static void appPush(const Packet& p) {
  int next = (appHead + 1) % APP_RING;
  if (next == appTail) return;
  appBuf[appHead] = p;
  appHead = next;
}

// Pin identity/IR codes from a forced role (FORCE_ROLE != 0). Shared by
// begin() (so the board acts as its role before pairing) and learnPeer().
static void setRole(GameContext& ctx, bool host) {
  ctx.isHost   = host;
  ctx.playerID = host ? 1 : 2;
  if (host) { ctx.myIRCode = IR_CODE_P1; ctx.enemyIRCode = IR_CODE_P2; }
  else      { ctx.myIRCode = IR_CODE_P2; ctx.enemyIRCode = IR_CODE_P1; }
}

static void learnPeer(GameContext& ctx, const uint8_t* mac) {
  memcpy(ctx.peerMac, mac, 6);
  ctx.peerKnown = true;

#if FORCE_ROLE
  setRole(ctx, FORCE_ROLE == 1);                 // role pinned at boot; don't recompute
#else
  setRole(ctx, memcmp(ctx.myMac, mac, 6) < 0);   // lower MAC = host
#endif

  addPeer(mac);
  ctx.peerConnected  = true;
  ctx.lastRxFromPeer = millis();
  ctx.pingMisses     = 0;

  LOG_I("paired: I am P%d (%s) ir=%08X peer=%02X%02X%02X%02X%02X%02X",
        ctx.playerID, ctx.isHost ? "HOST" : "client", (unsigned)ctx.myIRCode,
        mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
}

// ── ESP-NOW callbacks (core 2.0.x signatures) ─────────────────
static void onRecv(const uint8_t* mac, const uint8_t* data, int len) {
  if (len < (int)sizeof(Packet)) return;
  portENTER_CRITICAL(&rawMux);
  int next = (rawHead + 1) % RAW_RING;
  if (next != rawTail) {
    memcpy(rawBuf[rawHead].mac, mac, 6);
    memcpy(&rawBuf[rawHead].pkt, data, sizeof(Packet));
    rawHead = next;
  }
  portEXIT_CRITICAL(&rawMux);
}
static void onSent(const uint8_t* /*mac*/, esp_now_send_status_t status) {
  if (status != ESP_NOW_SEND_SUCCESS) LOG_D("net: tx fail");
}

static bool rawPop(RawMsg& out) {
  bool got = false;
  portENTER_CRITICAL(&rawMux);
  if (rawTail != rawHead) {
    out = rawBuf[rawTail];
    rawTail = (rawTail + 1) % RAW_RING;
    got = true;
  }
  portEXIT_CRITICAL(&rawMux);
  return got;
}

// ── public ────────────────────────────────────────────────────
bool begin(GameContext& ctx) {
  if (WiFi.getMode() == WIFI_MODE_NULL) WiFi.mode(WIFI_STA);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
  WiFi.setSleep(false);            // no modem sleep: steadier ESP-NOW + less ISR jitter

  WiFi.macAddress(ctx.myMac);

#if FORCE_ROLE
  setRole(ctx, FORCE_ROLE == 1);   // act as the pinned role even before pairing (host AP, IR codes)
  LOG_I("ROLE FORCED: P%d (%s)", ctx.playerID, ctx.isHost ? "HOST" : "client");
#endif

  if (esp_now_init() != ESP_OK) { LOG_E("esp_now_init failed"); return false; }
  esp_now_register_recv_cb(onRecv);
  esp_now_register_send_cb(onSent);
  addPeer(BROADCAST);

  ctx.lastRxFromPeer = millis();
  LOG_I("net up: MAC %02X%02X%02X%02X%02X%02X ch%d",
        ctx.myMac[0],ctx.myMac[1],ctx.myMac[2],ctx.myMac[3],ctx.myMac[4],ctx.myMac[5], WIFI_CHANNEL);
  return true;
}

void loop(GameContext& ctx) {
  unsigned long now = millis();

  // 1) drain the whole raw queue
  RawMsg m;
  while (rawPop(m)) {
    const Packet& p = m.pkt;

    if (!ctx.peerKnown) learnPeer(ctx, m.mac);
    if (ctx.peerKnown && memcmp(m.mac, ctx.peerMac, 6) == 0) {
      if (!ctx.peerConnected) {           // reconnect edge: peer may have rebooted ->
        ctx.lastProcessedSeq[1] = 0;      // reset dedup so its restarted seqs aren't dropped
        ctx.lastProcessedSeq[2] = 0;
        LOG_I("net: peer (re)connected, dedup reset");
      }
      ctx.lastRxFromPeer = now;
      ctx.pingMisses     = 0;
      ctx.peerConnected  = true;
    }

    if (p.type == MSG_ACK) {
      if (pending.active && p.seq == pending.seq) {
        pending.active = false;
        LOG_D("net: ack seq=%u", p.seq);
      }
      continue;
    }
    if (p.type == MSG_PING) continue;            // keepalive / discovery beacon only

    if (isCritical(p.type)) {
      rawSend(ctx, m.mac, MSG_ACK, p.seq, nullptr, 0);     // always ACK criticals
      if (p.senderID >= 1 && p.senderID <= 2) {            // rollover-safe dedup
        int16_t diff = (int16_t)(p.seq - ctx.lastProcessedSeq[p.senderID]);
        if (diff <= 0) continue;                           // duplicate/old
        ctx.lastProcessedSeq[p.senderID] = p.seq;
      }
    }
    appPush(p);
  }

  // 2) keepalive ping + miss accounting
  if (now - lastPingTx >= PING_INTERVAL_MS) {
    lastPingTx = now;
    rawSend(ctx, dest(ctx), MSG_PING, 0, nullptr, 0);
    if (ctx.peerKnown && now - ctx.lastRxFromPeer > PING_INTERVAL_MS) {
      if (ctx.pingMisses < 255) ctx.pingMisses++;
      if (ctx.pingMisses >= PING_MAX_MISSES) {
        if (ctx.peerConnected) ctx.discReason = DISC_TIMEOUT;
        ctx.peerConnected = false;
      }
    }
  }

  // 3) reliable retransmit
  if (pending.active && now - pending.sentAt >= ACK_TIMEOUT_MS) {
    if (pending.retries < ACK_MAX_RETRIES) {
      pending.retries++;
      pending.sentAt = now;
      esp_now_send(ctx.peerMac, (const uint8_t*)&pending.pkt, sizeof(pending.pkt));
      LOG_D("net: retx seq=%u (%u/%u)", pending.seq, pending.retries, ACK_MAX_RETRIES);
    } else {
      LOG_E("net: reliable seq=%u type=%u exhausted ACK retries", pending.seq, pending.type);
      pending.active = false;
    }
  }
}

bool popApp(Packet& out) {
  if (appTail == appHead) return false;
  out = appBuf[appTail];
  appTail = (appTail + 1) % APP_RING;
  return true;
}

void send(GameContext& ctx, uint8_t type, const void* payload, uint8_t len) {
  rawSend(ctx, dest(ctx), type, 0, payload, len);
}

bool sendReliable(GameContext& ctx, uint8_t type, const void* payload, uint8_t len) {
  if (pending.active) { LOG_W("net: reliable busy, dropping type=%u", type); return false; }
  if (!ctx.peerKnown) return false;

  uint16_t seq = ctx.txSeq++;
  if (seq == 0) seq = ctx.txSeq++;

  pending.active  = true;
  pending.seq     = seq;
  pending.type    = type;
  pending.retries = 0;
  pending.sentAt  = millis();

  Packet& pkt = pending.pkt;
  memset(&pkt, 0, sizeof(pkt));
  pkt.senderID   = ctx.playerID;
  pkt.receiverID = ctx.isHost ? 2 : 1;
  pkt.type       = type;
  pkt.seq        = seq;
  pkt.timestamp  = pending.sentAt;
  if (payload && len) memcpy(&pkt.data, payload, len);

  esp_now_send(ctx.peerMac, (const uint8_t*)&pkt, sizeof(pkt));
  LOG_D("net: tx reliable seq=%u type=%u", seq, type);
  return true;
}

bool reliablePending() { return pending.active; }

}  // namespace net
