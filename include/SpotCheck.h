#pragma once

#include <Arduino.h>

// Pengukuran sekali jalan ("Ukur sekarang"): tempelkan ibu jari, tunggu
// ±10-20 detik, keluar satu hasil akhir (BPM, SpO2 perkiraan, suhu kulit).
// Sensor hanya menyala selama pengukuran, setelah itu mati lagi.

enum class SpotState : uint8_t
{
  IDLE,
  WAIT_CONTACT, // menunggu ibu jari menempel
  MEASURING,
  DONE,
  FAILED
};

struct SpotStatus
{
  SpotState state = SpotState::IDLE;
  uint8_t progress = 0;      // 0-100
  int liveBpm = 0;           // 0 = belum ada
  uint8_t quality = 0;       // kualitas sinyal sesaat
  uint8_t secondsLeft = 0;   // sisa waktu maksimal

  // Hasil akhir (state == DONE)
  int bpm = 0;
  int spo2 = 0;              // 0 = tidak cukup andal
  bool hasSkin = false;
  float skinTemp = 0.0f;
  uint8_t resultQuality = 0;

  const char *failReason = ""; // "no_contact" / "poor_signal" (state == FAILED)
};

void startSpotCheck();
void cancelSpotCheck();
bool isSpotCheckRunning();   // WAIT_CONTACT atau MEASURING
void updateSpotCheck();      // panggil di loop()
SpotStatus getSpotStatus();