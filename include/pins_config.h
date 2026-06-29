#pragma once
// ================================================================
//  LASER TAG — Pin map, IR codes, timings, feature constants
//  ESP32 WROOM-32. One firmware for both rifles.
//  Hardware: SSD1306 OLED (I2C) + single button + IR LED + IR RX.
// ================================================================
#include <Arduino.h>

// ── Firmware / protocol ───────────────────────────────────────
#define FW_VERSION_STR    "0.3.0"
#define PROTOCOL_VERSION  1

// ── Diagnostics ───────────────────────────────────────────────
// 1 = bench IR test: bypass the game/ESP-NOW, auto-TX a fixed NEC code
// once per second (and on button press), and print every RX frame to
// serial. Use to isolate IR TX/RX hardware. Set back to 0 for play.
#define IR_TEST_MODE      0

// Role override for testing. 0 = auto-assign by MAC (normal play).
// 1 = force this board to be P1 (host), 2 = force P2 (client).
// Flash one board with 1 and the other with 2 to pin roles.
#define FORCE_ROLE        0

// ── Logging (printf-style, level-gated) ───────────────────────
#define LOG_LEVEL_NONE   0
#define LOG_LEVEL_ERROR  1
#define LOG_LEVEL_WARN   2
#define LOG_LEVEL_INFO   3
#define LOG_LEVEL_DEBUG  4
#ifndef CURRENT_LOG_LEVEL
#define CURRENT_LOG_LEVEL LOG_LEVEL_DEBUG   // set to LOG_LEVEL_NONE for production
#endif
#define LOG_E(fmt, ...) do { if (CURRENT_LOG_LEVEL>=LOG_LEVEL_ERROR) Serial.printf("[E] " fmt "\n", ##__VA_ARGS__); } while (0)
#define LOG_W(fmt, ...) do { if (CURRENT_LOG_LEVEL>=LOG_LEVEL_WARN ) Serial.printf("[W] " fmt "\n", ##__VA_ARGS__); } while (0)
#define LOG_I(fmt, ...) do { if (CURRENT_LOG_LEVEL>=LOG_LEVEL_INFO ) Serial.printf("[I] " fmt "\n", ##__VA_ARGS__); } while (0)
#define LOG_D(fmt, ...) do { if (CURRENT_LOG_LEVEL>=LOG_LEVEL_DEBUG) Serial.printf("[D] " fmt "\n", ##__VA_ARGS__); } while (0)

// ── Pins (ESP32 WROOM-32) ─────────────────────────────────────
#define PIN_IR_EMITTER    25     // -> base of 2N2222A via ~330R (low-side NPN driver).
                                 // LED on collector, emitter to GND. Non-inverting:
                                 // GPIO HIGH = LED on, which matches IRremote's default.
#define PIN_IR_RX         26     // TSOP IR receiver (single zone)
#define PIN_BUTTON        27     // single button: tap=shoot, hold=reload (INPUT_PULLUP -> GND)
#define PIN_OLED_SDA      18     // avoid 32/33 (RTC 32kHz crystal on some boards) & 16/17 (PSRAM on WROVER)
#define PIN_OLED_SCL      19
#define PIN_STATUS_LED     2     // onboard LED, used only for safe-mode blink (free here)
#define PIN_VIBRATION     23     // coin vibration motor: GPIO -> NPN base via ~1k, motor on
                                 // collector w/ flyback diode (cathode to +V). HIGH = buzz.

// ── OLED ──────────────────────────────────────────────────────
#define OLED_WIDTH       128
#define OLED_HEIGHT       64
#define OLED_I2C_ADDR   0x3C

// ── IR codes (NEC raw 32-bit). Assigned by role at runtime. ───
#define IR_CODE_P1   0xAB12CD34UL
#define IR_CODE_P2   0x12AB34CDUL

// ── Input ─────────────────────────────────────────────────────
#define DEBOUNCE_MS         25
#define HOLD_RELOAD_MS     700     // hold the button this long to reload

// ── Timings ───────────────────────────────────────────────────
#define SHOT_COOLDOWN_MS_DEFAULT  500
#define COUNTDOWN_MS             5000
#define ACK_TIMEOUT_MS            200
#define ACK_MAX_RETRIES            3
#define PING_INTERVAL_MS         2000
#define PING_MAX_MISSES            3
#define STATE_SYNC_MS            5000

// ── Timed mode ────────────────────────────────────────────────
#define TIMED_ENDGAME_SECS        30    // last 30s: no freeze, unlimited ammo

// ── Scarcity mode ─────────────────────────────────────────────
#define SCARCITY_MAG               5
#define SCARCITY_RESERVE          15
#define SCARCITY_SURVIVAL_MS    5000

// ── Web dashboard (host SoftAP) ───────────────────────────────
#define WIFI_SSID     "LaserTag_P1"
#define WIFI_PASS     "lasertag"
#define WIFI_CHANNEL  1
#define WEB_PORT      80

// ── Watchdog ──────────────────────────────────────────────────
#define WDT_TIMEOUT_S 4
