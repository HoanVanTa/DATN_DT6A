#pragma once

class String;

namespace smartir {
class SmartIrApp;

void statusDisplayBegin();
bool statusDisplayReady();
const char *roomSensorStatus();
float roomCoolingTemperature();
String roomConditionsJson(const SmartIrApp &app);
void printRoomI2cStatus();
void statusDisplayTick(const SmartIrApp &app);
}
