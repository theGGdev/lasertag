# Laser Tag — ESP32 1v1 IR Blaster

A complete two-player infrared laser-tag system built on the ESP32. **One firmware** is flashed to **both** blasters; they auto-discover each other over ESP-NOW, auto-assign roles (host/client) by MAC address, and run a full match with health, ammo, reloads, four game modes, haptic feedback, an OLED HUD, and a phone-friendly web dashboard hosted by the host unit.

No central base station, no app install — power on two units and play.

---

## Features

- **Auto-pairing over ESP-NOW** — broadcast discovery, the lower-MAC unit becomes **P1 (host)**, the other becomes **P2**. Reliable delivery for critical packets (ACK + retry + de-dup), keepalive ping with disconnect/reconnect handling.
- **IR shooting & hit detection** — NEC-coded 38 kHz IR. Each player carries a unique code; you only take damage from the *enemy's* code. Receive is captured on the ESP32 **RMT** peripheral so it stays reliable even with WiFi/ESP-NOW running.
- **Four game modes**
  - **Classic** — fixed lives, freeze-on-hit, reloadable magazine.
  - **Timed** — round timer; the final 30 s drop freeze and give unlimited ammo. Ties trigger a sudden-death tiebreaker.
  - **Sudden Death** — one life, first clean hit wins (shooter-authoritative).
  - **Scarcity** — small magazine + limited reserve; run dry and a survival countdown starts.
- **0.96" OLED HUD** — your/enemy health pips, cooldown bar, ammo, round timer, freeze/reload banners, hit flash, countdown, and win/lose/draw screens. Degrades gracefully (headless) if no panel is attached.
- **Haptic feedback** — coin vibration motor buzzes on shoot, getting tagged, and win/lose.
- **Web dashboard** — the host raises a `LaserTag_P1` WiFi AP while idle and serves a dark, mobile-first control panel to configure the match (mode, lives, ammo, round time, freeze, reload, cooldown), start it, and watch live stats.
- **Single-button control** — tap to shoot (or host quick-start when idle), hold to reload.
- **Safety** — hardware task watchdog and a non-blocking safe-mode fallback.

---

## Hardware

Per blaster (build two identical units):

| Part | Notes |
| --- | --- |
| ESP32 WROOM-32 dev board | Main MCU |
| 0.96" SSD1306 OLED (I2C) | Status HUD. Confirm address `0x3C` |
| IR LED (940 nm) + 2N2222 (or logic-level MOSFET) | Emitter, transistor-driven |
| TSOP IR receiver (38 kHz, e.g. TSOP38238 / VS1838B) | Hit detection |
| Momentary push button | Tap = shoot, hold = reload |
| Coin vibration motor + driver (transistor/MOSFET + flyback diode) | Haptics |
| Resistors / flyback diode | See wiring |

### Pin map

| Function | GPIO |
| --- | --- |
| IR LED emitter (via transistor base) | 25 |
| IR receiver (TSOP out) | 26 |
| Button (to GND, `INPUT_PULLUP`) | 27 |
| OLED SDA | 18 |
| OLED SCL | 19 |
| Vibration motor (via driver) | 23 |
| Onboard status LED (safe-mode blink) | 2 |

> I2C is on 18/19 deliberately — avoid GPIO 32/33 (RTC crystal on some boards) and 16/17 (PSRAM on WROVER modules).

### Wiring notes

- **IR emitter:** low-side NPN driver. GPIO25 → base via ~220 Ω; IR LED on the collector with a **10–22 Ω** series resistor, fed from **5 V** for range. `GPIO HIGH = LED on`.
- **Vibration motor:** low-side driver from **3 V3** (coin motors are 3 V parts). With a BJT use a 1 kΩ base resistor; with a logic-level MOSFET the gate goes straight to GPIO23 (add a 100 kΩ gate pulldown). A **flyback diode** across the motor is mandatory (cathode to +3 V3).
- All grounds (ESP32, both transistor emitters, OLED, TSOP, supplies) must be **common**.

---

## Build & flash (PlatformIO)

```bash
# Build
pio run

# Build, upload, and open the serial monitor
pio run -t upload -t monitor --upload-port COMx

# List attached ports
pio device list
```

Flash the **same** firmware to both units. Roles are decided at runtime — no per-unit configuration needed.

> **Bootloader note:** if your board doesn't auto-reset, hold **BOOT**, tap **EN/RST**, then release **BOOT** to enter the bootloader before uploading.

---

## How to play

1. Power on both units. They pair automatically (`paired: I am P1/P2…` on serial). The host shows `P1 HOST`.
2. **Configure & start** either from the host's web dashboard (join WiFi `LaserTag_P1`, password `lasertag`, open `http://192.168.4.1`) or, for a quick game with current settings, **tap the host's button** while idle.
3. A countdown runs on both units, then the match begins.
4. **Tap** to shoot, **hold** to reload. Getting tagged costs a life and (most modes) briefly freezes you.
5. Win/lose/draw shows on the OLED and dashboard. The **host** can rematch (tap or "Play Again").

---

## Diagnostics & test builds

Configuration flags live in [`include/pins_config.h`](include/pins_config.h):

- `IR_TEST_MODE 1` — bench-test IR TX/RX in isolation (no game, no ESP-NOW).
- `FORCE_ROLE` — `0` auto (normal), `1` force this unit P1/host, `2` force P2/client. Handy for testing one unit alone.

Standalone diagnostic environments (don't build the game):

```bash
# I2C scanner — find the OLED's address / confirm the bus
pio run -e i2cscan -t upload -t monitor --upload-port COMx

# Vibration motor test — buzz on a timer and on button press
pio run -e motortest -t upload -t monitor --upload-port COMx
```

---

## Project structure

```
include/
  pins_config.h      # pin map, IR codes, timings, feature flags
  lasertag_types.h   # shared structs/enums, wire packets, game context
src/
  main.cpp           # setup/loop, button polling, module wiring
  game.cpp/.h        # FSM, the four game modes, scoring
  net_espnow.cpp/.h  # ESP-NOW pairing, roles, reliable messaging
  ir_blaster.cpp/.h  # IR transmit (IRremote) + RMT receive/decode
  display_oled.cpp/.h# SSD1306 HUD
  haptics.cpp/.h     # coin vibration motor patterns
  web_dashboard.cpp/.h # host SoftAP + control/stats web UI
  safety.cpp/.h      # watchdog + safe mode
diag/
  i2c_scan.cpp       # I2C scanner (env: i2cscan)
  motor_test.cpp     # vibration motor test (env: motortest)
platformio.ini       # envs: esp32dev (game), i2cscan, motortest
```

---

## Tech notes

- **Framework:** Arduino-ESP32 core 2.0.x (uses the older TWDT / ESP-NOW callback signatures).
- **IR:** transmit via [Arduino-IRremote](https://github.com/Arduino-IRremote/Arduino-IRremote) v4; receive via the RMT peripheral for WiFi-immune capture.
- **Protocol:** packed, versioned ESP-NOW packets with rollover-safe sequence de-duplication.
