#ifndef SENSORS_WIND_H
#define SENSORS_WIND_H

#include <Arduino.h>

void setupWindSensors();
void readWindSensors(float &windSpeed, float &windDir);

#endif
