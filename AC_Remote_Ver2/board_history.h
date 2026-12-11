#pragma once

#include "ac_types.h"
#include <Arduino.h>

namespace smartir {
void syncHistoryClock(uint32_t unixSeconds);
void recordClimateCommand(const Command &command, bool automatic, bool handTest, bool sent, int people,
                          int slot, const RuntimeState &before, const RuntimeState &after);
void recordRoomReturn(bool countValid, int people, int slot);
bool awaitingRoomReturn();
String climateHistoryJson(bool storageReady, uint32_t before);
bool recordDoorwayPassage(bool entering, bool handTest, int count, uint32_t at);
String passageHistoryJson(bool storageReady, bool handTest, uint32_t before, bool lost);
}
