#include "station_log.h"
#include <Arduino.h>
#include <time.h>
#include "config.h"
#include "time_service.h"

volatile bool timeReady = false;

void setupTime() {
  timeReady = false;
  ST_LOG_INFO("time", "sync_started");
  configTzTime(TIMEZONE, "pool.ntp.org", "time.google.com");
}

void updateTime() {
  if (!timeReady) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 0)) {
      timeReady = true;
      ST_LOG_INFO("time", "sync_completed");
    }
  }
}
