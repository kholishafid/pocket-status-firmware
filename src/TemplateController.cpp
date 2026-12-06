#include <Preferences.h>
#include <time.h>
#include <WiFi.h>

#include "Config.h"
#include "Display.h"
#include "Environment.h"
#include "SensorTemplates.h"
#include "Sensors.h"
#include "SpotCheck.h"
#include "TemplateController.h"

namespace
{
// Urutan putaran tombol BOOT.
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

// ---------------------------------------------------------------------------
// TOMBOL, DATA, RENDER
// ---------------------------------------------------------------------------

void TemplateController::handleButton()
{
  bool reading = digitalRead(BUTTON_PIN);

  if (reading != lastReading_)
  {
    lastDebounceTime_ = millis();
  }

  if (millis() - lastDebounceTime_ >= DEBOUNCE_MS &&
      reading != stableButtonState_)
  {
    stableButtonState_ = reading;

    if (stableButtonState_ == LOW)
    {
      currentTemplate_ = nextEnabled(currentTemplate_);
      lastAutoAdvance_ = millis();
      Serial.println("Template changed");
    }
  }

  lastReading_ = reading;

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
      Serial.println("Template auto-advanced");
    }
    lastAutoAdvance_ = now;
  }
}

void TemplateController::updateData()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    return;
  }

  const unsigned long now = millis();

  switch (currentTemplate_)
  {
  case Template::WEATHER:
    if (lastWeatherUpdate_ == 0 ||
        now - lastWeatherUpdate_ >= DATA_FETCH_INTERVAL)
    {
      fetchWeather(weather_);
      lastWeatherUpdate_ = millis();
    }
    break;

  case Template::FINANCE:
    if (lastFinanceUpdate_ == 0 ||
        now - lastFinanceUpdate_ >= DATA_FETCH_INTERVAL)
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
    }
    break;

  case Template::JADWAL_SHOLAT:
    if (lastSholatUpdate_ == 0 ||
        now - lastSholatUpdate_ >= DATA_FETCH_INTERVAL)
    {
      fetchSholat(sholat_);
      lastSholatUpdate_ = millis();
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
      drawClock(timeText, dateText);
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

  lastWeatherUpdate_ = 0; 
  lastFinanceUpdate_ = 0;
  lastSholatUpdate_ = 0;
  lastAutoAdvance_ = millis();
  
  Serial.println("BLE Command: Layar diganti ke " + templateName);
}