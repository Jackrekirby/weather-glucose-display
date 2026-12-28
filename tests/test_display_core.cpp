#include "../firmware/weather_glucose_display/display_core.h"
#include "../firmware/weather_glucose_display/weather_conditions.h"
#include "../firmware/weather_glucose_display/weather_window.h"
#include <algorithm>
#include <cassert>
#include <numeric>
#include <random>
#include <vector>

static void testHistory() {
  const size_t capacity = 10;
  HistoryPoint points[capacity] = {};
  size_t count = 0, head = 0;
  std::vector<int> values(100);
  std::iota(values.begin(), values.end(), 1);
  std::mt19937 random(42);
  std::shuffle(values.begin(), values.end(), random);
  for (int value : values) {
    HistoryPoint point = {50, uint32_t(value)};
    insertHistoryPoint(points, capacity, count, head, point);
    assert(!insertHistoryPoint(points, capacity, count, head, point));
    assert(validHistoryRing(points, capacity, count, head));
  }
  assert(count == capacity);
  for (size_t i = 0; i < count; ++i)
    assert(points[(head + capacity - count + i) % capacity].epoch == 91 + i);

  HistoryPoint legacy[] = {{50, 30}, {50, 10}, {50, 20}, {60, 20}, {0, 0}};
  HistoryPoint normalized[5] = {};
  assert(validHistoryRing(legacy, 5, 4, 4));
  assert(!validHistoryRing(legacy, 5, 5, 4));
  assert(!validHistoryRing(legacy, 5, 6, 0));
  assert(!validHistoryRing(legacy, 5, 1, 5));
  size_t used = normalizeHistory(legacy, 5, 4, 4, normalized);
  assert(used == 3);
  assert(normalized[0].epoch == 10 && normalized[1].epoch == 20 && normalized[2].epoch == 30);
  bool primary = false;
  int reads = 0;
  assert(readPreferredHistory([&](const char* path) {
    ++reads;
    return strcmp(path, "/glucose.bak") == 0;
  }, primary));
  assert(!primary && reads == 2);
  reads = 0;
  assert(readPreferredHistory([&](const char*) { ++reads; return true; }, primary));
  assert(primary && reads == 1);
  assert(!readPreferredHistory([](const char*) { return false; }, primary));
  HistoryPoint prune[] = {{50, 1700000000u}, {50, 1700000100u},
                          {50, 1700000200u}, {50, 1700000300u}};
  size_t pruneCount = 4, pruneHead = 0;
  pruneHistory(prune, 4, pruneCount, pruneHead, 1700000200u, 150);
  assert(pruneCount == 2);
  assert(prune[(pruneHead + 4 - pruneCount) % 4].epoch == 1700000100u);
  assert(prune[(pruneHead + 3) % 4].epoch == 1700000200u);
  HistoryPoint wrapped[] = {{50, 30}, {50, 40}, {50, 10}, {50, 20}};
  used = normalizeHistory(wrapped, 4, 4, 2, normalized);
  assert(used == 4);
  for (size_t i = 0; i < used; ++i) assert(normalized[i].epoch == (i + 1) * 10);
  // A late duplicate must leave all previously normalized points intact.
  HistoryPoint duplicate[] = {{50, 10}, {51, 20}, {52, 30}, {53, 40}, {99, 20}};
  used = normalizeHistory(duplicate, 5, 5, 0, normalized);
  assert(used == 4);
  for (size_t i = 0; i < used; ++i) {
    assert(normalized[i].epoch == (i + 1) * 10);
    assert(normalized[i].tenths == 50 + (int)i);
  }
}

static void testTime() {
  assert(parseLibreTimestamp("1/1/1970 12:00:01 AM") == 1);
  assert(parseLibreTimestamp("1/1/1970 12:00:00 PM") == 43200);
  assert(parseLibreTimestamp("2/29/2024 12:00:00 AM") == 1709164800);
  assert(parseLibreTimestamp("2/29/2023 12:00:00 AM") == 0);
  assert(parseLibreTimestamp("1/1/2024 13:00:00 AM") == 0);
  assert(parseLibreTimestamp("1/1/2024 1:00:00 XX") == 0);
  assert(parseLibreTimestamp("1/1/2024 1:00:00 AM extra") == 0);
  assert(parseLibreTimestamp(nullptr) == 0);
  assert(!intervalElapsed(0xfffffff0u, 0xffffffe0u, 32));
  assert(intervalElapsed(0x10u, 0xfffffff0u, 32));
  assert(intervalElapsed(0x90000000u, 100, 60000));
  assert(acceptsCurrentTimestamp(1700000010, 1700000005, 1700000020));
  assert(!acceptsCurrentTimestamp(1700000004, 1700000005, 1700000020));
  assert(!acceptsCurrentTimestamp(1700000030, 1700000005, 1700000020));
  assert(!acceptsCurrentTimestamp(1700000010, 0, 0));
  assert(acceptsCurrentTimestamp(1700000010, 1700000100, 1700000020));
  assert(historyPointsAreAdjacent(100, 400));
  assert(!historyPointsAreAdjacent(100, 1000));
  assert(!historyPointsAreAdjacent(100, 90));
}

static void testWeatherWindow() {
  const char* hours[] = {"2026-12-23T12:00", "2026-12-23T13:00",
                         "2026-12-23T14:00", "2026-12-23T15:00"};
  auto timeAt = [&](size_t i) { return hours[i]; };
  assert(nextForecastHour(4, "2026-12-23T13:00", timeAt) == 2);
  assert(nextForecastHour(4, "2026-12-23T13:45", timeAt) == 2);
  assert(nextForecastHour(4, "2026-12-23T15:30", timeAt) == 4);
  assert(nextForecastHour(4, nullptr, timeAt) == 4);
  assert(forecastWindowEnd(1, 20) == 13);
  assert(forecastWindowEnd(2, 4) == 4);
  assert(forecastWindowEnd(4, 4) == 4);
}

static void testWeatherDescriptions() {
  const int codes[] = {0,1,2,3,45,48,51,53,55,56,57,61,63,65,66,67,
                       71,73,75,77,80,81,82,85,86,95,96,97,99};
  const size_t count = sizeof(codes) / sizeof(codes[0]);
  for (size_t i = 0; i < count; ++i) {
    const char* description = weatherDescriptionForCode(codes[i]);
    assert(strcmp(description, "UNKNOWN") != 0);
    assert(strlen(description) <= 21);
    for (size_t j = 0; j < i; ++j)
      assert(strcmp(description, weatherDescriptionForCode(codes[j])) != 0);
  }
  assert(strcmp(weatherDescriptionForCode(-1), "UNKNOWN") == 0);
}

int main() {
  testHistory();
  testTime();
  testWeatherWindow();
  testWeatherDescriptions();
  puts("Display core tests passed");
}
