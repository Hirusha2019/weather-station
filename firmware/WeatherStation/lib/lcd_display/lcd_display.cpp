#include "lcd_display.h"
#include "weather_station_config.h"

#include <Wire.h>
#include <stdio.h>
#include <math.h>

namespace {
// The LCD uses the second I2C controller, separate from sensor Wire.
TwoWire lcdWire(1);
bool lcdReady = false;
uint8_t lcdAddress = LCD_I2C_ADDRESS;

constexpr uint8_t LCD_RS = 0x01;
constexpr uint8_t LCD_ENABLE = 0x04;
constexpr uint8_t LCD_BACKLIGHT = 0x08;

void expanderWrite(uint8_t value) {
  lcdWire.beginTransmission(lcdAddress);
  lcdWire.write(value | LCD_BACKLIGHT);
  lcdWire.endTransmission();
}

void pulseEnable(uint8_t value) {
  expanderWrite(value | LCD_ENABLE);
  delayMicroseconds(1);
  expanderWrite(value & static_cast<uint8_t>(~LCD_ENABLE));
  delayMicroseconds(50);
}

void writeNibble(uint8_t value) {
  expanderWrite(value);
  pulseEnable(value);
}

void sendByte(uint8_t value, uint8_t mode) {
  writeNibble((value & 0xF0) | mode);
  writeNibble(((value << 4) & 0xF0) | mode);
}

void command(uint8_t value) { sendByte(value, 0); }

void writeText(const char *text) {
  while (*text) {
    sendByte(static_cast<uint8_t>(*text++), LCD_RS);
  }
}

void setCursor(uint8_t column, uint8_t row) {
  static const uint8_t rowOffsets[] = {0x00, 0x40};
  command(0x80 | (rowOffsets[row] + column));
}

void writeLine(uint8_t row, const char *text) {
  char padded[LCD_COLUMNS + 1];
  size_t i = 0;
  while (i < LCD_COLUMNS && text[i] != '\0') {
    padded[i] = text[i];
    ++i;
  }
  while (i < LCD_COLUMNS) {
    padded[i++] = ' ';
  }
  padded[LCD_COLUMNS] = '\0';

  setCursor(0, row);
  writeText(padded);
}

void initializeLcd() {
  delay(50);
  writeNibble(0x30);
  delay(5);
  writeNibble(0x30);
  delayMicroseconds(150);
  writeNibble(0x30);
  writeNibble(0x20);
  command(0x28); // 4-bit mode, 2 lines, 5x8 font
  command(0x0C); // Display on, cursor off
  command(0x06); // Increment cursor
  command(0x01); // Clear display
  delay(2);
}
} // namespace

void setupDisplay() {
  Serial.printf("Initializing 16x2 LCD on I2C bus 1 (SDA GPIO%d, SCL GPIO%d)... ",
                LCD_I2C_SDA_PIN, LCD_I2C_SCL_PIN);
  lcdWire.begin(LCD_I2C_SDA_PIN, LCD_I2C_SCL_PIN);
  lcdWire.setClock(100000);
  bool found = false;
  for (uint8_t address = 0x20; address <= 0x27 && !found; ++address) {
    lcdWire.beginTransmission(address);
    if (lcdWire.endTransmission() == 0) {
      lcdAddress = address;
      found = true;
    }
  }
  for (uint8_t address = 0x38; address <= 0x3F && !found; ++address) {
    lcdWire.beginTransmission(address);
    if (lcdWire.endTransmission() == 0) {
      lcdAddress = address;
      found = true;
    }
  }
  if (!found) {
    Serial.println("FAIL (no I2C expander ACK; check LCD power, SDA/SCL, and wiring)");
    return;
  }
  Serial.printf("I2C expander found at 0x%02X. ", lcdAddress);
  lcdReady = true;
  initializeLcd();
  writeLine(0, "Weather Station");
  writeLine(1, "Booting up...");
  Serial.println("OK");
}

void updateDisplay(float temp, float hum, float pres, uint16_t voc,
                   float wSpeed, float wDir, bool rain, float bat) {
  if (!lcdReady) {
    return;
  }
  (void)pres;
  (void)wDir;
  (void)bat;

  static bool showWindPage = false;
  showWindPage = !showWindPage;

  char row0[LCD_COLUMNS + 1];
  char row1[LCD_COLUMNS + 1];
  if (!showWindPage) {
    snprintf(row0, sizeof(row0), "T:%4.1fC H:%2.0f%%", temp, hum);
    snprintf(row1, sizeof(row1), "Rain:%s", rain ? "YES" : "NO");
  } else {
    snprintf(row0, sizeof(row0), "Wind:%4.1f km/h", wSpeed);
    snprintf(row1, sizeof(row1), "%s", rain ? "Rain detected" : "Weather clear");
  }
  writeLine(0, row0);
  writeLine(1, row1);
}

void updateEnvDisplay(float temp, float hum, float pres, uint16_t voc,
                      float windSpeed, bool raining, float dailyRainMm,
                      float batteryVoltage) {
  if (!lcdReady) return;
  (void)voc;
  static uint8_t page = 0;
  static uint32_t lastPageChangeMs = 0;
  const uint32_t now = millis();
  if (now - lastPageChangeMs >= 3000UL) {
    page = (page + 1) % 4;
    lastPageChangeMs = now;
  }
  char row0[LCD_COLUMNS + 1];
  char row1[LCD_COLUMNS + 1];
  if (page == 0) {
    if (isfinite(temp) && isfinite(hum))
      snprintf(row0, sizeof(row0), "T:%4.1fC H:%2.0f%%", temp, hum);
    else
      snprintf(row0, sizeof(row0), "Temp/Humidity N/A");
    if (isfinite(pres)) snprintf(row1, sizeof(row1), "P:%6.1f hPa", pres);
    else snprintf(row1, sizeof(row1), "Pressure: N/A");
  } else if (page == 1) {
    if (isfinite(pres)) snprintf(row0, sizeof(row0), "P:%6.1f hPa", pres);
    else snprintf(row0, sizeof(row0), "Pressure: N/A");
    snprintf(row1, sizeof(row1), "VOC index: %u", voc);
  } else if (page == 2) {
    if (isfinite(windSpeed)) snprintf(row0, sizeof(row0), "Wind:%5.1f km/h", windSpeed);
    else snprintf(row0, sizeof(row0), "Wind: N/A");
    snprintf(row1, sizeof(row1), "Rain: %s", raining ? "Detected" : "No rain");
  } else {
    if (isfinite(dailyRainMm)) snprintf(row0, sizeof(row0), "Day rain:%4.1fmm", dailyRainMm);
    else snprintf(row0, sizeof(row0), "Day rain: N/A");
    if (isfinite(batteryVoltage)) snprintf(row1, sizeof(row1), "Battery:%4.2f V", batteryVoltage);
    else snprintf(row1, sizeof(row1), "Battery: N/A");
  }
  writeLine(0, row0);
  writeLine(1, row1);
}
