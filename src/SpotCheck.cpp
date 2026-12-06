#include <Arduino.h>
#include <ArduinoJson.h>
#include <math.h>
#include <time.h>

#include "BleDebug.h"
#include "Environment.h"
#include "Sensors.h"
#include "SpotCheck.h"

namespace
{
constexpr unsigned long WAIT_CONTACT_MAX_MS = 30000UL;
constexpr uint8_t MEASURE_MIN_S = 10;     // paling cepat selesai
constexpr uint8_t MEASURE_MAX_S = 20;     // batas waktu pengukuran
constexpr uint8_t BPM_NEEDED = 6;         // sampel BPM valid untuk cek kestabilan
constexpr uint8_t BPM_MIN_FOR_TIMEOUT = 4;
constexpr uint8_t LOST_CONTACT_RESET_S = 3;
constexpr uint8_t SKIN_SETTLE_S = 3;      // lewati 3 detik pertama (sensor menyesuaikan)
constexpr uint8_t MAX_SAMPLES = 25;
constexpr float BPM_STABLE_STDEV = 4.0f;

SpotStatus status;
unsigned long stateSince = 0;
unsigned long lastTick = 0;

uint8_t contactSeconds = 0;
uint8_t lostSeconds = 0;

int bpmSamples[MAX_SAMPLES];
uint8_t bpmCount = 0;
int spo2Samples[MAX_SAMPLES];
uint8_t spo2Count = 0;

float skinRing[5];
uint8_t skinCount = 0;
uint8_t skinPos = 0;

uint32_t qualitySum = 0;
uint16_t qualityCount = 0;

float round1(float value)
{
  return roundf(value * 10.0f) / 10.0f;
}

int medianOf(const int *values, uint8_t count)
{
  if (count == 0)
  {
    return 0;
  }

  int tmp[MAX_SAMPLES];
  for (uint8_t i = 0; i < count; i++)
  {
    tmp[i] = values[i];
  }

  for (uint8_t i = 1; i < count; i++)
  {
    const int key = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j] > key)
    {
      tmp[j + 1] = tmp[j];
      j--;
    }
    tmp[j + 1] = key;
  }
  return tmp[count / 2];
}

void resetAccumulators()
{
  contactSeconds = 0;
  lostSeconds = 0;
  bpmCount = 0;
  spo2Count = 0;
  skinCount = 0;
  skinPos = 0;
  qualitySum = 0;
  qualityCount = 0;

  status.progress = 0;
  status.liveBpm = 0;
  status.quality = 0;
  status.secondsLeft = MEASURE_MAX_S;
}

// ---------------------------------------------------------------------------
// EVENT KE APLIKASI
// ---------------------------------------------------------------------------

void sendJson(JsonDocument &doc)
{
  String payload;
  serializeJson(doc, payload);
  bleSendJson(payload);
}

void sendSimple(const char *state)
{
  JsonDocument doc;
  doc["event"] = "measure";
  doc["state"] = state;
  sendJson(doc);
}

void sendProgress()
{
  JsonDocument doc;
  doc["event"] = "measure";
  doc["state"] = "measuring";
  doc["progress"] = status.progress;
  doc["bpm"] = status.liveBpm;
  doc["q"] = status.quality;
  doc["left"] = status.secondsLeft;
  sendJson(doc);
}

void sendFailed(const char *reason)
{
  JsonDocument doc;
  doc["event"] = "measure";
  doc["state"] = "failed";
  doc["reason"] = reason;
  sendJson(doc);
}

void sendDone()
{
  const EnvData &env = getEnvData();

  JsonDocument doc;
  doc["event"] = "measure";
  doc["state"] = "done";
  doc["progress"] = 100;
  doc["bpm"] = status.bpm;
  doc["spo2"] = status.spo2;
  doc["q"] = status.resultQuality;
  doc["dur"] = contactSeconds;

  if (status.hasSkin)
  {
    doc["skin"] = round1(status.skinTemp);
  }
  if (env.valid)
  {
    doc["temp"] = round1(env.temperature);
    doc["hum"] = round1(env.humidity);
    doc["pres"] = round1(env.pressure);
  }

  const time_t now = time(nullptr);
  if (now > 1700000000) // jam sudah tersinkron NTP
  {
    doc["ts"] = (uint32_t)now;
  }

  sendJson(doc);
}

// ---------------------------------------------------------------------------
// LOGIKA PENGUKURAN
// ---------------------------------------------------------------------------

// BPM dianggap stabil kalau sebaran enam sampel terakhir kecil.
bool bpmStable()
{
  if (bpmCount < BPM_NEEDED)
  {
    return false;
  }

  const uint8_t first = bpmCount - BPM_NEEDED;

  float mean = 0.0f;
  for (uint8_t i = first; i < bpmCount; i++)
  {
    mean += bpmSamples[i];
  }
  mean /= BPM_NEEDED;

  float var = 0.0f;
  for (uint8_t i = first; i < bpmCount; i++)
  {
    const float diff = bpmSamples[i] - mean;
    var += diff * diff;
  }
  var /= BPM_NEEDED;

  return sqrtf(var) <= BPM_STABLE_STDEV;
}

void finish()
{
  status.bpm = medianOf(bpmSamples, bpmCount);
  // SpO2 hanya dilaporkan kalau sampel cukup; jika tidak, 0 = tidak andal.
  status.spo2 = (spo2Count >= 4) ? medianOf(spo2Samples, spo2Count) : 0;

  status.hasSkin = skinCount > 0;
  if (status.hasSkin)
  {
    float sum = 0.0f;
    for (uint8_t i = 0; i < skinCount; i++)
    {
      sum += skinRing[i];
    }
    status.skinTemp = sum / skinCount;
  }

  status.resultQuality =
      qualityCount > 0 ? (uint8_t)(qualitySum / qualityCount) : 0;
  status.progress = 100;
  status.secondsLeft = 0;
  status.state = SpotState::DONE;

  sendDone();
}

void fail(const char *reason)
{
  status.state = SpotState::FAILED;
  status.failReason = reason;
  sendFailed(reason);
}
} // namespace

// ---------------------------------------------------------------------------
// API PUBLIK
// ---------------------------------------------------------------------------

void startSpotCheck()
{
  status = SpotStatus();
  resetAccumulators();

  status.state = SpotState::WAIT_CONTACT;
  stateSince = millis();
  lastTick = 0;

  restartPulseMeasurement(); // buang sisa pengukuran lama di sensor
  sendSimple("waiting");
}

void cancelSpotCheck()
{
  if (isSpotCheckRunning())
  {
    status.state = SpotState::IDLE;
    sendSimple("cancelled");
    return;
  }
  status.state = SpotState::IDLE; // DONE/FAILED/IDLE -> IDLE tanpa event
}

bool isSpotCheckRunning()
{
  return status.state == SpotState::WAIT_CONTACT ||
         status.state == SpotState::MEASURING;
}

SpotStatus getSpotStatus()
{
  return status;
}

void updateSpotCheck()
{
  if (!isSpotCheckRunning())
  {
    return;
  }

  const unsigned long now = millis();
  if (now - lastTick < 1000UL)
  {
    return;
  }
  lastTick = now;

  PulseData pulse;
  IrTempData skin;
  getPulseData(pulse);
  getIrTempData(skin);

  // --- Menunggu ibu jari menempel ---
  if (status.state == SpotState::WAIT_CONTACT)
  {
    if (pulse.fingerPresent)
    {
      resetAccumulators();
      status.state = SpotState::MEASURING;
      sendProgress();
    }
    else if (now - stateSince > WAIT_CONTACT_MAX_MS)
    {
      fail("no_contact");
    }
    return;
  }

  // --- Mengukur ---
  if (!pulse.fingerPresent)
  {
    if (++lostSeconds >= LOST_CONTACT_RESET_S)
    {
      // Kontak hilang: ulang dari awal supaya hasil tidak tercampur.
      resetAccumulators();
      status.state = SpotState::WAIT_CONTACT;
      stateSince = now;
      restartPulseMeasurement();
      sendSimple("waiting");
    }
    return;
  }

  lostSeconds = 0;
  contactSeconds++;

  status.liveBpm = pulse.bpmValid ? (int)lroundf(pulse.bpm) : 0;
  status.quality = pulse.quality;

  if (pulse.bpmValid && bpmCount < MAX_SAMPLES)
  {
    bpmSamples[bpmCount++] = (int)lroundf(pulse.bpm);
  }
  if (pulse.spo2Valid && spo2Count < MAX_SAMPLES)
  {
    spo2Samples[spo2Count++] = (int)lroundf(pulse.spo2);
  }
  if (skin.valid && contactSeconds >= SKIN_SETTLE_S)
  {
    skinRing[skinPos] = skin.objectTemp;
    skinPos = (skinPos + 1) % 5;
    if (skinCount < 5)
    {
      skinCount++;
    }
  }
  qualitySum += pulse.quality;
  qualityCount++;

  uint16_t progress = (uint16_t)contactSeconds * 95 / MEASURE_MIN_S;
  if (progress > 95)
  {
    progress = 95;
  }
  status.progress = (uint8_t)progress;
  status.secondsLeft =
      (contactSeconds >= MEASURE_MAX_S) ? 0 : (MEASURE_MAX_S - contactSeconds);

  if (contactSeconds >= MEASURE_MIN_S && bpmStable())
  {
    finish();
  }
  else if (contactSeconds >= MEASURE_MAX_S)
  {
    if (bpmCount >= BPM_MIN_FOR_TIMEOUT)
    {
      finish();
    }
    else
    {
      fail("poor_signal");
    }
  }
  else
  {
    sendProgress();
  }
}