#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

#include "Config.h"
#include "Display.h"

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(
    U8G2_R0,
    U8X8_PIN_NONE);

void initDisplay()
{
    Wire.begin(OLED_SDA, OLED_SCL);
    oled.begin();
}

void drawClock(
    const char *timeText,
    const char *dateText,
    bool wifiConnected,
    bool bleConnected)
{
    oled.clearBuffer();

    // Ikon hanya muncul kalau benar-benar terhubung.
    if (wifiConnected || bleConnected)
    {
        oled.setFont(u8g2_font_open_iconic_embedded_1x_t);

        constexpr int ICON_WIDTH = 8;
        constexpr int ICON_GAP = 4;

        int totalWidth = 0;
        if (wifiConnected)
        {
            totalWidth += ICON_WIDTH;
        }
        if (bleConnected)
        {
            totalWidth += ICON_WIDTH;
        }
        if (wifiConnected && bleConnected)
        {
            totalWidth += ICON_GAP;
        }

        int iconX = (oled.getDisplayWidth() - totalWidth) / 2;

        if (wifiConnected)
        {
            oled.drawGlyph(iconX, 10, 80);
            iconX += ICON_WIDTH + ICON_GAP;
        }
        if (bleConnected)
        {
            oled.drawGlyph(iconX, 10, 74);
        }
    }

    oled.setFont(u8g2_font_logisoso24_tf);
    int timeX = (oled.getDisplayWidth() - oled.getStrWidth(timeText)) / 2;
    int timeY = (oled.getDisplayHeight() + 24) / 2; // 24 adalah tinggi font logisoso24_tf
    oled.drawStr(timeX, timeY, timeText);

    oled.setFont(u8g2_font_6x10_tf);
    int dateX = (oled.getDisplayWidth() - oled.getStrWidth(dateText)) / 2;
    oled.drawStr(dateX, 60, dateText);

    oled.sendBuffer();
}

void drawWeather(const WeatherData &weather)
{
    oled.clearBuffer();

    oled.setFont(u8g2_font_6x10_tf);
    char location[24];
    snprintf(
        location, sizeof(location),
        "%.20s",
        weather.locationName);
    const int locationX =
        (oled.getDisplayWidth() - oled.getStrWidth(location)) / 2;
    oled.drawStr(locationX, 9, location);

    if (!weather.valid)
    {
        oled.drawStr(0, 35, "Weather unavailable");
        oled.drawStr(0, 50, "Check WiFi/API");
    }
    else
    {
        char temp[20];
        char details[32];
        char wind[32];

        snprintf(
            temp, sizeof(temp),
            "%.1f C", weather.temperature);

        if (weather.airQuality >= 0)
        {
            snprintf(
                details, sizeof(details),
                "H:%d%%  AQI:%d",
                weather.humidity,
                weather.airQuality);
        }
        else
        {
            snprintf(
                details, sizeof(details),
                "H:%d%%  AQI:--",
                weather.humidity);
        }

        snprintf(
            wind, sizeof(wind),
            "A:%s %.1f",
            weather.windDirection,
            weather.windSpeed);

        // Compact line-art icon keeps the weather screen independent of font glyphs.
        const int iconX = 0;
        const int iconY = 29;
        if (weather.weatherCode <= 1)
        {
            oled.drawDisc(iconX + 10, iconY, 6);
            oled.drawCircle(iconX + 10, iconY, 9);
        }
        else
        {
            oled.drawDisc(iconX + 8, iconY + 2, 5);
            oled.drawDisc(iconX + 15, iconY, 7);
            oled.drawDisc(iconX + 23, iconY + 3, 5);
            oled.drawBox(iconX + 5, iconY + 2, 21, 7);
        }

        oled.setFont(u8g2_font_logisoso24_tf);
        oled.drawStr(32, 41, temp);

        oled.setFont(u8g2_font_6x10_tf);
        int descX = (oled.getDisplayWidth() - oled.getStrWidth(weather.description)) / 2;
        oled.drawStr(descX, 52, weather.description);

        oled.setFont(u8g2_font_5x8_tf);
        oled.drawStr(0, 63, details);
        oled.drawStr(88, 63, wind);
    }

    oled.sendBuffer();
}

void drawMessage(const char *message)
{
    oled.clearBuffer();
    oled.setFont(u8g2_font_6x10_tf);
    oled.drawStr(0, 30, message);
    oled.sendBuffer();
}

void drawLoading(const char *message)
{
    oled.clearBuffer();

    oled.setFont(u8g2_font_6x10_tf);
    const int messageX =
        (oled.getDisplayWidth() - oled.getStrWidth(message)) / 2;
    oled.drawStr(messageX, 28, message);

    // Bar sederhana sebagai indikator proses. Animasi tidak memungkinkan
    // selama request jaringan masih memblokir loop utama.
    const int barX = 24;
    const int barY = 38;
    const int barWidth = 80;
    const int barHeight = 8;
    oled.drawFrame(barX, barY, barWidth, barHeight);
    oled.drawBox(barX + 2, barY + 2, (barWidth - 4) / 3, barHeight - 4);

    oled.sendBuffer();
}

void drawStartupGreeting(const char *status)
{
    oled.clearBuffer();

    // Logo robot sebagai branding PocketStatus.
    constexpr int cx = 64;
    constexpr int headWidth = 38;
    constexpr int headHeight = 17;
    constexpr int headX = cx - headWidth / 2;
    constexpr int headY = 7;

    oled.drawDisc(cx, 2, 2);   // lampu antena
    oled.drawVLine(cx, 3, 4);  // antena
    oled.drawRFrame(headX, headY, headWidth, headHeight, 4);
    oled.drawBox(headX - 2, headY + 5, 2, 6);
    oled.drawBox(headX + headWidth, headY + 5, 2, 6);
    oled.drawDisc(headX + 11, headY + 7, 3);
    oled.drawDisc(headX + headWidth - 11, headY + 7, 3);
    oled.drawHLine(headX + 12, headY + 12, headWidth - 24);

    const char *greeting = "PocketStatus";
    oled.setFont(u8g2_font_9x18B_tf);
    const int greetingX =
        (oled.getDisplayWidth() - oled.getStrWidth(greeting)) / 2;
    oled.drawStr(greetingX, 42, greeting);

    oled.setFont(u8g2_font_6x10_tf);
    const int statusX =
        (oled.getDisplayWidth() - oled.getStrWidth(status)) / 2;
    oled.drawStr(statusX, 58, status);
    oled.sendBuffer();
}

U8G2 &getDisplay()
{
    return oled;
}
