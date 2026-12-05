#pragma once

#include <U8g2lib.h>

#include "Sensors.h"

void drawIrTempTemplate(U8G2 &display, const IrTempData &data);
void drawPulseTemplate(U8G2 &display, const PulseData &data);