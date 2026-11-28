#ifndef NETWORK_H
#define NETWORK_H

#include <Arduino.h>

bool weatherUndergroundConfigured();
bool uploadToWeatherUnderground(float tempC, float humidity, float pressureHpa,
                                float windKmh, float windDirectionDeg,
                                float dailyRainMm, float uvIndex);

#endif
