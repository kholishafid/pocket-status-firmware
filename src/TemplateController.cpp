#include <Preferences.h>
#include <time.h>
#include <WiFi.h>

#include "BleDebug.h"
#include "Config.h"
#include "Display.h"
#include "Environment.h"
#include "SensorTemplates.h"
#include "Sensors.h"
#include "SpotCheck.h"
#include "TemplateController.h"

namespace
{
// Urutan putaran tombol (push button).
constexpr Template kCycleOrder[] = {
    Template::CLOCK,
    Template::WEATHER,
    Template::ENVIRONMENT,
    Template::ENV_PRESSURE,
    Template::ENV_COMFORT,
    Template::ENV_MINMAX,
    Template::IR_TEMP,
    Template::PULSE,
    Template::SPOT_CHECK,
    Template::FINANCE,
    Template::JADWAL_SHOLAT,
    Template::IDLE_FACE};

constexpr size_t kCycleCount = sizeof(kCycleOrder) / sizeof(kCycleOrder[0]);

uint16_t bitOf(Template t)
{
  return (uint16_t)(1u << static_cast<uint8_t>(t));
}
} // namespace

TemplateController::TemplateController(
    WeatherData &weather,
    FinanceData &finance,
    uint8_t &financePage,
    SholatData &sholat)
    : weather_(weather),
      finance_(finance),
      financePage_(financePage),
      sholat_(sholat)
{
}

const char *TemplateController::nameOf(Template t)
{
  switch (t)
  {
  case Template::IDLE_FACE:
    return "catface";
  case Template::CLOCK:
    return "clock";
  case Template::WEATHER:
    return "weather";
  case Template::ENVIRONMENT:
    return "environment";
  case Template::ENV_PRESSURE:
    return "pressure";
  case Template::ENV_COMFORT:
    return "comfort";
  case Template::ENV_MINMAX:
    return "env_minmax";
  case Template::IR_TEMP:
    return "ir_temp";
  case Template::PULSE:
    return "pulse";
  case Template::SPOT_CHECK:
    return "spot";
  case Template::FINANCE:
    return "finance";
  case Template::JADWAL_SHOLAT:
    return "jadwal_sholat";
  }
  return "clock";
}

// ---------------------------------------------------------------------------
// DAFTAR TEMPLATE AKTIF (ikut putaran tombol)
// ---------------------------------------------------------------------------

void TemplateController::loadEnabled()
{
  Preferences prefs;
  prefs.begin("tpl", false);
  enabledMask_ = prefs.getUShort("mask", 0xFFFF);
  autoAdvanceEnabled_ = prefs.getBool("auto", false);
  prefs.end();

  if (enabledMask_ == 0)
  {
    enabledMask_ = 0xFFFF;
  }

  lastAutoAdvance_ = millis();
}

void TemplateController::saveEnabled()
{
  Preferences prefs;
  prefs.begin("tpl", false);
  prefs.putUShort("mask", enabledMask_);
  prefs.end();
}

void TemplateController::saveAutoAdvanceEnabled()
{
  Preferences prefs;
  prefs.begin("tpl", false);
  prefs.putBool("auto", autoAdvanceEnabled_);
  prefs.end();
}

bool TemplateController::isEnabled(Template t) const
{
  return (enabledMask_ & bitOf(t)) != 0;
}

void TemplateController::setAutoAdvanceEnabled(bool enabled)
{
  if (autoAdvanceEnabled_ == enabled)
  {
    lastAutoAdvance_ = millis();
    return;
  }

  autoAdvanceEnabled_ = enabled;
  lastAutoAdvance_ = millis();
  saveAutoAdvanceEnabled();
}

bool TemplateController::autoAdvanceEnabled() const
{
  return autoAdvanceEnabled_;
}

void TemplateController::setEnabledFromCsv(const String &csv)
{
  uint16_t mask = 0;
  int start = 0;

  while (start <= (int)csv.length())
  {
    const int comma = csv.indexOf(',', start);
    String item =
        (comma < 0) ? csv.substring(start) : csv.substring(start, comma);
    item.trim();

    for (size_t i = 0; i < kCycleCount; i++)
    {
      if (item == nameOf(kCycleOrder[i]) ||
          (item == "idle" && kCycleOrder[i] == Template::IDLE_FACE))
      {
        mask |= bitOf(kCycleOrder[i]);
      }
    }

    if (comma < 0)
    {
      break;
    }
    start = comma + 1;
  }

  // Minimal satu template harus aktif, kalau tidak putaran tombol mati.
  if (mask == 0)
  {
    return;
  }

  enabledMask_ = mask;
  saveEnabled();
}

String TemplateController::enabledCsv() const
{
  String csv = "";
  for (size_t i = 0; i < kCycleCount; i++)
  {
    if (isEnabled(kCycleOrder[i]))
    {
      if (csv.length() > 0)
      {
        csv += ",";
      }
      csv += nameOf(kCycleOrder[i]);
    }
  }
  return csv;
}

Template TemplateController::nextEnabled(Template from, bool skipSpotCheck) const
{
  size_t idx = 0;
  for (size_t i = 0; i < kCycleCount; i++)
  {
    if (kCycleOrder[i] == from)
    {
      idx = i;
      break;
    }
  }

  for (size_t step = 1; step <= kCycleCount; step++)
  {
    const Template candidate = kCycleOrder[(idx + step) % kCycleCount];
    if (isEnabled(candidate) &&
        (!skipSpotCheck || candidate != Template::SPOT_CHECK))
    {
      return candidate;
    }
  }
  return from;
}

Template TemplateController::prevEnabled(Template from, bool skipSpotCheck) const
{
  size_t idx = 0;
  for (size_t i = 0; i < kCycleCount; i++)
  {
    if (kCycleOrder[i] == from)
    {
      idx = i;
      break;
    }
  }

  for (size_t step = 1; step <= kCycleCount; step++)
  {
    const Template candidate = kCycleOrder[(idx + kCycleCount - (step % kCycleCount)) % kCycleCount];
    if (isEnabled(candidate) &&
        (!skipSpotCheck || candidate != Template::SPOT_CHECK))
    {
      return candidate;
    }
  }
  return from;
}

// ---------------------------------------------------------------------------
// TOMBOL, DATA, RENDER
// ---------------------------------------------------------------------------

void TemplateController::handleButtonPin(int pin, ButtonState &state, bool next)
{
  bool reading = digitalRead(pin);

  if (reading != state.lastReading)
  {
    state.lastDebounceTime = millis();
  }

  if (millis() - state.lastDebounceTime >= DEBOUNCE_MS &&
      reading != state.stableState)
  {
    state.stableState = reading;

    if (state.stableState == LOW)
    {
      const Template previous = currentTemplate_;
      currentTemplate_ = next ? nextEnabled(currentTemplate_)
                              : prevEnabled(currentTemplate_);
      if (currentTemplate_ != previous)
      {
        templateChanged_ = true;
      }
      lastAutoAdvance_ = millis();
      Serial.print("[BTN] Terdeteksi tekan GPIO");
      Serial.print(pin);
      Serial.print(next ? " (NEXT)" : " (PREV)");
      Serial.print(" -> template: ");
      Serial.println(nameOf(currentTemplate_));
    }
  }

  state.lastReading = reading;
}

void TemplateController::handleButton()
{
  handleButtonPin(BUTTON_NEXT_PIN, nextButton_, true);
  handleButtonPin(BUTTON_PREV_PIN, prevButton_, false);

  const unsigned long now = millis();
  if (currentTemplate_ == Template::SPOT_CHECK)
  {
    lastAutoAdvance_ = now;
  }
  else if (autoAdvanceEnabled_ &&
           now - lastAutoAdvance_ >= TEMPLATE_AUTO_ADVANCE_INTERVAL_MS)
  {
    const Template next = nextEnabled(currentTemplate_, true);
    if (next != currentTemplate_)
    {
      currentTemplate_ = next;
      templateChanged_ = true;
      Serial.println("Template auto-advanced");
    }
    lastAutoAdvance_ = now;
  }
}

bool TemplateController::dataFetchDue(unsigned long lastUpdate) const
{
  const unsigned long now = millis();
  return lastUpdate == 0 || now - lastUpdate >= DATA_FETCH_INTERVAL;
}

bool TemplateController::currentNeedsLoading() const
{
  // Loading hanya ditampilkan kalau data memang belum ada dan request akan
  // dijalankan. Kalau data lama masih tersedia, template langsung memakai
  // data tersebut tanpa loading.
  if (WiFi.status() != WL_CONNECTED)
  {
    return false;
  }

  switch (currentTemplate_)
  {
  case Template::WEATHER:
    return !weather_.valid && dataFetchDue(lastWeatherUpdate_);
  case Template::FINANCE:
    return !finance_.valid && dataFetchDue(lastFinanceUpdate_);
  case Template::JADWAL_SHOLAT:
    return !sholat_.valid && dataFetchDue(lastSholatUpdate_);
  default:
    return false;
  }
}

bool TemplateController::updateData()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    return false;
  }

  switch (currentTemplate_)
  {
  case Template::WEATHER:
    if (dataFetchDue(lastWeatherUpdate_))
    {
      fetchWeather(weather_);
      lastWeatherUpdate_ = millis();
      return true;
    }
    break;

  case Template::FINANCE:
    if (dataFetchDue(lastFinanceUpdate_))
    {
      Serial.println("Starting finance fetch...");
      if (fetchFinance(finance_))
      {
        Serial.println("Finance fetch success");
      }
      else
      {
        Serial.println("Finance fetch failed");
      }
      lastFinanceUpdate_ = millis();
      return true;
    }
    break;

  case Template::JADWAL_SHOLAT:
    if (dataFetchDue(lastSholatUpdate_))
    {
      fetchSholat(sholat_);
      lastSholatUpdate_ = millis();
      return true;
    }
    break;

  // Template di bawah ini tidak butuh internet.
  case Template::IDLE_FACE:
  case Template::CLOCK:
  case Template::ENVIRONMENT:
  case Template::ENV_PRESSURE:
  case Template::ENV_COMFORT:
  case Template::ENV_MINMAX:
  case Template::IR_TEMP:
  case Template::PULSE:
  case Template::SPOT_CHECK:
    break;
  }

  return false;
}

void TemplateController::render()
{
  switch (currentTemplate_)
  {
  case Template::IDLE_FACE:
    break;
  case Template::CLOCK:
  {
    struct tm timeInfo;
    if (getLocalTime(&timeInfo, 10))
    {
      char timeText[12];
      char dateText[24];

      strftime(timeText, sizeof(timeText), "%H:%M:%S", &timeInfo);
      strftime(dateText, sizeof(dateText), "%a, %d %b", &timeInfo);
      drawClock(
          timeText,
          dateText,
          WiFi.status() == WL_CONNECTED,
          isBleConnected());
    }
    else
    {
      drawMessage("Waiting for time...");
    }
    break;
  }
  case Template::WEATHER:
    drawWeather(weather_);
    break;
  case Template::ENVIRONMENT:
    drawEnvTemplate(getDisplay(), getEnvData(), EnvView::LIVE);
    break;
  case Template::ENV_PRESSURE:
    drawEnvTemplate(getDisplay(), getEnvData(), EnvView::PRESSURE);
    break;
  case Template::ENV_COMFORT:
    drawEnvTemplate(getDisplay(), getEnvData(), EnvView::COMFORT);
    break;
  case Template::ENV_MINMAX:
    drawEnvTemplate(getDisplay(), getEnvData(), EnvView::MINMAX);
    break;
  case Template::IR_TEMP:
  {
    IrTempData irTemp;
    getIrTempData(irTemp);
    drawIrTempTemplate(getDisplay(), irTemp);
    break;
  }
  case Template::PULSE:
  {
    PulseData pulse;
    getPulseData(pulse);
    drawPulseTemplate(getDisplay(), pulse);
    break;
  }
  case Template::SPOT_CHECK:
    drawSpotCheckTemplate(getDisplay(), getSpotStatus());
    break;
  case Template::FINANCE:
    drawFinanceTemplate(getDisplay(), finance_, financePage_);
    break;
  case Template::JADWAL_SHOLAT:
    drawSholatTemplate(getDisplay(), sholat_);
    break;
  }
}

void TemplateController::renderLoading()
{
  switch (currentTemplate_)
  {
  case Template::WEATHER:
    drawLoading("Memuat cuaca...");
    break;
  case Template::FINANCE:
    drawLoading("Memuat pasar...");
    break;
  case Template::JADWAL_SHOLAT:
    drawLoading("Memuat sholat...");
    break;
  default:
    drawMessage("Memuat...");
    break;
  }
}

bool TemplateController::consumeTemplateChanged()
{
  const bool changed = templateChanged_;
  templateChanged_ = false;
  return changed;
}

void TemplateController::onWeatherLocationChanged()
{
  weather_.valid = false;
  lastWeatherUpdate_ = 0;

  if (currentTemplate_ == Template::WEATHER)
  {
    // Paksa layar weather langsung menampilkan loading lalu fetch lokasi baru.
    templateChanged_ = true;
  }
}

Template TemplateController::current() const
{
  return currentTemplate_;
}

// Template denyut butuh refresh cepat (gelombang bergerak), suhu kulit sedang,
// sisanya cukup 1 detik.
unsigned long TemplateController::renderIntervalMs() const
{
  switch (currentTemplate_)
  {
  case Template::PULSE:
    return 80;
  case Template::SPOT_CHECK:
    return 150;
  case Template::IR_TEMP:
    return 250;
  default:
    return 1000;
  }
}

void TemplateController::setTemplateByName(const String& templateName)
{
  const Template previous = currentTemplate_;

  if (templateName == "weather") {
    currentTemplate_ = Template::WEATHER;
  } 
  else if (templateName == "environment" || templateName == "sensor") {
    currentTemplate_ = Template::ENVIRONMENT;
  }
  else if (templateName == "pressure") {
    currentTemplate_ = Template::ENV_PRESSURE;
  }
  else if (templateName == "comfort") {
    currentTemplate_ = Template::ENV_COMFORT;
  }
  else if (templateName == "env_minmax") {
    currentTemplate_ = Template::ENV_MINMAX;
  }
  else if (templateName == "ir_temp" || templateName == "suhu_ir") {
    currentTemplate_ = Template::IR_TEMP;
  }
  else if (templateName == "pulse" || templateName == "detak") {
    currentTemplate_ = Template::PULSE;
  }
  else if (templateName == "spot" || templateName == "measure") {
    currentTemplate_ = Template::SPOT_CHECK;
  }
  else if (templateName == "finance") {
    currentTemplate_ = Template::FINANCE;
  } 
  else if (templateName == "jadwal_sholat") {
    currentTemplate_ = Template::JADWAL_SHOLAT;
  } 
  else if (templateName == "catface" || templateName == "idle") {
    currentTemplate_ = Template::IDLE_FACE;
  } 
  else if (templateName == "clock") {
    currentTemplate_ = Template::CLOCK;
  }

  if (currentTemplate_ != previous)
  {
    templateChanged_ = true;
  }

  // Timer fetch TIDAK direset saat pindah template. Data lama tetap dipakai
  // dan request berikutnya mengikuti interval berkala (DATA_FETCH_INTERVAL),
  // supaya pindah template tidak memicu fetch berulang.
  lastAutoAdvance_ = millis();

  Serial.println("BLE Command: Layar diganti ke " + templateName);
}