#include "station_log.h"
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>
#include <string.h>
#include <time.h>
#include "config.h"
#include "screen.h"
#include "time_service.h"
#include "weather.h"
#include "glucose.h"
#include "history.h"

static Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
static bool oledAvailable = false, screenDimmed = false;
static unsigned long lastDisplayUpdate = 0, lastInteractionAt = 0, buttonChangedAt = 0;
static int lastButtonRaw = HIGH, buttonStable = HIGH;
static HistoryPoint displayHistory[HISTORY_CAPACITY];
DisplayPage displayPage = PAGE_TIME;
bool startupStatusActive = false;
static unsigned long startupStatusStartedAt = 0;

#ifndef OLED_DIM_CONTRAST
#define OLED_DIM_CONTRAST 1
#endif
#ifndef OLED_DIM_AFTER_MS
#define OLED_DIM_AFTER_MS 30000UL
#endif

static void drawStartupStatus(const char* phase, int spinnerFrame);

bool screenAvailable() {
  return oledAvailable;
}

void setupScreen() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  ST_LOG_INFO("screen", "init_started", logField("sda", OLED_SDA),
              logField("scl", OLED_SCL), logField("address", OLED_ADDRESS));
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.beginTransmission(OLED_ADDRESS);
  const bool responds = Wire.endTransmission() == 0;
  oledAvailable = responds && display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS, true, false);
  if (oledAvailable) {
    display.ssd1306_command(SSD1306_SETCONTRAST);
    display.ssd1306_command(constrain(OLED_CONTRAST, 0, 255));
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
    if (startupStatusActive) drawStartupStatus("INTERNET", 0);
  }
}

void updateButtonPage() {
  const unsigned long now = millis();
  const int raw = digitalRead(BUTTON_PIN);
  if (raw != lastButtonRaw) {
    lastButtonRaw = raw;
    buttonChangedAt = now;
  }
  if (!startupStatusActive && !screenDimmed && now - lastInteractionAt >= OLED_DIM_AFTER_MS && oledAvailable) {
    display.ssd1306_command(SSD1306_SETCONTRAST);
    display.ssd1306_command(constrain(OLED_DIM_CONTRAST, 0, 255));
    screenDimmed = true;
  }
  if (now - buttonChangedAt < BUTTON_DEBOUNCE_MS || raw == buttonStable) return;
  buttonStable = raw;
  ST_LOG_DEBUG("button", "state_changed", logField("gpio", BUTTON_PIN),
               logField("state", raw == LOW ? "pressed" : "released"));
  if (raw == LOW) {
    lastInteractionAt = now;
    if (startupStatusActive) {
      startupStatusActive = false;
    }
    if (screenDimmed) {
      if (oledAvailable) {
        display.ssd1306_command(SSD1306_SETCONTRAST);
        display.ssd1306_command(constrain(OLED_CONTRAST, 1, 255));
      }
      screenDimmed = false;
      return;
    }
    displayPage = static_cast<DisplayPage>((displayPage + 1) % 4);
    lastDisplayUpdate = now - DISPLAY_INTERVAL;
    ST_LOG_INFO("screen", "page_changed", logField("page", (int)displayPage));
  }
}

static void drawTrendArrow(int x, int y, int trend) {
  int bx=x+9, by=y+8, tx=x+9, ty=y;
  if (trend == 1) { ty=y+16; by=y+8; }
  else if (trend == 2) { bx=x+7; by=y+6; tx=x+16; ty=y+15; }
  else if (trend == 3) { bx=x+2; by=y+8; tx=x+16; ty=y+8; }
  else if (trend == 4) { bx=x+7; by=y+10; tx=x+16; ty=y+1; }
  else if (trend != 5) { display.drawCircle(x+9,y+8,5,SSD1306_WHITE); return; }
  display.drawLine(bx, by, tx, ty, SSD1306_WHITE);
  if (trend == 3) display.fillTriangle(tx,ty,tx-5,ty-4,tx-5,ty+4,SSD1306_WHITE);
  else if (trend == 2 || trend == 4) {
    const int sign = trend == 2 ? 1 : -1;
    display.fillTriangle(tx,ty,tx-6,ty,tx,ty-sign*6,SSD1306_WHITE);
  } else {
    const int sign = (trend == 1) ? 1 : -1;
    display.fillTriangle(tx,ty,tx-5,ty-sign*5,tx+5,ty-sign*5,SSD1306_WHITE);
  }
}

static void drawTinyWeather(int code, int x, int y) {
  if (code == 0 || code == 1) {
    display.drawCircle(x+4,y+4,3,SSD1306_WHITE);
    display.drawLine(x+4,y,x+4,y+1,SSD1306_WHITE);
    display.drawLine(x+4,y+7,x+4,y+9,SSD1306_WHITE);
    display.drawLine(x,y+4,x+1,y+4,SSD1306_WHITE);
    display.drawLine(x+7,y+4,x+9,y+4,SSD1306_WHITE);
  } else {
    display.drawCircle(x+4,y+4,3,SSD1306_WHITE);
    display.drawCircle(x+7,y+5,3,SSD1306_WHITE);
    display.drawLine(x+2,y+7,x+8,y+7,SSD1306_WHITE);
    if ((code>=51&&code<=67)||(code>=80&&code<=82)) {
      display.drawLine(x+3,y+8,x+2,y+10,SSD1306_WHITE);
      display.drawLine(x+7,y+8,x+6,y+10,SSD1306_WHITE);
    }
  }
}

static void drawStartupStatus(const char* phase, int spinnerFrame) {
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
    drawStartupStatus(phases[stage], 0);
    lastFrame = now;
  }
}

// A separate mask makes overlapping trace segments invert the grid only once.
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
      drawTinyWeather(w.code, 4, 8);
      char temp[12]; snprintf(temp,sizeof(temp),"%.1f",w.temperature);
      display.setTextSize(3);
      int tempWidth=strlen(temp)*18+17, tempX=(SCREEN_WIDTH-tempWidth)/2;
      display.setCursor(tempX,4); display.print(temp);
      int degreeX=display.getCursorX();
      display.drawCircle(degreeX+3,6,2,SSD1306_WHITE);
      display.setCursor(degreeX+8,4); display.print(F("C"));
      const char* sky=getWeatherDescription(w.code);
      const int skySize=strlen(sky)<=10 ? 2 : 1;
      display.setTextSize(skySize);
      int skyWidth=strlen(sky)*6*skySize;
      display.setCursor((SCREEN_WIDTH-skyWidth)/2,29); display.print(sky);
      int lo=(int)roundf(w.min12), hi=(int)roundf(w.max12);
      int rainLo=(int)roundf(w.rainMin12), rainHi=(int)roundf(w.rainMax12);
      char tempRange[16], rainRange[16];
      if (lo==hi) snprintf(tempRange,sizeof(tempRange),"%d",lo);
      else snprintf(tempRange,sizeof(tempRange),"%d-%d",lo,hi);
      if (!w.rainAvailable) snprintf(rainRange,sizeof(rainRange),"--%%");
      else if (rainLo==rainHi) snprintf(rainRange,sizeof(rainRange),"%d%%",rainLo);
      else snprintf(rainRange,sizeof(rainRange),"%d-%d%%",rainLo,rainHi);
      display.setTextSize(1); display.setCursor(4,55); display.print(tempRange);
      int degreeSmall=display.getCursorX();
      display.drawCircle(degreeSmall+2,56,1,SSD1306_WHITE);
      display.setCursor(degreeSmall+5,55); display.print(F("C"));
      display.setCursor(SCREEN_WIDTH-4-strlen(rainRange)*6,55); display.print(rainRange);
    }
    display.display(); return;
  }

  GlucoseData g = getGlucoseSnapshot();
  // A reading is usable only while its measurement time is recent.
  g.valid = glucoseIsFresh(g, time(nullptr));
  const time_t nowEpoch = time(nullptr);
  time_t firstEpoch = nowEpoch;
  size_t count = copyRecentHistory(displayHistory, HISTORY_CAPACITY, nowEpoch);
  if (displayPage == PAGE_GLUCOSE_DETAIL) {
    display.setTextSize(3);
    char reading[16];
    if (g.valid) snprintf(reading,sizeof(reading),"%.1f",g.mmolL);
    else snprintf(reading,sizeof(reading),"--.-");
    int16_t bx,by; uint16_t bw,bh;
    display.getTextBounds(reading,0,0,&bx,&by,&bw,&bh);
    int readingX=(SCREEN_WIDTH-(int)bw)/2;
    display.setCursor(readingX,0); display.print(reading);
    int arrowX=readingX+bw+4;
    if (g.valid && g.trend == 3) display.fillRect(arrowX,10,9,2,SSD1306_WHITE);
    else if (g.valid && g.trend >= 1 && g.trend <= 5) {
      bool up=g.trend >= 4;
      int n=(g.trend == 1 || g.trend == 5) ? 2 : 1;
      for (int c=0; c<n; ++c) {
        int y=n == 2 ? c*10+1 : 6;
        for (int t=0; t<2; ++t) {
          int tip=up ? y+t : y+7-t;
          int end=up ? y+7+t : y-t;
          display.drawLine(arrowX,end,arrowX+4,tip,SSD1306_WHITE);
          display.drawLine(arrowX+4,tip,arrowX+8,end,SSD1306_WHITE);
        }
      }
    }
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
  if (count) firstEpoch = displayHistory[0].epoch;
  const unsigned long span = nowEpoch > firstEpoch ? nowEpoch-firstEpoch : 0;
  const unsigned long hours = span >= 4*3600 ? 8 : span >= 2*3600 ? 4 : span >= 3600 ? 2 : 1;
  const unsigned long seconds = hours*3600UL;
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
  if (g.valid && g.trend >= 1 && g.trend <= 5) {
    bool up=g.trend >= 4;
    int n=(g.trend == 1 || g.trend == 5) ? 2 : 1;
    if (g.trend == 3) display.fillRect(96,25,12,2,SSD1306_WHITE);
    else for (int c=0; c<n; ++c) {
      int y=20+c*7, tip=up ? y : y+5, end=up ? y+5 : y;
      display.drawLine(96,end,102,tip,SSD1306_WHITE);
      display.drawLine(102,tip,108,end,SSD1306_WHITE);
    }
  }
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
  else updateDisplay();
}
