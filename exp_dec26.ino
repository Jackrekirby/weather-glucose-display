#include "config.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <time.h>
#include <math.h>
#include <string.h>
#include <mbedtls/sha256.h>
#include <LittleFS.h>

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_NeoPixel.h>

// ==========================================
// HARDWARE OBJECTS
// ==========================================

Adafruit_NeoPixel led(
  LED_COUNT,
  LED_PIN,
  NEO_GRB + NEO_KHZ800
);

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  -1
);

// ==========================================
// GLOBAL STATE
// ==========================================

uint16_t currentHue = 0;
unsigned long lastLedUpdate = 0;
unsigned long lastDisplayUpdate = 0;
bool oledAvailable = false;
unsigned long startupStatusStartedAt = 0;
bool startupLedDebug = false;
unsigned long lastLedLogAt = 0;
enum DisplayPage { PAGE_TIME, PAGE_WEATHER, PAGE_GLUCOSE, PAGE_GLUCOSE_DETAIL };
DisplayPage displayPage = PAGE_TIME;
#ifndef OLED_DIM_CONTRAST
#define OLED_DIM_CONTRAST 1
#endif
#ifndef OLED_DIM_AFTER_MS
#define OLED_DIM_AFTER_MS 30000UL
#endif
unsigned long lastInteractionAt = 0;
bool screenDimmed = false;
unsigned long buttonChangedAt = 0;
int lastButtonRaw = HIGH, buttonStable = HIGH;
struct GlucoseData;

void updateButtonPage() {
  const unsigned long now = millis();
  const int raw = digitalRead(BUTTON_PIN);
  if (raw != lastButtonRaw) {
    lastButtonRaw = raw;
    buttonChangedAt = now;
  }
  if (!screenDimmed && now - lastInteractionAt >= OLED_DIM_AFTER_MS && oledAvailable) {
    display.ssd1306_command(SSD1306_SETCONTRAST);
    display.ssd1306_command(1);
    screenDimmed = true;
  }
  if (now - buttonChangedAt < BUTTON_DEBOUNCE_MS || raw == buttonStable) return;
  buttonStable = raw;
  Serial.printf("[BUTTON] GPIO %d: %s\n", BUTTON_PIN, raw == LOW ? "pressed" : "released");
  if (raw == LOW) {
    lastInteractionAt = now;
    if (screenDimmed) {
      if (oledAvailable) {
        display.ssd1306_command(SSD1306_SETCONTRAST);
        display.ssd1306_command(constrain(OLED_CONTRAST, 1, 255));
      }
      screenDimmed = false;
      return;
    }
    displayPage = static_cast<DisplayPage>((displayPage + 1) % 4);
    lastDisplayUpdate = now - DISPLAY_INTERVAL;
    Serial.printf("[DISPLAY] Button: page %d\n", (int)displayPage);
  }
}

// Startup readiness flags, updated by the background tasks.
volatile bool internetReady = false;
volatile bool timeReady = false;
volatile bool weatherReady = false;
volatile bool glucoseReady = false;

struct GlucoseData {
  float mmolL = 0.0f;
  int trend = 0;
  time_t timestamp = 0;
  bool valid = false;
};
bool glucoseIsFresh(const GlucoseData& reading, time_t now) {
  return reading.valid && now > 1700000000 && reading.timestamp > 0 &&
         reading.timestamp <= now &&
         (uint64_t)(now - reading.timestamp) * 1000ULL <= LIBRELINKUP_STALE_MS;
}
GlucoseData glucose;
portMUX_TYPE glucoseMux = portMUX_INITIALIZER_UNLOCKED;

struct HistoryPoint { int16_t tenths; uint32_t epoch; };
static const size_t HISTORY_CAPACITY = 500; // More than 8h at one new reading per minute
HistoryPoint glucoseHistory[HISTORY_CAPACITY];
// Separate buffers keep large copies off the FreeRTOS task stacks.
HistoryPoint historySnapshot[HISTORY_CAPACITY];
HistoryPoint displayHistory[HISTORY_CAPACITY];
size_t historyCount = 0, historyHead = 0;
bool historyStorageReady = false;
portMUX_TYPE historyMux = portMUX_INITIALIZER_UNLOCKED;

String libreToken;
String libreAccountId;
String librePatientId;
String libreBaseUrl = LIBRELINKUP_BASE_URL;
time_t libreTokenExpiry = 0;
volatile bool libreRateLimited = false;
volatile unsigned long libreNextReadingAt = 0;

struct WeatherData {
  float temperature = 0.0f;
  int code = -1;
  float min12 = 0.0f, max12 = 0.0f, rainMin12 = 0.0f, rainMax12 = 0.0f;
  bool valid = false;
  bool rainAvailable = false;
  unsigned long updatedAt = 0;
};

WeatherData weather;
portMUX_TYPE weatherMux = portMUX_INITIALIZER_UNLOCKED;

// ==========================================
// WEATHER API URL
// ==========================================

String getWeatherURL() {
  return String("https://api.open-meteo.com/v1/forecast?latitude=") +
         String(WEATHER_LATITUDE, 4) +
         "&longitude=" + String(WEATHER_LONGITUDE, 4) +
         "&current=apparent_temperature%2Cweather_code%2Cis_day" +
         "&hourly=apparent_temperature%2Cweather_code%2Cprecipitation_probability" +
         "&forecast_hours=13" +
         "&timezone=Europe%2FLondon";
}

void addHistory(const GlucoseData& point, bool defer = false, bool flushOnly = false) {
  if (!historyStorageReady || point.timestamp <= 0) return;
  // Persist the first point immediately, then batch five new points.
  static unsigned pendingPoints = 0;
  static bool savedThisBoot = false;
  size_t savedCount, savedHead;
  portENTER_CRITICAL(&historyMux);
  if (!flushOnly) {
    const uint32_t epoch = (uint32_t)point.timestamp;
    // Locate duplicates before changing the ring, including older arrivals.
    for (size_t i = 0; i < historyCount; ++i) {
      const size_t idx = (historyHead + HISTORY_CAPACITY - 1 - i) % HISTORY_CAPACITY;
      if (glucoseHistory[idx].epoch == epoch) {
        portEXIT_CRITICAL(&historyMux);
        return;
      }
      if (glucoseHistory[idx].epoch < epoch) break;
    }
    if (historyCount == HISTORY_CAPACITY) {
      const size_t oldest = historyHead;
      if (epoch <= glucoseHistory[oldest].epoch) {
        portEXIT_CRITICAL(&historyMux);
        return;
      }
      --historyCount; // Drop the oldest point to make room.
    }
    size_t position = historyHead;
    size_t shifted = 0;
    while (shifted < historyCount) {
      const size_t previous = (position + HISTORY_CAPACITY - 1) % HISTORY_CAPACITY;
      if (glucoseHistory[previous].epoch <= epoch) break;
      glucoseHistory[position] = glucoseHistory[previous];
      position = previous;
      ++shifted;
    }
    glucoseHistory[position] = {(int16_t)lroundf(point.mmolL * 10.0f), epoch};
    historyHead = (historyHead + 1) % HISTORY_CAPACITY;
    ++historyCount;
    ++pendingPoints;
  }
  if (defer || !pendingPoints || (savedThisBoot && pendingPoints < 5)) {
    portEXIT_CRITICAL(&historyMux);
    return;
  }
  savedCount = historyCount;
  savedHead = historyHead;
  memcpy(historySnapshot, glucoseHistory, sizeof(historySnapshot));
  portEXIT_CRITICAL(&historyMux);
  // Keep the previous complete file until the replacement is fully written.
  File f = LittleFS.open("/glucose.tmp", "w");
  if (!f) return;
  const bool written =
      f.write((const uint8_t*)&savedCount, sizeof(savedCount)) == sizeof(savedCount) &&
      f.write((const uint8_t*)&savedHead, sizeof(savedHead)) == sizeof(savedHead) &&
      f.write((const uint8_t*)historySnapshot, sizeof(historySnapshot)) == sizeof(historySnapshot);
  f.close();
  if (!written) {
    LittleFS.remove("/glucose.tmp");
    return;
  }
  if (LittleFS.exists("/glucose.bin")) {
    LittleFS.remove("/glucose.bak");
    if (!LittleFS.rename("/glucose.bin", "/glucose.bak")) return;
  }
  if (!LittleFS.rename("/glucose.tmp", "/glucose.bin")) {
    Serial.println(F("[HISTORY] Failed to replace history file"));
    return;
  }
  pendingPoints = 0;
  savedThisBoot = true;
}

void loadHistory() {
  historyStorageReady = LittleFS.begin(true);
  if (!historyStorageReady) return;
  // A restart between the two renames leaves the previous file in .bak.
  if (!LittleFS.exists("/glucose.bin") && LittleFS.exists("/glucose.bak"))
    LittleFS.rename("/glucose.bak", "/glucose.bin");
  File f = LittleFS.open("/glucose.bin", "r");
  if (!f) return;
  // Older firmware saved a 100-point ring. Read either size and reorder it
  // into the larger ring so existing history survives the upgrade.
  const size_t headerSize = sizeof(historyCount) + sizeof(historyHead);
  const size_t fileSize = f.size();
  const size_t savedCapacity = fileSize >= headerSize &&
      (fileSize - headerSize) % sizeof(HistoryPoint) == 0
      ? (fileSize - headerSize) / sizeof(HistoryPoint) : 0;
  if ((savedCapacity != 100 && savedCapacity != HISTORY_CAPACITY) ||
      f.read((uint8_t*)&historyCount, sizeof(historyCount)) != sizeof(historyCount) ||
      f.read((uint8_t*)&historyHead, sizeof(historyHead)) != sizeof(historyHead) ||
      historyCount > savedCapacity || historyHead >= savedCapacity ||
      f.read((uint8_t*)historySnapshot, savedCapacity * sizeof(HistoryPoint)) != savedCapacity * sizeof(HistoryPoint)) {
    historyCount = historyHead = 0;
  } else {
    const size_t oldest = (historyHead + savedCapacity - historyCount) % savedCapacity;
    for (size_t i = 0; i < historyCount; ++i)
      glucoseHistory[i] = historySnapshot[(oldest + i) % savedCapacity];
    // Older files may contain readings that arrived out of order.
    for (size_t i = 1; i < historyCount; ++i) {
      HistoryPoint point = glucoseHistory[i];
      size_t j = i;
      while (j && glucoseHistory[j - 1].epoch > point.epoch) {
        glucoseHistory[j] = glucoseHistory[j - 1];
        --j;
      }
      glucoseHistory[j] = point;
    }
    size_t unique = 0;
    for (size_t i = 0; i < historyCount; ++i) {
      if (!unique || glucoseHistory[i].epoch != glucoseHistory[unique - 1].epoch)
        glucoseHistory[unique++] = glucoseHistory[i];
    }
    historyCount = unique;
    historyHead = historyCount % HISTORY_CAPACITY;
  }
  f.close();
  const time_t now = time(nullptr);
  // setup() loads history before NTP is ready. Do not prune against epoch 0
  // (or an unset clock), which would make every saved point look too old.
  if (now > 1700000000) {
    const uint32_t cutoff = (uint32_t)now - 8 * 3600;
    while (historyCount) {
      const size_t oldest = (historyHead + HISTORY_CAPACITY - historyCount) % HISTORY_CAPACITY;
      if (glucoseHistory[oldest].epoch >= cutoff) break;
      --historyCount;
    }
  }
}

// ==========================================
// RAINBOW LED
// ==========================================

// Compensate for the observed channel order on this board.
uint32_t boardLedColor(uint8_t red, uint8_t green, uint8_t blue) {
  return led.Color(green, red, blue);
}

void updateLed() {
  const unsigned long now = millis();

  if (now - lastLedUpdate < LED_INTERVAL) {
    return;
  }

  lastLedUpdate = now;
  if (startupLedDebug) {
    unsigned long elapsed=now-startupStatusStartedAt;
    const char* name=elapsed < 1000 ? "off" : elapsed < 2000 ? "red" : elapsed < 4000 ? "green" : "blue";
    led.setBrightness(128);
    led.setPixelColor(0,boardLedColor(elapsed >= 1000 && elapsed < 2000 ? 255 : 0,
                                 elapsed >= 2000 && elapsed < 4000 ? 255 : 0,
                                 elapsed >= 4000 ? 255 : 0));
    led.show();
    if (now-lastLedLogAt >= 5000) {
      lastLedLogAt=now;
      Serial.printf("[LED] setup color=%s elapsed=%lu ms brightness=128\n",name,elapsed);
    }
    return;
  }
  if (displayPage == PAGE_GLUCOSE || displayPage == PAGE_GLUCOSE_DETAIL) {
    GlucoseData g;
    portENTER_CRITICAL(&glucoseMux); g=glucose; portEXIT_CRITICAL(&glucoseMux);
    g.valid = glucoseIsFresh(g, time(nullptr));
    if (!g.valid && (displayPage == PAGE_GLUCOSE || displayPage == PAGE_GLUCOSE_DETAIL)) {
      if (now-lastLedLogAt >= 5000) {
        lastLedLogAt=now;
        Serial.println(F("[LED] glucose unavailable color=off"));
      }
      led.clear(); led.show(); return;
    }
    if (g.valid) {
    uint8_t brightness=1, r=0, green=0, b=0;
    if (g.mmolL > 14) { r=255; brightness=128; }
    else if (g.mmolL < 4) { b=255; brightness=128; }
    else { green=255; }
    if (now-lastLedLogAt >= 5000) {
      lastLedLogAt=now;
      Serial.printf("[LED] page=%d glucose=%.1f color=%s RGB=(%u,%u,%u) brightness=%u\n",
                    (int)displayPage+1,g.mmolL,r ? "red" : b ? "blue" : "green",
                    r,green,b,brightness);
    }
    led.setBrightness(brightness);
    led.setPixelColor(0,boardLedColor(r,green,b));
    led.show(); return;
    }
  }
  led.setBrightness(LED_BRIGHTNESS);
  currentHue = ((uint32_t)(now % RAINBOW_PERIOD) * 65535UL) / RAINBOW_PERIOD;

  const uint32_t colour = led.gamma32(led.ColorHSV(currentHue));
  led.setPixelColor(0, boardLedColor((colour >> 16) & 255, (colour >> 8) & 255, colour & 255));
  led.show();
}

// ==========================================
// WEATHER DESCRIPTION
// ==========================================

const char* getWeatherDescription(int code) {
  if (code == 0) return "CLEAR";
  if (code == 1) return "MOSTLY CLEAR";
  if (code == 2) return "PART CLOUDY";
  if (code == 3) return "OVERCAST";
  if (code == 45 || code == 48) return "FOGGY";
  if (code >= 51 && code <= 57) return "DRIZZLE";
  if (code >= 61 && code <= 67) return "RAIN";
  if (code >= 71 && code <= 77) return "SNOW";
  if (code >= 80 && code <= 82) return "SHOWERS";
  if (code == 85 || code == 86) return "SNOW SHOWERS";
  if (code >= 95 && code <= 99) return "THUNDERSTORM";
  return "UNKNOWN";
}

void drawTrendArrow(int x, int y, int trend) {
  int bx=x+9, by=y+8, tx=x+9, ty=y;
  if (trend == 1) { ty=y+16; by=y+8; }
  else if (trend == 2) { bx=x+7; by=y+6; tx=x+16; ty=y+15; }
  else if (trend == 3) { bx=x+2; by=y+8; tx=x+16; ty=y+8; }
  else if (trend == 4) { bx=x+7; by=y+10; tx=x+16; ty=y+1; }
  else if (trend != 5) { display.drawCircle(x+9,y+8,5,SSD1306_WHITE); return; }
  display.drawLine(bx, by, tx, ty, SSD1306_WHITE);
  if (trend == 3) display.fillTriangle(tx,ty,tx-5,ty-4,tx-5,ty+4,SSD1306_WHITE);
  else if (trend == 2 || trend == 4) {
    const int sign = trend == 2 ? 1 : -1;
    display.fillTriangle(tx,ty,tx-6,ty,tx,ty-sign*6,SSD1306_WHITE);
  } else {
    const int sign = (trend == 1) ? 1 : -1;
    display.fillTriangle(tx,ty,tx-5,ty-sign*5,tx+5,ty-sign*5,SSD1306_WHITE);
  }
}

void drawTinyWeather(int code, int x, int y) {
  if (code == 0 || code == 1) {
    display.drawCircle(x+4,y+4,3,SSD1306_WHITE);
    display.drawLine(x+4,y,x+4,y+1,SSD1306_WHITE);
    display.drawLine(x+4,y+7,x+4,y+9,SSD1306_WHITE);
    display.drawLine(x,y+4,x+1,y+4,SSD1306_WHITE);
    display.drawLine(x+7,y+4,x+9,y+4,SSD1306_WHITE);
  } else {
    display.drawCircle(x+4,y+4,3,SSD1306_WHITE);
    display.drawCircle(x+7,y+5,3,SSD1306_WHITE);
    display.drawLine(x+2,y+7,x+8,y+7,SSD1306_WHITE);
    if ((code>=51&&code<=67)||(code>=80&&code<=82)) {
      display.drawLine(x+3,y+8,x+2,y+10,SSD1306_WHITE);
      display.drawLine(x+7,y+8,x+6,y+10,SSD1306_WHITE);
    }
  }
}

// ==========================================
// WEATHER FETCHING AND DIAGNOSTICS
// ==========================================

bool fetchWeather() {
  Serial.println();
  Serial.println(F("[WEATHER] Starting Open-Meteo request"));

  WiFiClientSecure client;

  // TESTING NOTE: setInsecure() skips TLS certificate validation.
  // Replace this with certificate validation before production use.
  client.setInsecure();

  HTTPClient http;
  http.setTimeout(WEATHER_TIMEOUT);

  const String url = getWeatherURL();
  Serial.printf("[WEATHER] URL: %s\n", url.c_str());

  if (!http.begin(client, url)) {
    Serial.println(F("[WEATHER] ERROR: http.begin() failed"));
    return false;
  }

  const int httpCode = http.GET();
  Serial.printf("[WEATHER] HTTP status: %d\n", httpCode);

  if (httpCode != HTTP_CODE_OK) {
    if (httpCode > 0) {
      const String errorBody = http.getString();
      Serial.printf("[WEATHER] Response body: %s\n", errorBody.c_str());
    } else {
      Serial.printf("[WEATHER] Transport error: %s\n",
                    http.errorToString(httpCode).c_str());
    }
    http.end();
    return false;
  }

  const String payload = http.getString();
  Serial.printf("[WEATHER] Response (%u bytes): %s\n",
                (unsigned int)payload.length(), payload.c_str());

  JsonDocument doc;
  const DeserializationError jsonError = deserializeJson(doc, payload);

  if (jsonError) {
    Serial.printf("[WEATHER] JSON parse failed: %s\n", jsonError.c_str());
    http.end();
    return false;
  }

  JsonVariantConst current = doc["current"];
  if (current.isNull()) {
    Serial.println(F("[WEATHER] ERROR: JSON has no 'current' object"));
    http.end();
    return false;
  }

  JsonVariantConst temperatureValue = current["apparent_temperature"];
  JsonVariantConst codeValue = current["weather_code"];

  if (temperatureValue.isNull() || codeValue.isNull()) {
    Serial.println(F("[WEATHER] ERROR: current data is missing apparent_temperature or weather_code"));
    http.end();
    return false;
  }

  WeatherData newWeather;
  newWeather.temperature = temperatureValue.as<float>();
  newWeather.code = codeValue.as<int>();
  newWeather.min12 = newWeather.max12 = newWeather.temperature;
  JsonArray hourlyTemps = doc["hourly"]["apparent_temperature"].as<JsonArray>();
  JsonArray hourlyRain = doc["hourly"]["precipitation_probability"].as<JsonArray>();
  const size_t n = hourlyTemps.size() < 13 ? hourlyTemps.size() : 13;
  for (size_t i = 0; i < n; ++i) {
    if (!hourlyTemps[i].isNull()) {
      const float t = hourlyTemps[i].as<float>();
      if (isfinite(t) && t < newWeather.min12) newWeather.min12 = t;
      if (isfinite(t) && t > newWeather.max12) newWeather.max12 = t;
    }
  }
  float rainMin = 100.0f, rainMax = 0.0f;
  const size_t rainCount = hourlyRain.size() < 13 ? hourlyRain.size() : 13;
  for (size_t i = 0; i < rainCount; ++i) {
    if (hourlyRain[i].isNull()) continue;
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
    Serial.printf("[WEATHER] ERROR: invalid values (temperature=%.2f, code=%d)\n",
                  newWeather.temperature, newWeather.code);
    return false;
  }

  newWeather.updatedAt = millis();
  portENTER_CRITICAL(&weatherMux);
  weather = newWeather;
  portEXIT_CRITICAL(&weatherMux);
  weatherReady = true;

  Serial.printf("[WEATHER] SUCCESS: Oxford feels like %.1f C, code %d (%s)\n",
                newWeather.temperature,
                newWeather.code,
                getWeatherDescription(newWeather.code));
  return true;
}

void weatherTask(void* parameter) {
  bool wasConnected = false;
  unsigned long nextAttempt = 0;
  unsigned long nextReconnectLog = 0;
  bool fetchImmediately = true;
  bool reconnectImmediately = true;

  Serial.println(F("[WIFI] Weather task started"));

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
      Serial.println(F("[WIFI] Connected"));
      Serial.printf("[WIFI] IP address: %s\n", WiFi.localIP().toString().c_str());
      Serial.printf("[WIFI] Signal strength: %d dBm\n", WiFi.RSSI());
      fetchImmediately = true;
    } else if (!connected && wasConnected) {
      Serial.println(F("[WIFI] Connection lost"));
      reconnectImmediately = true;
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

        Serial.printf("[WEATHER] Next attempt in %lu seconds\n",
                      waitMs / 1000UL);
      }
    } else {
      if (reconnectImmediately || (long)(millis() - nextReconnectLog) >= 0) {
        reconnectImmediately = false;
        Serial.printf("[WIFI] Not connected (status %d). Retrying connection...\n",
                      (int)WiFi.status());
        WiFi.reconnect();
        nextReconnectLog = millis() + WEATHER_RETRY_INTERVAL;
      }
    }

    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

// ==========================================
// LIBRELINKUP (unofficial API)
// ==========================================

String sha256Hex(const String& value) {
  uint8_t digest[32];
  mbedtls_sha256((const unsigned char*)value.c_str(), value.length(), digest, 0);
  char hex[65];
  for (int i = 0; i < 32; ++i) sprintf(hex + i * 2, "%02x", digest[i]);
  hex[64] = '\0';
  return String(hex);
}

bool libreRequest(const String& method, const String& path, const String& body,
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

bool authenticateLibre() {
  if (!strlen(LIBRELINKUP_EMAIL) || !strlen(LIBRELINKUP_PASSWORD)) {
    Serial.println(F("[GLUCOSE] Configure LibreLinkUp email/password in config.h"));
    return false;
  }
  JsonDocument request;
  request["email"] = LIBRELINKUP_EMAIL;
  request["password"] = LIBRELINKUP_PASSWORD;
  String body;
  serializeJson(request, body);
  String payload;
  int status = -1;
  if (!libreRequest("POST", "/llu/auth/login", body, payload, status) || status != 200) {
    Serial.printf("[GLUCOSE] Login HTTP failure: %d\n", status);
    if (payload.length()) Serial.printf("[GLUCOSE] Login response: %.240s\n", payload.c_str());
    return false;
  }
  JsonDocument doc;
  DeserializationError jsonError = deserializeJson(doc, payload);
  if (jsonError || doc["status"].as<int>() != 0) {
    Serial.println(F("[GLUCOSE] Login rejected or response invalid"));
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
      Serial.println(F("[GLUCOSE] Invalid API region redirect"));
      return false;
    }
    libreBaseUrl = "https://api-" + region + ".libreview.io";
    Serial.printf("[GLUCOSE] API requested regional host: %s\n", libreBaseUrl.c_str());
    status = -1;
    if (!libreRequest("POST", "/llu/auth/login", body, payload, status) || status != 200 ||
        deserializeJson(doc, payload) || doc["status"].as<int>() != 0) {
      Serial.printf("[GLUCOSE] Regional login failed (HTTP %d)\n", status);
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
  Serial.println(F("[GLUCOSE] Authenticated"));
  return true;
}

bool findLibrePatient() {
  String payload;
  int status;
  status = -1;
  Serial.println(F("[GLUCOSE] Looking up patient connection"));
  if (!libreRequest("GET", "/llu/connections", "", payload, status) || status != 200) {
    Serial.printf("[GLUCOSE] Connections HTTP failure: %d\n", status);
    return false;
  }
  JsonDocument doc;
  DeserializationError jsonError = deserializeJson(doc, payload);
  if (jsonError || doc["status"].as<int>() != 0) {
    Serial.printf("[GLUCOSE] Invalid connections response: %s\n",
                  jsonError ? jsonError.c_str() : "API status not zero");
    return false;
  }
  JsonArray connections = doc["data"].as<JsonArray>();
  if (connections.isNull() || connections.size() == 0) return false;
  librePatientId = connections[0]["patientId"].as<String>();
  if (librePatientId.length()) Serial.println(F("[GLUCOSE] Patient connection found"));
  else Serial.println(F("[GLUCOSE] Connection is missing patientId"));
  return librePatientId.length() > 0;
}

// FactoryTimestamp is the LibreLinkUp UTC timestamp. Reject malformed
// dates instead of allowing the C time routines to normalize them.
time_t parseLibreTimestamp(const char* text) {
  int month, day, year, hour, minute, second, consumed = 0;
  char ampm[3] = {0};
  if (!text || sscanf(text, "%d/%d/%d %d:%d:%d %2s%n", &month, &day, &year,
                      &hour, &minute, &second, ampm, &consumed) != 7 ||
      text[consumed] != '\0') return 0;
  if (year < 1970 || year > 2100 || month < 1 || month > 12 ||
      hour < 1 || hour > 12 || minute < 0 || minute > 59 ||
      second < 0 || second > 59 ||
      (strcmp(ampm, "AM") != 0 && strcmp(ampm, "PM") != 0)) return 0;
  const auto leap = [](int y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); };
  const int daysInMonth[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const int monthDays = daysInMonth[month - 1] + (month == 2 && leap(year));
  if (day < 1 || day > monthDays) return 0;
  int64_t days = 0;
  for (int y = 1970; y < year; ++y) days += leap(y) ? 366 : 365;
  for (int m = 1; m < month; ++m)
    days += daysInMonth[m - 1] + (m == 2 && leap(year));
  days += day - 1;
  hour = hour % 12 + (strcmp(ampm, "PM") == 0 ? 12 : 0);
  const int64_t epoch = ((days * 24 + hour) * 60 + minute) * 60 + second;
  const time_t result = (time_t)epoch;
  return (int64_t)result == epoch ? result : 0;
}

bool parseGlucoseMeasurement(JsonObject measurement, GlucoseData& latest) {
  if (measurement.isNull() || measurement["Value"].isNull()) {
    Serial.println(F("[GLUCOSE] Graph contains no current glucose measurement"));
    return false;
  }
  float mmolL = 0.0f;
  if (!measurement["ValueInMgPerDl"].isNull() &&
      measurement["ValueInMgPerDl"].as<float>() > 0.0f) {
    mmolL = measurement["ValueInMgPerDl"].as<float>() / 18.0f;
  } else if (measurement["GlucoseUnits"].isNull() ||
             !measurement["GlucoseUnits"].is<int>()) {
    Serial.println(F("[GLUCOSE] Missing or invalid glucose unit flag"));
    return false;
  } else if (measurement["GlucoseUnits"].as<int>() == 0) {
    // LibreLinkUp Value is already in mmol/L for GlucoseUnits == 0.
    mmolL = measurement["Value"].as<float>();
  } else if (measurement["GlucoseUnits"].as<int>() == 1) {
    mmolL = measurement["Value"].as<float>() / 18.0f;
  } else {
    Serial.printf("[GLUCOSE] Unknown glucose unit flag: %d\n",
                  measurement["GlucoseUnits"].as<int>());
    return false;
  }
  const char* timestampText = measurement["FactoryTimestamp"] | "";
  const time_t timestamp = parseLibreTimestamp(timestampText);
  // History stores tenths in a signed 16-bit integer.
  if (!isfinite(mmolL) || mmolL <= 0 || mmolL > 3276.7f || timestamp <= 0) {
    Serial.printf("[GLUCOSE] Invalid measurement (value %.2f, timestamp '%s')\n",
                  mmolL, timestampText);
    return false;
  }
  latest.mmolL = mmolL;
  latest.trend = measurement["TrendArrow"] | 0;
  latest.timestamp = timestamp;
  latest.valid = true;
  return true;
}

bool fetchLibreGlucose() {
  String payload;
  int status = -1;
  const String path = "/llu/connections/" + librePatientId + "/graph";
  Serial.println(F("[GLUCOSE] Fetching latest glucose graph"));
  if (!libreRequest("GET", path, "", payload, status) || status != 200) {
    Serial.printf("[GLUCOSE] Graph HTTP failure: %d\n", status);
    return false;
  }
  JsonDocument doc;
  DeserializationError jsonError = deserializeJson(doc, payload);
  if (jsonError || doc["status"].as<int>() != 0) {
    Serial.printf("[GLUCOSE] Invalid graph response: %s\n",
                  jsonError ? jsonError.c_str() : "API status not zero");
    return false;
  }
  JsonObject measurement = doc["data"]["connection"]["glucoseMeasurement"];
  GlucoseData latest;
  if (!parseGlucoseMeasurement(measurement, latest)) return false;
  portENTER_CRITICAL(&glucoseMux);
  glucose = latest;
  portEXIT_CRITICAL(&glucoseMux);
  glucoseReady = true;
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
  Serial.printf("[GLUCOSE] Updated: %.1f mmol/L, trend %d\n", latest.mmolL, latest.trend);
  return true;
}

void glucoseTask(void* parameter) {
  unsigned long nextAttempt = 0;
  Serial.println(F("[GLUCOSE] Background task running"));
  for (;;) {
    if (WiFi.status() == WL_CONNECTED && (long)(millis() - nextAttempt) >= 0) {
      const time_t now = time(nullptr);
      if (!libreToken.length() || (libreTokenExpiry && now > 0 && now >= libreTokenExpiry)) {
        libreToken = ""; librePatientId = "";
        Serial.println(F("[GLUCOSE] Starting login"));
        authenticateLibre();
        Serial.printf("[GLUCOSE] Login step finished; token available: %s\n",
                      libreToken.length() ? "yes" : "no");
      }
      if (libreToken.length()) {
        if (!librePatientId.length()) {
          Serial.println(F("[GLUCOSE] Starting connection lookup"));
          if (!findLibrePatient()) librePatientId = "";
        }
      }
      bool success = false;
      if (librePatientId.length()) success = fetchLibreGlucose();
      const unsigned long retryDelay = success ? LIBRELINKUP_INTERVAL :
        (libreRateLimited ? LIBRELINKUP_RATE_LIMIT_RETRY : LIBRELINKUP_RETRY);
      if (libreRateLimited) {
        Serial.printf("[GLUCOSE] Rate limited; pausing login retries for %lu seconds\n",
                      retryDelay / 1000UL);
        libreRateLimited = false;
      }
      nextAttempt = millis() + retryDelay;
      libreNextReadingAt = nextAttempt;
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

// ==========================================
// STARTUP STATUS SCREEN
// Shows Internet, time and weather readiness.
// Each wait has a limit so startup cannot hang forever.
// ==========================================

void drawStartupStatus(const char* phase, int spinnerFrame) {
  if (!oledAvailable) {
    return;
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  // Twelve 2x2 perimeter dots; three adjacent dark dots form the moving gap.
  // Derive phase from uptime so it continues across setup phase changes.
  const int sx=116, sy=0;
  const int px[12]={0,2,4,6,6,6,6,4,2,0,0,0};
  const int py[12]={0,0,0,0,2,4,6,6,6,6,4,2};
  const int gap=(millis()/120UL)%12;
  for(int i=0;i<12;i++) {
    const int fromGap=(i-gap+12)%12;
    if(fromGap>=0 && fromGap<3) continue;
    display.fillRect(sx+px[i],sy+py[i],2,2,SSD1306_WHITE);
  }

  display.setTextSize(1);
  display.setCursor(4, 3);
  display.print((millis() - startupStatusStartedAt) / 1000UL);
  display.print(F("s"));

  display.drawLine(4, 13, 123, 13, SSD1306_WHITE);

  display.setCursor(5, 17);
  display.print(F("INTERNET"));
  display.setCursor(85, 17);
  display.print(internetReady ? F("READY") : F("PENDING"));

  display.setCursor(5, 28);
  display.print(F("TIME"));
  display.setCursor(85, 28);
  display.print(timeReady ? F("READY") : F("PENDING"));

  display.setCursor(5, 39);
  display.print(F("WEATHER"));
  display.setCursor(85, 39);
  display.print(weatherReady ? F("READY") : F("PENDING"));

  display.setCursor(5, 50);
  display.print(F("LIBRE LINKUP"));
  display.setCursor(85, 50);
  display.print(glucoseReady ? F("READY") : F("PENDING"));

  // Invert the label of the phase currently being checked.
  if (strcmp(phase, "INTERNET") == 0) {
    display.fillRect(0, 16, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "TIME") == 0) {
    display.fillRect(0, 27, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "WEATHER") == 0) {
    display.fillRect(0, 38, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "GLUCOSE") == 0) {
    display.fillRect(0, 49, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  }

  display.display();
}

void waitForStartupStatus(const char* phase,
                          volatile bool* status,
                          unsigned long timeoutMs) {
  const unsigned long started = millis();
  int frame = 0;

  while (!*status && millis() - started < timeoutMs) {
    updateLed();

    // Time status is checked directly against the system clock.
    if (strcmp(phase, "TIME") == 0) {
      struct tm timeinfo;
      if (getLocalTime(&timeinfo, 20)) {
        timeReady = true;
      }
    }

    drawStartupStatus(phase, frame++);
    delay(100);
  }

  drawStartupStatus(phase, frame);

  if (*status) {
    Serial.printf("[STARTUP] %s: READY\n", phase);
  } else {
    Serial.printf("[STARTUP] %s: still pending after %lu ms; continuing\n",
                  phase, timeoutMs);
  }
}

void startupStatusSequence() {
  startupStatusStartedAt = millis();
  if (!oledAvailable) {
    Serial.println(F("[STARTUP] OLED unavailable; skipping status screen"));
    return;
  }

  Serial.println(F("[STARTUP] Checking Internet, time, weather and LibreLinkUp readiness"));

  // These are bounded waits. If a service is unavailable, the station
  // continues to the normal display and background retries keep running.
  waitForStartupStatus("INTERNET", &internetReady, STARTUP_WIFI_TIMEOUT);
  waitForStartupStatus("TIME", &timeReady, STARTUP_TIME_TIMEOUT);
  waitForStartupStatus("WEATHER", &weatherReady, STARTUP_WEATHER_TIMEOUT);
  // Keep the existing bounded startup flow. LibreLinkUp continues retrying
  // independently if this readiness window expires.
  waitForStartupStatus("GLUCOSE", &glucoseReady, STARTUP_GLUCOSE_TIMEOUT);

  display.clearDisplay();
  display.display();
  Serial.println(F("[STARTUP] Status sequence complete"));
}

// ==========================================
// DISPLAY UPDATE - NO LED COLOUR LABEL
// ==========================================

void updateDisplay() {
  const unsigned long now = millis();
  if (now - lastDisplayUpdate < DISPLAY_INTERVAL || !oledAvailable) return;
  lastDisplayUpdate = now;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  if (displayPage == PAGE_TIME) {
    struct tm local;
    char clockText[9] = "--:--:--", dateText[24] = "Waiting for time";
    if (getLocalTime(&local, 0)) {
      strftime(clockText, sizeof(clockText), "%H:%M:%S", &local);
      strftime(dateText, sizeof(dateText), "%a %d %b", &local);
    }
    const int clockWidth=6*17+2*8;
    int clockX=(SCREEN_WIDTH-clockWidth)/2;
    display.setTextSize(3);
    for (int i=0; clockText[i]; ++i) {
      if (clockText[i] == ':') {
        display.fillRect(clockX+2,20,3,3,SSD1306_WHITE);
        display.fillRect(clockX+2,29,3,3,SSD1306_WHITE);
        clockX += 8;
      } else {
        display.setCursor(clockX,14); display.write(clockText[i]);
        clockX += 17;
      }
    }
    display.setTextSize(strlen(dateText)>10 ? 1 : 2);
    int16_t x,y; uint16_t w,h;
    display.getTextBounds(dateText,0,0,&x,&y,&w,&h);
    display.setCursor((SCREEN_WIDTH-w)/2,42); display.print(dateText);
    display.display(); return;
  }

  if (displayPage == PAGE_WEATHER) {
    WeatherData w;
    portENTER_CRITICAL(&weatherMux); w = weather; portEXIT_CRITICAL(&weatherMux);
    if (!w.valid) { display.setCursor(0,0); display.print(F("Weather unavailable")); }
    else {
      drawTinyWeather(w.code, 4, 8);
      char temp[12]; snprintf(temp,sizeof(temp),"%.1f",w.temperature);
      display.setTextSize(3);
      int tempWidth=strlen(temp)*18+17, tempX=(SCREEN_WIDTH-tempWidth)/2;
      display.setCursor(tempX,4); display.print(temp);
      int degreeX=display.getCursorX();
      display.drawCircle(degreeX+3,6,2,SSD1306_WHITE);
      display.setCursor(degreeX+8,4); display.print(F("C"));
      const char* sky=getWeatherDescription(w.code);
      const int skySize=strlen(sky)<=10 ? 2 : 1;
      display.setTextSize(skySize);
      int skyWidth=strlen(sky)*6*skySize;
      display.setCursor((SCREEN_WIDTH-skyWidth)/2,29); display.print(sky);
      int lo=(int)roundf(w.min12), hi=(int)roundf(w.max12);
      int rainLo=(int)roundf(w.rainMin12), rainHi=(int)roundf(w.rainMax12);
      char tempRange[16], rainRange[16];
      if (lo==hi) snprintf(tempRange,sizeof(tempRange),"%d",lo);
      else snprintf(tempRange,sizeof(tempRange),"%d-%d",lo,hi);
      if (!w.rainAvailable) snprintf(rainRange,sizeof(rainRange),"--%%");
      else if (rainLo==rainHi) snprintf(rainRange,sizeof(rainRange),"%d%%",rainLo);
      else snprintf(rainRange,sizeof(rainRange),"%d-%d%%",rainLo,rainHi);
      display.setTextSize(1); display.setCursor(4,55); display.print(tempRange);
      int degreeSmall=display.getCursorX();
      display.drawCircle(degreeSmall+2,56,1,SSD1306_WHITE);
      display.setCursor(degreeSmall+5,55); display.print(F("C"));
      display.setCursor(SCREEN_WIDTH-4-strlen(rainRange)*6,55); display.print(rainRange);
    }
    display.display(); return;
  }

  GlucoseData g;
  portENTER_CRITICAL(&glucoseMux); g = glucose; portEXIT_CRITICAL(&glucoseMux);
  // A reading is usable only while its measurement time is recent.
  g.valid = glucoseIsFresh(g, time(nullptr));
  const time_t nowEpoch = time(nullptr), cutoff = nowEpoch - 8*3600;
  time_t firstEpoch = nowEpoch;
  size_t count = 0;
  portENTER_CRITICAL(&historyMux);
  for (size_t i=0; i<historyCount; ++i) {
    size_t idx=(historyHead+HISTORY_CAPACITY-historyCount+i)%HISTORY_CAPACITY;
    if (nowEpoch > 1700000000 && glucoseHistory[idx].epoch >= cutoff && glucoseHistory[idx].epoch <= nowEpoch)
      displayHistory[count++] = glucoseHistory[idx];
  }
  portEXIT_CRITICAL(&historyMux);
  if (displayPage == PAGE_GLUCOSE_DETAIL) {
    display.setTextSize(3);
    char reading[16];
    if (g.valid) snprintf(reading,sizeof(reading),"%.1f",g.mmolL);
    else snprintf(reading,sizeof(reading),"--.-");
    int16_t bx,by; uint16_t bw,bh;
    display.getTextBounds(reading,0,0,&bx,&by,&bw,&bh);
    int readingX=(SCREEN_WIDTH-(int)bw)/2;
    display.setCursor(readingX,0); display.print(reading);
    int arrowX=readingX+bw+4;
    if (g.valid && g.trend == 3) display.fillRect(arrowX,10,9,2,SSD1306_WHITE);
    else if (g.valid && g.trend >= 1 && g.trend <= 5) {
      bool up=g.trend >= 4;
      int n=(g.trend == 1 || g.trend == 5) ? 2 : 1;
      for (int c=0; c<n; ++c) {
        int y=n == 2 ? c*10+1 : 6;
        for (int t=0; t<2; ++t) {
          int tip=up ? y+t : y+7-t;
          int end=up ? y+7+t : y-t;
          display.drawLine(arrowX,end,arrowX+4,tip,SSD1306_WHITE);
          display.drawLine(arrowX+4,tip,arrowX+8,end,SSD1306_WHITE);
        }
      }
    }
    display.setTextSize(2);
    const int ages[] = {5,15};
    const time_t reference=g.valid && g.timestamp > 0 ? g.timestamp : nowEpoch;
    for (int a=0; a<2; ++a) {
      const time_t target=reference-ages[a]*60;
      int best=-1;
      // Require a distinct earlier measurement within two minutes of the target.
      long distance=121;
      for (size_t i=0; i<count; ++i) {
        if ((time_t)displayHistory[i].epoch >= reference) continue;
        long delta=labs((long)((time_t)displayHistory[i].epoch-target));
        if (delta<distance) { distance=delta; best=(int)i; }
      }
      display.setCursor(8+a*64,32);
      if (best>=0) display.print(displayHistory[best].tenths/10.0f,1);
      else display.print(F("--.-"));
    }
    const unsigned long next=libreNextReadingAt;
    const long remaining=(long)(next-now);
    char countdown[16]="--s";
    if (next) snprintf(countdown,sizeof(countdown),"%lus",remaining>0 ? ((unsigned long)remaining+999)/1000 : 0UL);
    display.setTextSize(1);
    display.setCursor((SCREEN_WIDTH-(int)strlen(countdown)*6)/2,54);
    display.print(countdown);
    display.display(); return;
  }
  if (count) firstEpoch = displayHistory[0].epoch;
  const unsigned long span = nowEpoch > firstEpoch ? nowEpoch-firstEpoch : 0;
  const unsigned long hours = span >= 4*3600 ? 8 : span >= 2*3600 ? 4 : span >= 3600 ? 2 : 1;
  const unsigned long seconds = hours*3600UL;
  const int gx=0, gy=0, gw=73, gh=63;
  const time_t graphStart=nowEpoch-seconds;

  for (size_t i=0;i<count;++i) {
    if (displayHistory[i].epoch < graphStart) continue;
    int x=gx+(int)(((int64_t)displayHistory[i].epoch-graphStart)*gw/seconds);
    int y=gy+gh-(int)lroundf(displayHistory[i].tenths*gh/200.0f);
    y=constrain(y,gy,gy+gh); x=constrain(x,gx,gx+gw);
    display.drawPixel(x,y,SSD1306_WHITE);
    if (i && displayHistory[i-1].epoch >= graphStart) {
      int px=gx+(int)(((int64_t)displayHistory[i-1].epoch-graphStart)*gw/seconds);
      int py=gy+gh-(int)lroundf(displayHistory[i-1].tenths*gh/200.0f);
      display.drawLine(constrain(px,gx,gx+gw),constrain(py,gy,gy+gh),x,y,SSD1306_WHITE);
    }
  }
  // Invert alternating tiles in both dimensions, including the trace.
  for (int row=0; row<4; ++row) {
    int y0=(row*(gh+1))/4, y1=((row+1)*(gh+1))/4;
    for (int col=0; col<4; ++col) {
      if ((row+col)%2 == 0) continue;
      int x0=(col*(gw+1))/4, x1=((col+1)*(gw+1))/4;
      display.fillRect(gx+x0,gy+y0,x1-x0,y1-y0,SSD1306_INVERSE);
    }
  }
  // Information column to the right of the full-height plot.
  display.setTextSize(2);
  display.setCursor(78,2);
  if (g.valid) display.print(g.mmolL,1); else display.print(F("--.-"));
  display.setTextSize(1);
  if (g.valid && g.trend >= 1 && g.trend <= 5) {
    bool up=g.trend >= 4;
    int n=(g.trend == 1 || g.trend == 5) ? 2 : 1;
    if (g.trend == 3) display.fillRect(96,25,12,2,SSD1306_WHITE);
    else for (int c=0; c<n; ++c) {
      int y=20+c*7, tip=up ? y : y+5, end=up ? y+5 : y;
      display.drawLine(96,end,102,tip,SSD1306_WHITE);
      display.drawLine(102,tip,108,end,SSD1306_WHITE);
    }
  }
  display.setCursor(78,38); display.print(hours); display.print(F("h"));
  display.setCursor(78,47); display.print(F("0-20"));
  char countdown[16]="--s";
  const unsigned long nextReading=libreNextReadingAt;
  const long remaining=(long)(nextReading-now);
  if (nextReading) snprintf(countdown,sizeof(countdown),"%lus",
                             remaining > 0 ? ((unsigned long)remaining+999)/1000 : 0UL);
  display.setCursor(78,56); display.print(countdown);
  display.display();
}

// ==========================================
// TIME CONFIGURATION
// ==========================================

void setupTime() {
  timeReady = false;
  Serial.println(F("[TIME] Starting NTP time synchronisation"));
  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");
}

// ==========================================
// SETUP
// ==========================================

void setup() {
  Serial.begin(115200);
  delay(500);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  loadHistory();

  Serial.println();
  Serial.println(F("===================================="));
  Serial.println(F(" J KIRBY WEATHER STATION"));
  Serial.println(F(" ESP32-C6 startup"));
  Serial.println(F("===================================="));

  // Start RGB LED.
  Serial.printf("[LED] Starting on GPIO %d\n", LED_PIN);
  led.begin();
  led.setBrightness(LED_BRIGHTNESS);
  led.clear();
  led.show();

  // Start OLED.
  Serial.printf("[OLED] Starting I2C (SDA=%d, SCL=%d, address=0x%02X)\n",
                OLED_SDA, OLED_SCL, OLED_ADDRESS);
  Wire.begin(OLED_SDA, OLED_SCL);
  oledAvailable = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS);

  if (oledAvailable) {
    display.ssd1306_command(SSD1306_SETCONTRAST);
    display.ssd1306_command(constrain(OLED_CONTRAST, 0, 255));
    Serial.println(F("[OLED] Initialised successfully"));
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println(F("Starting station..."));
    display.display();
  } else {
    Serial.println(F("[OLED] ERROR: SSD1306 not found. Check wiring and I2C address."));
  }

  // Start Wi-Fi. The weather task waits for connection before making requests.
  Serial.printf("[WIFI] Connecting to SSID: %s\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  // Start NTP synchronisation.
  setupTime();

  // Start independent weather task.
  const BaseType_t taskResult = xTaskCreate(
    weatherTask,
    "Weather",
    8192,
    nullptr,
    1,
    nullptr
  );

  if (taskResult != pdPASS) {
    Serial.println(F("[WEATHER] ERROR: failed to create weather task"));
  } else {
    Serial.println(F("[WEATHER] Background task created"));
  }

  const BaseType_t glucoseTaskResult = xTaskCreate(
    glucoseTask, "LibreLinkUp", 20480, nullptr, 1, nullptr
  );
  if (glucoseTaskResult != pdPASS) {
    Serial.println(F("[GLUCOSE] ERROR: failed to create background task"));
  } else {
    Serial.println(F("[GLUCOSE] Background task created"));
  }

  if (BOOT_ANIMATION_ENABLED) {
    startupStatusStartedAt=millis();
    startupLedDebug=true;
    startupStatusSequence();
    startupLedDebug=false;
  }
}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {
  updateLed();
  updateButtonPage();

  if (!timeReady) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 0)) {
      timeReady = true;
      Serial.println(F("[TIME] NTP time synchronised"));
    }
  }

  updateDisplay();
  delay(1); // Yield to the ESP32 FreeRTOS scheduler.
}
