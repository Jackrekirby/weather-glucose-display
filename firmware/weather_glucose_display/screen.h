#ifndef SCREEN_H
#define SCREEN_H
#include <Arduino.h>
enum DisplayPage { PAGE_TIME, PAGE_WEATHER, PAGE_GLUCOSE, PAGE_GLUCOSE_DETAIL };
extern DisplayPage displayPage;
extern bool startupStatusActive;
void setupScreen();
bool screenAvailable();
void beginStartupStatus();
void updateButtonPage();
void updateScreen();
#endif
