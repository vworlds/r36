// The battery icon: how full it is, and whether the charger is connected.
#pragma once
#include "r36.h"

void BatteryUpdate(float dt);             // reads the battery now and then
void BatteryDraw(float right, float y);   // the icon and its number, ending at x = right; nothing without a battery
