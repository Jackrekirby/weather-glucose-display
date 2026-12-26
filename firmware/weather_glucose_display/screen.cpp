#include "station_log.h"
#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include "config.h"
#include "screen.h"
#include "led.h"
#include "time_service.h"
#include "weather.h"
#include "weather_sprites.h"
#include "glucose.h"
#include "history.h"

static Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
static Preferences settingsStore;
static bool oledAvailable = false, screenDimmed = false, oledPanelOn = true;
static bool settingsStoreAvailable = false, settingsDirty = false;
static ScreenBrightness activeScreenBrightness = {OLED_CONTRAST, OLED_VCOMH, OLED_PRECHARGE, OLED_CLOCK_DIV, true};
static ScreenBrightness dimScreenBrightness = {OLED_DIM_CONTRAST, OLED_DIM_VCOMH, OLED_DIM_PRECHARGE, OLED_DIM_CLOCK_DIV, true};
static ScreenBrightness currentScreenBrightness = {OLED_CONTRAST, OLED_VCOMH, OLED_PRECHARGE, OLED_CLOCK_DIV, true};
static uint8_t ledActiveBrightness = LED_BRIGHTNESS;
static uint8_t ledDimBrightness = LED_DIM_BRIGHTNESS;
static uint8_t ledActiveDuty = LED_DITHER_DUTY;
static uint8_t ledDimDuty = LED_DIM_DITHER_DUTY;
static uint32_t dimAfterMs = OLED_DIM_AFTER_MS;
static unsigned long lastDisplayUpdate = 0, lastInteractionAt = 0, buttonChangedAt = 0;
static unsigned long settingsChangedAt = 0;
static int lastButtonRaw = HIGH, buttonStable = HIGH;
static HistoryPoint displayHistory[HISTORY_CAPACITY];
DisplayPage displayPage = PAGE_TIME;
bool startupStatusActive = false;
static unsigned long startupStatusStartedAt = 0;
static uint8_t graphRangeIndex = 3;

static const unsigned long DOUBLE_CLICK_MS = 300UL;
static const unsigned long LONG_PRESS_MS = 650UL;
static const unsigned long SETTINGS_REPEAT_START_MS = 240UL;
static const unsigned long SETTINGS_REPEAT_FAST_MS = 80UL;
static const unsigned long SETTINGS_REPEAT_ACCELERATE_MS = 1800UL;
static const unsigned long SETTINGS_SAVE_DELAY_MS = 1500UL;
static const uint32_t ALWAYS_DIM_SECONDS = 0;
static const uint32_t INFINITE_DIM_AFTER_SECONDS = UINT32_MAX;
static const uint32_t MIN_DIM_AFTER_SECONDS = 1;
static const uint32_t MAX_DIM_AFTER_SECONDS = 300;
static const uint32_t DIM_AFTER_STEP_SECONDS = 1;

enum SettingItem {
  SETTING_ACTIVE_CONTRAST,
  SETTING_ACTIVE_VCOMH,
  SETTING_ACTIVE_PRECHARGE_PHASE1,
  SETTING_ACTIVE_PRECHARGE_PHASE2,
  SETTING_DIM_CONTRAST,
  SETTING_DIM_VCOMH,
  SETTING_DIM_PRECHARGE_PHASE1,
  SETTING_DIM_PRECHARGE_PHASE2,
  SETTING_DIM_AFTER,
  SETTING_LED_ACTIVE_BRIGHTNESS,
  SETTING_LED_DIM_BRIGHTNESS,
  SETTING_LED_ACTIVE_DUTY,
  SETTING_LED_DIM_DUTY,
  MENU_SCREEN_FOLDER,
  MENU_LED_FOLDER,
  MENU_RESET_DEFAULTS,
  MENU_EXIT,
  MENU_BACK
};
enum SettingsFolder { FOLDER_ROOT, FOLDER_SCREEN, FOLDER_LED };
static bool settingsOpen = false, editingSetting = false;
static SettingsFolder settingsFolder = FOLDER_ROOT;
static uint8_t settingPosition = 0;
static uint8_t rootSelection = 0;
static SettingItem settingItem = MENU_SCREEN_FOLDER;
static bool buttonDown = false, buttonLongHandled = false, secondClickCandidate = false;
static bool suppressButtonGesture = false;
static unsigned long buttonPressedAt = 0, nextButtonRepeatAt = 0;
static bool clickPending = false;
static unsigned long clickReleasedAt = 0;

#ifndef OLED_VCOMH
#define OLED_VCOMH 0x40
#endif
#ifndef OLED_PRECHARGE
#define OLED_PRECHARGE 0xF1
#endif
#ifndef OLED_DIM_CONTRAST
#define OLED_DIM_CONTRAST 0
#endif
#ifndef OLED_DIM_VCOMH
#define OLED_DIM_VCOMH 0x00
#endif
#ifndef OLED_DIM_PRECHARGE
#define OLED_DIM_PRECHARGE 0x11
#endif
#ifndef OLED_CLOCK_DIV
#define OLED_CLOCK_DIV 0x80
#endif
#ifndef OLED_DIM_CLOCK_DIV
#define OLED_DIM_CLOCK_DIV 0x80
#endif
#ifndef OLED_DIM_AFTER_MS
#define OLED_DIM_AFTER_MS 10000UL
#endif
#ifndef LED_DITHER_DUTY
#define LED_DITHER_DUTY 255
#endif
#ifndef LED_DIM_DITHER_DUTY
#define LED_DIM_DITHER_DUTY 32
#endif

void setScreenBrightness(const ScreenBrightness& settings) {
  currentScreenBrightness = settings;
  if (!oledAvailable) return;
  display.ssd1306_command(SSD1306_SETCONTRAST);
  display.ssd1306_command(settings.contrast);
  display.ssd1306_command(SSD1306_SETVCOMDETECT);
  display.ssd1306_command(settings.vcomh);
  display.ssd1306_command(SSD1306_SETPRECHARGE);
  display.ssd1306_command(settings.precharge);
  display.ssd1306_command(SSD1306_SETDISPLAYCLOCKDIV);
  display.ssd1306_command(settings.clockDiv);
  if (settings.displayOn != oledPanelOn) {
    display.ssd1306_command(settings.displayOn ? SSD1306_DISPLAYON : SSD1306_DISPLAYOFF);
    oledPanelOn = settings.displayOn;
  }
}

ScreenBrightness getScreenBrightness() {
  return currentScreenBrightness;
}

static void applyOledBrightness(bool dimmed) {
  ScreenBrightness settings = dimmed ? dimScreenBrightness : activeScreenBrightness;
  settings.displayOn = true;
  setScreenBrightness(settings);
  setLedBrightness({dimmed ? ledDimBrightness : ledActiveBrightness, dimmed ? ledDimDuty : ledActiveDuty});
}

static uint8_t prechargePhase1(uint8_t value) {
  return value & 0x0F;
}

static uint8_t prechargePhase2(uint8_t value) {
  return (value >> 4) & 0x0F;
}

static uint8_t composePrecharge(uint8_t phase1, uint8_t phase2) {
  return (uint8_t)((constrain(phase2, 1, 15) << 4) | constrain(phase1, 1, 15));
}

static bool validVcomh(uint8_t value) {
  return value == 0x00 || value == 0x20 || value == 0x30 || value == 0x40;
}

static void saveSettings();
static void drawSettings();
static void handleSingleClick();
static void handleDoubleClick();
static void incrementSetting();

static void drawStartupStatus(const char* phase);

bool screenAvailable() {
  return oledAvailable;
}

static void loadSettings() {
  settingsStoreAvailable = settingsStore.begin("weatherdisplay", false);
  if (!settingsStoreAvailable) {
    ST_LOG_WARN("settings", "storage_unavailable");
    return;
  }

  activeScreenBrightness.contrast = settingsStore.getUChar("ac", activeScreenBrightness.contrast);
  activeScreenBrightness.vcomh = settingsStore.getUChar("av", activeScreenBrightness.vcomh);
  activeScreenBrightness.precharge = settingsStore.getUChar("ap", activeScreenBrightness.precharge);
  dimScreenBrightness.contrast = settingsStore.getUChar("dc", dimScreenBrightness.contrast);
  dimScreenBrightness.vcomh = settingsStore.getUChar("dv", dimScreenBrightness.vcomh);
  dimScreenBrightness.precharge = settingsStore.getUChar("dp", dimScreenBrightness.precharge);
  ledActiveBrightness = settingsStore.getUChar("lb", ledActiveBrightness);
  ledDimBrightness = settingsStore.getUChar("ldb", ledDimBrightness);
  ledActiveDuty = settingsStore.getUChar("la", ledActiveDuty);
  ledDimDuty = settingsStore.getUChar("ld", ledDimDuty);
  const uint32_t dimSeconds = settingsStore.getUInt("dim_s", dimAfterMs / 1000UL);
  if (dimSeconds == ALWAYS_DIM_SECONDS) dimAfterMs = 0;
  else if (dimSeconds == INFINITE_DIM_AFTER_SECONDS) dimAfterMs = UINT32_MAX;
  else dimAfterMs = constrain(dimSeconds, MIN_DIM_AFTER_SECONDS, MAX_DIM_AFTER_SECONDS) * 1000UL;

  if (!validVcomh(activeScreenBrightness.vcomh)) activeScreenBrightness.vcomh = OLED_VCOMH;
  if (!validVcomh(dimScreenBrightness.vcomh)) dimScreenBrightness.vcomh = OLED_DIM_VCOMH;
  if (!prechargePhase1(activeScreenBrightness.precharge) || !prechargePhase2(activeScreenBrightness.precharge))
    activeScreenBrightness.precharge = OLED_PRECHARGE;
  if (!prechargePhase1(dimScreenBrightness.precharge) || !prechargePhase2(dimScreenBrightness.precharge))
    dimScreenBrightness.precharge = OLED_DIM_PRECHARGE;
}

static void saveSettings() {
  if (!settingsDirty) return;
  if (!settingsStoreAvailable) {
    settingsDirty = false;
    return;
  }
  settingsStore.putUChar("ac", activeScreenBrightness.contrast);
  settingsStore.putUChar("av", activeScreenBrightness.vcomh);
  settingsStore.putUChar("ap", activeScreenBrightness.precharge);
  settingsStore.putUChar("dc", dimScreenBrightness.contrast);
  settingsStore.putUChar("dv", dimScreenBrightness.vcomh);
  settingsStore.putUChar("dp", dimScreenBrightness.precharge);
  settingsStore.putUChar("lb", ledActiveBrightness);
  settingsStore.putUChar("ldb", ledDimBrightness);
  settingsStore.putUChar("la", ledActiveDuty);
  settingsStore.putUChar("ld", ledDimDuty);
  const uint32_t dimSeconds = dimAfterMs == 0 ? ALWAYS_DIM_SECONDS
    : dimAfterMs == UINT32_MAX ? INFINITE_DIM_AFTER_SECONDS : dimAfterMs / 1000UL;
  settingsStore.putUInt("dim_s", dimSeconds);
  settingsDirty = false;
  ST_LOG_INFO("settings", "saved");
}

static void markSettingsChanged() {
  settingsDirty = true;
  settingsChangedAt = millis();
  lastInteractionAt = settingsChangedAt;
  applyOledBrightness(screenDimmed);
  lastDisplayUpdate = millis() - DISPLAY_INTERVAL;
}

void setupScreen() {
  loadSettings();
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  ST_LOG_INFO("screen", "init_started", logField("sda", OLED_SDA),
              logField("scl", OLED_SCL), logField("address", OLED_ADDRESS));
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.beginTransmission(OLED_ADDRESS);
  const bool responds = Wire.endTransmission() == 0;
  oledAvailable = responds && display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS, true, false);
  if (oledAvailable) {
    applyOledBrightness(false);
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
  } else {
    ST_LOG_WARN("screen", "init_failed", logField("i2c_responded", responds));
  }
}

void beginStartupStatus() {
  if (BOOT_ANIMATION_ENABLED) {
    startupStatusStartedAt = millis();
    startupStatusActive = oledAvailable;
    if (startupStatusActive) drawStartupStatus("INTERNET");
  }
}

static const SettingItem* menuItems(SettingsFolder folder, uint8_t& count) {
  static const SettingItem rootItems[] = {
    MENU_SCREEN_FOLDER, MENU_LED_FOLDER, SETTING_DIM_AFTER, MENU_RESET_DEFAULTS, MENU_EXIT
  };
  static const SettingItem screenItems[] = {
    SETTING_ACTIVE_CONTRAST, SETTING_ACTIVE_VCOMH,
    SETTING_ACTIVE_PRECHARGE_PHASE1, SETTING_ACTIVE_PRECHARGE_PHASE2,
    SETTING_DIM_CONTRAST, SETTING_DIM_VCOMH,
    SETTING_DIM_PRECHARGE_PHASE1, SETTING_DIM_PRECHARGE_PHASE2, MENU_BACK
  };
  static const SettingItem ledItems[] = {
    SETTING_LED_ACTIVE_BRIGHTNESS, SETTING_LED_DIM_BRIGHTNESS,
    SETTING_LED_ACTIVE_DUTY, SETTING_LED_DIM_DUTY, MENU_BACK
  };
  if (folder == FOLDER_SCREEN) {
    count = sizeof(screenItems) / sizeof(screenItems[0]);
    return screenItems;
  }
  if (folder == FOLDER_LED) {
    count = sizeof(ledItems) / sizeof(ledItems[0]);
    return ledItems;
  }
  count = sizeof(rootItems) / sizeof(rootItems[0]);
  return rootItems;
}

static void setSettingPosition(uint8_t position) {
  uint8_t count;
  const SettingItem* items = menuItems(settingsFolder, count);
  settingPosition = position % count;
  settingItem = items[settingPosition];
  if (settingsFolder == FOLDER_ROOT) rootSelection = settingPosition;
}

static const char* folderTitle() {
  if (settingsFolder == FOLDER_SCREEN) return "SCREEN";
  if (settingsFolder == FOLDER_LED) return "LED";
  return "SETTINGS";
}

static const char* settingLabel(SettingItem item) {
  switch (item) {
    case SETTING_ACTIVE_CONTRAST: return "ACTIVE CONTR";
    case SETTING_ACTIVE_VCOMH: return "ACTIVE VCOMH";
    case SETTING_ACTIVE_PRECHARGE_PHASE1: return "ACTIVE P1";
    case SETTING_ACTIVE_PRECHARGE_PHASE2: return "ACTIVE P2";
    case SETTING_DIM_CONTRAST: return "DIM CONTR";
    case SETTING_DIM_VCOMH: return "DIM VCOMH";
    case SETTING_DIM_PRECHARGE_PHASE1: return "DIM P1";
    case SETTING_DIM_PRECHARGE_PHASE2: return "DIM P2";
    case SETTING_DIM_AFTER: return "DIM AFTER";
    case SETTING_LED_ACTIVE_BRIGHTNESS: return "ACTIVE BRIGHT";
    case SETTING_LED_DIM_BRIGHTNESS: return "DIM BRIGHT";
    case SETTING_LED_ACTIVE_DUTY: return "ACTIVE DUTY";
    case SETTING_LED_DIM_DUTY: return "DIM DUTY";
    case MENU_SCREEN_FOLDER: return "SCREEN >";
    case MENU_LED_FOLDER: return "LED >";
    case MENU_RESET_DEFAULTS: return "RESET DEFAULTS";
    case MENU_EXIT: return "EXIT";
    case MENU_BACK: return "BACK";
    default: return "";
  }
}

static void settingValue(SettingItem item, char* value, size_t capacity) {
  switch (item) {
    case SETTING_ACTIVE_CONTRAST: snprintf(value, capacity, "%u", activeScreenBrightness.contrast); break;
    case SETTING_ACTIVE_VCOMH: snprintf(value, capacity, "0x%02X", activeScreenBrightness.vcomh); break;
    case SETTING_ACTIVE_PRECHARGE_PHASE1: snprintf(value, capacity, "%u", prechargePhase1(activeScreenBrightness.precharge)); break;
    case SETTING_ACTIVE_PRECHARGE_PHASE2: snprintf(value, capacity, "%u", prechargePhase2(activeScreenBrightness.precharge)); break;
    case SETTING_DIM_CONTRAST: snprintf(value, capacity, "%u", dimScreenBrightness.contrast); break;
    case SETTING_DIM_VCOMH: snprintf(value, capacity, "0x%02X", dimScreenBrightness.vcomh); break;
    case SETTING_DIM_PRECHARGE_PHASE1: snprintf(value, capacity, "%u", prechargePhase1(dimScreenBrightness.precharge)); break;
    case SETTING_DIM_PRECHARGE_PHASE2: snprintf(value, capacity, "%u", prechargePhase2(dimScreenBrightness.precharge)); break;
    case SETTING_LED_ACTIVE_BRIGHTNESS: snprintf(value, capacity, "%u", ledActiveBrightness); break;
    case SETTING_LED_DIM_BRIGHTNESS: snprintf(value, capacity, "%u", ledDimBrightness); break;
    case SETTING_LED_ACTIVE_DUTY: snprintf(value, capacity, "%u", ledActiveDuty); break;
    case SETTING_LED_DIM_DUTY: snprintf(value, capacity, "%u", ledDimDuty); break;
    case SETTING_DIM_AFTER:
      if (dimAfterMs == 0) snprintf(value, capacity, "0");
      else if (dimAfterMs == UINT32_MAX) value[0] = '\0';
      else snprintf(value, capacity, "%lus", (unsigned long)(dimAfterMs / 1000UL));
      break;
    default: value[0] = '\0'; break;
  }
}

static void drawInfinity(int x, int y, uint16_t color) {
  static const int8_t px[] = {0, 2, 4, 6, 8, 10, 12, 10, 8, 6, 4, 2, 0};
  static const int8_t py[] = {4, 2, 2, 4, 6, 6, 4, 2, 2, 4, 6, 6, 4};
  for (size_t i = 1; i < sizeof(px) / sizeof(px[0]); ++i)
    display.drawLine(x + px[i - 1], y + py[i - 1], x + px[i], y + py[i], color);
}

static void drawSettings() {
  const unsigned long now = millis();
  if (!oledAvailable || now - lastDisplayUpdate < DISPLAY_INTERVAL) return;
  lastDisplayUpdate = now;
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  if (editingSetting) {
    display.print(F("EDIT "));
    display.print(folderTitle());
  } else {
    display.print(folderTitle());
  }
  uint8_t itemCount;
  const SettingItem* items = menuItems(settingsFolder, itemCount);
  display.setCursor(84, 0);
  display.print((unsigned)settingPosition + 1);
  display.print('/');
  display.print((unsigned)itemCount);

  static const uint8_t visibleRows = 7;
  const uint8_t firstItem = settingPosition >= visibleRows ? settingPosition - visibleRows + 1 : 0;
  for (uint8_t row = 0; row < visibleRows && firstItem + row < itemCount; ++row) {
    const SettingItem item = items[firstItem + row];
    const int y = 8 + row * 8;
    const bool selected = row + firstItem == settingPosition;
    if (selected && editingSetting) {
      display.fillRect(0, y, SCREEN_WIDTH, 8, SSD1306_WHITE);
      display.setTextColor(SSD1306_BLACK);
    } else {
      display.setTextColor(SSD1306_WHITE);
    }
    display.setCursor(0, y);
    display.write(selected ? '>' : ' ');
    display.print(settingLabel(item));
    char value[12];
    settingValue(item, value, sizeof(value));
    if (item == SETTING_DIM_AFTER && dimAfterMs == UINT32_MAX) {
      drawInfinity(104, y, selected && editingSetting ? SSD1306_BLACK : SSD1306_WHITE);
    } else if (value[0]) {
      display.setCursor(98, y);
      display.print(value);
    }
  }
  display.setTextColor(SSD1306_WHITE);
  display.display();
}

static void incrementSetting() {
  if (!editingSetting) return;
  switch (settingItem) {
    case SETTING_ACTIVE_CONTRAST:
      ++activeScreenBrightness.contrast;
      break;
    case SETTING_ACTIVE_VCOMH: {
      const uint8_t choices[] = {0x00, 0x20, 0x30, 0x40};
      uint8_t index = 0;
      while (index < 3 && choices[index] != activeScreenBrightness.vcomh) ++index;
      activeScreenBrightness.vcomh = choices[(index + 1) % 4];
      break;
    }
    case SETTING_ACTIVE_PRECHARGE_PHASE1:
      activeScreenBrightness.precharge = composePrecharge(
        prechargePhase1(activeScreenBrightness.precharge) >= 15 ? 1 : prechargePhase1(activeScreenBrightness.precharge) + 1,
        prechargePhase2(activeScreenBrightness.precharge));
      break;
    case SETTING_ACTIVE_PRECHARGE_PHASE2:
      activeScreenBrightness.precharge = composePrecharge(
        prechargePhase1(activeScreenBrightness.precharge),
        prechargePhase2(activeScreenBrightness.precharge) >= 15 ? 1 : prechargePhase2(activeScreenBrightness.precharge) + 1);
      break;
    case SETTING_DIM_CONTRAST:
      ++dimScreenBrightness.contrast;
      break;
    case SETTING_DIM_VCOMH: {
      const uint8_t choices[] = {0x00, 0x20, 0x30, 0x40};
      uint8_t index = 0;
      while (index < 3 && choices[index] != dimScreenBrightness.vcomh) ++index;
      dimScreenBrightness.vcomh = choices[(index + 1) % 4];
      break;
    }
    case SETTING_DIM_PRECHARGE_PHASE1:
      dimScreenBrightness.precharge = composePrecharge(
        prechargePhase1(dimScreenBrightness.precharge) >= 15 ? 1 : prechargePhase1(dimScreenBrightness.precharge) + 1,
        prechargePhase2(dimScreenBrightness.precharge));
      break;
    case SETTING_DIM_PRECHARGE_PHASE2:
      dimScreenBrightness.precharge = composePrecharge(
        prechargePhase1(dimScreenBrightness.precharge),
        prechargePhase2(dimScreenBrightness.precharge) >= 15 ? 1 : prechargePhase2(dimScreenBrightness.precharge) + 1);
      break;
    case SETTING_LED_ACTIVE_BRIGHTNESS:
      ++ledActiveBrightness;
      break;
    case SETTING_LED_DIM_BRIGHTNESS:
      ++ledDimBrightness;
      break;
    case SETTING_LED_ACTIVE_DUTY:
      ++ledActiveDuty;
      break;
    case SETTING_LED_DIM_DUTY:
      ++ledDimDuty;
      break;
    case SETTING_DIM_AFTER:
      if (dimAfterMs == 0) dimAfterMs = MIN_DIM_AFTER_SECONDS * 1000UL;
      else if (dimAfterMs == UINT32_MAX) dimAfterMs = 0;
      else if (dimAfterMs / 1000UL >= MAX_DIM_AFTER_SECONDS)
        dimAfterMs = UINT32_MAX;
      else dimAfterMs += DIM_AFTER_STEP_SECONDS * 1000UL;
      break;
    default:
      return;
  }
  markSettingsChanged();
}

static void resetSettingsToDefaults() {
  activeScreenBrightness = {OLED_CONTRAST, OLED_VCOMH, OLED_PRECHARGE, OLED_CLOCK_DIV, true};
  dimScreenBrightness = {OLED_DIM_CONTRAST, OLED_DIM_VCOMH, OLED_DIM_PRECHARGE, OLED_DIM_CLOCK_DIV, true};
  ledActiveBrightness = LED_BRIGHTNESS;
  ledDimBrightness = LED_DIM_BRIGHTNESS;
  ledActiveDuty = LED_DITHER_DUTY;
  ledDimDuty = LED_DIM_DITHER_DUTY;
  dimAfterMs = OLED_DIM_AFTER_MS;
  editingSetting = false;
  markSettingsChanged();
  saveSettings();
  ST_LOG_INFO("settings", "reset_to_defaults");
}

static bool isAdjustableSetting(SettingItem item) {
  switch (item) {
    case SETTING_ACTIVE_CONTRAST:
    case SETTING_ACTIVE_VCOMH:
    case SETTING_ACTIVE_PRECHARGE_PHASE1:
    case SETTING_ACTIVE_PRECHARGE_PHASE2:
    case SETTING_DIM_CONTRAST:
    case SETTING_DIM_VCOMH:
    case SETTING_DIM_PRECHARGE_PHASE1:
    case SETTING_DIM_PRECHARGE_PHASE2:
    case SETTING_DIM_AFTER:
    case SETTING_LED_ACTIVE_BRIGHTNESS:
    case SETTING_LED_DIM_BRIGHTNESS:
    case SETTING_LED_ACTIVE_DUTY:
    case SETTING_LED_DIM_DUTY:
      return true;
    default:
      return false;
  }
}

static void handleSingleClick() {
  if (settingsOpen) {
    if (!editingSetting) {
      uint8_t count;
      menuItems(settingsFolder, count);
      setSettingPosition((settingPosition + 1) % count);
      lastDisplayUpdate = millis() - DISPLAY_INTERVAL;
    } else if (settingItem == MENU_RESET_DEFAULTS) {
      resetSettingsToDefaults();
    } else if (isAdjustableSetting(settingItem)) {
      incrementSetting();
    }
    return;
  }
  displayPage = static_cast<DisplayPage>((displayPage + 1) % 4);
  lastDisplayUpdate = millis() - DISPLAY_INTERVAL;
  ST_LOG_INFO("screen", "page_changed", logField("page", (int)displayPage));
}

static void handleDoubleClick() {
  if (settingsOpen) {
    if (editingSetting) {
      editingSetting = false;
      saveSettings();
    } else if (settingsFolder == FOLDER_ROOT) {
      if (settingItem == MENU_SCREEN_FOLDER || settingItem == MENU_LED_FOLDER) {
        rootSelection = settingPosition;
        settingsFolder = settingItem == MENU_SCREEN_FOLDER ? FOLDER_SCREEN : FOLDER_LED;
        setSettingPosition(0);
      } else if (settingItem == SETTING_DIM_AFTER || settingItem == MENU_RESET_DEFAULTS) {
        editingSetting = true;
      } else if (settingItem == MENU_EXIT) {
        saveSettings();
        settingsOpen = false;
        lastInteractionAt = millis();
      }
    } else if (settingItem == MENU_BACK) {
      settingsFolder = FOLDER_ROOT;
      setSettingPosition(rootSelection);
    } else {
      editingSetting = true;
    }
    lastDisplayUpdate = millis() - DISPLAY_INTERVAL;
    return;
  }
  if (displayPage == PAGE_TIME) {
    settingsOpen = true;
    editingSetting = false;
    settingsFolder = FOLDER_ROOT;
    setSettingPosition(0);
    lastDisplayUpdate = millis() - DISPLAY_INTERVAL;
    ST_LOG_INFO("settings", "opened");
  } else if (displayPage == PAGE_GLUCOSE) {
    graphRangeIndex = (graphRangeIndex + 1) % 4;
    lastDisplayUpdate = millis() - DISPLAY_INTERVAL;
    ST_LOG_INFO("screen", "graph_range_changed", logField("hours", (graphRangeIndex == 0) ? 1 : graphRangeIndex == 1 ? 2 : graphRangeIndex == 2 ? 4 : 8));
  }
}

static void handleBrowseLongPress() {
  if (!settingsOpen || editingSetting) return;
  if (settingsFolder == FOLDER_ROOT) {
    saveSettings();
    settingsOpen = false;
    lastInteractionAt = millis();
  } else {
    settingsFolder = FOLDER_ROOT;
    setSettingPosition(rootSelection);
  }
  lastDisplayUpdate = millis() - DISPLAY_INTERVAL;
}

void updateButtonPage() {
  const unsigned long now = millis();
  const int raw = digitalRead(BUTTON_PIN);
  if (raw != lastButtonRaw) {
    lastButtonRaw = raw;
    buttonChangedAt = now;
  }

  const bool shouldDimNow = dimAfterMs == 0 ||
    (dimAfterMs != UINT32_MAX && now - lastInteractionAt >= dimAfterMs);
  if (!startupStatusActive && !screenDimmed && shouldDimNow && oledAvailable) {
    applyOledBrightness(true);
    screenDimmed = true;
  }

  if (now - buttonChangedAt >= BUTTON_DEBOUNCE_MS && raw != buttonStable) {
    buttonStable = raw;
    ST_LOG_DEBUG("button", "state_changed", logField("gpio", BUTTON_PIN),
                 logField("state", raw == LOW ? "pressed" : "released"));
    if (raw == LOW) {
      if (clickPending && buttonChangedAt - clickReleasedAt > DOUBLE_CLICK_MS) {
        clickPending = false;
        handleSingleClick();
      }
      buttonDown = true;
      buttonPressedAt = buttonChangedAt;
      buttonLongHandled = false;
      secondClickCandidate = clickPending && buttonChangedAt - clickReleasedAt <= DOUBLE_CLICK_MS;
      lastInteractionAt = now;
      if (startupStatusActive) startupStatusActive = false;
      if (screenDimmed && dimAfterMs != 0) {
        applyOledBrightness(false);
        screenDimmed = false;
        suppressButtonGesture = true;
        clickPending = false;
        secondClickCandidate = false;
      }
    } else {
      const unsigned long pressDuration = buttonChangedAt - buttonPressedAt;
      buttonDown = false;
      if (suppressButtonGesture) {
        suppressButtonGesture = false;
        clickPending = false;
        secondClickCandidate = false;
      } else if (pressDuration >= LONG_PRESS_MS) {
        if (clickPending) {
          clickPending = false;
          handleSingleClick();
        }
        clickPending = false;
        secondClickCandidate = false;
        if (!buttonLongHandled) {
          buttonLongHandled = true;
          if (settingsOpen && !editingSetting) handleBrowseLongPress();
          else if (settingsOpen && editingSetting && isAdjustableSetting(settingItem)) incrementSetting();
        }
        if (settingsOpen && editingSetting) saveSettings();
      } else if (secondClickCandidate && clickPending) {
        clickPending = false;
        secondClickCandidate = false;
        handleDoubleClick();
      } else {
        clickPending = true;
        clickReleasedAt = buttonChangedAt;
        secondClickCandidate = false;
      }
    }
  }

  if (buttonDown && raw == LOW && !suppressButtonGesture && !buttonLongHandled &&
      now - buttonPressedAt >= LONG_PRESS_MS) {
    if (clickPending) {
      clickPending = false;
      handleSingleClick();
    }
    buttonLongHandled = true;
    if (settingsOpen && !editingSetting) {
      handleBrowseLongPress();
    } else if (settingsOpen && editingSetting && isAdjustableSetting(settingItem)) {
      nextButtonRepeatAt = now + SETTINGS_REPEAT_START_MS;
      incrementSetting();
    }
  } else if (buttonDown && raw == LOW && !suppressButtonGesture && buttonLongHandled &&
             settingsOpen && editingSetting && isAdjustableSetting(settingItem) &&
             now >= nextButtonRepeatAt) {
    incrementSetting();
    const unsigned long heldFor = now - buttonPressedAt;
    nextButtonRepeatAt = now + (heldFor >= SETTINGS_REPEAT_ACCELERATE_MS ? SETTINGS_REPEAT_FAST_MS : SETTINGS_REPEAT_START_MS);
  }

  const bool possibleSecondPress = raw == LOW && buttonChangedAt - clickReleasedAt <= DOUBLE_CLICK_MS;
  if (clickPending && !buttonDown && !possibleSecondPress && now - clickReleasedAt > DOUBLE_CLICK_MS) {
    clickPending = false;
    handleSingleClick();
  }
  if (settingsDirty && now - settingsChangedAt >= SETTINGS_SAVE_DELAY_MS) saveSettings();
}

static void drawTrendArrow(int x, int y, int trend) {
  if (trend < 1 || trend > 5) return;
  // Use an 18x18 tile so cardinal shafts straddle the center equally.
  // Rotate the same symmetric shapes for the other directions.
  auto point = [&](int &px, int &py, bool mirror) {
    if (mirror) {
      if (trend == 2 || trend == 4) {
        int oldX = px; px = 17-py; py = 17-oldX;
      } else py = 17-py;
    }
    if (trend == 5) {
      int oldX = px; px = py; py = 17-oldX;
    } else if (trend == 1 || trend == 2) {
      int oldX = px; px = 17-py; py = oldX;
    }
  };
  auto stroke = [&](int x0, int y0, int x1, int y1, bool mirror) {
    point(x0, y0, mirror); point(x1, y1, mirror);
    display.drawLine(x+x0, y+y0, x+x1, y+y1, SSD1306_WHITE);
  };
  if (trend == 2 || trend == 4) {
    stroke(2,15,15,2,false);
    // The two flanks mirror each other across the diagonal shaft.
    stroke(3,13,14,2,false);
    stroke(3,13,14,2,true);
    // Widen the tail by one pixel on each side of the center.
    stroke(2,14,2,14,false);
    stroke(2,14,2,14,true);
    for (int m = 0; m < 2; ++m) {
      stroke(9,2,15,2,m);
      stroke(9,3,15,3,m);
    }
  } else {
    stroke(1,8,16,8,false);
    stroke(1,9,16,9,false);
    for (int m = 0; m < 2; ++m) {
      stroke(10,2,16,8,m);
      stroke(10,3,16,9,m);
    }
  }
}

static void drawWeatherIcon(int code, int x, int y) {
  display.drawBitmap(x, y, WEATHER_SPRITES[weatherIconForCode(code)], 20, 20, SSD1306_WHITE);
}

// Keep long weather ranges on one line by reducing inter-character spacing.
static void drawCenteredWeatherRow(const char* text, int y) {
  const int length = strlen(text);
  if (!length) return;
  const int advance = min(6, max(4, SCREEN_WIDTH / length));
  int x = (SCREEN_WIDTH - (length * advance - 1)) / 2;
  for (int i = 0; i < length; ++i) {
    display.setCursor(x, y);
    display.write(text[i]);
    x += advance;
  }
}

static void drawStartupStatus(const char* phase) {
  if (!oledAvailable) {
    return;
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  // Twelve 2x2 perimeter dots; three adjacent dark dots form the moving gap.
  // Derive phase from uptime so it continues across setup phase changes.
  const int sx=116, sy=0;
  const int px[12]={0,2,4,6,6,6,6,4,2,0,0,0};
  const int py[12]={0,0,0,0,2,4,6,6,6,6,4,2};
  const int gap=(millis()/120UL)%12;
  for(int i=0;i<12;i++) {
    const int fromGap=(i-gap+12)%12;
    if(fromGap>=0 && fromGap<3) continue;
    display.fillRect(sx+px[i],sy+py[i],2,2,SSD1306_WHITE);
  }

  display.setTextSize(1);
  display.setCursor(4, 3);
  display.print((millis() - startupStatusStartedAt) / 1000UL);
  display.print(F("s"));

  display.drawLine(4, 13, 123, 13, SSD1306_WHITE);

  display.setCursor(5, 17);
  display.print(F("INTERNET"));
  display.setCursor(85, 17);
  display.print(internetReady ? F("READY") : F("PENDING"));

  display.setCursor(5, 28);
  display.print(F("TIME"));
  display.setCursor(85, 28);
  display.print(timeReady ? F("READY") : F("PENDING"));

  display.setCursor(5, 39);
  display.print(F("WEATHER"));
  display.setCursor(85, 39);
  display.print(weatherReady ? F("READY") : F("PENDING"));

  display.setCursor(5, 50);
  display.print(F("LIBRE LINKUP"));
  display.setCursor(85, 50);
  display.print(glucoseIsReady() ? F("READY") : F("PENDING"));

  // Invert the label of the phase currently being checked.
  if (strcmp(phase, "INTERNET") == 0) {
    display.fillRect(0, 16, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "TIME") == 0) {
    display.fillRect(0, 27, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "WEATHER") == 0) {
    display.fillRect(0, 38, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  } else if (strcmp(phase, "GLUCOSE") == 0) {
    display.fillRect(0, 49, SCREEN_WIDTH, 10, SSD1306_INVERSE);
  }

  display.display();
}

static void updateStartupStatus() {
  static unsigned stage = 0;
  static unsigned long stageStarted = 0, lastFrame = 0;
  const char* phases[] = {"INTERNET", "TIME", "WEATHER", "GLUCOSE"};
  const bool states[] = {internetReady, timeReady, weatherReady, glucoseIsReady()};
  const unsigned long limits[] = {STARTUP_WIFI_TIMEOUT, STARTUP_TIME_TIMEOUT,
                                  STARTUP_WEATHER_TIMEOUT, STARTUP_GLUCOSE_TIMEOUT};
  const unsigned long now = millis();
  if (!stageStarted) stageStarted = now;
  while (stage < 4 && (states[stage] || now - stageStarted >= limits[stage])) {
    ST_LOG_INFO("startup", "phase_finished", logField("phase", phases[stage]),
                logField("status", states[stage] ? "ready" : "timeout"));
    ++stage;
    stageStarted = now;
    lastFrame = 0;
  }
  if (stage == 4) {
    startupStatusActive = false;
    lastInteractionAt = now;
    lastDisplayUpdate = now - DISPLAY_INTERVAL;
    return;
  }
  if (!lastFrame || now - lastFrame >= 100) {
    drawStartupStatus(phases[stage]);
    lastFrame = now;
  }
}

// Combine trace segments before clearing the surrounding grid and painting.
static const int GRAPH_WIDTH = 74, GRAPH_HEIGHT = 64;
static uint8_t graphTraceMask[GRAPH_WIDTH * ((GRAPH_HEIGHT + 7) / 8)];

static void markGraphPixel(int x, int y) {
  if (x < 0 || x >= GRAPH_WIDTH || y < 0 || y >= GRAPH_HEIGHT) return;
  graphTraceMask[x * ((GRAPH_HEIGHT + 7) / 8) + y / 8] |= uint8_t(1U << (y % 8));
}

static void markGraphStroke(int x0, int y0, int x1, int y1, int radius) {
  const bool steep = abs(y1 - y0) > abs(x1 - x0);
  int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int error = dx + dy;
  for (;;) {
    for (int offset = -radius; offset <= radius; ++offset)
      markGraphPixel(x0 + (steep ? offset : 0), y0 + (steep ? 0 : offset));
    if (x0 == x1 && y0 == y1) break;
    const int twice = 2 * error;
    if (twice >= dy) { error += dy; x0 += sx; }
    if (twice <= dx) { error += dx; y0 += sy; }
  }
}

static void updateDisplay() {
  const unsigned long now = millis();
  if (now - lastDisplayUpdate < DISPLAY_INTERVAL || !oledAvailable) return;
  lastDisplayUpdate = now;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);

  if (displayPage == PAGE_TIME) {
    struct tm local;
    char clockText[9] = "--:--:--", dateText[24] = "Waiting for time";
    if (getLocalTime(&local, 0)) {
      strftime(clockText, sizeof(clockText), "%H:%M:%S", &local);
      strftime(dateText, sizeof(dateText), "%a %d %b", &local);
    }
    const int clockWidth=6*17+2*8;
    int clockX=(SCREEN_WIDTH-clockWidth)/2;
    display.setTextSize(3);
    for (int i=0; clockText[i]; ++i) {
      if (clockText[i] == ':') {
        display.fillRect(clockX+2,20,3,3,SSD1306_WHITE);
        display.fillRect(clockX+2,29,3,3,SSD1306_WHITE);
        clockX += 8;
      } else {
        display.setCursor(clockX,14); display.write(clockText[i]);
        clockX += 17;
      }
    }
    display.setTextSize(strlen(dateText)>10 ? 1 : 2);
    int16_t x,y; uint16_t w,h;
    display.getTextBounds(dateText,0,0,&x,&y,&w,&h);
    display.setCursor((SCREEN_WIDTH-w)/2,42); display.print(dateText);
    display.display(); return;
  }

  if (displayPage == PAGE_WEATHER) {
    WeatherData w = getWeatherSnapshot();
    if (!w.valid) { display.setCursor(0,0); display.print(F("Weather unavailable")); }
    else {
      drawWeatherIcon(w.code, 3, 3);
      char temp[12]; snprintf(temp,sizeof(temp),"%.1f",w.temperature);
      int textSize = strlen(temp)*18+26 <= SCREEN_WIDTH-26 ? 3 : 2;
      display.setTextSize(textSize);
      int tempWidth=strlen(temp)*6*textSize+8+6*textSize;
      int tempX=26+(SCREEN_WIDTH-26-tempWidth)/2;
      int tempY=textSize == 3 ? 4 : 8;
      display.setCursor(tempX,tempY); display.print(temp);
      int degreeX=display.getCursorX();
      display.drawCircle(degreeX+3,tempY+2,2,SSD1306_WHITE);
      display.setCursor(degreeX+8,tempY); display.print(F("C"));
      const char* sky=getWeatherDescription(w.code);
      display.setTextSize(1);
      display.setCursor((SCREEN_WIDTH-(int)strlen(sky)*6)/2,28); display.print(sky);
      int lo=(int)roundf(w.min12), hi=(int)roundf(w.max12);
      int rainLo=(int)roundf(w.rainMin12), rainHi=(int)roundf(w.rainMax12);
      char tempRange[16], rainRange[16], rainNow[16], windNow[20], windRange[24];
      if (lo==hi) snprintf(tempRange,sizeof(tempRange),"%dC",lo);
      else snprintf(tempRange,sizeof(tempRange),"%d-%dC",lo,hi);
      if (!w.rainAvailable) snprintf(rainRange,sizeof(rainRange),"--%%");
      else if (rainLo==rainHi) snprintf(rainRange,sizeof(rainRange),"%d%%",rainLo);
      else snprintf(rainRange,sizeof(rainRange),"%d-%d%%",rainLo,rainHi);
      if (w.rainNowAvailable) snprintf(rainNow,sizeof(rainNow),"%d%%",(int)roundf(w.rainNow));
      else snprintf(rainNow,sizeof(rainNow),"--%%");
      if (w.windNowAvailable) snprintf(windNow,sizeof(windNow),"%dmph",(int)roundf(w.windNow));
      else snprintf(windNow,sizeof(windNow),"--mph");
      if (!w.windRangeAvailable) snprintf(windRange,sizeof(windRange),"--mph");
      else {
        int a=(int)roundf(w.windMin12), b=(int)roundf(w.windMax12);
        if (a==b) snprintf(windRange,sizeof(windRange),"%dmph",a);
        else snprintf(windRange,sizeof(windRange),"%d-%dmph",a,b);
      }
      char currentRow[40], summary[64];
      snprintf(currentRow,sizeof(currentRow),"%s %s",rainNow,windNow);
      snprintf(summary,sizeof(summary),"%s %s %s",tempRange,rainRange,windRange);
      drawCenteredWeatherRow(currentRow,38);
      drawCenteredWeatherRow(summary,54);
    }
    display.display(); return;
  }

  GlucoseData g = getGlucoseSnapshot();
  // A reading is usable only while its measurement time is recent.
  g.valid = glucoseIsFresh(g, time(nullptr));
  const time_t nowEpoch = time(nullptr);
  size_t count = copyRecentHistory(displayHistory, HISTORY_CAPACITY, nowEpoch);
  if (displayPage == PAGE_GLUCOSE_DETAIL) {
    display.setTextSize(3);
    char reading[16];
    if (g.valid) snprintf(reading,sizeof(reading),"%.1f",g.mmolL);
    else snprintf(reading,sizeof(reading),"--.-");
    int16_t bx,by; uint16_t bw,bh;
    display.getTextBounds(reading,0,0,&bx,&by,&bw,&bh);
    const int arrowSpace = g.valid && g.trend >= 1 && g.trend <= 5 ? 21 : 0;
    int readingX=(SCREEN_WIDTH-(int)bw-arrowSpace)/2;
    display.setCursor(readingX,0); display.print(reading);
    if (arrowSpace) drawTrendArrow(readingX + bw + 4, 1, g.trend);
    display.setTextSize(2);
    const int ages[] = {5,15};
    const time_t reference=g.valid && g.timestamp > 0 ? g.timestamp : nowEpoch;
    for (int a=0; a<2; ++a) {
      const time_t target=reference-ages[a]*60;
      int best=-1;
      // Require a distinct earlier measurement within two minutes of the target.
      long distance=121;
      for (size_t i=0; i<count; ++i) {
        if ((time_t)displayHistory[i].epoch >= reference) continue;
        long delta=labs((long)((time_t)displayHistory[i].epoch-target));
        if (delta<distance) { distance=delta; best=(int)i; }
      }
      display.setCursor(8+a*64,32);
      if (best>=0) display.print(displayHistory[best].tenths/10.0f,1);
      else display.print(F("--.-"));
    }
    uint32_t secondsLeft;
    char countdown[16]="--s";
    if (glucoseCountdown(secondsLeft)) snprintf(countdown,sizeof(countdown),"%lus", (unsigned long)secondsLeft);
    display.setTextSize(1);
    display.setCursor((SCREEN_WIDTH-(int)strlen(countdown)*6)/2,54);
    display.print(countdown);
    display.display(); return;
  }
  const unsigned long requestedHours = graphRangeIndex == 0 ? 1 : graphRangeIndex == 1 ? 2 : graphRangeIndex == 2 ? 4 : 8;
  time_t firstEpoch = nowEpoch;
  if (count) firstEpoch = displayHistory[0].epoch;
  const unsigned long availableSpan = nowEpoch > firstEpoch ? nowEpoch - firstEpoch : 0;
  const unsigned long availableHours = availableSpan < 3600UL ? 1
    : availableSpan < 2UL * 3600UL ? 2
    : availableSpan < 4UL * 3600UL ? 4 : 8;
  const unsigned long hours = min(requestedHours, availableHours);
  const unsigned long seconds = hours * 3600UL;
  const int gx=0, gy=0, gw=73, gh=63;
  const time_t graphStart=nowEpoch-seconds;

  // Draw interior grid lines at quarter intervals.
  for (int i = 1; i < 4; ++i) {
    display.drawFastVLine(gx + i * (gw + 1) / 4, gy, gh + 1, SSD1306_WHITE);
    display.drawFastHLine(gx, gy + i * (gh + 1) / 4, gw + 1, SSD1306_WHITE);
  }
  // Build the complete trace before clearing its surrounding grid.
  {
    const int radius = 1;
    memset(graphTraceMask, 0, sizeof(graphTraceMask));
    for (size_t i = 0; i < count; ++i) {
      if (displayHistory[i].epoch < graphStart) continue;
      int x = (int)(((int64_t)displayHistory[i].epoch - graphStart) * gw / seconds);
      int y = gh - (int)lroundf(displayHistory[i].tenths * gh / 200.0f);
      x = constrain(x, 0, gw);
      y = constrain(y, 0, gh);
      markGraphStroke(x, y, x, y, radius);
      if (i && displayHistory[i - 1].epoch >= graphStart &&
          historyPointsAreAdjacent(displayHistory[i - 1].epoch, displayHistory[i].epoch)) {
        int px = (int)(((int64_t)displayHistory[i - 1].epoch - graphStart) * gw / seconds);
        int py = gh - (int)lroundf(displayHistory[i - 1].tenths * gh / 200.0f);
        markGraphStroke(constrain(px, 0, gw), constrain(py, 0, gh), x, y, radius);
      }
    }
    // Clear three pixels in every direction around each trace pixel.
    for (int x = 0; x < GRAPH_WIDTH; ++x) {
      for (int y = 0; y < GRAPH_HEIGHT; ++y) {
        if (!(graphTraceMask[x * ((GRAPH_HEIGHT + 7) / 8) + y / 8] & (1U << (y % 8)))) continue;
        const int left = max(0, x - 3), right = min(gw, x + 3);
        const int top = max(0, y - 3), bottom = min(gh, y + 3);
        display.fillRect(gx + left, gy + top, right - left + 1, bottom - top + 1, SSD1306_BLACK);
      }
    }
    // Paint the entire trace after all clearing is finished.
    for (int x = 0; x < GRAPH_WIDTH; ++x) {
      for (int y = 0; y < GRAPH_HEIGHT; ++y) {
        if (graphTraceMask[x * ((GRAPH_HEIGHT + 7) / 8) + y / 8] & (1U << (y % 8)))
          display.drawPixel(gx + x, gy + y, SSD1306_WHITE);
      }
    }
  }
  // Information column to the right of the full-height plot.
  display.setTextSize(2);
  display.setCursor(78,2);
  if (g.valid) display.print(g.mmolL,1); else display.print(F("--.-"));
  display.setTextSize(1);
  if (g.valid) drawTrendArrow(94, 18, g.trend);
  display.setCursor(78,38); display.print(hours); display.print(F("h"));
  display.setCursor(78,47); display.print(F("0-20"));
  char countdown[16]="--s";
  uint32_t secondsLeft;
  if (glucoseCountdown(secondsLeft)) snprintf(countdown,sizeof(countdown),"%lus", (unsigned long)secondsLeft);
  display.setCursor(78,56); display.print(countdown);
  display.display();
}

void updateScreen() {
  if (startupStatusActive) updateStartupStatus();
  else if (settingsOpen) drawSettings();
  else updateDisplay();
}
