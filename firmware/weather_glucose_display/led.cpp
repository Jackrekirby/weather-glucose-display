#include "station_log.h"
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include "config.h"
#include "glucose.h"
#include "screen.h"
#include "led.h"

static Adafruit_NeoPixel led(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
static uint16_t currentHue = 0;
static unsigned long lastLedUpdate = 0, lastLedLogAt = 0;

void setupLed() {
  ST_LOG_INFO("led", "initialized", logField("gpio", LED_PIN));
  led.begin();
  led.setBrightness(LED_BRIGHTNESS);
  led.clear();
  led.show();
}

static uint32_t boardLedColor(uint8_t red, uint8_t green, uint8_t blue) {
  return led.Color(green, red, blue);
}

void updateLed() {
  const unsigned long now = millis();

  if (now - lastLedUpdate < LED_INTERVAL) {
    return;
  }

  lastLedUpdate = now;
  if (displayPage == PAGE_GLUCOSE || displayPage == PAGE_GLUCOSE_DETAIL) {
    GlucoseData g = getGlucoseSnapshot();
    g.valid = glucoseIsFresh(g, time(nullptr));
    if (!g.valid && (displayPage == PAGE_GLUCOSE || displayPage == PAGE_GLUCOSE_DETAIL)) {
      if (now-lastLedLogAt >= 5000) {
        lastLedLogAt=now;
        ST_LOG_DEBUG("led", "glucose_unavailable");
      }
      led.clear(); led.show(); return;
    }
    if (g.valid) {
    uint8_t brightness=1, r=0, green=0, b=0;
    if (g.mmolL > 14) { r=255; brightness=128; }
    else if (g.mmolL < 4) { b=255; brightness=128; }
    else { green=255; }
    if (now-lastLedLogAt >= 5000) {
      lastLedLogAt=now;
      ST_LOG_DEBUG("led", "glucose_color", logField("page", (int)displayPage),
                   logField("color", r ? "red" : b ? "blue" : "green"),
                   logField("brightness", (int)brightness));
    }
    led.setBrightness(brightness);
    led.setPixelColor(0,boardLedColor(r,green,b));
    led.show(); return;
    }
  }
  led.setBrightness(LED_BRIGHTNESS);
  currentHue = ((uint32_t)(now % RAINBOW_PERIOD) * 65535UL) / RAINBOW_PERIOD;

  const uint32_t colour = led.gamma32(led.ColorHSV(currentHue));
  led.setPixelColor(0, boardLedColor((colour >> 16) & 255, (colour >> 8) & 255, colour & 255));
  led.show();
}
