#ifndef DISPLAY_CORE_H
#define DISPLAY_CORE_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

struct HistoryPoint { int16_t tenths; uint32_t epoch; };

// The ring is kept in chronological order, with head pointing to the next slot.
// Callers provide synchronization when sharing the buffer between tasks.
inline bool insertHistoryPoint(HistoryPoint* points, size_t capacity,
                               size_t& count, size_t& head, HistoryPoint point) {
  if (!capacity || !point.epoch || point.tenths <= 0) return false;
  for (size_t i = 0; i < count; ++i) {
    size_t index = (head + capacity - 1 - i) % capacity;
    if (points[index].epoch == point.epoch) return false;
    if (points[index].epoch < point.epoch) break;
  }
  if (count == capacity) {
    if (point.epoch <= points[head].epoch) return false;
    --count;
  }
  size_t position = head;
  for (size_t shifted = 0; shifted < count; ++shifted) {
    size_t previous = (position + capacity - 1) % capacity;
    if (points[previous].epoch <= point.epoch) break;
    points[position] = points[previous];
    position = previous;
  }
  points[position] = point;
  head = (head + 1) % capacity;
  ++count;
  return true;
}

inline bool validHistoryRing(const HistoryPoint* points, size_t capacity,
                             size_t count, size_t head) {
  if (!capacity || count > capacity || head >= capacity) return false;
  for (size_t i = 0; i < count; ++i) {
    HistoryPoint point = points[(head + capacity - count + i) % capacity];
    if (!point.epoch || point.tenths <= 0) return false;
  }
  return true;
}

// Normalize a loaded ring into chronological order in a separate output buffer.
inline size_t normalizeHistory(const HistoryPoint* input, size_t capacity,
                               size_t count, size_t head, HistoryPoint* output) {
  if (!capacity || count > capacity || head >= capacity) return 0;
  size_t used = 0;
  for (size_t i = 0; i < count; ++i) {
    HistoryPoint point = input[(head + capacity - count + i) % capacity];
    if (!point.epoch || point.tenths <= 0) continue;
    size_t j = used;
    while (j && output[j - 1].epoch > point.epoch) --j;
    if ((j && output[j - 1].epoch == point.epoch) ||
        (j < used && output[j].epoch == point.epoch)) continue;
    for (size_t k = used; k > j; --k) output[k] = output[k - 1];
    output[j] = point;
    ++used;
  }
  return used;
}

// Remove points outside the display window after the clock synchronizes.
inline void pruneHistory(HistoryPoint* points, size_t capacity, size_t& count,
                         size_t& head, uint32_t now, uint32_t window) {
  if (!capacity || count > capacity || head >= capacity || now <= 1700000000u) return;
  const size_t oldest = (head + capacity - count) % capacity;
  size_t kept = 0;
  for (size_t i = 0; i < count; ++i) {
    HistoryPoint point = points[(oldest + i) % capacity];
    if (point.epoch <= now && now - point.epoch <= window) {
      points[(oldest + kept) % capacity] = point;
      ++kept;
    }
  }
  count = kept;
  head = (oldest + kept) % capacity;
}

// Prefer the primary file, falling back to the backup only when it is invalid.
template <typename Reader>
inline bool readPreferredHistory(Reader read, bool& primaryValid) {
  primaryValid = read("/glucose.bin");
  return primaryValid || read("/glucose.bak");
}

inline bool intervalElapsed(uint32_t now, uint32_t since, uint32_t interval) {
  return uint32_t(now - since) >= interval;
}

inline bool acceptsCurrentTimestamp(time_t candidate, time_t previous, time_t now) {
  return now > 1700000000 && candidate > 0 && candidate <= now &&
         (previous <= 0 || previous > now || candidate >= previous);
}

inline bool historyPointsAreAdjacent(uint32_t earlier, uint32_t later,
                                     uint32_t maxGapSeconds = 12 * 60) {
  return later > earlier && later - earlier <= maxGapSeconds;
}

inline time_t parseLibreTimestamp(const char* text) {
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
  for (int m = 1; m < month; ++m) days += daysInMonth[m - 1] + (m == 2 && leap(year));
  days += day - 1;
  hour = hour % 12 + (strcmp(ampm, "PM") == 0 ? 12 : 0);
  const int64_t epoch = ((days * 24 + hour) * 60 + minute) * 60 + second;
  const time_t result = (time_t)epoch;
  return (int64_t)result == epoch ? result : 0;
}
#endif
