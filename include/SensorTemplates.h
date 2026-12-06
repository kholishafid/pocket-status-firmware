#pragma once

#include <U8g2lib.h>

#include "Sensors.h"
#include "SpotCheck.h"

void drawIrTempTemplate(U8G2 &display, const IrTempData &data);
void drawPulseTemplate(U8G2 &display, const PulseData &data);
void drawSpotCheckTemplate(U8G2 &display, const SpotStatus &status);