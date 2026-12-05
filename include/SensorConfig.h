#pragma once

#include <Arduino.h>

// Bus I2C ke-2 (Wire1): GY-906 (MLX90614) + MH-ET LIVE (MAX30102).
// Bus 1 (Wire, D21/D22) tetap untuk OLED + BME280.
constexpr int SENSOR_BUS2_SDA = 32;
constexpr int SENSOR_BUS2_SCL = 33;

// 100 kHz: aman untuk MLX90614. Turunkan ke 50000 kalau pembacaan sering error.
constexpr uint32_t SENSOR_BUS2_HZ = 100000;

constexpr uint8_t GY906_I2C_ADDRESS = 0x5A;

// Koreksi manual suhu IR (°C). Bandingkan dengan termometer referensi,
// lalu isi selisihnya di sini (positif = naikkan, negatif = turunkan).
constexpr float IR_TEMP_OFFSET_C = 0.0f;

// Nilai IR mentah MAX30102 di atas ini dianggap ada jari di sensor.
// Naikkan kalau sensor "melihat jari" padahal kosong (terkena cahaya terang).
constexpr uint32_t FINGER_IR_THRESHOLD = 50000;