#include "display_config.h"
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "display_defaults.h"
#include "display_log.h"

static const char* CONFIG_NAMESPACE = "displaycfg";
static DisplayConfig displayConfig;
static SemaphoreHandle_t configMutex = nullptr;
static bool configLoaded = false;

static void lockConfig() {
  if (!configMutex) configMutex = xSemaphoreCreateMutex();
  if (configMutex) xSemaphoreTake(configMutex, portMAX_DELAY);
}

static void unlockConfig() {
  if (configMutex) xSemaphoreGive(configMutex);
}

void loadDisplayConfig() {
  lockConfig();
  displayConfig.wifiSsid = "";
  displayConfig.wifiPassword = "";
  displayConfig.libreEmail = "";
  displayConfig.librePassword = "";
  displayConfig.libreBaseUrl = LIBRELINKUP_BASE_URL_DEFAULT;
  displayConfig.weatherLatitude = 0.0f;
  displayConfig.weatherLongitude = 0.0f;
  displayConfig.hasWeatherLocation = false;
  displayConfig.weatherTimezone = "";

  Preferences preferences;
  if (preferences.begin(CONFIG_NAMESPACE, true)) {
    displayConfig.wifiSsid = preferences.getString("wifi", "");
    displayConfig.wifiPassword = preferences.getString("wpass", "");
    displayConfig.libreEmail = preferences.getString("email", "");
    displayConfig.librePassword = preferences.getString("apass", "");
    displayConfig.libreBaseUrl = preferences.getString("base_url", LIBRELINKUP_BASE_URL_DEFAULT);
    displayConfig.hasWeatherLocation = preferences.isKey("wlat") && preferences.isKey("wlon");
    if (displayConfig.hasWeatherLocation) {
      displayConfig.weatherLatitude = preferences.getFloat("wlat", 0.0f);
      displayConfig.weatherLongitude = preferences.getFloat("wlon", 0.0f);
    }
    displayConfig.weatherTimezone = preferences.getString("wtz", "");
    preferences.end();
  } else {
    DISPLAY_LOG_WARN("config", "storage_unavailable");
  }
  configLoaded = true;
  unlockConfig();
}

DisplayConfig getDisplayConfig() {
  lockConfig();
  if (!configLoaded) {
    unlockConfig();
    loadDisplayConfig();
    lockConfig();
  }
  DisplayConfig result = displayConfig;
  unlockConfig();
  return result;
}

bool saveDisplayConfig(const DisplayConfig& config) {
  Preferences preferences;
  if (!preferences.begin(CONFIG_NAMESPACE, false)) {
    DISPLAY_LOG_ERROR("config", "storage_unavailable");
    return false;
  }

  preferences.putString("wifi", config.wifiSsid);
  preferences.putString("wpass", config.wifiPassword);
  preferences.putString("email", config.libreEmail);
  preferences.putString("apass", config.librePassword);
  preferences.putString("base_url", config.libreBaseUrl);
  preferences.putFloat("wlat", config.weatherLatitude);
  preferences.putFloat("wlon", config.weatherLongitude);
  preferences.putString("wtz", config.weatherTimezone);
  const bool saved =
    preferences.getString("wifi", "\x01") == config.wifiSsid &&
    preferences.getString("wpass", "\x01") == config.wifiPassword &&
    preferences.getString("email", "\x01") == config.libreEmail &&
    preferences.getString("apass", "\x01") == config.librePassword &&
    preferences.getString("base_url", "\x01") == config.libreBaseUrl &&
    preferences.getFloat("wlat", 999.0f) == config.weatherLatitude &&
    preferences.getFloat("wlon", 999.0f) == config.weatherLongitude &&
    preferences.getString("wtz", "\x01") == config.weatherTimezone;
  preferences.end();
  if (!saved) {
    DISPLAY_LOG_ERROR("config", "save_failed");
    return false;
  }

  lockConfig();
  displayConfig = config;
  displayConfig.hasWeatherLocation = true;
  configLoaded = true;
  unlockConfig();
  DISPLAY_LOG_INFO("config", "saved");
  return true;
}
