#pragma once

#include <Arduino.h>

#include "WifiScanner.h"

void initBleDebug();
void updateBleDebug(WifiScanner &wifiScanner);

// Kirim hasil percobaan pindah Wi-Fi ke aplikasi Flutter.
// state: "success", "failed_restoring", "failed_no_previous",
//        "restored", "restore_failed", "busy"
void notifyWifiChange(
    const char *state,
    const String &ssid,
    const String &previousSsid);

// --- Live Monitor & daftar template (perintah dari aplikasi) ---

// Diisi saat aplikasi mengirim set_templates (CSV nama template, atau "-"
// kalau daftar kosong). main.cpp mengambil lalu mengosongkannya lagi.
extern String incomingTemplateMask;

// true saat aplikasi meminta daftar template (get_templates).
extern volatile bool templatesRequested;

// Perintah "Ukur sekarang" dari aplikasi (start_measure / cancel_measure).
// main.cpp mengambil lalu mengosongkannya lagi.
extern volatile bool measureStartRequested;
extern volatile bool measureCancelRequested;

// Mode perpindahan template yang dikirim dari aplikasi.
extern volatile bool templateModeRequested;
extern volatile bool requestedTemplateAutoAdvance;
extern volatile bool templateModeQueryRequested;

// true selama aplikasi menyalakan Live Monitor (set_live).
bool isLiveMonitorOn();

// true kalau ada aplikasi yang benar-benar terhubung ke BLE device.
bool isBleConnected();

// Kirim daftar template aktif + template yang sedang tampil ke aplikasi.
void notifyTemplates(const String &enabledCsv, const char *currentName);
void notifyTemplateMode(bool autoAdvanceEnabled);

// Kirim JSON mentah lewat notify tanpa event error kalau MTU kecil.
bool bleSendJson(const String &payload);