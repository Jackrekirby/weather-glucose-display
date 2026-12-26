#ifndef LED_H
#define LED_H
#include <stdint.h>

struct LedBrightness {
  uint8_t brightness = 1;    // NeoPixel hardware brightness (0 = off, 1..255)
  uint8_t ditherDuty = 255;  // Temporal dither duty cycle (0 = off, 255 = steady)
};

void setupLed();
void setLedBrightness(const LedBrightness& settings);
LedBrightness getLedBrightness();
void updateLed();
#endif
