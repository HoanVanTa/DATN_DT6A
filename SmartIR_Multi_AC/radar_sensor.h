#pragma once
#include <Arduino.h>

namespace smartir {
void radarSensorBegin();
void radarSensorTick(const char *bootId);
int radarSensorPresence();  // -1 unknown, 0 clear, 1 occupied.
size_t radarSensorJson(char (&line)[256], const char *bootId, uint32_t sequence, uint32_t now);
}
