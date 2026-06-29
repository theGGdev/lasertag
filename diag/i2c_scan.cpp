// ================================================================
//  I2C scanner — diagnostic only. Build/flash with:
//     pio run -e i2cscan -t upload -t monitor --upload-port COMx
//  Prints every address that ACKs on the OLED's I2C pins so we can
//  tell SSD1306@0x3C vs 0x3D vs no-device (bad bus / wrong pins).
//  Does NOT touch the game firmware.
// ================================================================
#include <Arduino.h>
#include <Wire.h>
#include "pins_config.h"   // uses the SAME PIN_OLED_SDA / PIN_OLED_SCL as the game

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 800) {}
  Serial.printf("\n[I2C SCAN] SDA=GPIO%d  SCL=GPIO%d\n", PIN_OLED_SDA, PIN_OLED_SCL);
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
}

void loop() {
  int found = 0;
  Serial.println("[I2C SCAN] scanning 0x03..0x77 ...");
  for (uint8_t addr = 0x03; addr < 0x78; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("  -> device ACK at 0x%02X\n", addr);
      found++;
    }
  }
  if (!found) Serial.println("  -> NOTHING responded (check wiring/pull-ups/power/pins)");
  Serial.println("[I2C SCAN] done. Re-scanning in 3s.\n");
  delay(3000);
}
