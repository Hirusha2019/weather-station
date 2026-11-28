#include "sensors_env.h"
#include "weather_station_config.h"
#include <Wire.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_SGP41.h>
#include <VOCGasIndexAlgorithm.h>
#include <math.h>

Adafruit_AHTX0 aht;
Adafruit_BMP280 bmp;
Adafruit_SGP41 sgp;
VOCGasIndexAlgorithm vocAlgorithm;
bool sgpReady = false;
bool ahtReady = false;
bool bmpReady = false;
uint32_t sgpStartedMs = 0;

void setupEnvSensors() {
  Serial.print("Initializing AHT20... ");
  if (!aht.begin()) {
    Serial.println("FAIL");
  } else {
    Serial.println("OK");
    ahtReady = true;
  }

  Serial.print("Initializing BMP280... ");
  if (!bmp.begin(0x77)) { 
    Serial.println("FAIL at 0x77 (check BMP280 wiring/address)");
  } else {
    Serial.println("OK");
    bmpReady = true;
    bmp.setSampling(Adafruit_BMP280::MODE_NORMAL,
                    Adafruit_BMP280::SAMPLING_X2,
                    Adafruit_BMP280::SAMPLING_X16,
                    Adafruit_BMP280::FILTER_X16,
                    Adafruit_BMP280::STANDBY_MS_500);
  }
  
  Serial.print("Initializing SGP41 VOC Sensor... ");
  if (!sgp.begin()) {
    Serial.println("FAIL");
  } else {
    Serial.println("OK");
    sgpReady = true;
    sgpStartedMs = millis();
    Serial.println("SGP41: VOC index is conditioning for about 10 seconds; NOx index for about 60 seconds.");
  }
}

bool envAhtReady() { return ahtReady; }
bool envBmpReady() { return bmpReady; }
bool envSgpReady() { return sgpReady; }

void readEnvSensors(float &temp, float &humidity, float &pressure, uint16_t &voc_index, int &ldr_val, float &uv_index, float &bat_voltage) {
  temp = NAN;
  humidity = NAN;
  pressure = NAN;
  if (ahtReady) {
    sensors_event_t h_event, t_event;
    aht.getEvent(&h_event, &t_event);
    temp = t_event.temperature;
    humidity = h_event.relative_humidity;
  }

  if (bmpReady) {
    pressure = bmp.readPressure() / 100.0F; // hPa
  }
  
  // SGP41 returns raw gas ticks; Sensirion's algorithm converts them to an
  // adaptive VOC index. Feed it once per second, matching this task's cadence.
  uint16_t rawVoc = 0;
  uint16_t rawNox = 0;
  const float compensationHumidity = isfinite(humidity) ? humidity : 50.0F;
  const float compensationTemperature = isfinite(temp) ? temp : 25.0F;
  if (sgpReady && sgp.measureRawSignals(&rawVoc, &rawNox,
                                        compensationHumidity,
                                        compensationTemperature)) {
    if (millis() - sgpStartedMs < 10000UL) {
      voc_index = 0; // Algorithm startup period; zero is not a valid reading yet.
    } else {
      int32_t index = vocAlgorithm.process(rawVoc);
      voc_index = (index < 0) ? 0 : (uint16_t)index;
    }
  } else {
    voc_index = 0;
  }
  
  ldr_val = analogRead(LDR_PIN);
  
  // Average repeated ADC reads to reduce ESP32 ADC noise on the battery divider.
  uint32_t bat_mv_sum = 0;
  for (uint8_t sample = 0; sample < 16; ++sample) {
    bat_mv_sum += analogReadMilliVolts(BATTERY_PIN);
    delayMicroseconds(250);
  }
  const float bat_pin_voltage = (bat_mv_sum / 16.0f) / 1000.0f;
  bat_voltage = bat_pin_voltage * 2.0f; // Documented 100k/100k divider
  
  uint32_t uv_mv = analogReadMilliVolts(UV_PIN);
  float uv_voltage = uv_mv / 1000.0;
  uv_index = uv_voltage / 0.1; // GUVA-S12SD: ~0.1V per UV Index
}
