#include "display_log.h"
#include <Arduino.h>
#include <WiFi.h>
#include "display_defaults.h"
#include "time_service.h"
#include "weather.h"
#include "glucose.h"
#include "history.h"
#include "screen.h"
#include "led.h"
#include "diagnostics.h"
#include "provisioning.h"
#include "display_config.h"

void setup() {
  Serial.begin(115200);
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT && defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE
  // Avoid long waits for a laptop that has not opened the USB serial port.
  Serial.setTxTimeoutMs(10);
#endif
  setupLogging();
  DISPLAY_LOG_INFO("system", "boot", logField("firmware", "weather_glucose_display"));
  setupDiagnostics();
  loadDisplayConfig();

  // Show progress before mounting history or starting background services.
  setupScreen();
  beginStartupStatus();
  setupLed();
  setupHistory();

  const DisplayConfig config = getDisplayConfig();
  WiFi.setAutoReconnect(true);
  if (config.wifiSsid.length()) {
    DISPLAY_LOG_INFO("wifi", "connect_started");
    WiFi.mode(WIFI_STA);
    WiFi.begin(config.wifiSsid.c_str(), config.wifiPassword.c_str());
  } else {
    DISPLAY_LOG_INFO("wifi", "credentials_missing");
    startProvisioning();
  }
  setupTime();

  if (xTaskCreate(weatherTask, "Weather", 8192, nullptr, 1, nullptr) != pdPASS)
    DISPLAY_LOG_ERROR("weather", "task_create_failed");
  if (xTaskCreate(glucoseTask, "LibreLinkUp", 20480, nullptr, 1, nullptr) != pdPASS)
    DISPLAY_LOG_ERROR("glucose", "task_create_failed");

}

void loop() {
  updateProvisioning();
  updateLed();
  updateButtonPage();
  updateTime();
  pruneHistoryAfterClockSync();
  updateScreen();
  updateDiagnostics();
  delay(1);
}
