#ifndef SENSORS_RAIN_H
#define SENSORS_RAIN_H

#include <Arduino.h>
#include <math.h>

struct RainTestReadings {
  bool raining = false;
  float massGrams = NAN;
  int distanceMm = -1;
  float levelRainMm = NAN;
  float massRainMm = NAN;
  float estimatedRainMm = NAN;
  bool tofReady = false;
  bool scaleReady = false;
};

void setupRainSensors();
void readRainSensors(RainTestReadings &readings);

#endif
