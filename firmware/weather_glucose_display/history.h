#ifndef HISTORY_H
#define HISTORY_H
#include <stddef.h>
#include <time.h>
#include "station_types.h"
#include "display_core.h"
static const size_t HISTORY_CAPACITY = 500;
void setupHistory();
bool historyPersistenceAvailable();
void addHistory(const GlucoseData& point, bool defer = false, bool flushOnly = false);
void pruneHistoryAfterClockSync();
size_t copyRecentHistory(HistoryPoint* output, size_t capacity, time_t now);
#endif
