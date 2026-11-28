#include "sensors_wind.h"
#include "weather_station_config.h"
#include <Wire.h>
#include <math.h>

volatile unsigned long anemometerPulses = 0;
unsigned long lastWindTime = 0;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;

void IRAM_ATTR anemometerISR() {
  static unsigned long last_interrupt_time = 0;
  unsigned long interrupt_time = millis();
  if (interrupt_time - last_interrupt_time > 15) { // 15ms hardware debounce
    portENTER_CRITICAL_ISR(&mux);
    anemometerPulses++;
    portEXIT_CRITICAL_ISR(&mux);
  }
  last_interrupt_time = interrupt_time;
}

void setupWindSensors() {
  pinMode(ANEMOMETER_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(ANEMOMETER_PIN), anemometerISR, FALLING);
  lastWindTime = millis();
  
  Wire.beginTransmission(MT6701_I2C_ADDRESS);
  const bool mt6701Found = Wire.endTransmission() == 0;
  Serial.printf("Wind subsystem initialized; MT6701 at 0x%02X: %s\n",
                MT6701_I2C_ADDRESS, mt6701Found ? "OK" : "NOT FOUND");
}

void readWindSensors(float &windSpeed, float &windDir) {
  // Safely grab the volatile pulse count
  portENTER_CRITICAL(&mux);
  unsigned long pulses = anemometerPulses;
  anemometerPulses = 0; 
  portEXIT_CRITICAL(&mux);
  
  unsigned long currentMillis = millis();
  unsigned long elapsedWindTime = currentMillis - lastWindTime;
  lastWindTime = currentMillis;
  
  if (elapsedWindTime > 0) {
    float wind_hz = (float)pulses / (elapsedWindTime / 1000.0);
    // Standard hobby anemometer calibration: 1 Hz = 2.4 km/h
    windSpeed = wind_hz * 2.4; 
  } else {
    windSpeed = 0;
  }
  
  Wire.beginTransmission(MT6701_I2C_ADDRESS);
  Wire.write(0x03); // MT6701 angle register, MSB first
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(static_cast<uint8_t>(MT6701_I2C_ADDRESS),
                       static_cast<uint8_t>(2)) != 2) {
    windDir = NAN;
    return;
  }

  const uint8_t msb = Wire.read();
  const uint8_t lsb = Wire.read();
  const uint16_t rawAngle = (static_cast<uint16_t>(msb) << 6) | (lsb >> 2);
  windDir = (rawAngle * 360.0f) / 16384.0f;
}
