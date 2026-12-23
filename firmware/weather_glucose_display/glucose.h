#ifndef GLUCOSE_H
#define GLUCOSE_H
#include "station_types.h"
bool glucoseIsFresh(const GlucoseData& reading, time_t now);
GlucoseData getGlucoseSnapshot();
bool glucoseIsReady();
bool glucoseCountdown(uint32_t& seconds);
void glucoseTask(void* parameter);
#endif
