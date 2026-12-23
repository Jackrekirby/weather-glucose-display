#ifndef WEATHER_H
#define WEATHER_H
#include "station_types.h"
extern volatile bool internetReady;
extern volatile bool weatherReady;
WeatherData getWeatherSnapshot();
const char* getWeatherDescription(int code);
void weatherTask(void* parameter);
#endif
