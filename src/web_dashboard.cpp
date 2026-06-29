#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_wifi.h>
#include "web_dashboard.h"
#include "game.h"
#include "pins_config.h"

namespace web {

static GameContext* gctx    = nullptr;
static WebServer     server(WEB_PORT);
static bool          routesUp = false;
static bool          apUp     = false;

// ── dashboard page (dark, mobile-first) ───────────────────────
static const char DASHBOARD_HTML[] PROGMEM = R"HTML(<!doctype html><html><head>
<meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>Laser Tag</title><style>
*{box-sizing:border-box;font-family:system-ui,Segoe UI,Roboto,sans-serif}
body{margin:0;background:#0f0f0f;color:#eee}
.wrap{max-width:460px;margin:0 auto;padding:18px}
h1{font-size:22px;letter-spacing:3px;margin:6px 0 2px;color:#ff3b3b;text-align:center}
.bar{display:flex;justify-content:space-between;font-size:12px;color:#888;margin-bottom:14px}
.pill{padding:2px 8px;border-radius:10px;background:#1d1d1d}
.pill.on{color:#39d353}.pill.off{color:#ff5252}
.card{background:#171717;border:1px solid #262626;border-radius:14px;padding:16px;margin-bottom:14px}
label{display:block;font-size:13px;color:#aaa;margin:12px 0 4px}
.row{display:flex;align-items:center;gap:10px}
input[type=range]{flex:1}
.val{min-width:46px;text-align:right;font-variant-numeric:tabular-nums;color:#fff}
.modes{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.modes button{padding:12px;border-radius:10px;border:1px solid #333;background:#1d1d1d;color:#ccc;font-size:14px}
.modes button.sel{background:#ff3b3b;color:#fff;border-color:#ff3b3b}
.go{width:100%;padding:16px;margin-top:16px;border:0;border-radius:12px;background:#39d353;color:#04210e;font-size:18px;font-weight:700;letter-spacing:1px}
.again{width:100%;padding:16px;border:0;border-radius:12px;background:#ff3b3b;color:#fff;font-size:18px;font-weight:700}
.duel{display:flex;gap:12px}.duel>div{flex:1;text-align:center}
.me{color:#4aa3ff}.en{color:#ff5252}
.life{font-size:34px;letter-spacing:4px}
.k{font-size:12px;color:#888}.v{font-size:20px;font-weight:700}
.res{font-size:40px;font-weight:800;text-align:center;margin:8px 0}
.win{color:#39d353}.lose{color:#ff5252}.draw{color:#ffd54a}
.cd{font-size:64px;font-weight:800;text-align:center;color:#ffd54a}
</style></head><body><div class=wrap>
<h1>LASER&nbsp;TAG</h1>
<div class=bar><span>role <b id=role>--</b></span><span class=pill id=peer>...</span></div>

<div class=card id=config>
  <div class=modes id=modes>
    <button data-m=1 class=sel>Classic</button><button data-m=2>Timed</button>
    <button data-m=3>Sudden Death</button><button data-m=5>Scarcity</button>
  </div>
  <label>Lives <span class=val id=vlives>3</span></label>
  <div class=row><input type=range id=lives min=1 max=5 value=3 oninput=vlives.textContent=this.value></div>
  <label>Ammo (mag) <span class=val id=vammo>10</span></label>
  <div class=row><input type=range id=ammo min=1 max=30 value=10 oninput=vammo.textContent=this.value></div>
  <label>Round secs <span class=val id=vround>180</span></label>
  <div class=row><input type=range id=round min=60 max=600 step=10 value=180 oninput=vround.textContent=this.value></div>
  <label>Freeze secs <span class=val id=vfreeze>10</span></label>
  <div class=row><input type=range id=freeze min=1 max=30 value=10 oninput=vfreeze.textContent=this.value></div>
  <label>Reload secs <span class=val id=vreload>3</span></label>
  <div class=row><input type=range id=reload min=1 max=10 value=3 oninput=vreload.textContent=this.value></div>
  <label>Shot cooldown ms <span class=val id=vcool>500</span></label>
  <div class=row><input type=range id=cool min=100 max=2000 step=50 value=500 oninput=vcool.textContent=this.value></div>
  <button class=go id=startBtn onclick=startGame()>START GAME</button>
</div>

<div class=card id=live style=display:none>
  <div id=cdwrap style=display:none class=cd>--</div>
  <div class=duel>
    <div><div class=k>YOU</div><div class="life me" id=mlife></div>
      <div class=v id=mhits>0</div><div class=k>hits</div></div>
    <div><div class=k>ENEMY</div><div class="life en" id=elife></div>
      <div class=v id=ehits>0</div><div class=k>taken</div></div>
  </div>
  <div style=text-align:center;margin-top:12px>
    <span class=k>acc</span> <b id=acc>0</b>% &nbsp; <span class=k>time</span> <b id=time>--</b>
  </div>
</div>

<div class=card id=over style=display:none>
  <div class=res id=result>--</div>
  <div style=text-align:center;color:#aaa id=ostats></div>
  <button class=again onclick=playAgain() style=margin-top:14px>PLAY AGAIN</button>
</div>
</div><script>
let mode=1;
document.querySelectorAll('#modes button').forEach(b=>b.onclick=()=>{
  mode=+b.dataset.m;document.querySelectorAll('#modes button').forEach(x=>x.classList.remove('sel'));b.classList.add('sel');});
function show(id){['config','live','over'].forEach(x=>document.getElementById(x).style.display=x==id?'block':'none');}
async function startGame(){
  const b=new URLSearchParams();
  b.set('mode',mode);b.set('lives',lives.value);b.set('ammo',ammo.value);
  b.set('round',round.value);b.set('freeze',freeze.value);b.set('reload',reload.value);b.set('cool',cool.value);
  await fetch('/start',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b});
}
async function playAgain(){await fetch('/again',{method:'POST'});}
function hearts(n){return '◆'.repeat(Math.max(0,n));}
async function poll(){
  let s;try{s=await(await fetch('/status')).json();}catch(e){return;}
  role.textContent=s.role;
  peer.textContent=s.peer?'LINKED':'NO PEER';peer.className='pill '+(s.peer?'on':'off');
  if(['PLAYING','FROZEN','RELOADING','COUNTDOWN'].includes(s.state)){
    show('live');
    cdwrap.style.display=s.state=='COUNTDOWN'?'block':'none';
    mlife.textContent=hearts(s.lives);elife.textContent=hearts(s.enemy);
    mhits.textContent=s.hits;ehits.textContent=s.taken;acc.textContent=s.acc;
    time.textContent=s.time<0?'--':(Math.floor(s.time/60)+':'+String(s.time%60).padStart(2,'0'));
  }else if(s.state=='GAME_OVER'){
    show('over');
    result.textContent=s.draw?'DRAW':(s.won?'YOU WIN':'YOU LOSE');
    result.className='res '+(s.draw?'draw':(s.won?'win':'lose'));
    ostats.textContent='hits '+s.hits+'  /  taken '+s.taken+'  /  acc '+s.acc+'%';
  }else{show('config');}
}
setInterval(poll,1200);poll();
</script></body></html>)HTML";

// ── helpers ───────────────────────────────────────────────────
static const char* stateName(GameState s) {
  switch (s) {
    case IDLE: return "IDLE"; case COUNTDOWN: return "COUNTDOWN";
    case PLAYING: return "PLAYING"; case FROZEN: return "FROZEN";
    case RELOADING: return "RELOADING"; case DEAD: return "DEAD";
    case GAME_OVER: return "GAME_OVER"; case DISCONNECTED: return "DISCONNECTED";
  }
  return "?";
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ── route handlers ────────────────────────────────────────────
static void handleRoot() {
  server.send_P(200, "text/html", DASHBOARD_HTML);
}

static void handleStatus() {
  GameContext& c = *gctx;
  int acc = (c.shots > 0) ? (int)((c.hits * 100.0f) / c.shots) : 0;
  long timeLeft = -1;
  unsigned long now = millis();
  if ((c.state == PLAYING || c.state == FROZEN) && c.settings.mode == MODE_TIMED &&
      c.roundEndsAt > now) {
    timeLeft = (long)((c.roundEndsAt - now) / 1000);
  }
  char buf[420];
  snprintf(buf, sizeof(buf),
    "{\"state\":\"%s\",\"role\":\"P%u\",\"peer\":%d,\"mode\":%u,"
    "\"lives\":%u,\"enemy\":%u,\"shots\":%u,\"hits\":%u,\"taken\":%u,"
    "\"acc\":%d,\"time\":%ld,\"won\":%d,\"draw\":%d}",
    stateName(c.state), c.playerID, c.peerConnected ? 1 : 0, (unsigned)c.settings.mode,
    c.lives, c.enemyLives, c.shots, c.hits, c.taken,
    acc, timeLeft, c.iWon ? 1 : 0, c.draw ? 1 : 0);
  server.send(200, "application/json", buf);
}

static void handleStart() {
  GameContext& c = *gctx;
  GameSettings s;
  int m = server.hasArg("mode") ? server.arg("mode").toInt() : MODE_CLASSIC;
  if (m != MODE_CLASSIC && m != MODE_TIMED && m != MODE_SUDDEN_DEATH && m != MODE_SCARCITY)
    m = MODE_CLASSIC;
  s.mode       = (GameMode)m;
  s.lives      = clampi(server.hasArg("lives")  ? server.arg("lives").toInt()  : 3, 1, 5);
  s.ammo       = clampi(server.hasArg("ammo")   ? server.arg("ammo").toInt()   : 10, 1, 30);
  s.roundSecs  = clampi(server.hasArg("round")  ? server.arg("round").toInt()  : 180, 60, 600);
  s.freezeSecs = clampi(server.hasArg("freeze") ? server.arg("freeze").toInt() : 10, 1, 30);
  s.reloadSecs = clampi(server.hasArg("reload") ? server.arg("reload").toInt() : 3, 1, 10);
  s.cooldownMs = clampi(server.hasArg("cool")   ? server.arg("cool").toInt()   : 500, 100, 2000);
  server.send(200, "application/json", "{\"ok\":1}");
  game::startMatch(c, s);
}

static void handleAgain() {
  server.send(200, "application/json", "{\"ok\":1}");
  game::stopMatch(*gctx);
}

static void registerRoutes() {
  server.on("/", handleRoot);
  server.on("/status", handleStatus);
  server.on("/start", HTTP_POST, handleStart);
  server.on("/again", HTTP_POST, handleAgain);
  server.onNotFound(handleRoot);
}

// ── public ────────────────────────────────────────────────────
void begin(GameContext& ctx) {
  gctx = &ctx;                            // AP started lazily once we know we're host
}

static void apOn() {
  WiFi.mode(WIFI_AP_STA);                 // keep STA so ESP-NOW keeps running
  WiFi.softAP(WIFI_SSID, WIFI_PASS, WIFI_CHANNEL);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);   // pin ESP-NOW channel
  if (!routesUp) { registerRoutes(); server.begin(); routesUp = true; }
  apUp = true;
  LOG_I("web: AP up '%s'  http://%s", WIFI_SSID, WiFi.softAPIP().toString().c_str());
}

static void apOff() {
  WiFi.softAPdisconnect(true);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  apUp = false;
  LOG_I("web: AP down (gameplay)");
}

void loop(GameContext& ctx, unsigned long /*now*/) {
  if (!ctx.isHost) return;                // only P1 serves the dashboard
  bool want = (ctx.state == IDLE || ctx.state == GAME_OVER);
  if (want && !apUp)  apOn();
  if (!want && apUp)  apOff();
  if (apUp) server.handleClient();
}

}  // namespace web
