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
  void updateData();
  void render();
  unsigned long renderIntervalMs() const;
  Template current() const;
  void setTemplateByName(const String& templateName);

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
  void saveEnabled();
  void saveAutoAdvanceEnabled();
  Template nextEnabled(Template from, bool skipSpotCheck = false) const;

  WeatherData &weather_;
  FinanceData &finance_;
  uint8_t &financePage_;
  SholatData &sholat_;

  Template currentTemplate_ = Template::IDLE_FACE;
  uint16_t enabledMask_ = 0xFFFF;
  bool autoAdvanceEnabled_ = false;
  bool lastReading_ = HIGH;
  bool stableButtonState_ = HIGH;
  unsigned long lastDebounceTime_ = 0;
  unsigned long lastAutoAdvance_ = 0;
  unsigned long lastWeatherUpdate_ = 0;
  unsigned long lastFinanceUpdate_ = 0;
  unsigned long lastSholatUpdate_ = 0;
};