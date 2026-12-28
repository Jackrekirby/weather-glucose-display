#include "display_log.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include "display_defaults.h"
#include "display_config.h"
#include "weather.h"
#include "weather_conditions.h"
#include "weather_window.h"

volatile bool internetReady = false;
volatile bool weatherReady = false;
static WeatherData weather;
static portMUX_TYPE weatherMux = portMUX_INITIALIZER_UNLOCKED;

WeatherData getWeatherSnapshot() {
  portENTER_CRITICAL(&weatherMux);
  WeatherData result = weather;
  portEXIT_CRITICAL(&weatherMux);
  return result;
}

static String encodeTimezone(const String& timezone) {
  String encoded;
  encoded.reserve(timezone.length() + 8);
  for (size_t i = 0; i < timezone.length(); ++i) {
    if (timezone[i] == '/') encoded += "%2F";
    else if (timezone[i] == '+') encoded += "%2B";
    else encoded += timezone[i];
  }
  return encoded;
}

static String getWeatherURL(const DisplayConfig& config) {
  return String("https://api.open-meteo.com/v1/forecast?latitude=") +
         String(config.weatherLatitude, 4) +
         "&longitude=" + String(config.weatherLongitude, 4) +
         "&current=apparent_temperature%2Cweather_code%2Cwind_speed_10m" +
         "&hourly=apparent_temperature%2Cprecipitation_probability%2Cwind_speed_10m" +
         "&wind_speed_unit=mph" +
         "&forecast_hours=13" +
         "&timezone=" + encodeTimezone(config.weatherTimezone);
}

const char* getWeatherDescription(int code) {
  return weatherDescriptionForCode(code);
}

static bool fetchWeather() {
  const DisplayConfig config = getDisplayConfig();
  if (!config.hasWeatherLocation || !config.weatherTimezone.length()) {
    static bool missingLocationLogged = false;
    if (!missingLocationLogged) {
      DISPLAY_LOG_WARN("weather", "location_not_configured");
      missingLocationLogged = true;
    }
    return false;
  }
  DISPLAY_LOG_DEBUG("weather", "request_started", logField("provider", "open_meteo"));

  WiFiClientSecure client;

  // TESTING NOTE: setInsecure() skips TLS certificate validation.
  // Replace this with certificate validation before production use.
  client.setInsecure();

  HTTPClient http;
  http.setTimeout(WEATHER_TIMEOUT);

  const String url = getWeatherURL(config);

  if (!http.begin(client, url)) {
    DISPLAY_LOG_ERROR("weather", "request_init_failed");
    return false;
  }

  const int httpCode = http.GET();
  DISPLAY_LOG_DEBUG("weather", "http_response", logField("status", httpCode));

  if (httpCode != HTTP_CODE_OK) {
    DISPLAY_LOG_WARN("weather", "request_failed", logField("status", httpCode),
                logField("reason", http.errorToString(httpCode)));
    http.end();
    return false;
  }

  const String payload = http.getString();
  DISPLAY_LOG_DEBUG("weather", "response_received", logField("bytes", (unsigned int)payload.length()));

  JsonDocument doc;
  const DeserializationError jsonError = deserializeJson(doc, payload);

  if (jsonError) {
    DISPLAY_LOG_WARN("weather", "json_invalid", logField("reason", jsonError.c_str()));
    http.end();
    return false;
  }

  JsonVariantConst current = doc["current"];
  if (current.isNull()) {
    DISPLAY_LOG_WARN("weather", "current_missing");
    http.end();
    return false;
  }

  JsonVariantConst temperatureValue = current["apparent_temperature"];
  JsonVariantConst codeValue = current["weather_code"];

  if (!temperatureValue.is<float>() || !codeValue.is<int>()) {
    DISPLAY_LOG_WARN("weather", "current_fields_invalid");
    http.end();
    return false;
  }

  WeatherData newWeather;
  newWeather.temperature = temperatureValue.as<float>();
  newWeather.code = codeValue.as<int>();
  newWeather.min12 = newWeather.max12 = newWeather.temperature;
  JsonArray hourlyTemps = doc["hourly"]["apparent_temperature"].as<JsonArray>();
  JsonArray hourlyRain = doc["hourly"]["precipitation_probability"].as<JsonArray>();
  JsonArray hourlyWind = doc["hourly"]["wind_speed_10m"].as<JsonArray>();
  JsonArray hourlyTimes = doc["hourly"]["time"].as<JsonArray>();
  const char* currentTime = current["time"].as<const char*>();
  JsonVariantConst currentWind = current["wind_speed_10m"];
  if (currentWind.is<float>()) {
    const float wind = currentWind.as<float>();
    if (isfinite(wind) && wind >= 0) {
      newWeather.windNow = wind;
      newWeather.windNowAvailable = true;
    }
  }
  // The next hourly timestamp describes the hour containing the current time.
  const size_t nextHour = nextForecastHour(hourlyTimes.size(), currentTime,
      [&](size_t i) { return hourlyTimes[i].as<const char*>(); });
  if (nextHour < hourlyRain.size() && hourlyRain[nextHour].is<float>()) {
    const float rain = hourlyRain[nextHour].as<float>();
    if (isfinite(rain) && rain >= 0 && rain <= 100) {
      newWeather.rainNow = rain;
      newWeather.rainNowAvailable = true;
    }
  }
  const size_t windEnd = forecastWindowEnd(nextHour, hourlyWind.size());
  for (size_t i = nextHour; i < windEnd; ++i) {
    if (!hourlyWind[i].is<float>()) continue;
    const float wind = hourlyWind[i].as<float>();
    if (!isfinite(wind) || wind < 0) continue;
    if (!newWeather.windRangeAvailable || wind < newWeather.windMin12) newWeather.windMin12 = wind;
    if (!newWeather.windRangeAvailable || wind > newWeather.windMax12) newWeather.windMax12 = wind;
    newWeather.windRangeAvailable = true;
  }
  // Include the current apparent temperature and the next 12 hourly values.
  const size_t tempEnd = forecastWindowEnd(nextHour, hourlyTemps.size());
  for (size_t i = nextHour; i < tempEnd; ++i) {
    if (hourlyTemps[i].is<float>()) {
      const float t = hourlyTemps[i].as<float>();
      if (isfinite(t) && t < newWeather.min12) newWeather.min12 = t;
      if (isfinite(t) && t > newWeather.max12) newWeather.max12 = t;
    }
  }
  float rainMin = 100.0f, rainMax = 0.0f;
  const size_t rainEnd = forecastWindowEnd(nextHour, hourlyRain.size());
  for (size_t i = nextHour; i < rainEnd; ++i) {
    if (!hourlyRain[i].is<float>()) continue;
    const float r = hourlyRain[i].as<float>();
    if (!isfinite(r) || r < 0 || r > 100) continue;
    if (r < rainMin) rainMin = r;
    if (r > rainMax) rainMax = r;
    newWeather.rainAvailable = true;
  }
  newWeather.rainMin12 = rainMin;
  newWeather.rainMax12 = rainMax;
  newWeather.valid = isfinite(newWeather.temperature) &&
                     newWeather.code >= 0 && newWeather.code <= 99;

  http.end();

  if (!newWeather.valid) {
    DISPLAY_LOG_WARN("weather", "values_invalid", logField("code", newWeather.code));
    return false;
  }

  newWeather.updatedAt = millis();
  portENTER_CRITICAL(&weatherMux);
  weather = newWeather;
  portEXIT_CRITICAL(&weatherMux);
  weatherReady = true;

  DISPLAY_LOG_INFO("weather", "updated", logField("code", newWeather.code),
              logField("condition", getWeatherDescription(newWeather.code)));
  return true;
}

#ifndef WIFI_RECONNECT_DELAY_MS
#define WIFI_RECONNECT_DELAY_MS 30000UL
#endif

void weatherTask(void* parameter) {
  bool wasConnected = false;
  unsigned long nextAttempt = 0;
  // WiFi.begin() is already in progress when this task starts. Give it,
  // and the core's automatic reconnect, time to finish before retrying.
  unsigned long lastConnectAttemptAt = millis();
  bool fetchImmediately = true;

  DISPLAY_LOG_INFO("weather", "task_started");

  for (;;) {
    // Stop presenting old forecasts as current after two refresh intervals.
    portENTER_CRITICAL(&weatherMux);
    if (weather.valid && millis() - weather.updatedAt > 2UL * WEATHER_INTERVAL) {
      weather.valid = false;
      weatherReady = false;
    }
    portEXIT_CRITICAL(&weatherMux);
    const bool connected = (WiFi.status() == WL_CONNECTED);
    internetReady = connected;

    if (connected && !wasConnected) {
      DISPLAY_LOG_INFO("wifi", "connected", logField("rssi_dbm", WiFi.RSSI()));
      fetchImmediately = true;
    } else if (!connected && wasConnected) {
      DISPLAY_LOG_WARN("wifi", "connection_lost");
      lastConnectAttemptAt = millis();
    }

    wasConnected = connected;

    if (connected) {
      if (fetchImmediately || (long)(millis() - nextAttempt) >= 0) {
        fetchImmediately = false;
        const bool success = fetchWeather();
        const unsigned long waitMs = success
          ? WEATHER_INTERVAL
          : WEATHER_RETRY_INTERVAL;
        nextAttempt = millis() + waitMs;

        DISPLAY_LOG_DEBUG("weather", "retry_scheduled", logField("delay_ms", waitMs),
                     logField("last_success", success));
      }
    } else {
      if (millis() - lastConnectAttemptAt >= WIFI_RECONNECT_DELAY_MS) {
        const int status = (int)WiFi.status();
        const bool started = WiFi.reconnect();
        lastConnectAttemptAt = millis();
        DISPLAY_LOG_WARN("wifi", "reconnect_requested", logField("status", status),
                    logField("started", started));
      }
    }

    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
