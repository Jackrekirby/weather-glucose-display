#include <Arduino.h>
#include <WiFi.h>
#include <esp_system.h>
#include <time.h>
#include "display_defaults.h"
#include "diagnostics.h"
#include "display_log.h"
#include "weather.h"
#include "glucose.h"
#include "history.h"
#include "screen.h"
#include "time_service.h"

#ifndef DIAGNOSTICS_INTERVAL_MS
#define DIAGNOSTICS_INTERVAL_MS 30000UL
#endif

static const char* wifiStatusName(wl_status_t status) {
  switch (status) {
    case WL_IDLE_STATUS: return "idle";
    case WL_NO_SSID_AVAIL: return "ssid_unavailable";
    case WL_SCAN_COMPLETED: return "scan_complete";
    case WL_CONNECTED: return "connected";
    case WL_CONNECT_FAILED: return "connect_failed";
    case WL_CONNECTION_LOST: return "connection_lost";
    case WL_DISCONNECTED: return "disconnected";
    case WL_NO_SHIELD: return "no_shield";
    default: return "unknown";
  }
}

void setupDiagnostics() {
  DISPLAY_LOG_INFO("system", "diagnostics_enabled",
              logField("reset_reason", (int)esp_reset_reason()),
              logField("cpu_mhz", (unsigned int)ESP.getCpuFreqMHz()),
              logField("summary_interval_ms", (unsigned long)DIAGNOSTICS_INTERVAL_MS));
}

void updateDiagnostics() {
  static int previousWifi = -1;
  static unsigned long lastSummary = 0;
  static bool printedSummary = false;
  const unsigned long now = millis();
  const wl_status_t wifi = WiFi.status();
  if ((int)wifi != previousWifi) {
    previousWifi = (int)wifi;
    DISPLAY_LOG_INFO("wifi", "status_changed", logField("status", wifiStatusName(wifi)),
                logField("status_code", (int)wifi));
  }
  const unsigned long interval = now < 60000UL ? 10000UL : DIAGNOSTICS_INTERVAL_MS;
  if (printedSummary && now - lastSummary < interval) return;
  printedSummary = true;
  lastSummary = now;

  const WeatherData w = getWeatherSnapshot();
  const GlucoseData g = getGlucoseSnapshot();
  const time_t epoch = time(nullptr);
  const bool fresh = glucoseIsFresh(g, epoch);
  const long weatherAge = w.updatedAt ? (long)((now - w.updatedAt) / 1000UL) : -1;
  const long glucoseAge = g.valid && epoch > 1700000000 && epoch >= g.timestamp
      ? (long)(epoch - g.timestamp) : -1;
  DISPLAY_LOG_INFO("system", "health",
              logField("heap_bytes", (unsigned int)ESP.getFreeHeap()),
              logField("wifi", wifiStatusName(wifi)),
              logField("time", timeReady ? "ready" : "pending"),
              logField("weather", w.valid ? "ready" : "pending"),
              logField("weather_age_s", weatherAge),
              logField("glucose", fresh ? "fresh" : (g.valid ? "stale_or_clock_pending" : "pending")),
              logField("glucose_age_s", glucoseAge),
              logField("history", historyPersistenceAvailable() ? "flash" : "ram_only"),
              logField("oled", screenAvailable() ? "ready" : "unavailable"));
}
