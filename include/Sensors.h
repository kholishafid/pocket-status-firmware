#pragma once

#include <Arduino.h>

constexpr uint16_t PULSE_WAVE_SIZE = 128;

// Data GY-906 (MLX90614): suhu objek tanpa kontak + suhu ruang.
struct IrTempData
{
  bool sensorOk = false;
  bool valid = false;      // sudah ada pembacaan sejak template dibuka

  float objectTemp = 0.0f;  // °C, sudah dihaluskan + offset
  float ambientTemp = 0.0f; // °C (suhu sensor / ruang)
  float minObject = 0.0f;   // terendah sejak template dibuka
  float maxObject = 0.0f;   // tertinggi sejak template dibuka
  float peakObject = 0.0f;  // puncak ~8 detik terakhir
};

// Data MH-ET LIVE (MAX30102): detak jantung, SpO2, gelombang denyut.
struct PulseData
{
  bool sensorOk = false;
  bool fingerPresent = false;
  uint32_t irRaw = 0;

  bool bpmValid = false;
  float bpm = 0.0f;
  bool spo2Valid = false;
  float spo2 = 0.0f;

  uint8_t progress = 0;          // 0-100, kemajuan pengukuran awal
  uint8_t quality = 0;           // 0-100, kualitas sinyal denyut
  unsigned long lastBeatMs = 0;  // millis() saat detak terakhir terdeteksi

  uint16_t waveCount = 0;        // jumlah titik valid (terlama -> terbaru)
  int32_t wave[PULSE_WAVE_SIZE] = {0};
};

// Panggil sekali di setup(). Return true kalau minimal satu sensor ditemukan.
bool initSensors();

// Sensor hanya dibaca saat template-nya sedang tampil (hemat daya,
// LED MAX30102 mati saat tidak dipakai).
void setIrTempActive(bool active);
void setPulseActive(bool active);

// Ulangi pengukuran denyut dari awal (dipakai mode "Ukur sekarang").
void restartPulseMeasurement();

// Ambil salinan data terbaru (aman dipanggil dari loop()).
bool getIrTempData(IrTempData &out);
bool getPulseData(PulseData &out);

// Kunci bus I2C Wire1 (D32/D33) saat akses dari luar task sensor,
// mis. pembacaan BME280 di loop utama. Task sensor mengunci sendiri.
void lockWire1Bus();
void unlockWire1Bus();

// Kunci bus I2C Wire (D21/D22) saat akses sensor di bus OLED (MAX30102)
// agar tidak bentrok dengan render OLED.
void lockWireBus();
void unlockWireBus();