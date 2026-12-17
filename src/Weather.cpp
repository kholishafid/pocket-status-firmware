#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

#include "Location.h"
#include "Weather.h"

namespace
{
constexpr char WEATHER_API[] =
    "https://api.open-meteo.com/v1/forecast";
constexpr char AIR_QUALITY_API[] =
    "https://air-quality-api.open-meteo.com/v1/air-quality";

bool fetchJson(const char *url, JsonDocument &document, uint32_t timeoutMs)
{
  WiFiClientSecure client;
  // Prototype only. Use certificate verification in production.
  client.setInsecure();

  HTTPClient http;
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);

  if (!http.begin(client, url))
  {
    Serial.println("Weather: HTTP begin failed");
    return false;
  }

  http.addHeader("Accept", "application/json");
  const int status = http.GET();

  if (status != HTTP_CODE_OK)
  {
    Serial.printf(
        "Weather HTTP error: %d (%s)\n",
        status,
        HTTPClient::errorToString(status).c_str());
    http.end();
    return false;
  }

  const String payload = http.getString();
  http.end();

  if (payload.isEmpty())
  {
    Serial.println("Weather: empty response");
    return false;
  }

  const DeserializationError error = deserializeJson(document, payload);
  if (error)
  {
    Serial.printf("Weather JSON error: %s\n", error.c_str());
    return false;
  }

  return true;
}

const char *windDirectionText(int degrees)
{
  if (degrees < 0)
  {
    return "-";
  }

  static const char *directions[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  const int index = (((degrees % 360) + 360) % 360 + 22) / 45 % 8;
  return directions[index];
}
} // namespace

bool fetchWeather(WeatherData &data)
{
  if (WiFi.status() != WL_CONNECTED)
  {
    Serial.println("Weather: Wi-Fi disconnected");
    return false;
  }

  const LocationData &location = currentLocation();

  String url = String(WEATHER_API) +
               "?latitude=" + String(location.latitude, 6) +
               "&longitude=" + String(location.longitude, 6) +
               "&current=temperature_2m,relative_humidity_2m,weather_code,"
               "wind_speed_10m,wind_direction_10m" +
               "&daily=temperature_2m_max,temperature_2m_min" +
               "&wind_speed_unit=kmh&timezone=auto";

  Serial.printf(
      "Fetching Open-Meteo weather for %s (%.6f, %.6f)...\n",
      location.name,
      location.latitude,
      location.longitude);

  JsonDocument document;
  if (!fetchJson(url.c_str(), document, 8000))
  {
    return false;
  }

  if (!document["error"].isNull())
  {
    Serial.printf(
        "Weather API error: %s\n",
        document["reason"] | "unknown error");
    return false;
  }

  JsonObject current = document["current"];
  if (current.isNull() || current["temperature_2m"].isNull())
  {
    Serial.println("Weather: missing current data");
    return false;
  }

  const float temperature =
      current["temperature_2m"] | 0.0f;
  const int weatherCode =
      current["weather_code"] | -1;
  const int humidity =
      current["relative_humidity_2m"] | 0;
  const float windSpeed =
      current["wind_speed_10m"] | 0.0f;
  const int windDegrees =
      current["wind_direction_10m"] | -1;

  data.temperature = temperature;
  data.weatherCode = weatherCode;
  data.humidity = humidity;
  data.windSpeed = windSpeed;

  data.maxTemperature =
      document["daily"]["temperature_2m_max"][0] | temperature;
  data.minTemperature =
      document["daily"]["temperature_2m_min"][0] | temperature;

  snprintf(
      data.description,
      sizeof(data.description),
      "%s",
      weatherDescription(weatherCode));

  snprintf(
      data.windDirection,
      sizeof(data.windDirection),
      "%s",
      windDirectionText(windDegrees));

  snprintf(
      data.locationName,
      sizeof(data.locationName),
      "%s",
      location.name);

  // AQI diambil dari endpoint air quality Open-Meteo. Kalau gagal, cuaca
  // tetap dianggap valid dan AQI ditampilkan sebagai "--".
  data.airQuality = -1;

  String airUrl = String(AIR_QUALITY_API) +
                  "?latitude=" + String(location.latitude, 6) +
                  "&longitude=" + String(location.longitude, 6) +
                  "&current=us_aqi&timezone=auto";

  JsonDocument airDocument;
  if (fetchJson(airUrl.c_str(), airDocument, 5000))
  {
    JsonObject airCurrent = airDocument["current"];
    if (!airCurrent.isNull() && !airCurrent["us_aqi"].isNull())
    {
      data.airQuality = airCurrent["us_aqi"] | -1;
    }
  }

  data.valid = true;

  Serial.printf(
      "Weather updated: %.1f C, %d%% humidity, AQI %d, code %d, %s, wind %s %.1f km/h\n",
      data.temperature,
      data.humidity,
      data.airQuality,
      data.weatherCode,
      data.description,
      data.windDirection,
      data.windSpeed);

  return true;
}

const char *weatherDescription(int code)
{
  // WMO weather codes used by Open-Meteo.
  switch (code)
  {
  case 0:
    return "Cerah";
  case 1:
    return "Cerah Berawan";
  case 2:
    return "Berawan";
  case 3:
    return "Mendung";
  case 45:
  case 48:
    return "Berkabut";
  case 51:
  case 53:
  case 55:
    return "Gerimis";
  case 56:
  case 57:
    return "Gerimis Beku";
  case 61:
  case 63:
  case 65:
    return "Hujan";
  case 66:
  case 67:
    return "Hujan Beku";
  case 71:
  case 73:
  case 75:
    return "Salju";
  case 77:
    return "Butir Salju";
  case 80:
  case 81:
  case 82:
    return "Hujan Lokal";
  case 85:
  case 86:
    return "Hujan Salju";
  case 95:
    return "Badai Petir";
  case 96:
  case 99:
    return "Badai Es";
  default:
    return "Tidak diketahui";
  }
}
