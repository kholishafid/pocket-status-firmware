#pragma once

// Panggil di loop(). Saat Live Monitor dinyalakan dari aplikasi, kirim paket
// data sensor ke aplikasi lewat BLE tiap 1 detik (event "sensor_data").
void updateLiveMonitor();