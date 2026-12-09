#pragma once

namespace smartir {
class SmartIrApp;

void statusDisplayBegin();
bool statusDisplayReady();
void printRoomI2cStatus();
void statusDisplayTick(const SmartIrApp &app);
}
