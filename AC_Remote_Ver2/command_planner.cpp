#include "command_planner.h"
namespace smartir {
const char *planErrorCode(PlanError e) {
  const char *codes[]={"none","profile_not_learned","temperature_range","target_unknown","fan_unsupported","previous_power_unknown","raw_combination_not_learned","raw_carrier_not_configured"};
  return e<=PlanError::RawCarrierUnknown ? codes[static_cast<uint8_t>(e)] : "invalid";
}
PlanError planCommand(const Profile &p,const RuntimeState &r,const Command &c,CommandPlan *out) {
  if(!validProfile(p) || p.meta.stage<Stage::Learned) return PlanError::NotLearned;
  CommandPlan plan;
  plan.desired=r.targetKnown ? r.desired : p.meta.baseline;
  if(c.action==Action::PowerOn || c.action==Action::PowerOff) {
    plan.desired.power=c.action==Action::PowerOn;
    plan.feature=Feature::Power;
  } else if(c.action==Action::SetFan) {
    if(c.value<0 || c.value>=4 || !(p.meta.fanMask & (1U<<c.value))) return PlanError::FanUnsupported;
    plan.desired.fan=static_cast<Fan>(c.value);
    plan.desired.nativeFan=255; // a new user choice replaces the decoded sublevel
    plan.desired.power=1; plan.desired.mode=Mode::Cool;
    plan.feature=Feature::Fan;
  } else {
    float desired=c.value;
    if(c.action==Action::TempUp || c.action==Action::TempDown) {
      if(!r.targetKnown) return PlanError::UnknownTarget;
      desired=r.desired.degrees+(c.action==Action::TempUp ? 1 : -1);
    }
    if(desired<p.meta.minTemp || desired>p.meta.maxTemp) return PlanError::TemperatureRange;
    plan.desired.degrees=desired; plan.desired.celsius=1;
    plan.desired.power=1; plan.desired.mode=Mode::Cool;
    plan.feature=Feature::Temperature;
  }
  if(p.meta.backend==Backend::RawOnly) {
    if(!p.meta.rawCarrierConfigured || p.meta.carrierHz<20000 || p.meta.carrierHz>60000 || p.meta.duty<10 || p.meta.duty>50)
      return PlanError::RawCarrierUnknown;
    for(uint8_t i=0;i<p.meta.sampleCount;++i) {
      const Sample &s=p.samples[i];
      if(c.action==Action::PowerOff ? !s.state.power : sameClimate(s.state,plan.desired)) {
        plan.rawSample=i; break;
      }
    }
    if(plan.rawSample<0) return PlanError::RawCombinationMissing;
  } else if(p.meta.requiresPreviousPower && !r.powerKnown) return PlanError::PreviousPowerUnknown;
  *out=plan; return PlanError::None;
}
}
