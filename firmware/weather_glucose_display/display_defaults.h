// Hardware and service defaults. Credentials and weather location are entered on the phone page.
#ifndef DISPLAY_DEFAULTS_H
#define DISPLAY_DEFAULTS_H

#define WIFI_RECONNECT_DELAY_MS 30000UL

// Device clock timezone (POSIX TZ format).
#define TIMEZONE "GMT0BST,M3.5.0/1,M10.5.0/2"

// Hardware
#define LED_PIN          8
#define LED_COUNT        1
#define OLED_SDA         6
#define OLED_SCL         7
#define SCREEN_WIDTH     128
#define SCREEN_HEIGHT    64
#define OLED_ADDRESS     0x3C
#define BUTTON_PIN       5
#define BUTTON_DEBOUNCE_MS 35UL

// LED and display defaults
#define LED_BRIGHTNESS      1
#define LED_DIM_BRIGHTNESS  LED_BRIGHTNESS
#define LED_DITHER_DUTY     255
#define LED_DIM_DITHER_DUTY 32
#define RAINBOW_PERIOD      2000UL
#define LED_INTERVAL        1UL
#define DISPLAY_INTERVAL    500UL
#define OLED_CONTRAST       128
#define OLED_VCOMH          0x40
#define OLED_PRECHARGE      0xF1
#define OLED_CLOCK_DIV      0x80
#define OLED_DIM_CONTRAST   0
#define OLED_DIM_VCOMH      0x00
#define OLED_DIM_PRECHARGE  0x1F
#define OLED_DIM_CLOCK_DIV  0x80
#define OLED_DIM_AFTER_MS   10000UL

// Weather and LibreLinkUp polling defaults
#define WEATHER_INTERVAL          600000UL
#define WEATHER_RETRY_INTERVAL     15000UL
#define WEATHER_TIMEOUT           10000UL
#define LIBRELINKUP_BASE_URL_DEFAULT "https://api-eu.libreview.io"
#define LIBRELINKUP_INTERVAL       60000UL
#define LIBRELINKUP_RETRY          15000UL
#define LIBRELINKUP_RATE_LIMIT_RETRY 300000UL
#define LIBRELINKUP_TIMEOUT        12000UL
#define LIBRELINKUP_STALE_MS       600000UL

// Startup and diagnostics
#define STARTUP_WIFI_TIMEOUT    20000UL
#define STARTUP_TIME_TIMEOUT    15000UL
#define STARTUP_WEATHER_TIMEOUT 25000UL
#define STARTUP_GLUCOSE_TIMEOUT 25000UL
#define DISPLAY_LOG_LEVEL       1
#define DIAGNOSTICS_INTERVAL_MS 30000UL
#define BOOT_ANIMATION_ENABLED  true

#endif
