#ifndef DISPLAY_TYPES_H
#define DISPLAY_TYPES_H
#include <stdint.h>
#include <time.h>

struct GlucoseData {
  float mmolL = 0.0f;
  int trend = 0;
  time_t timestamp = 0;
  bool valid = false;
};

struct WeatherData {
  float temperature = 0.0f;
  int code = -1;
  float min12 = 0.0f, max12 = 0.0f, rainMin12 = 0.0f, rainMax12 = 0.0f;
  float rainNow = 0.0f, windNow = 0.0f, windMin12 = 0.0f, windMax12 = 0.0f;
  bool valid = false;
  bool rainAvailable = false;
  bool rainNowAvailable = false, windNowAvailable = false, windRangeAvailable = false;
  unsigned long updatedAt = 0;
};
#endif
