#include "firebase_sync.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <string.h>

#include "../../include/firebase_ca_roots.h"
#include "../../include/firebase_device_secrets.h"
#include "../../include/firebase_project_config.h"

namespace {
constexpr uint32_t PUBLISH_INTERVAL_MS = 5000;
constexpr uint32_t COMMAND_POLL_INTERVAL_MS = 3000;
constexpr uint32_t AUTH_REFRESH_MARGIN_MS = 120000;

String idToken;
uint32_t tokenExpiresAtMs = 0;
uint32_t lastPublishMs = 0;
uint32_t lastCommandPollMs = 0;
uint64_t handledServoRequestAt = 0;
uint64_t activeServoRequestAt = 0;
String activeServoRequestedBy;
bool credentialsReportedMissing = false;
bool deviceUidMismatch = false;

bool credentialsConfigured() {
  const String email = FIREBASE_DEVICE_EMAIL;
  const String password = FIREBASE_DEVICE_PASSWORD;
  return email.length() > 5 && email.indexOf('@') > 0 &&
         password.length() >= 6 &&
         email != "SET_DEVICE_ACCOUNT_EMAIL" &&
         password != "SET_DEVICE_ACCOUNT_PASSWORD";
}

bool request(const String &url, const char *method, const String &body,
             String &response) {
  if (time(nullptr) < 1700000000) {
    struct tm timeInfo;
    getLocalTime(&timeInfo, 3000);
    if (time(nullptr) < 1700000000) {
      Serial.println("Firebase HTTPS waiting for network time synchronization.");
      return false;
    }
  }
  WiFiClientSecure tls;
  tls.setCACert(FIREBASE_CA_ROOTS);
  HTTPClient http;
  http.setConnectTimeout(7000);
  http.setTimeout(7000);
  if (!http.begin(tls, url)) return false;
  http.addHeader("Content-Type", "application/json");
  const int status = http.sendRequest(method, body);
  if (status > 0) response = http.getString();
  http.end();
  return status >= 200 && status < 300;
}

bool authenticate() {
  if (!credentialsConfigured()) {
    if (!credentialsReportedMissing) {
      Serial.println("Firebase disabled: set the device account credentials in the ignored firebase_device_secrets.h file.");
      credentialsReportedMissing = true;
    }
    return false;
  }

  JsonDocument payload;
  payload["email"] = FIREBASE_DEVICE_EMAIL;
  payload["password"] = FIREBASE_DEVICE_PASSWORD;
  payload["returnSecureToken"] = true;
  String body;
  serializeJson(payload, body);

  String response;
  const String url = String("https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=") + FIREBASE_WEB_API_KEY;
  if (!request(url, "POST", body, response)) {
    Serial.println("Firebase authentication failed; will retry.");
    return false;
  }

  JsonDocument result;
  if (deserializeJson(result, response) ||
      !result["idToken"].is<const char *>() ||
      !result["localId"].is<const char *>()) {
    Serial.println("Firebase authentication response was invalid.");
    return false;
  }
  const String uid = result["localId"].as<String>();
  if (uid != FIREBASE_EXPECTED_DEVICE_UID) {
    deviceUidMismatch = true;
    Serial.printf("Firebase device account UID mismatch. Authenticated UID: %s; configured device UID: %s. Writes stopped until firmware credentials/config are corrected.\n",
                  uid.c_str(), FIREBASE_EXPECTED_DEVICE_UID);
    idToken = "";
    return false;
  }

  idToken = result["idToken"].as<String>();
  uint32_t expiresInSeconds = result["expiresIn"].as<uint32_t>();
  if (expiresInSeconds == 0) expiresInSeconds = 3600;
  tokenExpiresAtMs = millis() + expiresInSeconds * 1000UL;
  Serial.println("Firebase device account authenticated.");
  return true;
}

bool ensureToken() {
  if (deviceUidMismatch) return false;
  if (idToken.length() > 0 &&
      static_cast<int32_t>(tokenExpiresAtMs - millis()) >
          static_cast<int32_t>(AUTH_REFRESH_MARGIN_MS)) return true;
  idToken = "";
  return authenticate();
}

bool databaseRequest(const char *method, const char *path, const String &body,
                     String &response) {
  if (!ensureToken()) return false;
  const String url = String(FIREBASE_DATABASE_URL) + path + ".json?auth=" + idToken;
  if (request(url, method, body, response)) return true;
  // Re-authenticate once after an expired or revoked ID token.
  idToken = "";
  if (!authenticate()) return false;
  const String retryUrl = String(FIREBASE_DATABASE_URL) + path + ".json?auth=" + idToken;
  return request(retryUrl, method, body, response);
}

String servoStatusBody(const String &status) {
  JsonDocument body;
  body["requestedAt"] = activeServoRequestAt;
  body["requestedBy"] = activeServoRequestedBy;
  body["status"] = status;
  body["statusUpdatedAt"] = static_cast<uint64_t>(time(nullptr)) * 1000ULL;
  String json;
  serializeJson(body, json);
  return json;
}
} // namespace

void firebaseSyncBegin() {
  lastPublishMs = millis() - PUBLISH_INTERVAL_MS;
  lastCommandPollMs = millis() - COMMAND_POLL_INTERVAL_MS;
  Serial.println("Firebase bridge initialized (verified HTTPS; 5-second sample updates).");
}

void firebaseSyncPublish(const String &publicJson, const String &developerJson) {
  if (deviceUidMismatch) return;
  if (WiFi.status() != WL_CONNECTED || millis() - lastPublishMs < PUBLISH_INTERVAL_MS) return;
  lastPublishMs = millis();

  String response;
  if (!databaseRequest("PUT", "/station/public", publicJson, response)) {
    Serial.println("Firebase public sample write failed; will retry.");
    return;
  }
  if (!databaseRequest("PUT", "/station/developer", developerJson, response)) {
    Serial.println("Firebase developer sample write failed; will retry.");
    return;
  }
  Serial.println("Firebase sample updated.");
}

bool firebaseSyncTakeServoTest() {
  if (WiFi.status() != WL_CONNECTED ||
      millis() - lastCommandPollMs < COMMAND_POLL_INTERVAL_MS) return false;
  lastCommandPollMs = millis();

  String response;
  if (!databaseRequest("GET", "/station/commands/servoTest", "", response) ||
      response == "null") return false;

  JsonDocument command;
  if (deserializeJson(command, response)) return false;
  const char *status = command["status"] | "";
  const uint64_t requestedAt = command["requestedAt"].as<uint64_t>();
  if (strcmp(status, "pending") != 0 || requestedAt == 0 ||
      requestedAt == handledServoRequestAt) return false;

  activeServoRequestAt = requestedAt;
  activeServoRequestedBy = command["requestedBy"] | "";
  handledServoRequestAt = requestedAt;
  response = "";
  databaseRequest("PUT", "/station/commands/servoTest",
                  servoStatusBody("running"), response);
  Serial.println("Firebase servo test command received.");
  return true;
}

void firebaseSyncCompleteServoTest() {
  if (activeServoRequestAt == 0) return;
  String response;
  if (databaseRequest("PUT", "/station/commands/servoTest",
                      servoStatusBody("completed"), response)) {
    Serial.println("Firebase servo test command completed.");
  } else {
    Serial.println("Firebase could not acknowledge servo test completion.");
  }
  activeServoRequestAt = 0;
  activeServoRequestedBy = "";
}
