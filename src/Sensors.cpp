#include <Arduino.h>
#include <Wire.h>
#include <math.h>
#include <string.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <Adafruit_MLX90614.h>
#include <MAX30105.h> // library SparkFun, kompatibel dengan MAX30102
#include <heartRate.h>

#include "SensorConfig.h"
#include "Sensors.h"

// Satu task FreeRTOS membaca sensor secara periodik. Alasannya: MAX30102
// harus dibaca terus-menerus (FIFO-nya cuma 32 sampel ~0,3 detik), sementara
// loop() sering terblokir fetch HTTP hingga beberapa detik.
// Wire1 (D32/D33) dipakai bersama BME280 (loop utama) sehingga aksesnya dikunci.

namespace
{
constexpr unsigned long IR_READ_INTERVAL_MS = 300UL;
constexpr unsigned long PEAK_HOLD_MS = 8000UL;

constexpr uint8_t RATE_SIZE = 4;                // rata-rata 4 detak terakhir
constexpr uint32_t DC_WARMUP_SAMPLES = 100;     // ±1 detik @ 100 sps
constexpr uint32_t SPO2_WINDOW_SAMPLES = 200;   // ±2 detik @ 100 sps
constexpr unsigned long SIGNAL_LOST_MS = 4000UL;
constexpr unsigned long FINGER_LOST_RESET_MS = 1000UL;
constexpr uint8_t WAVE_DECIMATE = 3;            // 100 sps / 3 ≈ 33 titik/detik
constexpr uint8_t SPO2_RING_SIZE = 5;

Adafruit_MLX90614 mlx;
MAX30105 particleSensor;

bool mlxOk = false;
bool maxOk = false;

volatile bool wantIr = false;
volatile bool wantPulse = false;

SemaphoreHandle_t dataMutex = nullptr;
SemaphoreHandle_t wire1BusMutex = nullptr;
SemaphoreHandle_t wireBusMutex = nullptr;
IrTempData irData;
PulseData pulseData;

// ---- state khusus task: suhu IR ----
float irSmooth = 0.0f;
unsigned long irPeakTime = 0;

// ---- state khusus task: denyut ----
uint8_t rates[RATE_SIZE];
uint8_t rateSpot = 0;
uint8_t beatCount = 0;
unsigned long lastBeat = 0;
float bpmLocal = 0.0f;
bool bpmValidLocal = false;

float dcRed = 0.0f;
float dcIr = 0.0f;
bool dcInit = false;
uint32_t warmup = DC_WARMUP_SAMPLES;
double sumSqRed = 0.0;
double sumSqIr = 0.0;
double sumDcRed = 0.0;
double sumDcIr = 0.0;
uint32_t windowSamples = 0;

float spo2Ring[SPO2_RING_SIZE];
uint8_t spo2Count = 0;
uint8_t spo2Pos = 0;
float spo2Local = 0.0f;
bool spo2Have = false;

float waveFilt = 0.0f;
uint8_t waveCounter = 0;

bool fingerNow = false;
unsigned long fingerLostAt = 0;
uint32_t fingerSamples = 0;

float piLocal = 0.0f;       // kekuatan denyut (AC/DC) jendela terakhir
uint8_t qualityLocal = 0;   // 0-100
bool saturatedNow = false;

uint8_t ledCurrent = PULSE_LED_CURRENT;
unsigned long lastGainAdjust = 0;
volatile bool pulseResetRequested = false;

struct Lock
{
  Lock() { xSemaphoreTake(dataMutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(dataMutex); }
};

struct Wire1Lock
{
  Wire1Lock()
  {
    if (wire1BusMutex)
    {
      xSemaphoreTake(wire1BusMutex, portMAX_DELAY);
    }
  }
  ~Wire1Lock()
  {
    if (wire1BusMutex)
    {
      xSemaphoreGive(wire1BusMutex);
    }
  }
};

struct WireLock
{
  WireLock()
  {
    if (wireBusMutex)
    {
      xSemaphoreTakeRecursive(wireBusMutex, portMAX_DELAY);
    }
  }
  ~WireLock()
  {
    if (wireBusMutex)
    {
      xSemaphoreGiveRecursive(wireBusMutex);
    }
  }
};

// ---------------------------------------------------------------------------
// UTILITAS
// ---------------------------------------------------------------------------

void scanBus2()
{
  Serial.println("Scan I2C Bus 2 (Wire1):");
  uint8_t found = 0;
  for (uint8_t addr = 1; addr < 127; addr++)
  {
    Wire1.beginTransmission(addr);
    if (Wire1.endTransmission() == 0)
    {
      Serial.printf("  Ditemukan 0x%02X\n", addr);
      found++;
    }
  }
  if (found == 0)
  {
    Serial.println("  (tidak ada perangkat)");
  }
}

// ---------------------------------------------------------------------------
// SUHU IR (MLX90614)
// ---------------------------------------------------------------------------

void resetIrStats()
{
  Lock lock;
  irData.valid = false;
}

void readIrTemp(unsigned long now)
{
  float obj;
  float amb;
  {
    Wire1Lock bus;
    obj = mlx.readObjectTempC();
    amb = mlx.readAmbientTempC();
  }

  if (isnan(obj) || isnan(amb) || obj < -70.0f || obj > 380.0f)
  {
    return; // pembacaan buruk, abaikan
  }

  const float corrected = obj + IR_TEMP_OFFSET_C;

  Lock lock;
  if (!irData.valid)
  {
    irSmooth = corrected;
    irData.minObject = corrected;
    irData.maxObject = corrected;
    irData.peakObject = corrected;
    irPeakTime = now;
  }
  else
  {
    irSmooth += 0.6f * (corrected - irSmooth);
    if (irSmooth < irData.minObject) irData.minObject = irSmooth;
    if (irSmooth > irData.maxObject) irData.maxObject = irSmooth;

    if (irSmooth >= irData.peakObject || now - irPeakTime > PEAK_HOLD_MS)
    {
      irData.peakObject = irSmooth;
      irPeakTime = now;
    }
  }

  irData.objectTemp = irSmooth;
  irData.ambientTemp = amb;
  irData.valid = true;
}

// ---------------------------------------------------------------------------
// DETAK JANTUNG + SpO2 (MAX30102)
// ---------------------------------------------------------------------------

void setLed(uint8_t value)
{
  particleSensor.setPulseAmplitudeRed(value);
  particleSensor.setPulseAmplitudeIR(value);
  ledCurrent = value;
}

// Buang akumulator AC/DC (dipakai setelah arus LED berubah).
void resetSpo2Window()
{
  sumSqRed = 0.0;
  sumSqIr = 0.0;
  sumDcRed = 0.0;
  sumDcIr = 0.0;
  windowSamples = 0;
  dcInit = false;
  warmup = DC_WARMUP_SAMPLES / 2;
}

// Jaga level DC IR di rentang yang sehat: turunkan arus kalau mentok,
// naikkan kalau terlalu lemah. Maksimal sekali tiap 1,5 detik.
void maybeAdjustGain(unsigned long now)
{
  if (!PULSE_AUTO_GAIN || now - lastGainAdjust < 1500UL)
  {
    return;
  }

  uint8_t next = ledCurrent;
  if (saturatedNow || dcIr > PULSE_DC_HIGH)
  {
    next = (uint8_t)(ledCurrent * 4 / 5);       // turun ~20%
  }
  else if (dcIr < PULSE_DC_LOW)
  {
    next = (uint8_t)(ledCurrent * 5 / 4 + 1);   // naik ~25%
  }
  else
  {
    return;
  }

  if (next < PULSE_LED_MIN) next = PULSE_LED_MIN;
  if (next > PULSE_LED_MAX) next = PULSE_LED_MAX;

  lastGainAdjust = now;
  if (next == ledCurrent)
  {
    return; // sudah di batas
  }

  setLed(next);
  resetSpo2Window();
}

void publishPulseStatus()
{
  Lock lock;
  pulseData.fingerPresent = fingerNow;
  pulseData.quality = qualityLocal;
  pulseData.bpmValid =
      bpmValidLocal && qualityLocal >= PULSE_MIN_QUALITY_BPM;
  pulseData.bpm = bpmLocal;
  pulseData.spo2Valid = spo2Have && bpmValidLocal &&
                        qualityLocal >= PULSE_MIN_QUALITY_SPO2;
  pulseData.spo2 = spo2Local;

  uint32_t progress = fingerSamples * 100UL / 400UL; // ±4 detik
  if (pulseData.bpmValid && pulseData.spo2Valid)
  {
    progress = 100;
  }
  pulseData.progress = (progress > 100) ? 100 : (uint8_t)progress;
}

void resetPulseMeasurement()
{
  if (ledCurrent != PULSE_LED_CURRENT)
  {
    setLed(PULSE_LED_CURRENT); // mulai lagi dari arus bawaan
  }
  lastGainAdjust = 0;

  memset(rates, 0, sizeof(rates));
  rateSpot = 0;
  beatCount = 0;
  lastBeat = 0;
  bpmLocal = 0.0f;
  bpmValidLocal = false;
  piLocal = 0.0f;
  qualityLocal = 0;
  saturatedNow = false;

  dcInit = false;
  warmup = DC_WARMUP_SAMPLES;
  sumSqRed = 0.0;
  sumSqIr = 0.0;
  sumDcRed = 0.0;
  sumDcIr = 0.0;
  windowSamples = 0;

  spo2Count = 0;
  spo2Pos = 0;
  spo2Local = 0.0f;
  spo2Have = false;

  waveFilt = 0.0f;
  waveCounter = 0;

  fingerNow = false;
  fingerLostAt = 0;
  fingerSamples = 0;

  Lock lock;
  pulseData.fingerPresent = false;
  pulseData.bpmValid = false;
  pulseData.bpm = 0.0f;
  pulseData.spo2Valid = false;
  pulseData.spo2 = 0.0f;
  pulseData.progress = 0;
  pulseData.quality = 0;
  pulseData.lastBeatMs = 0;
  pulseData.irRaw = 0;
  pulseData.waveCount = 0;
  memset(pulseData.wave, 0, sizeof(pulseData.wave));
}

void addSpo2(float value)
{
  spo2Ring[spo2Pos] = value;
  spo2Pos = (spo2Pos + 1) % SPO2_RING_SIZE;
  if (spo2Count < SPO2_RING_SIZE)
  {
    spo2Count++;
  }

  float sum = 0.0f;
  for (uint8_t i = 0; i < spo2Count; i++)
  {
    sum += spo2Ring[i];
  }
  spo2Local = sum / spo2Count;
  spo2Have = spo2Count >= 2;
}

float clamp01(float v)
{
  return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

// Skor kualitas 0-100 dari kekuatan denyut + keteraturan interval detak.
// Heuristik sederhana: angka bukan ukuran medis, hanya penanda "sinyal bagus
// atau sedang terganggu gerakan".
void updateQuality()
{
  if (saturatedNow)
  {
    qualityLocal = 0;
    return;
  }

  const float piScore =
      clamp01((piLocal - PULSE_PI_MIN) / (PULSE_PI_GOOD - PULSE_PI_MIN));

  float regScore = 0.0f;
  if (beatCount >= 3)
  {
    const uint8_t n = (beatCount < RATE_SIZE) ? beatCount : RATE_SIZE;

    float mean = 0.0f;
    for (uint8_t i = 0; i < n; i++)
    {
      mean += rates[i];
    }
    mean /= n;

    float var = 0.0f;
    for (uint8_t i = 0; i < n; i++)
    {
      const float diff = rates[i] - mean;
      var += diff * diff;
    }
    var /= n;

    const float cv = (mean > 0.0f) ? sqrtf(var) / mean : 1.0f;
    regScore = clamp01(1.0f - (cv - 0.05f) / 0.20f);
  }

  qualityLocal = (uint8_t)(100.0f * (0.5f * piScore + 0.5f * regScore));
}

// Estimasi SpO2 dengan rasio AC/DC merah vs IR (ratio-of-ratios),
// memakai kurva empiris umum untuk MAX30102. Ini perkiraan kasar,
// bukan hasil terkalibrasi.
void evaluateSpo2Window()
{
  const float n = (float)windowSamples;
  const float rmsRed = sqrtf((float)(sumSqRed / n));
  const float rmsIr = sqrtf((float)(sumSqIr / n));
  const float meanRed = (float)(sumDcRed / n);
  const float meanIr = (float)(sumDcIr / n);
  piLocal = (meanIr > 0.0f) ? (rmsIr / meanIr) : 0.0f;

  if (meanRed > 1000.0f && meanIr > 1000.0f &&
      rmsRed > 0.0f && (rmsIr / meanIr) > 0.0003f)
  {
    const float ratio = (rmsRed / meanRed) / (rmsIr / meanIr);
    if (ratio > 0.2f && ratio < 2.0f)
    {
      float s = -45.060f * ratio * ratio + 30.354f * ratio + 94.845f;
      if (s > 100.0f) s = 100.0f;
      if (s >= 70.0f)
      {
        addSpo2(s);
      }
    }
  }

  sumSqRed = 0.0;
  sumSqIr = 0.0;
  sumDcRed = 0.0;
  sumDcIr = 0.0;
  windowSamples = 0;

  updateQuality();
  publishPulseStatus();
}

void pushWave(int32_t value)
{
  Lock lock;
  if (pulseData.waveCount < PULSE_WAVE_SIZE)
  {
    pulseData.wave[pulseData.waveCount++] = value;
    return;
  }
  memmove(
      pulseData.wave,
      pulseData.wave + 1,
      (PULSE_WAVE_SIZE - 1) * sizeof(int32_t));
  pulseData.wave[PULSE_WAVE_SIZE - 1] = value;
}

void processPulseSample(uint32_t red, uint32_t ir, unsigned long now)
{
  // Deteksi kontak memakai IR yang dinormalkan ke arus LED bawaan,
  // supaya tetap benar setelah auto-gain mengubah arus LED.
  const uint32_t irNorm = (uint32_t)(
      ((uint64_t)ir * PULSE_LED_CURRENT) / (ledCurrent ? ledCurrent : 1));
  const bool finger = irNorm > SKIN_CONTACT_IR_THRESHOLD;
  saturatedNow = ir >= PULSE_SATURATION_IR || red >= PULSE_SATURATION_IR;

  if (!finger)
  {
    if (fingerNow)
    {
      fingerNow = false;
      fingerLostAt = now;
      publishPulseStatus();
    }
    else if (fingerLostAt != 0 && now - fingerLostAt > FINGER_LOST_RESET_MS)
    {
      resetPulseMeasurement(); // jari lepas > 1 detik: ukur ulang dari awal
    }

    Lock lock;
    pulseData.irRaw = ir;
    return;
  }

  if (!fingerNow)
  {
    fingerNow = true;
    fingerLostAt = 0;
    publishPulseStatus();
  }
  fingerSamples++;

  // Komponen DC (rata-rata lambat) dan AC (denyut) kedua kanal.
  if (!dcInit)
  {
    dcRed = (float)red;
    dcIr = (float)ir;
    dcInit = true;
  }
  dcRed += 0.02f * ((float)red - dcRed);
  dcIr += 0.02f * ((float)ir - dcIr);
  const float acRed = (float)red - dcRed;
  const float acIr = (float)ir - dcIr;

  maybeAdjustGain(now);

  if (warmup > 0)
  {
    warmup--;
  }
  else
  {
    sumSqRed += (double)acRed * acRed;
    sumSqIr += (double)acIr * acIr;
    sumDcRed += dcRed;
    sumDcIr += dcIr;
    windowSamples++;

    if (windowSamples >= SPO2_WINDOW_SAMPLES)
    {
      evaluateSpo2Window();
    }
  }

  // Deteksi detak (algoritma dari library SparkFun).
  if (checkForBeat((int32_t)ir))
  {
    if (lastBeat != 0)
    {
      const float bpm = 60000.0f / (float)(now - lastBeat);
      if (bpm > 30.0f && bpm < 220.0f)
      {
        rates[rateSpot++] = (uint8_t)bpm;
        rateSpot %= RATE_SIZE;
        if (beatCount < 255)
        {
          beatCount++;
        }

        const uint8_t count = (beatCount < RATE_SIZE) ? beatCount : RATE_SIZE;
        uint16_t sum = 0;
        for (uint8_t i = 0; i < count; i++)
        {
          sum += rates[i];
        }
        bpmLocal = (float)sum / count;
        bpmValidLocal = beatCount >= 3;
        updateQuality();
      }
    }
    lastBeat = now;

    {
      Lock lock;
      pulseData.lastBeatMs = now;
    }
    publishPulseStatus();
  }

  // Sinyal hilang (tidak ada detak > 4 detik): anggap BPM tidak valid.
  if (bpmValidLocal && now - lastBeat > SIGNAL_LOST_MS)
  {
    bpmValidLocal = false;
    beatCount = 0;
    publishPulseStatus();
  }

  // Gelombang denyut (dibalik: darah banyak = IR turun).
  waveFilt += 0.2f * (-acIr - waveFilt);
  if (++waveCounter >= WAVE_DECIMATE)
  {
    waveCounter = 0;
    pushWave((int32_t)waveFilt);
  }

  if (fingerSamples % 25 == 0)
  {
    {
      Lock lock;
      pulseData.irRaw = ir;
    }
    publishPulseStatus();
  }
}

// ---------------------------------------------------------------------------
// TASK
// ---------------------------------------------------------------------------

void sensorTask(void *)
{
  bool pulseRunning = false;
  bool irRunning = false;
  unsigned long lastIrRead = 0;

  for (;;)
  {
    const unsigned long now = millis();

    // Aktif/nonaktifkan sesuai template yang sedang tampil.
    const bool wantP = wantPulse;
    if (maxOk && wantP != pulseRunning)
    {
      WireLock bus;
      pulseRunning = wantP;
      if (pulseRunning)
      {
        particleSensor.wakeUp();
        particleSensor.clearFIFO();
      }
      else
      {
        particleSensor.shutDown();
      }
      resetPulseMeasurement();
    }

    const bool wantI = wantIr;
    if (mlxOk && wantI != irRunning)
    {
      irRunning = wantI;
      if (irRunning)
      {
        resetIrStats();
      }
    }

    if (irRunning && now - lastIrRead >= IR_READ_INTERVAL_MS)
    {
      lastIrRead = now;
      readIrTemp(now);
    }

    if (pulseResetRequested)
    {
      pulseResetRequested = false;
      if (pulseRunning)
      {
        WireLock bus;
        particleSensor.clearFIFO();
        resetPulseMeasurement();
      }
    }

    if (pulseRunning)
    {
      WireLock bus;
      particleSensor.check(); // baca FIFO sensor
      while (particleSensor.available())
      {
        const uint32_t red = particleSensor.getFIFORed();
        const uint32_t ir = particleSensor.getFIFOIR();
        particleSensor.nextSample();
        processPulseSample(red, ir, millis());
      }
    }

    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
} // namespace

// ---------------------------------------------------------------------------
// API PUBLIK
// ---------------------------------------------------------------------------

bool initSensors()
{
  dataMutex = xSemaphoreCreateMutex();
  wire1BusMutex = xSemaphoreCreateMutex();
  wireBusMutex = xSemaphoreCreateRecursiveMutex();

  Wire1.begin(SENSOR_BUS2_SDA, SENSOR_BUS2_SCL, SENSOR_BUS2_HZ);
  scanBus2();

  {
    Wire1Lock bus;
    mlxOk = mlx.begin(GY906_I2C_ADDRESS, &Wire1);
  }
  Serial.println(
      mlxOk
          ? "MLX90614 (GY-906) siap."
          : "MLX90614 tidak ditemukan (cek kabel D32/D33, alamat 0x5A).");

  // MAX30102 dipindah ke bus 1 (Wire, D21/D22) bersama OLED.
  maxOk = particleSensor.begin(Wire, SENSOR_BUS2_HZ);
  if (maxOk)
  {
    // LED 0x3C, rata-rata 4, mode merah+IR, 400 sps mentah -> 100 sps,
    // pulse width 411 us (18 bit), rentang ADC 4096.
    particleSensor.setup(PULSE_LED_CURRENT, 4, 2, 400, 411, 4096);
    particleSensor.shutDown(); // hemat daya sampai template Pulse dibuka
    Serial.println("MAX30102 (MH-ET LIVE) siap.");
  }
  else
  {
    Serial.println(
        "MAX30102 tidak ditemukan (cek kabel D21/D22, alamat 0x57, "
        "dan jumper pull-up 3V3 di modul).");
  }

  {
    Lock lock;
    irData.sensorOk = mlxOk;
    pulseData.sensorOk = maxOk;
  }

  if (mlxOk || maxOk)
  {
    xTaskCreatePinnedToCore(sensorTask, "sensors", 8192, nullptr, 2, nullptr, 1);
  }

  return mlxOk || maxOk;
}

void setIrTempActive(bool active)
{
  wantIr = active;
}

void setPulseActive(bool active)
{
  wantPulse = active;
}

void restartPulseMeasurement()
{
  pulseResetRequested = true;
}

bool getIrTempData(IrTempData &out)
{
  if (dataMutex == nullptr)
  {
    return false;
  }
  Lock lock;
  out = irData;
  return true;
}

bool getPulseData(PulseData &out)
{
  if (dataMutex == nullptr)
  {
    return false;
  }
  Lock lock;
  out = pulseData;
  return true;
}

void lockWire1Bus()
{
  if (wire1BusMutex)
  {
    xSemaphoreTake(wire1BusMutex, portMAX_DELAY);
  }
}

void unlockWire1Bus()
{
  if (wire1BusMutex)
  {
    xSemaphoreGive(wire1BusMutex);
  }
}

void lockWireBus()
{
  if (wireBusMutex)
  {
    xSemaphoreTakeRecursive(wireBusMutex, portMAX_DELAY);
  }
}

void unlockWireBus()
{
  if (wireBusMutex)
  {
    xSemaphoreGiveRecursive(wireBusMutex);
  }
}