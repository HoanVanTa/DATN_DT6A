#pragma once
#include <Arduino.h>
#include "occupancy_control.h"

namespace smartir {
void peopleSensorBegin();
void peopleSensorTick(bool learning, bool historyReady);
bool peoplePassageOverflow();
DoorObservation peopleOccupancy();
String peopleSensorJson(uint32_t after, bool learning);
// Return an error message for a command the device cannot apply.
const char *peopleSensorCommand(const String &action, const String &mode, const String &count, bool learning);
}
