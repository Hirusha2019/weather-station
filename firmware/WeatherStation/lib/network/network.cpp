#include "network.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <math.h>
#include <string.h>

#include "weather_station_config.h"
#include "wifi_secrets.h"

bool weatherUndergroundConfigured() {
  return strcmp(WU_STATION_ID, "YOUR_STATION_ID") != 0 &&
         strcmp(WU_STATION_KEY, "YOUR_STATION_KEY") != 0;
}

bool uploadToWeatherUnderground(float tempC, float humidity, float pressureHpa,
                                float windKmh, float windDirectionDeg,
                                float dailyRainMm, float uvIndex) {
  if (!weatherUndergroundConfigured()) {
    Serial.println("WU upload skipped: add station ID/key in wifi_secrets.h");
    return false;
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WU upload skipped: Wi-Fi is disconnected");
    return false;
  }
  if (!isfinite(tempC) || !isfinite(humidity) || !isfinite(pressureHpa)) {
    Serial.println("WU upload skipped: required environmental reading unavailable");
    return false;
  }

  const float tempF = tempC * 9.0f / 5.0f + 32.0f;
  const float windMph = windKmh * 0.621371f;
  const float rainIn = dailyRainMm * 0.0393701f;
  const float pressureInHg = pressureHpa * 0.02953f;
  String url = "http://weatherstation.wunderground.com/weatherstation/updateweatherstation.php?";
  url += "ID=" + String(WU_STATION_ID);
  url += "&PASSWORD=" + String(WU_STATION_KEY);
  url += "&dateutc=now&action=updateraw&realtime=1&rtfreq=60";
  url += "&tempf=" + String(tempF, 1);
  url += "&humidity=" + String(constrain(humidity, 0.0f, 100.0f), 0);
  url += "&baromin=" + String(pressureInHg, 2);
  url += "&windspeedmph=" + String(fmaxf(0.0f, windMph), 1);
  if (isfinite(windDirectionDeg)) {
    url += "&winddir=" + String(static_cast<int>(lroundf(windDirectionDeg)) % 360);
  }
  url += "&dailyrainin=" + String(fmaxf(0.0f, rainIn), 3);
  if (isfinite(uvIndex)) url += "&UV=" + String(fmaxf(0.0f, uvIndex), 1);

  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(url)) {
    Serial.println("WU upload failed: could not start HTTP request");
    return false;
  }
  const int code = http.GET();
  const String response = (code > 0) ? http.getString() : http.errorToString(code);
  http.end();
  const bool ok = (code == HTTP_CODE_OK) && response.indexOf("success") >= 0;
  Serial.printf("WU upload %s (HTTP %d): %s\n", ok ? "OK" : "failed",
                code, response.c_str());
  return ok;
}
