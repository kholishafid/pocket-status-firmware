#pragma once

#include <Arduino.h>

struct LocationData
{
  double latitude = 0.0;
  double longitude = 0.0;
  char name[32] = {};
};

// Panggil sekali di setup(). Memuat lokasi dari NVS, atau memakai default
// Jakarta kalau belum pernah diatur.
void initLocation();

// Lokasi yang sedang aktif (dipakai Weather untuk request Open-Meteo).
const LocationData &currentLocation();

// Simpan lokasi baru ke NVS. name boleh kosong; device akan memakai "Lokasi".
// Return false kalau koordinat tidak valid.
bool setLocation(double latitude, double longitude, const char *name);

// true sekali setelah lokasi berhasil diubah, supaya main.cpp bisa
// membuang cache cuaca lama.
bool consumeLocationChanged();
