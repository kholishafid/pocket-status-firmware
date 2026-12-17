#pragma once

#include <Arduino.h>

#include "Finance.h"
#include "JadwalSholat.h"
#include "Weather.h"

enum class Template : uint8_t
{
  IDLE_FACE,
  CLOCK,
  WEATHER,
  ENVIRONMENT,  // suhu, kelembapan, tekanan
  ENV_PRESSURE, // tekanan + tren/indikasi cuaca (berganti sendiri)
  ENV_COMFORT,  // titik embun, suhu terasa
  ENV_MINMAX,   // nilai terendah/tertinggi
  IR_TEMP,      // suhu kulit (GY-906)
  PULSE,        // detak jantung (MAX30102)
  FINANCE,
  JADWAL_SHOLAT,
  SPOT_CHECK    // "Ukur sekarang": pengukuran sekali jalan
};

class TemplateController
{
public:
  TemplateController(
      WeatherData &weather,
      FinanceData &finance,
      uint8_t &financePage,
      SholatData &sholat);

  void handleButton();
  bool updateData(); // true kalau baru melakukan request data
  void render();
  void renderLoading();
  unsigned long renderIntervalMs() const;
  Template current() const;
  void setTemplateByName(const String& templateName);

  // Buang cache cuaca setelah lokasi diganti lewat BLE.
  void onWeatherLocationChanged();

  // true sekali setelah template berubah (tombol, BLE, atau auto-advance),
  // supaya layar baru bisa langsung digambar sebelum request jaringan.
  bool consumeTemplateChanged();

  // true kalau template aktif butuh data jaringan yang belum tersedia dan
  // sudah waktunya diambil. Dipakai untuk menampilkan layar loading.
  bool currentNeedsLoading() const;

  // Nama template yang dipakai aplikasi (clock, weather, environment, ...).
  static const char *nameOf(Template t);

  // Daftar template yang ikut putaran tombol BOOT (disimpan di NVS).
  void loadEnabled();                           // panggil sekali di setup()
  bool isEnabled(Template t) const;
  void setEnabledFromCsv(const String &csv);    // "clock,weather,..."
  String enabledCsv() const;
  void setAutoAdvanceEnabled(bool enabled);
  bool autoAdvanceEnabled() const;

private:
  struct ButtonState
  {
    bool lastReading = HIGH;
    bool stableState = HIGH;
    unsigned long lastDebounceTime = 0;
  };

  bool dataFetchDue(unsigned long lastUpdate) const;
  void saveEnabled();
  void saveAutoAdvanceEnabled();
  Template nextEnabled(Template from, bool skipSpotCheck = false) const;
  Template prevEnabled(Template from, bool skipSpotCheck = false) const;
  void handleButtonPin(int pin, ButtonState &state, bool next);

  WeatherData &weather_;
  FinanceData &finance_;
  uint8_t &financePage_;
  SholatData &sholat_;

  Template currentTemplate_ = Template::IDLE_FACE;
  bool templateChanged_ = false;
  uint16_t enabledMask_ = 0xFFFF;
  bool autoAdvanceEnabled_ = false;
  ButtonState nextButton_;
  ButtonState prevButton_;
  unsigned long lastAutoAdvance_ = 0;
  unsigned long lastWeatherUpdate_ = 0;
  unsigned long lastFinanceUpdate_ = 0;
  unsigned long lastSholatUpdate_ = 0;
};