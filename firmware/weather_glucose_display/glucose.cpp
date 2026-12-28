#include "display_log.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <mbedtls/sha256.h>
#include <math.h>
#include <string.h>
#include "display_defaults.h"
#include "display_core.h"
#include "glucose.h"
#include "history.h"
#include "display_config.h"

static GlucoseData glucose;
static portMUX_TYPE glucoseMux = portMUX_INITIALIZER_UNLOCKED;
static portMUX_TYPE pollTimingMux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t lastGlucosePoll = 0, glucosePollDelay = 0;
static bool glucosePollScheduled = false;
static String libreToken, libreAccountId, librePatientId;
static String libreBaseUrl = LIBRELINKUP_BASE_URL_DEFAULT;
static time_t libreTokenExpiry = 0;
static bool libreRateLimited = false;

GlucoseData getGlucoseSnapshot() {
  portENTER_CRITICAL(&glucoseMux);
  GlucoseData result = glucose;
  portEXIT_CRITICAL(&glucoseMux);
  return result;
}

bool glucoseIsFresh(const GlucoseData& reading, time_t now) {
  return reading.valid && now > 1700000000 && reading.timestamp > 0 &&
         reading.timestamp <= now &&
         (uint64_t)(now - reading.timestamp) * 1000ULL <= LIBRELINKUP_STALE_MS;
}

bool glucoseIsReady() {
  GlucoseData reading = getGlucoseSnapshot();
  return glucoseIsFresh(reading, time(nullptr));
}

bool glucoseCountdown(uint32_t& seconds) {
  uint32_t since, delayMs;
  bool scheduled;
  portENTER_CRITICAL(&pollTimingMux);
  since = lastGlucosePoll;
  delayMs = glucosePollDelay;
  scheduled = glucosePollScheduled;
  portEXIT_CRITICAL(&pollTimingMux);
  if (!scheduled) return false;
  uint32_t elapsed = uint32_t(millis() - since);
  seconds = elapsed >= delayMs ? 0 : (delayMs - elapsed + 999) / 1000;
  return true;
}

static String sha256Hex(const String& value) {
  uint8_t digest[32];
  mbedtls_sha256((const unsigned char*)value.c_str(), value.length(), digest, 0);
  char hex[65];
  for (int i = 0; i < 32; ++i) sprintf(hex + i * 2, "%02x", digest[i]);
  hex[64] = '\0';
  return String(hex);
}

static bool libreRequest(const String& method, const String& path, const String& body,
                  String& response, int& status) {
  WiFiClientSecure client;
  // Matches the existing weather client TLS behavior; certificate pinning can
  // be added alongside the weather service's TLS validation work.
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(LIBRELINKUP_TIMEOUT);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  const String url = libreBaseUrl + path;
  if (!http.begin(client, url)) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Accept", "application/json, text/plain, */*");
  http.addHeader("Accept-Encoding", "identity");
  http.addHeader("Product", "llu.android");
  http.addHeader("Version", "4.16.0");
  http.addHeader("User-Agent", "okhttp/4.10.0");
  if (libreToken.length()) {
    http.addHeader("Authorization", "Bearer " + libreToken);
    http.addHeader("Account-Id", libreAccountId);
  }
  status = method == "POST" ? http.POST(body) : http.GET();
  response = status > 0 ? http.getString() : String();
  http.end();
  if (status == HTTP_CODE_UNAUTHORIZED && libreToken.length()) {
    libreToken = "";
    librePatientId = "";
    libreTokenExpiry = 0;
  }
  if (status == 429 || status == 430) libreRateLimited = true;
  return status > 0;
}

static bool authenticateLibre() {
  const DisplayConfig config = getDisplayConfig();
  if (!config.libreEmail.length() || !config.librePassword.length()) {
    DISPLAY_LOG_WARN("glucose", "configuration_missing");
    return false;
  }
  JsonDocument request;
  request["email"] = config.libreEmail;
  request["password"] = config.librePassword;
  String body;
  serializeJson(request, body);
  String payload;
  int status = -1;
  if (!libreRequest("POST", "/llu/auth/login", body, payload, status) || status != 200) {
    DISPLAY_LOG_WARN("glucose", "login_failed", logField("status", status));
    return false;
  }
  JsonDocument doc;
  DeserializationError jsonError = deserializeJson(doc, payload);
  if (jsonError || doc["status"].as<int>() != 0) {
    DISPLAY_LOG_WARN("glucose", "login_response_invalid");
    return false;
  }
  JsonObject data = doc["data"].as<JsonObject>();
  if (data["redirect"].as<bool>()) {
    const String region = data["region"].as<String>();
    bool validRegion = region.length() > 0;
    for (size_t i = 0; i < region.length(); ++i) {
      const char c = region[i];
      const bool alphaNumeric = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                (c >= '0' && c <= '9');
      if (!alphaNumeric && c != '-') validRegion = false;
    }
    if (!validRegion) {
      DISPLAY_LOG_WARN("glucose", "region_invalid");
      return false;
    }
    libreBaseUrl = "https://api-" + region + ".libreview.io";
    DISPLAY_LOG_DEBUG("glucose", "region_redirect");
    status = -1;
    if (!libreRequest("POST", "/llu/auth/login", body, payload, status) || status != 200 ||
        deserializeJson(doc, payload) || doc["status"].as<int>() != 0) {
      DISPLAY_LOG_WARN("glucose", "regional_login_failed", logField("status", status));
      return false;
    }
  }
  libreToken = doc["data"]["authTicket"]["token"].as<String>();
  const String userId = doc["data"]["user"]["id"].as<String>();
  if (!libreToken.length() || !userId.length()) return false;
  libreAccountId = sha256Hex(userId);
  const time_t now = time(nullptr);
  const long duration = doc["data"]["authTicket"]["duration"] | 3600;
  libreTokenExpiry = now > 0 ? now + duration - 300 : 0;
  DISPLAY_LOG_INFO("glucose", "authenticated");
  return true;
}

static bool findLibrePatient() {
  String payload;
  int status;
  status = -1;
  DISPLAY_LOG_DEBUG("glucose", "connection_lookup");
  if (!libreRequest("GET", "/llu/connections", "", payload, status) || status != 200) {
    DISPLAY_LOG_WARN("glucose", "connection_lookup_failed", logField("status", status));
    return false;
  }
  JsonDocument doc;
  DeserializationError jsonError = deserializeJson(doc, payload);
  if (jsonError || doc["status"].as<int>() != 0) {
    DISPLAY_LOG_WARN("glucose", "connections_invalid",
                logField("reason", jsonError ? jsonError.c_str() : "api_status"));
    return false;
  }
  JsonArray connections = doc["data"].as<JsonArray>();
  if (connections.isNull() || connections.size() == 0) return false;
  librePatientId = connections[0]["patientId"].as<String>();
  if (librePatientId.length()) DISPLAY_LOG_DEBUG("glucose", "connection_found");
  else DISPLAY_LOG_WARN("glucose", "connection_id_missing");
  return librePatientId.length() > 0;
}

static bool parseGlucoseMeasurement(JsonObject measurement, GlucoseData& latest) {
  if (measurement.isNull() || measurement["Value"].isNull()) {
    DISPLAY_LOG_DEBUG("glucose", "measurement_missing");
    return false;
  }
  float mmolL = 0.0f;
  if (!measurement["ValueInMgPerDl"].isNull() &&
      measurement["ValueInMgPerDl"].as<float>() > 0.0f) {
    mmolL = measurement["ValueInMgPerDl"].as<float>() / 18.0f;
  } else if (measurement["GlucoseUnits"].isNull() ||
             !measurement["GlucoseUnits"].is<int>()) {
    DISPLAY_LOG_DEBUG("glucose", "unit_missing");
    return false;
  } else if (measurement["GlucoseUnits"].as<int>() == 0) {
    // LibreLinkUp Value is already in mmol/L for GlucoseUnits == 0.
    mmolL = measurement["Value"].as<float>();
  } else if (measurement["GlucoseUnits"].as<int>() == 1) {
    mmolL = measurement["Value"].as<float>() / 18.0f;
  } else {
    DISPLAY_LOG_DEBUG("glucose", "unit_unknown", logField("unit", measurement["GlucoseUnits"].as<int>()));
    return false;
  }
  const char* timestampText = measurement["FactoryTimestamp"] | "";
  const time_t timestamp = parseLibreTimestamp(timestampText);
  // History stores tenths in a signed 16-bit integer.
  if (!isfinite(mmolL) || mmolL <= 0 || mmolL > 3276.7f || timestamp <= 0) {
    DISPLAY_LOG_DEBUG("glucose", "measurement_invalid", logField("timestamp_valid", timestamp > 0));
    return false;
  }
  latest.mmolL = mmolL;
  latest.trend = measurement["TrendArrow"] | 0;
  latest.timestamp = timestamp;
  latest.valid = true;
  return true;
}

static bool fetchLibreGlucose() {
  String payload;
  int status = -1;
  const String path = "/llu/connections/" + librePatientId + "/graph";
  DISPLAY_LOG_DEBUG("glucose", "request_started");
  if (!libreRequest("GET", path, "", payload, status) || status != 200) {
    DISPLAY_LOG_WARN("glucose", "request_failed", logField("status", status));
    return false;
  }
  JsonDocument doc;
  DeserializationError jsonError = deserializeJson(doc, payload);
  if (jsonError || doc["status"].as<int>() != 0) {
    DISPLAY_LOG_WARN("glucose", "graph_invalid",
                logField("reason", jsonError ? jsonError.c_str() : "api_status"));
    return false;
  }
  JsonObject measurement = doc["data"]["connection"]["glucoseMeasurement"];
  GlucoseData latest;
  if (!parseGlucoseMeasurement(measurement, latest)) return false;
  const time_t now = time(nullptr);
  portENTER_CRITICAL(&glucoseMux);
  const bool accepted = acceptsCurrentTimestamp(latest.timestamp, glucose.timestamp, now);
  if (accepted) glucose = latest;
  portEXIT_CRITICAL(&glucoseMux);
  if (!accepted) {
    DISPLAY_LOG_WARN("glucose", "timestamp_rejected", logField("clock_ready", now > 1700000000));
    return false;
  }
  // Recover available graph points after an outage, then write at most once.
  JsonArray graph = doc["data"]["graphData"].as<JsonArray>();
  for (JsonObject item : graph) {
    GlucoseData historical;
    if (parseGlucoseMeasurement(item, historical) &&
        historical.timestamp <= latest.timestamp &&
        latest.timestamp - historical.timestamp <= 8 * 3600) {
      addHistory(historical, true);
    }
  }
  addHistory(latest, true);
  addHistory(latest, false, true);
  DISPLAY_LOG_INFO("glucose", "updated", logField("trend", latest.trend));
  return true;
}

void glucoseTask(void* parameter) {
  libreBaseUrl = getDisplayConfig().libreBaseUrl;
  uint32_t lastAttempt = 0, waitMs = 0;
  bool attempted = false;
  DISPLAY_LOG_INFO("glucose", "task_started");
  for (;;) {
    if (WiFi.status() == WL_CONNECTED &&
        (!attempted || intervalElapsed(millis(), lastAttempt, waitMs))) {
      const time_t now = time(nullptr);
      if (!libreToken.length() || (libreTokenExpiry && now > 0 && now >= libreTokenExpiry)) {
        libreToken = ""; librePatientId = "";
        DISPLAY_LOG_DEBUG("glucose", "login_started");
        authenticateLibre();
        DISPLAY_LOG_DEBUG("glucose", "login_finished", logField("authenticated", libreToken.length() > 0));
      }
      if (libreToken.length()) {
        if (!librePatientId.length()) {
          DISPLAY_LOG_DEBUG("glucose", "connection_lookup_started");
          if (!findLibrePatient()) librePatientId = "";
        }
      }
      bool success = false;
      if (librePatientId.length()) success = fetchLibreGlucose();
      const unsigned long retryDelay = success ? LIBRELINKUP_INTERVAL :
        (libreRateLimited ? LIBRELINKUP_RATE_LIMIT_RETRY : LIBRELINKUP_RETRY);
      if (libreRateLimited) {
        DISPLAY_LOG_WARN("glucose", "rate_limited", logField("retry_ms", retryDelay));
        libreRateLimited = false;
      }
      lastAttempt = millis();
      waitMs = retryDelay;
      attempted = true;
      portENTER_CRITICAL(&pollTimingMux);
      lastGlucosePoll = lastAttempt;
      glucosePollDelay = waitMs;
      glucosePollScheduled = true;
      portEXIT_CRITICAL(&pollTimingMux);
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}
