#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "BleDebug.h"
#include "Config.h"
#include "Display.h"
#include "Environment.h"
#include "LiveMonitor.h"
#include "SpotCheck.h"
#include "Sensors.h"
#include "Weather.h"
#include "CatFace.h"
#include "Finance.h"
#include "JadwalSholat.h"
#include "Location.h"
#include "TemplateController.h"
#include "WifiConnection.h"

// Tarik semua variabel penampung dari BleDebug.cpp
extern String incomingTemplate;
extern String incomingSsid;
extern String incomingPassword;

static WeatherData weather;
static unsigned long lastDisplayUpdate = 0;

static FinanceData financeData;
static uint8_t financePage = 0;

static SholatData sholatData;
static WifiScanner wifiScanner;

static TemplateController templateController(
    weather,
    financeData,
    financePage,
    sholatData);

namespace
{
constexpr unsigned long STARTUP_GREETING_DURATION_MS = 2500UL;
constexpr unsigned long STARTUP_TIME_SYNC_TIMEOUT_MS = 15000UL;
constexpr unsigned long STARTUP_TIME_CHECK_INTERVAL_MS = 500UL;

enum class StartupScreenStatus
{
  STARTING,
  CONNECTING_WIFI,
  WIFI_CONNECTED,
  SYNCING_TIME,
  NO_WIFI,
  NO_INTERNET
};

bool startupGreetingActive = true;
bool startupWifiConnected = false;
unsigned long startupGreetingStartedAt = 0;
unsigned long startupTimeSyncStartedAt = 0;
unsigned long lastStartupTimeCheck = 0;
StartupScreenStatus startupScreenStatus = StartupScreenStatus::STARTING;

void setStartupScreenStatus(StartupScreenStatus status)
{
  if (startupScreenStatus == status)
  {
    return;
  }

  startupScreenStatus = status;
  const char *message = "";
  switch (status)
  {
  case StartupScreenStatus::STARTING:
    message = "Starting...";
    break;
  case StartupScreenStatus::CONNECTING_WIFI:
    message = "Connecting Wi-Fi...";
    break;
  case StartupScreenStatus::WIFI_CONNECTED:
    message = "Wi-Fi connected";
    break;
  case StartupScreenStatus::SYNCING_TIME:
    message = "Syncing clock...";
    break;
  case StartupScreenStatus::NO_WIFI:
    message = "No Wi-Fi connection";
    break;
  case StartupScreenStatus::NO_INTERNET:
    message = "No internet / time";
    break;
  }
  lockWireBus();
  drawStartupGreeting(message);
  unlockWireBus();
}

void updateStartupGreeting()
{
  if (!startupGreetingActive)
  {
    return;
  }

  const unsigned long now = millis();
  if (now - lastStartupTimeCheck < STARTUP_TIME_CHECK_INTERVAL_MS)
  {
    return;
  }
  lastStartupTimeCheck = now;

  if (WiFi.status() != WL_CONNECTED)
  {
    startupWifiConnected = false;
    setStartupScreenStatus(StartupScreenStatus::NO_WIFI);
    return;
  }

  if (!startupWifiConnected)
  {
    startupWifiConnected = true;
    startupTimeSyncStartedAt = now;
  }

  struct tm timeInfo;
  if (getLocalTime(&timeInfo, 10))
  {
    if (now - startupGreetingStartedAt >= STARTUP_GREETING_DURATION_MS)
    {
      startupGreetingActive = false;
      templateController.setTemplateByName("clock");
      templateController.render();
      templateController.consumeTemplateChanged();
      lastDisplayUpdate = millis();
      return;
    }

    setStartupScreenStatus(StartupScreenStatus::WIFI_CONNECTED);
    return;
  }

  if (now - startupTimeSyncStartedAt >= STARTUP_TIME_SYNC_TIMEOUT_MS)
  {
    setStartupScreenStatus(StartupScreenStatus::NO_INTERNET);
  }
  else
  {
    setStartupScreenStatus(StartupScreenStatus::SYNCING_TIME);
  }
}
} // namespace

void setup()
{
  Serial.begin(115200);

  // Tombol ditekan = LOW (sambungan ke GND), lepas = HIGH (internal pull-up).
  pinMode(BUTTON_NEXT_PIN, INPUT_PULLUP);
  pinMode(BUTTON_PREV_PIN, INPUT_PULLUP);
  Serial.printf("[BTN] NEXT GPIO%d state=%d (1=lepas, 0=ditekan)\n", BUTTON_NEXT_PIN, digitalRead(BUTTON_NEXT_PIN));
  Serial.printf("[BTN] PREV GPIO%d state=%d (1=lepas, 0=ditekan)\n", BUTTON_PREV_PIN, digitalRead(BUTTON_PREV_PIN));

  initDisplay();
  drawStartupGreeting("Starting...");
  initLocation();    // lokasi cuaca dari NVS, default Jakarta
  initSensors();     // Wire1 (D32/D33): GY-906 + BME280, MAX30102 di Wire (D21/D22)
  initEnvironment(); // BME280 di Wire1 (sudah di-init oleh initSensors)
  templateController.loadEnabled(); // daftar template aktif dari NVS

  initCatFace(getDisplay());

  // BLE dihidupkan duluan supaya aplikasi tetap bisa mengatur Wi-Fi
  // walaupun koneksi Wi-Fi saat boot gagal.
  initBleDebug();

  startupGreetingStartedAt = millis();
  setStartupScreenStatus(StartupScreenStatus::CONNECTING_WIFI);
  if (connectWifi())
  {
    startupWifiConnected = true;
    startupTimeSyncStartedAt = millis();
    setStartupScreenStatus(StartupScreenStatus::SYNCING_TIME);
  }
  else
  {
    setStartupScreenStatus(StartupScreenStatus::NO_WIFI);
  }
}

void loop()
{
  // Lokasi baru dari BLE membuang cache cuaca lama.
  if (consumeLocationChanged())
  {
    templateController.onWeatherLocationChanged();
  }

  if (!startupGreetingActive)
  {
    templateController.handleButton();
  }

  // --- LOGIKA TANGKAP PERINTAH BLE: GANTI TEMPLATE ---
  if (incomingTemplate != "") 
  {
    templateController.setTemplateByName(incomingTemplate);
    incomingTemplate = ""; // Kosongkan lagi string-nya
  }

  // --- LOGIKA TANGKAP PERINTAH BLE: DAFTAR TEMPLATE AKTIF ---
  if (incomingTemplateMask != "")
  {
    const String csv = incomingTemplateMask;
    incomingTemplateMask = "";

    templateController.setEnabledFromCsv(csv);
    notifyTemplates(
        templateController.enabledCsv(),
        TemplateController::nameOf(templateController.current()));
  }

  if (templatesRequested)
  {
    templatesRequested = false;
    notifyTemplates(
        templateController.enabledCsv(),
        TemplateController::nameOf(templateController.current()));
  }

  if (templateModeRequested)
  {
    const bool enabled = requestedTemplateAutoAdvance;
    templateModeRequested = false;
    templateController.setAutoAdvanceEnabled(enabled);
    notifyTemplateMode(templateController.autoAdvanceEnabled());
  }

  if (templateModeQueryRequested)
  {
    templateModeQueryRequested = false;
    notifyTemplateMode(templateController.autoAdvanceEnabled());
  }

  // --- LOGIKA TANGKAP PERINTAH BLE: UKUR SEKARANG (SPOT-CHECK) ---
  static Template prevTemplate = Template::IDLE_FACE;

  if (measureStartRequested)
  {
    measureStartRequested = false;
    templateController.setTemplateByName("spot"); // tampilkan layar pengukuran
    startSpotCheck();
    prevTemplate = Template::SPOT_CHECK;          // cegah start ganda di bawah
  }

  if (measureCancelRequested)
  {
    measureCancelRequested = false;
    cancelSpotCheck();
  }

  // Masuk template "spot" (tombol atau BLE) = mulai ukur; keluar = batalkan.
  const Template nowTemplate = templateController.current();
  if (nowTemplate != prevTemplate)
  {
    if (nowTemplate == Template::SPOT_CHECK)
    {
      startSpotCheck();
    }
    if (prevTemplate == Template::SPOT_CHECK)
    {
      cancelSpotCheck();
    }
    prevTemplate = nowTemplate;
  }

  // --- GAMBAR TEMPLATE BARU SEKARANG, SEBELUM FETCH DATA ---
  // Request jaringan memblokir loop, jadi layar baru harus digambar lebih
  // dulu. Kalau data belum ada, tampilkan loading; kalau data lama masih ada,
  // langsung tampilkan data tersebut tanpa loading.
  if (!startupGreetingActive && templateController.consumeTemplateChanged())
  {
    lockWireBus();
    if (templateController.currentNeedsLoading())
    {
      templateController.renderLoading();
    }
    else
    {
      templateController.render();
    }
    unlockWireBus();
    lastDisplayUpdate = millis();
  }

  // --- AMBIL DATA BERKALA (SETELAH LAYAR BARU TAMPIL) ---
  if (!startupGreetingActive && templateController.updateData())
  {
    // Data baru selesai diambil: paksa render pada blok render di bawah.
    lastDisplayUpdate = 0;
  }

  // --- LOGIKA TANGKAP PERINTAH BLE: GANTI WI-FI ---
  // Wi-Fi baru dicoba dulu. Kalau gagal (misal password salah), ESP
  // otomatis kembali ke Wi-Fi sebelumnya. Kredensial baru hanya disimpan
  // kalau benar-benar tersambung.
  if (incomingSsid != "")
  {
    const String ssid = incomingSsid;
    const String pass = incomingPassword;

    // Kosongkan variabel agar tidak dieksekusi berulang
    incomingSsid = "";
    incomingPassword = "";

    Serial.println("Mencoba Wi-Fi baru dari aplikasi: " + ssid);
    if (!requestWifiChange(ssid, pass))
    {
      // Percobaan sebelumnya masih berjalan.
      notifyWifiChange("busy", ssid, "");
    }
  }

  // --- PANTAU HASIL PERCOBAAN PINDAH WI-FI ---
  switch (updateWifiChange())
  {
  case WifiChangeResult::SUCCESS:
    Serial.println("Wi-Fi baru tersambung: " + wifiChangeTargetSsid());
    notifyWifiChange(
        "success",
        wifiChangeTargetSsid(),
        wifiChangePreviousSsid());
    break;

  case WifiChangeResult::FAILED_RESTORING:
    Serial.println("Gagal ke " + wifiChangeTargetSsid() +
                   ", kembali ke " + wifiChangePreviousSsid());
    notifyWifiChange(
        "failed_restoring",
        wifiChangeTargetSsid(),
        wifiChangePreviousSsid());
    break;

  case WifiChangeResult::FAILED_NO_PREVIOUS:
    Serial.println("Gagal ke " + wifiChangeTargetSsid() +
                   ", tidak ada Wi-Fi sebelumnya");
    notifyWifiChange("failed_no_previous", wifiChangeTargetSsid(), "");
    break;

  case WifiChangeResult::RESTORED:
    Serial.println("Kembali tersambung ke " + wifiChangePreviousSsid());
    notifyWifiChange(
        "restored",
        wifiChangePreviousSsid(),
        wifiChangePreviousSsid());
    break;

  case WifiChangeResult::RESTORE_FAILED:
    Serial.println("Gagal kembali ke " + wifiChangePreviousSsid());
    notifyWifiChange(
        "restore_failed",
        wifiChangePreviousSsid(),
        wifiChangePreviousSsid());
    break;

  default:
    break;
  }

  // --- BACA SENSOR (non-blocking, tetap jalan walau template lain aktif) ---
  updateEnvironment();

  // Sensor suhu IR dan denyut hanya aktif saat template-nya tampil
  // (hemat daya, LED MAX30102 mati di template lain).
  // Sensor juga aktif di latar belakang saat Live Monitor dinyalakan dari aplikasi.
  const bool live = isLiveMonitorOn();
  const bool spot = isSpotCheckRunning();
  setIrTempActive(
      live || spot || templateController.current() == Template::IR_TEMP);
  setPulseActive(
      live || spot || templateController.current() == Template::PULSE);
  updateLiveMonitor(); // kirim data sensor ke aplikasi tiap 1 detik
  updateSpotCheck();   // pengukuran sekali jalan ("Ukur sekarang")

  // --- RENDER LAYAR ---
  if (startupGreetingActive)
  {
    lockWireBus();
    updateStartupGreeting();
    unlockWireBus();
  }
  else if (templateController.current() == Template::IDLE_FACE)
  {
    lockWireBus();
    updateCatFace();
    unlockWireBus();
  }
  else if (millis() - lastDisplayUpdate >= templateController.renderIntervalMs())
  {
    lastDisplayUpdate = millis();
    lockWireBus();
    templateController.render();
    unlockWireBus();
  }

  updateBleDebug(wifiScanner);

  delay(1);
}