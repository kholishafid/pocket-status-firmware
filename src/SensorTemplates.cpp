#include <Arduino.h>
#include <U8g2lib.h>

#include "SensorTemplates.h"

namespace
{
void drawTitle(U8G2 &d, const char *title)
{
  d.setFont(u8g2_font_6x10_tf);
  d.drawStr(0, 9, title);
  d.drawHLine(0, 12, d.getDisplayWidth());
}

void drawCentered(U8G2 &d, int y, const char *text)
{
  d.drawStr((d.getDisplayWidth() - d.getStrWidth(text)) / 2, y, text);
}

// Ikon hati; membesar sesaat setiap ada detak.
void drawHeart(U8G2 &d, int cx, int cy, bool big)
{
  const int r = big ? 4 : 3;
  d.drawDisc(cx - r, cy - 1, r);
  d.drawDisc(cx + r, cy - 1, r);
  d.drawTriangle(cx - 2 * r + 1, cy, cx + 2 * r - 1, cy, cx, cy + 2 * r);
}

// Gelombang denyut, terbaru di kanan.
void drawWave(U8G2 &d, const PulseData &p, int top, int bottom)
{
  const int count = p.waveCount;
  if (count < 2)
  {
    return;
  }

  int32_t lo = p.wave[0];
  int32_t hi = p.wave[0];
  for (int i = 1; i < count; i++)
  {
    if (p.wave[i] < lo) lo = p.wave[i];
    if (p.wave[i] > hi) hi = p.wave[i];
  }

  // Rentang minimum supaya derau kecil tidak digambar seperti denyut.
  int32_t span = hi - lo;
  if (span < 150)
  {
    span = 150;
  }
  const int32_t base = (hi + lo) / 2 - span / 2;
  const int height = bottom - top;
  const int startX = d.getDisplayWidth() - count;

  int prevY = bottom - (int)(((int64_t)(p.wave[0] - base) * height) / span);
  for (int i = 1; i < count; i++)
  {
    int y = bottom - (int)(((int64_t)(p.wave[i] - base) * height) / span);
    if (y < top) y = top;
    if (y > bottom) y = bottom;
    d.drawLine(startX + i - 1, prevY, startX + i, y);
    prevY = y;
  }
}
} // namespace

void drawIrTempTemplate(U8G2 &d, const IrTempData &t)
{
  d.clearBuffer();
  drawTitle(d, "SUHU IR");

  if (!t.sensorOk)
  {
    d.setFont(u8g2_font_6x10_tf);
    d.drawStr(0, 26, "Sensor GY-906");
    d.drawStr(0, 40, "belum terbaca");
    d.setFont(u8g2_font_5x8_tf);
    d.drawStr(0, 56, "Cek kabel D32/D33");
    d.sendBuffer();
    return;
  }

  if (!t.valid)
  {
    d.setFont(u8g2_font_6x10_tf);
    drawCentered(d, 38, "Membaca...");
    d.sendBuffer();
    return;
  }

  char buf[28];

  d.setFont(u8g2_font_logisoso24_tf);
  snprintf(buf, sizeof(buf), "%.1f", t.objectTemp);
  d.drawStr(0, 42, buf);
  const int w = d.getStrWidth(buf);

  d.setFont(u8g2_font_6x10_tf);
  d.drawStr(w + 2, 26, "C");

  d.setFont(u8g2_font_5x8_tf);
  d.drawStr(0, 52, "OBJEK");

  // Kolom kanan: suhu ruang + puncak 8 detik terakhir.
  d.drawStr(84, 21, "RUANG");
  d.setFont(u8g2_font_6x10_tf);
  snprintf(buf, sizeof(buf), "%.1fC", t.ambientTemp);
  d.drawStr(84, 32, buf);

  d.setFont(u8g2_font_5x8_tf);
  d.drawStr(84, 43, "PUNCAK");
  d.setFont(u8g2_font_6x10_tf);
  snprintf(buf, sizeof(buf), "%.1fC", t.peakObject);
  d.drawStr(84, 54, buf);

  d.setFont(u8g2_font_5x8_tf);
  snprintf(buf, sizeof(buf), "MIN %.1f  MAX %.1f", t.minObject, t.maxObject);
  d.drawStr(0, 63, buf);

  d.sendBuffer();
}

void drawPulseTemplate(U8G2 &d, const PulseData &p)
{
  d.clearBuffer();
  drawTitle(d, "DETAK & SpO2");

  if (!p.sensorOk)
  {
    d.setFont(u8g2_font_6x10_tf);
    d.drawStr(0, 26, "Sensor MAX30102");
    d.drawStr(0, 40, "belum terbaca");
    d.setFont(u8g2_font_5x8_tf);
    d.drawStr(0, 56, "Cek kabel D32/D33");
    d.sendBuffer();
    return;
  }

  if (!p.fingerPresent)
  {
    d.setFont(u8g2_font_6x10_tf);
    drawCentered(d, 32, "Letakkan jari");
    drawCentered(d, 45, "di atas sensor");
    d.setFont(u8g2_font_5x8_tf);
    drawCentered(d, 61, "Tekan ringan & diam");
    d.sendBuffer();
    return;
  }

  const bool beat = p.lastBeatMs != 0 && (millis() - p.lastBeatMs) < 150;
  drawHeart(d, 8, 26, beat);

  char buf[8];

  d.setFont(u8g2_font_5x8_tf);
  d.drawStr(20, 20, "BPM");
  d.drawStr(74, 20, "SpO2");

  d.setFont(u8g2_font_logisoso16_tf);
  if (p.bpmValid)
    snprintf(buf, sizeof(buf), "%.0f", p.bpm);
  else
    snprintf(buf, sizeof(buf), "--");
  d.drawStr(20, 38, buf);

  if (p.spo2Valid)
    snprintf(buf, sizeof(buf), "%.0f", p.spo2);
  else
    snprintf(buf, sizeof(buf), "--");
  d.drawStr(74, 38, buf);
  const int spo2Width = d.getStrWidth(buf);

  d.setFont(u8g2_font_6x10_tf);
  d.drawStr(74 + spo2Width + 2, 38, "%");

  // Batang kemajuan selama pengukuran awal.
  if (!(p.bpmValid && p.spo2Valid))
  {
    d.drawFrame(0, 41, d.getDisplayWidth(), 3);
    d.drawBox(0, 41, (d.getDisplayWidth() * p.progress) / 100, 3);
  }

  drawWave(d, p, 47, 63);

  d.sendBuffer();
}