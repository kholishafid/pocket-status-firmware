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

// --- MAX30102 di punggung tangan (menempel di kulit, bukan jari) ---

// Arus LED (0x00-0xFF). Naikkan (mis. 0x5F) kalau sinyal di kulit terlalu
// lemah atau kontak tidak terdeteksi; turunkan kalau IR sering saturasi.
constexpr uint8_t PULSE_LED_CURRENT = 0x3C;

// IR mentah di atas ini dianggap sensor menempel di kulit.
constexpr uint32_t SKIN_CONTACT_IR_THRESHOLD = 50000;

// Mendekati batas 18-bit (262143) = saturasi -> kualitas sinyal 0.
constexpr uint32_t PULSE_SATURATION_IR = 250000;

// Batas kekuatan denyut (perfusion index, AC/DC) untuk skor kualitas.
constexpr float PULSE_PI_MIN = 0.0003f;  // di bawah ini skor 0
constexpr float PULSE_PI_GOOD = 0.003f;  // di atas ini skor penuh

// Kualitas sinyal minimum (0-100) supaya angka ditampilkan.
// Naikkan kalau angka sering melompat, turunkan kalau angka terlalu sering "--".
constexpr uint8_t PULSE_MIN_QUALITY_BPM = 25;
constexpr uint8_t PULSE_MIN_QUALITY_SPO2 = 60;

// --- Auto-gain arus LED ---
// Menyesuaikan arus LED otomatis supaya sinyal tidak mentok (ibu jari/telapak
// menghasilkan IR kuat) dan tidak terlalu lemah. Ambang kontak di atas
// dinormalkan ke arus LED bawaan, jadi tetap benar setelah arus diubah.
constexpr bool PULSE_AUTO_GAIN = true;
constexpr uint8_t PULSE_LED_MIN = 0x08;
constexpr uint8_t PULSE_LED_MAX = 0x7F;
constexpr float PULSE_DC_LOW = 80000.0f;    // di bawah ini -> naikkan arus LED
constexpr float PULSE_DC_HIGH = 190000.0f;  // di atas ini -> turunkan arus LED