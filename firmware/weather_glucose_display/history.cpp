#include "display_log.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <freertos/semphr.h>
#include <math.h>
#include <string.h>
#include "history.h"

static HistoryPoint glucoseHistory[HISTORY_CAPACITY];
static HistoryPoint historySnapshot[HISTORY_CAPACITY];
static size_t historyCount = 0, historyHead = 0;
static bool historyStorageReady = false, primaryHistoryValid = false;
static StaticSemaphore_t historyMutexStorage;
static SemaphoreHandle_t historyMutex = nullptr;

void addHistory(const GlucoseData& point, bool defer, bool flushOnly) {
  if (point.timestamp <= 0 || !historyMutex) return;
  static unsigned pendingPoints = 0;
  static bool savedThisBoot = false;
  size_t savedCount, savedHead;
  xSemaphoreTake(historyMutex, portMAX_DELAY);
  if (!flushOnly) {
    HistoryPoint stored = {(int16_t)lroundf(point.mmolL * 10.0f), (uint32_t)point.timestamp};
    if (insertHistoryPoint(glucoseHistory, HISTORY_CAPACITY, historyCount, historyHead, stored))
      ++pendingPoints;
  }
  if (!historyStorageReady || defer || !pendingPoints || (savedThisBoot && pendingPoints < 5)) {
    xSemaphoreGive(historyMutex);
    return;
  }
  savedCount = historyCount;
  savedHead = historyHead;
  memcpy(historySnapshot, glucoseHistory, sizeof(historySnapshot));
  xSemaphoreGive(historyMutex);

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
    if (primaryHistoryValid) {
      LittleFS.remove("/glucose.bak");
      if (!LittleFS.rename("/glucose.bin", "/glucose.bak")) return;
    } else if (!LittleFS.remove("/glucose.bin")) {
      return; // Preserve the backup if the corrupt primary cannot be removed.
    }
  }
  if (!LittleFS.rename("/glucose.tmp", "/glucose.bin")) {
    DISPLAY_LOG_ERROR("history", "replace_failed");
    return;
  }
  primaryHistoryValid = true;
  pendingPoints = 0;
  savedThisBoot = true;
}

static bool readHistoryFile(const char* path, size_t& count, size_t& head, size_t& capacity) {
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  const size_t headerSize = sizeof(size_t) * 2;
  const size_t fileSize = f.size();
  capacity = fileSize >= headerSize && (fileSize - headerSize) % sizeof(HistoryPoint) == 0
      ? (fileSize - headerSize) / sizeof(HistoryPoint) : 0;
  bool ok = (capacity == 100 || capacity == HISTORY_CAPACITY) &&
      f.read((uint8_t*)&count, sizeof(count)) == sizeof(count) &&
      f.read((uint8_t*)&head, sizeof(head)) == sizeof(head) &&
      count <= capacity && head < capacity &&
      f.read((uint8_t*)historySnapshot, capacity * sizeof(HistoryPoint)) == capacity * sizeof(HistoryPoint);
  f.close();
  return ok && validHistoryRing(historySnapshot, capacity, count, head);
}

static void loadHistory() {
  // Never format automatically on a mount failure. RAM history still works.
  historyStorageReady = LittleFS.begin(false);
  if (!historyStorageReady) {
    DISPLAY_LOG_WARN("history", "mount_failed", logField("mode", "ram_only"));
    return;
  }
  size_t count = 0, head = 0, capacity = 0;
  const bool recovered = readPreferredHistory([&](const char* path) {
    return readHistoryFile(path, count, head, capacity);
  }, primaryHistoryValid);
  if (!recovered) return;
  if (!primaryHistoryValid) DISPLAY_LOG_WARN("history", "backup_recovered");
  historyCount = normalizeHistory(historySnapshot, capacity, count, head, glucoseHistory);
  historyHead = historyCount % HISTORY_CAPACITY;
  DISPLAY_LOG_INFO("history", "loaded", logField("count", (unsigned long)historyCount));
}

void pruneHistoryAfterClockSync() {
  static bool pruned = false;
  const time_t now = time(nullptr);
  if (pruned || now <= 1700000000 || !historyMutex) return;
  xSemaphoreTake(historyMutex, portMAX_DELAY);
  pruneHistory(glucoseHistory, HISTORY_CAPACITY, historyCount, historyHead,
               (uint32_t)now, 8 * 3600);
  xSemaphoreGive(historyMutex);
  pruned = true;
}

void setupHistory() {
  historyMutex = xSemaphoreCreateMutexStatic(&historyMutexStorage);
  loadHistory();
}

size_t copyRecentHistory(HistoryPoint* output, size_t capacity, time_t now) {
  if (!output || !historyMutex || now <= 1700000000) return 0;
  size_t count = 0;
  const time_t cutoff = now - 8 * 3600;
  xSemaphoreTake(historyMutex, portMAX_DELAY);
  for (size_t i = 0; i < historyCount && count < capacity; ++i) {
    size_t index = (historyHead + HISTORY_CAPACITY - historyCount + i) % HISTORY_CAPACITY;
    if (glucoseHistory[index].epoch >= cutoff && glucoseHistory[index].epoch <= now)
      output[count++] = glucoseHistory[index];
  }
  xSemaphoreGive(historyMutex);
  return count;
}

bool historyPersistenceAvailable() {
  return historyStorageReady;
}
