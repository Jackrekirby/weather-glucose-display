#ifndef SCREEN_H
#define SCREEN_H
#include <Arduino.h>
#include <stdint.h>

struct ScreenBrightness {
  uint8_t contrast = 128;   // SSD1306_SETCONTRAST (0..255)
  uint8_t vcomh = 0x40;     // SSD1306_SETVCOMDETECT (0x00, 0x20, 0x30, 0x40)
  uint8_t precharge = 0xF1; // SSD1306_SETPRECHARGE (Phase 2 | Phase 1)
  uint8_t clockDiv = 0x80;  // SSD1306_SETDISPLAYCLOCKDIV
  bool displayOn = true;    // SSD1306_DISPLAYON / SSD1306_DISPLAYOFF
};

enum DisplayPage { PAGE_TIME, PAGE_WEATHER, PAGE_GLUCOSE, PAGE_GLUCOSE_DETAIL };
extern DisplayPage displayPage;
extern bool startupStatusActive;
void setupScreen();
bool screenAvailable();
void setScreenBrightness(const ScreenBrightness& settings);
ScreenBrightness getScreenBrightness();
void beginStartupStatus();
void updateButtonPage();
void updateScreen();
#endif
