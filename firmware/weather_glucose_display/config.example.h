// Copy to config.h and fill in the four local credential fields. Keep config.h ignored by Git.
#ifndef CONFIG_H
#define CONFIG_H

// ==========================================
// J KIRBY WEATHER STATION
// CONFIGURATION
// ==========================================

// Wi-Fi credentials
#define WIFI_SSID       ""
#define WIFI_PASSWORD   ""

// Allow Wi-Fi startup and automatic reconnection to complete before retrying.
#define WIFI_RECONNECT_DELAY_MS 30000UL

// Weather location: Oxford, UK
#define WEATHER_LATITUDE  51.7520
#define WEATHER_LONGITUDE -1.2577

// Timezone: UK GMT / BST
#define TIMEZONE "GMT0BST,M3.5.0/1,M10.5.0/2"

// ==========================================
// HARDWARE
// ==========================================

// RGB LED
#define LED_PIN          8
#define LED_COUNT        1

// OLED I2C
#define OLED_SDA         6
#define OLED_SCL         7
#define SCREEN_WIDTH     128
#define SCREEN_HEIGHT    64
#define OLED_ADDRESS     0x3C

// ==========================================
// LED SETTINGS
// ==========================================

#define LED_BRIGHTNESS      1
#define LED_DIM_BRIGHTNESS  LED_BRIGHTNESS
#define LED_DITHER_DUTY     255
#define LED_DIM_DITHER_DUTY 32
#define RAINBOW_PERIOD      2000UL
#define LED_INTERVAL        1UL

// ==========================================
// DISPLAY SETTINGS
// ==========================================

#define DISPLAY_INTERVAL 500UL
#define OLED_CONTRAST    128  // 0 (dimmest) to 255 (brightest)
#define OLED_VCOMH           0x40 // Normal VCOMH deselect level (0x00, 0x20, 0x30, 0x40)
#define OLED_PRECHARGE       0xF1 // Normal pre-charge period (Phase 2 | Phase 1)
#define OLED_CLOCK_DIV       0x80 // Normal display clock divide / oscillator (~100 Hz)
#define OLED_DIM_CONTRAST    0
#define OLED_DIM_VCOMH       0x00
#define OLED_DIM_PRECHARGE   0xF1
#define OLED_DIM_CLOCK_DIV   0x80
#define OLED_DIM_AFTER_MS    10000UL
#define BUTTON_PIN       5
#define BUTTON_DEBOUNCE_MS 35UL

// ==========================================
// WEATHER SETTINGS
// ==========================================

// Refresh after a successful reading.
#define WEATHER_INTERVAL      600000UL

// Retry sooner after Wi-Fi or API failures.
#define WEATHER_RETRY_INTERVAL 15000UL

// HTTP timeout in milliseconds.
#define WEATHER_TIMEOUT       10000UL

// LibreLinkUp (unofficial API). Set these in your local config.h only.
// Examples: https://api-eu.libreview.io, https://api-us.libreview.io
#define LIBRELINKUP_EMAIL       ""
#define LIBRELINKUP_PASSWORD    ""
#define LIBRELINKUP_BASE_URL    "https://api-eu.libreview.io"
#define LIBRELINKUP_INTERVAL    60000UL
#define LIBRELINKUP_RETRY       15000UL
#define LIBRELINKUP_RATE_LIMIT_RETRY 300000UL
#define LIBRELINKUP_TIMEOUT     12000UL
#define LIBRELINKUP_STALE_MS    600000UL

// Maximum time the startup status screen waits for each service.
#define STARTUP_WIFI_TIMEOUT    20000UL
#define STARTUP_TIME_TIMEOUT    15000UL
#define STARTUP_WEATHER_TIMEOUT 25000UL
#define STARTUP_GLUCOSE_TIMEOUT 25000UL

// Log level 0=debug, 1=info, 2=warn, 3=error.
#define STATION_LOG_LEVEL 1

// Runtime diagnostic summary interval after the first minute.
#define DIAGNOSTICS_INTERVAL_MS 30000UL

// ==========================================
// BOOT ANIMATION SETTINGS
// ==========================================

#define BOOT_ANIMATION_ENABLED true

#endif
