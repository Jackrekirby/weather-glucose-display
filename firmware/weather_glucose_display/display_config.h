#ifndef DISPLAY_CONFIG_H
#define DISPLAY_CONFIG_H

#include <Arduino.h>

struct DisplayConfig {
  String wifiSsid;
  String wifiPassword;
  String libreEmail;
  String librePassword;
  String libreBaseUrl;
  float weatherLatitude;
  float weatherLongitude;
  bool hasWeatherLocation;
  String weatherTimezone;
};

void loadDisplayConfig();
DisplayConfig getDisplayConfig();
bool saveDisplayConfig(const DisplayConfig& config);

#endif
