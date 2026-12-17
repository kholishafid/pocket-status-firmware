#pragma once

#define WIFI_SSID     "Android"      // Nanti ini bisa dioverride via BLE
#define WIFI_PASSWORD "qwerty12z"

// Tambahkan endpoint API Cloudflare lu di sini
#define CLOUDFLARE_API_URL "https://pocket-status-api.iwanfaiber1.workers.dev"

constexpr int BUTTON_NEXT_PIN = 13;  // Push button next (ke GND, internal pull-up)
constexpr int BUTTON_PREV_PIN = 27;  // Push button prev (ke GND, internal pull-up)
constexpr int OLED_SDA = 21;
constexpr int OLED_SCL = 22;

// Default lokasi: Jakarta. Bisa diganti dari aplikasi lewat BLE.
constexpr double DEFAULT_LATITUDE = -6.2088;
constexpr double DEFAULT_LONGITUDE = 106.8456;
constexpr char DEFAULT_LOCATION_NAME[] = "Jakarta";

constexpr unsigned long DATA_FETCH_INTERVAL = 30UL * 1000UL;
constexpr unsigned long DEBOUNCE_MS = 50;
constexpr unsigned long TEMPLATE_AUTO_ADVANCE_INTERVAL_MS = 10UL * 1000UL;

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

constexpr float FACE_EASING = 0.25f;
constexpr float FACE_ROUNDNESS = 0.45f;

constexpr unsigned long FACE_FRAME_MS = 33;
constexpr float FACE_EYE_CY = 26.0f;
constexpr float FACE_MOUTH_CY = 55.0f;

constexpr uint8_t ENV_SENSOR_ADDR = 0x76;   // sesuai hasil scan lu
constexpr float STATION_ALTITUDE_M = 0.0f;  // ketinggian lokasi lu (mdpl)
