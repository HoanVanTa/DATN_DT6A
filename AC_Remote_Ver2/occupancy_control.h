#pragma once

#include "ac_types.h"
#include "ld2410c.h"
#include <cmath>

namespace smartir {

constexpr float kCoolingMarginC = 0.5f;
constexpr uint32_t kTemperatureCooldownSeconds = 10;
constexpr uint32_t kManualToAutoCooldownSeconds = 10;

struct OccupancyPolicy {
  uint16_t smallMax = 2, mediumMax = 4;
  uint16_t smallTemp = 27, mediumTemp = 26, largeTemp = 25;
  uint16_t stableSeconds = 5, cooldownSeconds = 180, emptySeconds = 300;
  uint16_t emptyOff = 1;

  bool valid() const;
  int baseTemperature(int people) const;
};

struct DoorObservation {
  bool ready = false, countValid = false, clear = false;
  int count = -1;
  uint32_t revision = 0, activity = 0;
  unsigned entered = 0, exited = 0;
  bool handTest = false;
};

class OccupancyControl {
 public:
  enum class Reason {
    Off, WaitingSensor, WaitingCount, WaitingDoor, WaitingRadar, RadarOccupied,
    ConfirmingEntry, Stabilizing, EmptyHold,
    Cooldown, HandoffCooldown, AlreadyRequested, Sent, Manual, ProfileChanged, Failed, RoomComfortable
  };

  void arm();
  void stop(Reason reason);
  int coolingTarget(int people, float roomC, int minimum = kAppMin) const;
  bool evaluate(const DoorObservation &door, const RadarReading &radar,
                const RuntimeState &ac, uint32_t now, Command &out,
                float roomC = NAN, int minimum = kAppMin);
  void noteManualIr(uint32_t now) { haveIr_ = true; lastIr_ = now; lastIrWasRoomAuto_ = false; }
  void result(bool sent, uint32_t now, bool handTest = false);
  const char *reasonText() const;

  OccupancyPolicy policy;
  bool enabled = false;
  Reason reason = Reason::Off;
  int count = -1, target = -1;
  uint32_t waitingSeconds = 0;

 private:
  bool stable_ = false, haveIr_ = false, lastIrWasRoomAuto_ = false;
  uint32_t since_ = 0, revision_ = 0, activity_ = 0, radarRevision_ = 0, lastIr_ = 0;
  void wait(Reason why);
};

}  // namespace smartir
