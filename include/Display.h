#pragma once


#include <U8g2lib.h>
#include "Weather.h"

void initDisplay();

void drawClock(
    const char* timeText,
    const char* dateText,
    bool wifiConnected,
    bool bleConnected
);

void drawWeather(const WeatherData& weather);
void drawMessage(const char* message);
void drawLoading(const char* message);
void drawStartupGreeting(const char* status);

U8G2& getDisplay();
