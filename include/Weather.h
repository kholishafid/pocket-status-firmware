#pragma once

struct WeatherData {
    bool valid = false;
    float temperature = 0;
    float minTemperature = 0;
    float maxTemperature = 0;
    int weatherCode = -1;
    int humidity = 0;
    float windSpeed = 0;
    int airQuality = -1; // -1 = tidak tersedia
    char locationName[32] = {};
    char description[32] = {};
    char windDirection[8] = {};
};

bool fetchWeather(WeatherData& data);
const char* weatherDescription(int code);
