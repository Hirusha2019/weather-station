#include "station_io.h"

#include <Arduino.h>
#include <ESP32Servo.h>
#include <RTClib.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <time.h>

#include "weather_station_config.h"

namespace {
RTC_DS3231 rtc;
Servo drainServo;
bool rtcReady = false;
bool sdReady = false;
constexpr char LOG_PATH[] = "/weather_log.csv";
constexpr char CSV_HEADER[] =
    "timestamp_rtc,temp_C,humidity_pct,pressure_hPa,voc_index,light_adc,"
    "uv_index,battery_V,wind_kmh,wind_dir_deg,raining,rain_mass_g,"
    "tof_distance_mm,rain_level_mm,rain_mass_mm,rain_estimate_mm,daily_rain_mm";
}

void setupStationIo() {
  Serial.print("Initializing DS3231 at 0x68... ");
  if (!rtc.begin()) {
    Serial.println("NOT FOUND");
  } else {
    rtcReady = true;
    Serial.println("OK");
    if (rtc.lostPower()) {
      Serial.println("RTC lost power; setting initial time to firmware compile time.");
      rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    }
    Serial.print("RTC time: ");
    Serial.println(stationTimestamp());
  }

  Serial.print("Initializing MicroSD (CS GPIO ");
  Serial.print(SPI_CS_PIN);
  Serial.print(")... ");
  SPI.begin(SPI_SCK_PIN, SPI_MISO_PIN, SPI_MOSI_PIN, SPI_CS_PIN);
  sdReady = SD.begin(SPI_CS_PIN, SPI);
  if (!sdReady) {
    Serial.println("FAIL (check card, format, power, and SPI wiring)");
    return;
  }

  File file = SD.open(LOG_PATH, FILE_APPEND);
  if (!file) {
    sdReady = false;
    Serial.println("FAIL (could not open /weather_log.csv)");
    return;
  }
  if (file.size() == 0) {
    file.println(CSV_HEADER);
  }
  file.close();
  Serial.println("OK; CSV logging enabled");
}

bool rtcIsReady() { return rtcReady; }

String stationTimestamp() {
  if (!rtcReady) return String("RTC_UNAVAILABLE");
  return String(rtc.now().timestamp(DateTime::TIMESTAMP_FULL));
}

uint32_t stationDateKey() {
  if (!rtcReady) return 0;
  const DateTime now = rtc.now();
  return static_cast<uint32_t>(now.year()) * 10000UL +
         static_cast<uint32_t>(now.month()) * 100UL + now.day();
}

bool syncRtcFromNtp() {
  if (!rtcReady || WiFi.status() != WL_CONNECTED) return false;
  // RTC timestamps and CSV logs use Sri Lanka local time (UTC+05:30).
  configTime(5 * 3600 + 30 * 60, 0, "pool.ntp.org", "time.nist.gov");
  struct tm timeInfo;
  if (!getLocalTime(&timeInfo, 5000)) {
    Serial.println("NTP time sync failed; keeping DS3231 time.");
    return false;
  }
  rtc.adjust(DateTime(timeInfo.tm_year + 1900, timeInfo.tm_mon + 1,
                      timeInfo.tm_mday, timeInfo.tm_hour, timeInfo.tm_min,
                      timeInfo.tm_sec));
  Serial.print("DS3231 synchronized from NTP (Sri Lanka time, UTC+05:30): ");
  Serial.println(stationTimestamp());
  return true;
}

bool appendCsvRow(const String &row) {
  if (!sdReady) return false;
  File file = SD.open(LOG_PATH, FILE_APPEND);
  if (!file) {
    Serial.println("SD log write failed: unable to open CSV");
    sdReady = false;
    return false;
  }
  const size_t written = file.println(row);
  file.flush();
  file.close();
  if (written == 0) {
    Serial.println("SD log write failed");
    return false;
  }
  return true;
}

bool sdCardIsReady() { return sdReady; }

void testServoOnce() {
  Serial.println("Servo test: moving 0 -> 45 -> 90 -> 0 degrees.");
  Serial.println("Keep the drain mechanism clear; servo needs an external 5V rail.");
  drainServo.setPeriodHertz(50);
  drainServo.attach(SERVO_PIN, 500, 2400);
  if (!drainServo.attached()) {
    Serial.println("Servo attach failed.");
    return;
  }
  drainServo.write(0);
  delay(700);
  drainServo.write(45);
  delay(700);
  drainServo.write(90);
  delay(700);
  drainServo.write(0);
  delay(700);
  drainServo.detach();
  Serial.println("Servo test complete.");
}
