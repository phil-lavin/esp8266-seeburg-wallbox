#include "oled.h"
#include <U8g2lib.h>
#include <Wire.h>
#include "wifi.h"

// 0.42" OLED 72x40 with SSD1306-compatible driver (SSD1315)
// Default I2C on ESP-07: SDA = GPIO4, SCL = GPIO5
static U8G2_SSD1306_72X40_ER_F_HW_I2C display(U8G2_R0, /* reset=*/ U8X8_PIN_NONE);

static int signalPercent = 0;

// Draw WiFi signal bars (small, top-right corner)
// 1-35% = 1 bar, 36-65% = 2 bars, 66%+ = 3 bars
static void drawWifiIcon(int percent) {
  int bars = 0;
  if (percent >= 66) bars = 3;
  else if (percent >= 36) bars = 2;
  else if (percent >= 1) bars = 1;

  int cx = 65, cy = 8;
  // Always draw the dot (center)
  display.drawDisc(cx, cy, 1);
  // 1+ bars: small arc
  if (bars >= 1)
    display.drawCircle(cx, cy, 4, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  // 2+ bars: medium arc
  if (bars >= 2)
    display.drawCircle(cx, cy, 7, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  // 3 bars: large arc
  if (bars >= 3)
    display.drawCircle(cx, cy, 10, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
}

// Draw X icon (small, top-right corner)
static void drawDisconnectedIcon() {
  int x = 61, y = 1;
  display.drawLine(x, y, x + 8, y + 8);
  display.drawLine(x + 8, y, x, y + 8);
}

// Draw the WiFi status indicator
static void drawStatusIcon() {
  if (isWiFiConnected()) {
    drawWifiIcon(signalPercent);
  } else {
    drawDisconnectedIcon();
  }
}

void oledInit() {
  display.begin();
  display.setContrast(255);
}

void oledSetSignal(int percent) {
  signalPercent = percent;
}

void displayCenteredText(const char* line1, const char* line2) {
  display.clearBuffer();
  drawStatusIcon();
  display.setFont(u8g2_font_5x7_tr);
  if (line2) {
    int w1 = display.getStrWidth(line1);
    display.drawStr((72 - w1) / 2, 18, line1);
    int w2 = display.getStrWidth(line2);
    display.drawStr((72 - w2) / 2, 30, line2);
  } else {
    int w = display.getStrWidth(line1);
    display.drawStr((72 - w) / 2, 24, line1);
  }
  display.sendBuffer();
}

void displaySplitCount(int before, int after) {
  display.clearBuffer();
  drawStatusIcon();
  char buf[16];
  snprintf(buf, sizeof(buf), "%d | %d", before, after);
  display.setFont(u8g2_font_logisoso16_tr);
  int w = display.getStrWidth(buf);
  int x = (72 - w) / 2;
  if (x < 0) x = 0;
  int y = 30;
  display.drawStr(x, y, buf);
  display.sendBuffer();
}

void displayCombo(char letter, int number) {
  display.clearBuffer();
  drawStatusIcon();
  char buf[4];
  snprintf(buf, sizeof(buf), "%c%d", letter, number);
  display.setFont(u8g2_font_logisoso24_tr);
  int w = display.getStrWidth(buf);
  int x = (72 - w) / 2;
  if (x < 0) x = 0;
  int y = 34;
  display.drawStr(x, y, buf);
  display.sendBuffer();
}
