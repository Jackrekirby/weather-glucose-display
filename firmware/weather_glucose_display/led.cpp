#include "display_log.h"
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include "display_defaults.h"
#include "glucose.h"
#include "screen.h"
#include "led.h"

#ifndef LED_DITHER_DUTY
#define LED_DITHER_DUTY 255
#endif
#ifndef LED_DIM_DITHER_DUTY
#define LED_DIM_DITHER_DUTY 32
#endif

static Adafruit_NeoPixel led(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);
static uint16_t currentHue = 0;
static unsigned long lastLedUpdate = 0, lastLedLogAt = 0;
static LedBrightness activeLedBrightness = {LED_BRIGHTNESS, LED_DITHER_DUTY};
static uint16_t ledDitherAcc = 0;
static portMUX_TYPE ledMux = portMUX_INITIALIZER_UNLOCKED;
static bool ledTaskStarted = false;

static bool nextLedDitherOn(uint8_t duty) {
  if (duty >= 255) {
    ledDitherAcc = 0;
    return true;
  }
  if (duty == 0) {
    ledDitherAcc = 0;
    return false;
  }
  ledDitherAcc += duty;
  if (ledDitherAcc >= 255) {
    ledDitherAcc -= 255;
    return true;
  }
  return false;
}

void setLedBrightness(const LedBrightness& settings) {
  portENTER_CRITICAL(&ledMux);
  activeLedBrightness = settings;
  ledDitherAcc = 0;
  portEXIT_CRITICAL(&ledMux);
}

LedBrightness getLedBrightness() {
  portENTER_CRITICAL(&ledMux);
  LedBrightness copy = activeLedBrightness;
  portEXIT_CRITICAL(&ledMux);
  return copy;
}

static uint32_t boardLedColor(uint8_t red, uint8_t green, uint8_t blue) {
  return led.Color(green, red, blue);
}

static void stepLed() {
  const unsigned long now = millis();
  if (now - lastLedUpdate < LED_INTERVAL) return;
  lastLedUpdate = now;

  LedBrightness cfg;
  portENTER_CRITICAL(&ledMux);
  cfg = activeLedBrightness;
  portEXIT_CRITICAL(&ledMux);

  if (displayPage == PAGE_GLUCOSE || displayPage == PAGE_GLUCOSE_DETAIL) {
    GlucoseData g = getGlucoseSnapshot();
    g.valid = glucoseIsFresh(g, time(nullptr));
    if (!g.valid) {
      if (now - lastLedLogAt >= 5000) {
        lastLedLogAt = now;
        DISPLAY_LOG_DEBUG("led", "glucose_unavailable");
      }
      led.clear();
      led.show();
      return;
    }
    uint8_t r = 0, green = 0, b = 0;
    if (g.mmolL > 14) { r = 255; }
    else if (g.mmolL < 4) { b = 255; }
    else { green = 255; }
    if (now - lastLedLogAt >= 5000) {
      lastLedLogAt = now;
      DISPLAY_LOG_DEBUG("led", "glucose_color", logField("page", (int)displayPage),
                   logField("color", r ? "red" : b ? "blue" : "green"),
                   logField("brightness", (int)cfg.brightness));
    }
    const bool ditherOn = nextLedDitherOn(cfg.ditherDuty);
    led.setBrightness(ditherOn ? cfg.brightness : 0);
    led.setPixelColor(0, ditherOn ? boardLedColor(r, green, b) : 0);
    led.show();
    return;
  }
  const bool ditherOn = nextLedDitherOn(cfg.ditherDuty);
  led.setBrightness(ditherOn ? cfg.brightness : 0);
  currentHue = ((uint32_t)(now % RAINBOW_PERIOD) * 65535UL) / RAINBOW_PERIOD;

  const uint32_t colour = led.gamma32(led.ColorHSV(currentHue));
  led.setPixelColor(0, ditherOn ? boardLedColor((colour >> 16) & 255, (colour >> 8) & 255, colour & 255) : 0);
  led.show();
}

static void ledTask(void*) {
  const TickType_t period = max<TickType_t>(1, pdMS_TO_TICKS(LED_INTERVAL));
  for (;;) {
    stepLed();
    vTaskDelay(period);
  }
}

void setupLed() {
  DISPLAY_LOG_INFO("led", "initialized", logField("gpio", LED_PIN));
  led.begin();
  // setupScreen() loads persisted brightness before the LED task starts.
  led.clear();
  led.show();
  if (xTaskCreate(ledTask, "LedDither", 4096, nullptr, 3, nullptr) == pdPASS) {
    ledTaskStarted = true;
  } else {
    DISPLAY_LOG_WARN("led", "task_create_failed");
  }
}

void updateLed() {
  if (!ledTaskStarted) stepLed();
}
