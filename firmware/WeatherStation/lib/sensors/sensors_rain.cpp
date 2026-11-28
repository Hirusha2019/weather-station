#include "sensors_rain.h"
#include "weather_station_config.h"
#include <Adafruit_VL53L0X.h>
#include <HX711.h>
#include <math.h>

Adafruit_VL53L0X lox = Adafruit_VL53L0X();
HX711 scale;
static bool vl53Ready = false;
static bool scaleReady = false;
static float emptyDistanceMm = NAN;

void setupRainSensors() {
  pinMode(RAIN_DROP_PIN, INPUT);
  
  Serial.print("Initializing VL53L0X (Laser Rain)... ");
  if (!lox.begin()) {
    Serial.println("FAIL");
  } else {
    Serial.println("OK");
    vl53Ready = true;
    float distanceTotal = 0.0f;
    uint8_t validSamples = 0;
    for (uint8_t i = 0; i < 4; ++i) {
      VL53L0X_RangingMeasurementData_t measure;
      lox.rangingTest(&measure, false);
      if (measure.RangeStatus != 4 && measure.RangeMilliMeter > 0) {
        distanceTotal += measure.RangeMilliMeter;
        ++validSamples;
      }
      delay(20);
    }
    if (validSamples > 0) {
      emptyDistanceMm = distanceTotal / validSamples;
      Serial.printf("ToF empty baseline: %.1f mm (start with collector empty)\n",
                    emptyDistanceMm);
    }
  }

  Serial.println("Initializing HX711 (Load Cell)...");
  scale.begin(HX711_DOUT_PIN, HX711_SCK_PIN);
  scale.set_scale(HX711_CALIBRATION_FACTOR); // Provisional; calibrate with known mass.
  if (scale.is_ready()) {
    scale.tare();
    Serial.println("HX711: OK (tared; calibration factor is provisional)");
    scaleReady = true;
  } else {
    Serial.println("HX711: NOT READY (check DT, SCK, power, and load cell wiring)");
  }
}

void readRainSensors(RainTestReadings &readings) {
  // LM393 DO is active LOW when raining
  readings.raining = !digitalRead(RAIN_DROP_PIN);
  readings.tofReady = vl53Ready && isfinite(emptyDistanceMm);
  readings.scaleReady = scaleReady && scale.is_ready();
  readings.massGrams = NAN;
  readings.distanceMm = -1;
  readings.levelRainMm = NAN;
  readings.massRainMm = NAN;
  readings.estimatedRainMm = NAN;
  
  if (readings.scaleReady) {
    readings.massGrams = scale.get_units();
    if (isfinite(readings.massGrams)) {
      readings.massRainMm = fmaxf(0.0f, readings.massGrams) *
          10000.0f / (PI * RAIN_FUNNEL_DIAMETER_MM * RAIN_FUNNEL_DIAMETER_MM);
    }
  }
  
  if (vl53Ready) {
    VL53L0X_RangingMeasurementData_t measure;
    lox.rangingTest(&measure, false);
    if (measure.RangeStatus != 4 && measure.RangeMilliMeter > 0) {
      readings.distanceMm = measure.RangeMilliMeter;
      if (readings.tofReady) {
        const float waterHeightMm = fmaxf(0.0f, emptyDistanceMm - readings.distanceMm);
        const float diameterRatio = RAIN_CYLINDER_INNER_DIAMETER_MM /
                                    RAIN_FUNNEL_DIAMETER_MM;
        readings.levelRainMm = waterHeightMm * diameterRatio * diameterRatio;
      }
    }
  }

  // Use ToF depth when it agrees reasonably with the load cell; otherwise use
  // the mass estimate as the project rain-gauge design specifies.
  if (isfinite(readings.levelRainMm) && isfinite(readings.massRainMm)) {
    readings.estimatedRainMm =
        fabsf(readings.levelRainMm - readings.massRainMm) <= 2.5f
            ? (readings.levelRainMm + readings.massRainMm) * 0.5f
            : readings.massRainMm;
  } else if (isfinite(readings.massRainMm)) {
    readings.estimatedRainMm = readings.massRainMm;
  } else if (isfinite(readings.levelRainMm)) {
    readings.estimatedRainMm = readings.levelRainMm;
  }
}
