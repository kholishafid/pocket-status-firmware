#include <Arduino.h>
#include <string.h>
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
  drawTitle(d, "SUHU KULIT");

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
  d.drawStr(0, 52, "KULIT");

  // Kolom kanan: suhu ruang + puncak 8 detik terakhir.
  d.drawStr(84, 21, "SENSOR");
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
    d.drawStr(0, 56, "Cek kabel D21/D22");
    d.sendBuffer();
    return;
  }

  if (!p.fingerPresent)
  {
    d.setFont(u8g2_font_6x10_tf);
    drawCentered(d, 32, "Tempelkan sensor");
    drawCentered(d, 45, "ke kulit");
    d.setFont(u8g2_font_5x8_tf);
    drawCentered(d, 61, "Tahan & jangan gerak");
    d.sendBuffer();
    return;
  }

  const bool beat = p.lastBeatMs != 0 && (millis() - p.lastBeatMs) < 150;
  drawHeart(d, 8, 26, beat);

  char buf[8];

  d.setFont(u8g2_font_5x8_tf);
  d.drawStr(20, 20, "BPM");
  d.drawStr(74, 20, "SpO2");
  snprintf(buf, sizeof(buf), "Q%u%%", (unsigned)p.quality);
  d.drawStr(102, 20, buf);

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

void drawSpotCheckTemplate(U8G2 &d, const SpotStatus &s)
{
  d.clearBuffer();
  char buf[28];

  switch (s.state)
  {
  case SpotState::IDLE:
    drawTitle(d, "UKUR");
    d.setFont(u8g2_font_6x10_tf);
    drawCentered(d, 32, "Siap mengukur");
    d.setFont(u8g2_font_5x8_tf);
    drawCentered(d, 48, "Mulai dari aplikasi");
    break;

  case SpotState::WAIT_CONTACT:
    drawTitle(d, "UKUR");
    d.setFont(u8g2_font_6x10_tf);
    drawCentered(d, 32, "Tempelkan ibu jari");
    drawCentered(d, 45, "pada sensor");
    d.setFont(u8g2_font_5x8_tf);
    drawCentered(d, 61, "Menunggu kontak...");
    break;

  case SpotState::MEASURING:
  {
    drawTitle(d, "MENGUKUR");
    drawHeart(d, 8, 26, (millis() / 400) % 2 == 0);

    d.setFont(u8g2_font_5x8_tf);
    d.drawStr(20, 21, "BPM");
    snprintf(buf, sizeof(buf), "Q%u%%", (unsigned)s.quality);
    d.drawStr(102, 21, buf);

    d.setFont(u8g2_font_logisoso16_tf);
    if (s.liveBpm > 0)
      snprintf(buf, sizeof(buf), "%d", s.liveBpm);
    else
      snprintf(buf, sizeof(buf), "--");
    d.drawStr(20, 40, buf);

    d.drawFrame(0, 46, d.getDisplayWidth(), 8);
    d.drawBox(2, 48, ((d.getDisplayWidth() - 4) * s.progress) / 100, 4);

    d.setFont(u8g2_font_5x8_tf);
    snprintf(buf, sizeof(buf), "Tahan, sisa maks %us", (unsigned)s.secondsLeft);
    drawCentered(d, 63, buf);
    break;
  }

  case SpotState::DONE:
  {
    drawTitle(d, "HASIL");

    d.setFont(u8g2_font_logisoso24_tf);
    if (s.bpm > 0)
      snprintf(buf, sizeof(buf), "%d", s.bpm);
    else
      snprintf(buf, sizeof(buf), "--");
    d.drawStr(0, 44, buf);

    d.setFont(u8g2_font_5x8_tf);
    d.drawStr(0, 53, "BPM");

    d.drawStr(78, 24, "SpO2 est");
    d.setFont(u8g2_font_logisoso16_tf);
    if (s.spo2 > 0)
      snprintf(buf, sizeof(buf), "%d%%", s.spo2);
    else
      snprintf(buf, sizeof(buf), "--");
    d.drawStr(78, 42, buf);

    d.setFont(u8g2_font_5x8_tf);
    snprintf(buf, sizeof(buf), "Q%u%%", (unsigned)s.resultQuality);
    d.drawStr(78, 53, buf);

    d.setFont(u8g2_font_6x10_tf);
    if (s.hasSkin)
      snprintf(buf, sizeof(buf), "Kulit %.1f C", s.skinTemp);
    else
      snprintf(buf, sizeof(buf), "Kulit --");
    drawCentered(d, 63, buf);
    break;
  }

  case SpotState::FAILED:
    drawTitle(d, "GAGAL");
    d.setFont(u8g2_font_6x10_tf);
    if (strcmp(s.failReason, "no_contact") == 0)
      drawCentered(d, 30, "Jari tidak terdeteksi");
    else
      drawCentered(d, 30, "Sinyal terlalu lemah");
    d.setFont(u8g2_font_5x8_tf);
    drawCentered(d, 46, "Tempelkan lebih pas,");
    drawCentered(d, 57, "lalu ukur ulang");
    break;
  }

  d.sendBuffer();
}