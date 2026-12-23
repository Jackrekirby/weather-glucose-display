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
  float min12 = 0.0f, max12 = 0.0f, rainChance12 = 0.0f;
  bool valid = false;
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

void addHistory(const GlucoseData& point) {
  if (!historyStorageReady || point.timestamp <= 0) return;
  size_t savedCount, savedHead;
  portENTER_CRITICAL(&historyMux);
  if (historyCount) {
    const size_t newest = (historyHead + HISTORY_CAPACITY - 1) % HISTORY_CAPACITY;
    if (glucoseHistory[newest].epoch == (uint32_t)point.timestamp) {
      portEXIT_CRITICAL(&historyMux);
      return;
    }
  }
  glucoseHistory[historyHead] = {(int16_t)lroundf(point.mmolL * 10.0f), (uint32_t)point.timestamp};
  historyHead = (historyHead + 1) % HISTORY_CAPACITY;
  if (historyCount < HISTORY_CAPACITY) ++historyCount;
  savedCount = historyCount;
  savedHead = historyHead;
  memcpy(historySnapshot, glucoseHistory, sizeof(historySnapshot));
  portEXIT_CRITICAL(&historyMux);
  File f = LittleFS.open("/glucose.bin", "w");
  if (f) {
    f.write((const uint8_t*)&savedCount, sizeof(savedCount));
    f.write((const uint8_t*)&savedHead, sizeof(savedHead));
    f.write((const uint8_t*)historySnapshot, sizeof(historySnapshot));
    f.close();
  }
}

void loadHistory() {
  historyStorageReady = LittleFS.begin(true);
  if (!historyStorageReady) return;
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

void updateLed() {
  const unsigned long now = millis();

  if (now - lastLedUpdate < LED_INTERVAL) {
    return;
  }

  lastLedUpdate = now;
  currentHue = ((uint32_t)(now % RAINBOW_PERIOD) * 65535UL) / RAINBOW_PERIOD;

  const uint32_t colour = led.gamma32(led.ColorHSV(currentHue));
  led.setPixelColor(0, colour);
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
  float rainMax = 0.0f;
  for (size_t i = 1; i < n; ++i) {
    const float t = hourlyTemps[i].as<float>();
    if (t < newWeather.min12) newWeather.min12 = t;
    if (t > newWeather.max12) newWeather.max12 = t;
    if (i < hourlyRain.size() && hourlyRain[i].is<float>() && hourlyRain[i].as<float>() > rainMax)
      rainMax = hourlyRain[i].as<float>();
  }
  newWeather.rainChance12 = rainMax;
  newWeather.valid = isfinite(newWeather.temperature) &&
                     newWeather.code >= 0 && newWeather.code <= 99;

  http.end();

  if (!newWeather.valid) {
    Serial.printf("[WEATHER] ERROR: invalid values (temperature=%.2f, code=%d)\n",
                  newWeather.temperature, newWeather.code);
    return false;
  }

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

  Serial.println(F("[WIFI] Weather task started"));

  for (;;) {
    const bool connected = (WiFi.status() == WL_CONNECTED);
    internetReady = connected;

    if (connected && !wasConnected) {
      Serial.println(F("[WIFI] Connected"));
      Serial.printf("[WIFI] IP address: %s\n", WiFi.localIP().toString().c_str());
      Serial.printf("[WIFI] Signal strength: %d dBm\n", WiFi.RSSI());
      nextAttempt = 0; // Fetch immediately after connection.
    } else if (!connected && wasConnected) {
      Serial.println(F("[WIFI] Connection lost"));
      nextAttempt = 0;
    }

    wasConnected = connected;

    if (connected) {
      if ((long)(millis() - nextAttempt) >= 0) {
        const bool success = fetchWeather();
        const unsigned long waitMs = success
          ? WEATHER_INTERVAL
          : WEATHER_RETRY_INTERVAL;
        nextAttempt = millis() + waitMs;

        Serial.printf("[WEATHER] Next attempt in %lu seconds\n",
                      waitMs / 1000UL);
      }
    } else {
      if ((long)(millis() - nextReconnectLog) >= 0) {
        Serial.printf("[WIFI] Not connected (status %d). Retrying connection...\n",
                      (int)WiFi.status());
        WiFi.reconnect();
        nextReconnectLog = millis() + WEATHER_RETRY_INTERVAL;
        nextAttempt = nextReconnectLog;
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

time_t parseLibreTimestamp(const char* text) {
  int month, day, year, hour, minute, second;
  char ampm[3] = {0};
  if (!text || sscanf(text, "%d/%d/%d %d:%d:%d %2s", &month, &day, &year,
                      &hour, &minute, &second, ampm) != 7) return 0;
  if (hour == 12) hour = 0;
  if (strcmp(ampm, "PM") == 0) hour += 12;
  struct tm value = {};
  value.tm_year = year - 1900; value.tm_mon = month - 1; value.tm_mday = day;
  value.tm_hour = hour; value.tm_min = minute; value.tm_sec = second;
  return mktime(&value);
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
  if (measurement.isNull() || measurement["Value"].isNull()) {
    Serial.println(F("[GLUCOSE] Graph contains no current glucose measurement"));
    return false;
  }
  float mmolL = 0.0f;
  if (!measurement["ValueInMgPerDl"].isNull() &&
      measurement["ValueInMgPerDl"].as<float>() > 0.0f) {
    mmolL = measurement["ValueInMgPerDl"].as<float>() / 18.0f;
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
  const char* timestampText = measurement["Timestamp"] | "";
  const time_t timestamp = parseLibreTimestamp(timestampText);
  if (!isfinite(mmolL) || mmolL <= 0 || timestamp <= 0) {
    Serial.printf("[GLUCOSE] Invalid measurement (value %.2f, timestamp '%s')\n",
                  mmolL, timestampText);
    return false;
  }
  GlucoseData latest;
  latest.mmolL = mmolL;
  latest.trend = measurement["TrendArrow"] | 0;
  latest.timestamp = timestamp;
  latest.valid = true;
  portENTER_CRITICAL(&glucoseMux);
  glucose = latest;
  portEXIT_CRITICAL(&glucoseMux);
  glucoseReady = true;
  addHistory(latest);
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
    display.fillRect(4, 16, 120, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "TIME") == 0) {
    display.fillRect(4, 27, 120, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "WEATHER") == 0) {
    display.fillRect(4, 38, 120, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "GLUCOSE") == 0) {
    display.fillRect(4, 49, 120, 10, SSD1306_INVERSE);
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

  if (now - lastDisplayUpdate < DISPLAY_INTERVAL) {
    return;
  }
  lastDisplayUpdate = now;

  if (!oledAvailable) {
    return;
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  struct tm timeinfo;

  display.setTextSize(1);
  if (getLocalTime(&timeinfo, 0)) {
    char timeString[9], dateString[16];
    strftime(timeString, sizeof(timeString), "%H:%M:%S", &timeinfo);
    strftime(dateString, sizeof(dateString), "%a %d %b", &timeinfo);
    display.setCursor(0, 0); display.print(timeString);
    int16_t x1,y1; uint16_t w,h;
    display.getTextBounds(dateString,0,0,&x1,&y1,&w,&h);
    display.setCursor(SCREEN_WIDTH-w,0); display.print(dateString);
  } else {
    display.setCursor(0,0); display.print(F("--:--:--"));
    display.setCursor(78,0); display.print(F("-- ---"));
  }
  display.drawLine(0, 9, 127, 9, SSD1306_WHITE);

  WeatherData currentWeather;
  portENTER_CRITICAL(&weatherMux);
  currentWeather = weather;
  portEXIT_CRITICAL(&weatherMux);

  GlucoseData currentGlucose;
  portENTER_CRITICAL(&glucoseMux);
  currentGlucose = glucose;
  portEXIT_CRITICAL(&glucoseMux);
  const time_t nowEpoch=time(nullptr);
  time_t firstEpoch=nowEpoch;
  const time_t cutoff=nowEpoch-8*3600;
  portENTER_CRITICAL(&historyMux);
  for(size_t i=0;i<historyCount;i++) {
    size_t idx=(historyHead+HISTORY_CAPACITY-historyCount+i)%HISTORY_CAPACITY;
    if(glucoseHistory[idx].epoch >= (uint32_t)cutoff) { firstEpoch=glucoseHistory[idx].epoch; break; }
  }
  portEXIT_CRITICAL(&historyMux);
  const unsigned long spanSeconds=nowEpoch>firstEpoch?nowEpoch-firstEpoch:0;
  const unsigned long graphSeconds=spanSeconds>=4*3600?8*3600UL:
    spanSeconds>=2*3600?4*3600UL:spanSeconds>=1*3600?2*3600UL:1*3600UL;

  display.setTextSize(1);
  display.setCursor(0,11);
  if (currentGlucose.valid) display.print(currentGlucose.mmolL,1);
  else display.print(F("--.-"));
  // Compact trend arrow on the same baseline as the current value.
  const int ax=29, ay=14;
  if(currentGlucose.trend==1 || currentGlucose.trend==5) {
    const bool down=currentGlucose.trend==1;
    const int tipY=down?ay+4:ay-4, baseY=down?ay:ay;
    display.drawLine(ax+4,baseY,ax+4,tipY,SSD1306_WHITE);
    display.fillTriangle(ax+4,tipY,ax+1,tipY+(down?-3:3),ax+7,tipY+(down?-3:3),SSD1306_WHITE);
  } else if(currentGlucose.trend>=2 && currentGlucose.trend<=4) {
    const int tipX=ax+8, tipY=ay+(currentGlucose.trend==2?3:currentGlucose.trend==4?-3:0);
    display.drawLine(ax,ay,tipX,tipY,SSD1306_WHITE);
    display.fillTriangle(tipX,tipY,tipX-3,tipY-2,tipX-3,tipY+2,SSD1306_WHITE);
  }
  display.setCursor(42,11); display.print(F("0-20"));
  display.setCursor(72,11); display.print((unsigned long)(graphSeconds/3600)); display.print(F("h"));
  unsigned long remaining=0;
  if(libreNextReadingAt && (long)(libreNextReadingAt-millis())>0)
    remaining=(libreNextReadingAt-millis()+999UL)/1000UL;
  display.setCursor(94,11);
  if(libreNextReadingAt) { display.print(remaining); display.print(F("s")); }
  else display.print(F("--s"));
  if (currentGlucose.valid && time(nullptr)>currentGlucose.timestamp &&
      time(nullptr)-currentGlucose.timestamp>600) {
    display.setCursor(47,12); display.print(F("STALE"));
  }

  // Plot last eight hours, with 0..20 mmol/L mapped to the graph height.
  const int gx=2, gy=22, gw=124, gh=23;
  display.drawLine(gx,gy,gx,gy+gh,SSD1306_WHITE);
  // Y ticks at 0, 5, 10, 15 and 20 mmol/L.
  for(int tick=0;tick<=4;tick++) {
    int ty=gy+gh-(tick*gh/4);
    display.drawLine(gx-2,ty,gx+2,ty,SSD1306_WHITE);
  }
  // X ticks at quarter points; the existing footer separator is the x baseline.
  for(int tick=0;tick<=4;tick++) {
    int tx=gx+(tick*gw/4);
    display.drawLine(tx,47,tx,50,SSD1306_WHITE);
  }
  size_t count=0;
  portENTER_CRITICAL(&historyMux);
  for(size_t i=0;i<historyCount;i++) {
    size_t idx=(historyHead+HISTORY_CAPACITY-historyCount+i)%HISTORY_CAPACITY;
    if(glucoseHistory[idx].epoch >= (uint32_t)cutoff) displayHistory[count++]=glucoseHistory[idx];
  }
  portEXIT_CRITICAL(&historyMux);
  const time_t graphStart=nowEpoch-graphSeconds;
  if(count==1) {
    int y=gy+gh-(int)lroundf((displayHistory[0].tenths/10.0f)/20.0f*gh);
    if(displayHistory[0].epoch>=graphStart) display.drawPixel(gx+gw,y,SSD1306_WHITE);
  }
  for(size_t i=1;i<count;i++) {
    if(displayHistory[i].epoch<graphStart) continue;
    int x0=gx+(int)((((int64_t)displayHistory[i-1].epoch-graphStart)*gw)/graphSeconds);
    int x1=gx+(int)((((int64_t)displayHistory[i].epoch-graphStart)*gw)/graphSeconds);
    int y0=gy+gh-(int)lroundf((displayHistory[i-1].tenths/10.0f)/20.0f*gh);
    int y1=gy+gh-(int)lroundf((displayHistory[i].tenths/10.0f)/20.0f*gh);
    display.drawLine(constrain(x0,gx,gx+gw),constrain(y0,gy,gy+gh),
                     constrain(x1,gx,gx+gw),constrain(y1,gy,gy+gh),SSD1306_WHITE);
  }

  display.drawLine(0,48,127,48,SSD1306_WHITE); // lower graph boundary and footer separator
  if(currentWeather.valid) {
    drawTinyWeather(currentWeather.code,1,51);
    display.setCursor(12,52); display.print(currentWeather.temperature,1); display.print(F("C"));
    display.setCursor(50,52);
    display.print((int)roundf(currentWeather.min12)); display.print(F("-") );
    display.print((int)roundf(currentWeather.max12)); display.print(F("C"));
    display.setCursor(100,52);
    display.print((int)roundf(currentWeather.rainChance12)); display.print(F("%"));
  } else {
    display.setCursor(0,52); display.print(F("WEATHER --"));
  }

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
    startupStatusSequence();
  }
}

// ==========================================
// MAIN LOOP
// ==========================================

void loop() {
  updateLed();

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
