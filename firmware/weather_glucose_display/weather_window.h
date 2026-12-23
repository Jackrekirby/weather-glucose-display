#ifndef WEATHER_WINDOW_H
#define WEATHER_WINDOW_H

#include <stddef.h>
#include <string.h>

// Open-Meteo timestamps use the same local ISO format for current and hourly data.
template <typename TimeAt>
inline size_t nextForecastHour(size_t count, const char* current, TimeAt timeAt) {
  if (!current) return count;
  for (size_t i = 0; i < count; ++i) {
    const char* hour = timeAt(i);
    if (hour && strcmp(hour, current) > 0) return i;
  }
  return count;
}

inline size_t forecastWindowEnd(size_t start, size_t count, size_t hours = 12) {
  if (start >= count) return count;
  return start + (count - start < hours ? count - start : hours);
}

#endif
