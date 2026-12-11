#pragma once
#include "ac_types.h"
namespace smartir {
enum class PlanError : uint8_t { None, NotLearned, TemperatureRange, UnknownTarget, FanUnsupported, PreviousPowerUnknown, RawCombinationMissing, RawCarrierUnknown };
struct CommandPlan {
  AcState desired;
  int8_t rawSample = -1;
  Feature feature = Feature::Power;
};
PlanError planCommand(const Profile &profile,const RuntimeState &runtime,const Command &command,CommandPlan *plan);
const char *planErrorCode(PlanError error);
}
