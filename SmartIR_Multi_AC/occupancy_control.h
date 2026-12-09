#pragma once

#include "ac_types.h"

namespace smartir {

struct OccupancyPolicy {
  uint16_t smallMax = 2, mediumMax = 4;
  uint16_t smallTemp = 27, mediumTemp = 26, largeTemp = 25;
  uint16_t stableSeconds = 30, cooldownSeconds = 180, emptySeconds = 300;
  uint16_t emptyOff = 1;

  bool valid() const;
};

struct DoorObservation {
  bool ready = false, countValid = false, clear = false;
  int count = -1;
  uint32_t revision = 0, activity = 0;
  unsigned entered = 0, exited = 0;
};

class OccupancyControl {
 public:
  enum class Reason {
    Off, WaitingSensor, WaitingCount, WaitingDoor, Stabilizing, EmptyHold,
    Cooldown, AlreadyRequested, Sent, Manual, ProfileChanged, Failed
  };

  void arm();
  void stop(Reason reason);
  bool evaluate(const DoorObservation &door, const RuntimeState &ac, uint32_t now, Command &out);
  void noteIr(uint32_t now) { haveIr_ = true; lastIr_ = now; }
  void result(bool sent, uint32_t now);
  const char *reasonText() const;

  OccupancyPolicy policy;
  bool enabled = false;
  Reason reason = Reason::Off;
  int count = -1, target = -1;
  uint32_t waitingSeconds = 0;

 private:
  bool stable_ = false, haveIr_ = false;
  uint32_t since_ = 0, revision_ = 0, activity_ = 0, lastIr_ = 0;
  void wait(Reason why);
};

}  // namespace smartir
