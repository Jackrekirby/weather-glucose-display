#ifndef SCREEN_H
#define SCREEN_H
#include <Arduino.h>
#include <stdint.h>

struct ScreenBrightness {
  uint8_t contrast = 128;
  uint8_t vcomh = 0x40;
  uint8_t precharge = 0xF1;
  uint8_t clockDiv = 0x80;
  bool displayOn = true;
};

struct DisplaySettings {
  uint8_t activeContrast, activeVcomh, activePhase1, activePhase2;
  uint8_t dimContrast, dimVcomh, dimPhase1, dimPhase2;
  uint8_t ledActiveBrightness, ledDimBrightness, ledActiveDuty, ledDimDuty;
  uint32_t dimAfterSeconds;
};

enum DisplayPage { PAGE_TIME, PAGE_WEATHER, PAGE_GLUCOSE, PAGE_GLUCOSE_DETAIL };
extern DisplayPage displayPage;
extern bool startupStatusActive;
void setupScreen();
bool screenAvailable();
void setScreenBrightness(const ScreenBrightness& settings);
ScreenBrightness getScreenBrightness();
void beginStartupStatus();
void setProvisioningScreen(const char* ssid, const char* password, bool active);
DisplaySettings getDisplaySettings();
bool setDisplaySettings(const DisplaySettings& settings);
bool resetDisplaySettings();
void showProvisioningSavedScreen();
void updateButtonPage();
void updateScreen();
#endif
