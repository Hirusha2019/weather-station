#ifndef DISPLAY_H
#define DISPLAY_H

#include <Arduino.h>

void setupDisplay();
void updateDisplay(float temp, float hum, float pres, uint16_t voc, float wSpeed, float wDir, bool rain, float bat);
void updateEnvDisplay(float temp, float hum, float pres, uint16_t voc,
                      float windSpeed, bool raining, float dailyRainMm,
                      float batteryVoltage);

#endif
