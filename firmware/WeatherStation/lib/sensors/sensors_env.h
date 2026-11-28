#ifndef SENSORS_ENV_H
#define SENSORS_ENV_H

#include <Arduino.h>

void setupEnvSensors();
void readEnvSensors(float &temp, float &humidity, float &pressure, uint16_t &voc_index, int &ldr_val, float &uv_index, float &bat_voltage);
bool envAhtReady();
bool envBmpReady();
bool envSgpReady();

#endif
