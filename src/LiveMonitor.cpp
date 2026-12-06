#include <Arduino.h>
#include <ArduinoJson.h>
#include <math.h>

#include "BleDebug.h"
#include "Environment.h"
#include "LiveMonitor.h"
#include "Sensors.h"

namespace
{
constexpr unsigned long SEND_INTERVAL_MS = 1000UL;

float round1(float value)
{
  return roundf(value * 10.0f) / 10.0f;
}
} // namespace

void updateLiveMonitor()
{
  static unsigned long lastSend = 0;

  if (!isLiveMonitorOn())
  {
    return;
  }

  const unsigned long now = millis();
  if (now - lastSend < SEND_INTERVAL_MS)
  {
    return;
  }
  lastSend = now;

  IrTempData skin;
  PulseData pulse;
  getIrTempData(skin);
  getPulseData(pulse);
  const EnvData &env = getEnvData();

  JsonDocument doc;
  doc["event"] = "sensor_data";

  // Detak jantung (0 = tidak valid / belum ada).
  doc["contact"] = pulse.fingerPresent;
  doc["bpm"] = pulse.bpmValid ? (int)lroundf(pulse.bpm) : 0;
  doc["spo2"] = pulse.spo2Valid ? (int)lroundf(pulse.spo2) : 0;
  doc["q"] = pulse.quality;

  // Suhu kulit (GY-906 menghadap kulit).
  if (skin.valid)
  {
    doc["skin"] = round1(skin.objectTemp);
  }

  // Lingkungan (BME280).
  if (env.valid)
  {
    doc["temp"] = round1(env.temperature);
    doc["hum"] = round1(env.humidity);
    doc["pres"] = round1(env.pressure);
    doc["slp"] = round1(env.seaLevelPressure);
    doc["alt"] = (int)lroundf(env.altitude);
    doc["dew"] = round1(env.dewPoint);
    doc["heat"] = round1(env.heatIndex);

    if (env.trendReady)
    {
      doc["trend"] = round1(env.pressureTrend3h);
      doc["fc"] = env.forecast;
    }
  }

  String payload;
  serializeJson(doc, payload);
  bleSendJson(payload); // diam-diam gagal kalau BLE belum tersambung / MTU kecil
}