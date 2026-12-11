#include "learning_wizard.h"
#include <stdio.h>
namespace smartir {
static SampleTag tagFor(Step s) {
  switch(s) {
    case Step::On: return SampleTag::On;
    case Step::Up1: return SampleTag::Up1;
    case Step::Up2: return SampleTag::Up2;
    case Step::Down1: return SampleTag::Down1;
    case Step::Down2: return SampleTag::Down2;
    case Step::FanLow: return SampleTag::FanLow;
    case Step::FanMedium: return SampleTag::FanMedium;
    case Step::FanHigh: return SampleTag::FanHigh;
    case Step::FanAuto: return SampleTag::FanAuto;
    default: return SampleTag::Off;
  }
}
static Fan fanForStep(Step s,Fan baseline) {
  if(s==Step::FanLow) return Fan::Low;
  if(s==Step::FanMedium) return Fan::Medium;
  if(s==Step::FanHigh) return Fan::High;
  if(s==Step::FanAuto) return Fan::Auto;
  return baseline;
}
const char *stepCode(Step s) {
  const char *codes[]={"idle","prepare","on","temp_up_1","temp_up_2","temp_down_1","temp_down_2","fan_choice","fan_low","fan_medium","fan_high","fan_auto","off","complete","cancelled"};
  return s<=Step::Cancelled ? codes[static_cast<uint8_t>(s)] : "invalid";
}
const char *rejectCode(Reject r) {
  const char *codes[]={"none","not_ready","overflow","bad_envelope","wrong_protocol","wrong_model","select_cool_celsius","wrong_temperature","wrong_fan","wrong_power","unknown_state","pending_confirmation","incomplete_frame","invalid_frame"};
  return r<=Reject::InvalidFrame ? codes[static_cast<uint8_t>(r)] : "invalid";
}
bool LearningWizard::begin(uint8_t slot,const char *id,const char *name,uint32_t now,uint8_t startTemperature) {
  if(startTemperature<kAppMin || startTemperature+2>kAppMax) return false;
  if(slot>=kProfileSlots || !name || !name[0] || strlen(name)>=sizeof(draft_.meta.name)) return false;
  selected_ = !strcmp(id,"auto") ? nullptr : findCatalog(id);
  if(strlen(id)>=sizeof(selector_) || (strcmp(id,"auto") && !catalogHasSelector(id))) return false;
  snprintf(selector_,sizeof(selector_),"%s",id);
  clearProfile(draft_);
  draft_.meta.slot=slot;
  snprintf(draft_.meta.name,sizeof(draft_.meta.name),"%s",name);
  snprintf(draft_.meta.catalogId,sizeof(draft_.meta.catalogId),"%s",id);
  snprintf(draft_.meta.deviceHint,sizeof(draft_.meta.deviceHint),"%s",id);
  draft_.meta.stage=Stage::Candidate;
  startTemperature_=startTemperature;draft_.meta.baseline.degrees=startTemperature;
  step_=Step::Prepare; stepStarted_=now; lastAccepted_=0;
  pending_=hasAccepted_=false;
  pause_=Pause::None;
  return true;
}
bool LearningWizard::active() const {
  return step_!=Step::Idle && step_!=Step::Complete && step_!=Step::Cancelled;
}
bool LearningWizard::captureStep() const {
  return active() && step_!=Step::Prepare && step_!=Step::FanChoice;
}
bool LearningWizard::ready(uint32_t now) {
  if(step_==Step::Prepare) step_=Step::On;
  else if(!paused()) return false;
  pause_=Pause::None; pending_=false; stepStarted_=now;
  return true;
}
bool LearningWizard::pauseForReposition() {
  if(!captureStep() || repositioning()) return false;
  pending_ = false;
  pause_ = Pause::Reposition;
  return true;
}
bool LearningWizard::tick(uint32_t now) {
  if(!captureStep() || paused()) return false;
  if(static_cast<uint32_t>(now-stepStarted_)<90000) return false;
  pause_=Pause::Timeout; return true;
}
float LearningWizard::expectedTemperature() const {
  float value=draft_.meta.sampleCount ? draft_.meta.baseline.degrees : startTemperature_;
  if(step_==Step::Up1 || step_==Step::Down1) value+=1;
  if(step_==Step::Up2) value+=2;
  return value;
}
Fan LearningWizard::expectedFan() const {
  return fanForStep(step_,draft_.meta.sampleCount ? draft_.meta.baseline.fan:Fan::Auto);
}
LearnResult LearningWizard::feed(const Capture &c,uint32_t now) {
  if(!captureStep() || paused())
    return {LearnCode::Rejected,Reject::NotReady,step_};
  if(pending_) return {LearnCode::Waiting,Reject::PendingConfirmation,step_};
  if(c.auxiliary) return {LearnCode::Rejected,Reject::UnknownState,step_};
  if(hasAccepted_ && static_cast<uint32_t>(now-lastAccepted_)<550)
    return {LearnCode::Waiting,Reject::None,step_};
  if(c.overflow) return {LearnCode::Rejected,Reject::Overflow,step_};
  if(c.incomplete) return {LearnCode::Rejected,Reject::IncompleteFrame,step_};
  if(c.invalidFrame) return {LearnCode::Rejected,Reject::InvalidFrame,step_};
  const Sample &s=c.sample;
  uint32_t total=0; uint16_t tiny=0;
  if(s.rawCount<20 || s.rawCount>kMaxRaw) return {LearnCode::Rejected,Reject::BadEnvelope,step_};
  for(uint16_t i=0;i<s.rawCount;++i) {
    if(!s.raw[i] || (!(i&1) && s.raw[i]>UINT16_MAX)) return {LearnCode::Rejected,Reject::BadEnvelope,step_};
    total+=s.raw[i]; tiny+=s.raw[i]<100;
  }
  if(total<10000 || total>1500000 || tiny*10U>s.rawCount)
    return {LearnCode::Rejected,Reject::BadEnvelope,step_};
  if(!s.semantic) {
    // Unknown data is never silently treated as a decoded protocol or valid state.
    if(step_!=Step::On && draft_.meta.backend!=Backend::RawOnly)
      return {LearnCode::Rejected,Reject::UnknownState,step_};
    if(s.rawCount<60) return {LearnCode::Rejected,Reject::BadEnvelope,step_};
    pendingCapture_=c; pending_=true;
    return {LearnCode::NeedsRawConfirmation,Reject::None,step_};
  }
  return accept(c,false,now);
}
LearnResult LearningWizard::acceptRaw(uint32_t now) {
  if(!pending_ || paused()) return {LearnCode::Rejected,Reject::NotReady,step_};
  pending_=false;
  // Human confirms the exact displayed state. This remains RAW-only/unverified.
  pendingCapture_.sample.state=draft_.meta.baseline;
  pendingCapture_.sample.state.power=step_!=Step::Off;
  pendingCapture_.sample.state.mode=Mode::Cool;
  pendingCapture_.sample.state.degrees=expectedTemperature();
  pendingCapture_.sample.state.fan=expectedFan();
  pendingCapture_.sample.state.celsius=1;
  return accept(pendingCapture_,true,now);
}
LearnResult LearningWizard::accept(const Capture &c,bool labelled,uint32_t now) {
  const Sample &s=c.sample;
  if(!validState(s.state)) return {LearnCode::Rejected,Reject::UnknownState,step_};
  if(step_==Step::On) {
    if(!s.state.power) return {LearnCode::Rejected,Reject::WrongPower,step_};
    if(!s.state.celsius || s.state.mode!=Mode::Cool)
      return {LearnCode::Rejected,Reject::NotCoolCelsius,step_};
    // Record the first decoded fan as the baseline. Many remotes start COOL
    // at a fixed speed; receiving that valid state is not a capture failure.
    if(s.state.fan>=Fan::Unknown) return {LearnCode::Rejected,Reject::WrongFan,step_};
    if(s.state.degrees<kAppMin || s.state.degrees+2>kAppMax || !near(s.state.degrees,startTemperature_))
      return {LearnCode::Rejected,Reject::WrongTemperature,step_};
    if(selected_ && !labelled && selected_->protocol!=c.protocol)
      return {LearnCode::Rejected,Reject::WrongProtocol,step_};
    // A retail brand can use several OEM protocols. Only an explicitly selected
    // protocol/model template constrains detection; a brand name alone does not.
    if(selected_ && selected_->model>=0 && catalogModelIsExplicit(c.protocol,c.model) && selected_->model!=c.model)
      return {LearnCode::Rejected,Reject::WrongModel,step_};
    draft_.meta.protocol=labelled ? -1 : c.protocol;
    draft_.meta.model=selected_ && selected_->model>=0 ? selected_->model : c.model;
    draft_.meta.baseline=s.state;
    draft_.meta.backend=labelled || !c.nativeSupported ? Backend::RawOnly : Backend::Native;
    const CatalogEntry *entry=selected_ ? selected_ : matchCatalog(c.protocol,c.model);
    if(!labelled && entry) {
      const bool explicitModel=catalogModelIsExplicit(c.protocol,c.model);
      if(selected_ || explicitModel || entry->model<0)
        snprintf(draft_.meta.catalogId,sizeof(draft_.meta.catalogId),"%s",entry->id);
      if(!explicitModel && entry->model>=0) {
        draft_.meta.modelInferred=1;
        if(!selected_) draft_.meta.model=-1;
      }
      draft_.meta.requiresPreviousPower=entry->previousPower;
      if(draft_.meta.modelInferred && !selected_) {
        size_t count;const auto *all=catalog(&count);
        for(size_t i=0;i<count;++i) if(all[i].protocol==c.protocol) draft_.meta.requiresPreviousPower|=all[i].previousPower;
      }
    }
    // Standard fan choices are model-derived until optional FAN steps are learned.
    draft_.meta.fanMask=draft_.meta.backend==Backend::RawOnly ? fanBit(s.state.fan) : 15;
    if(draft_.meta.backend!=Backend::RawOnly) applyCatalogLimits(draft_.meta);
    if(s.state.degrees<draft_.meta.minTemp || s.state.degrees+2>draft_.meta.maxTemp)
      return {LearnCode::Rejected,Reject::WrongTemperature,step_};
  } else {
    if(!labelled && draft_.meta.backend!=Backend::RawOnly && c.protocol!=draft_.meta.protocol)
      return {LearnCode::Rejected,Reject::WrongProtocol,step_};
    if(!labelled && draft_.meta.backend!=Backend::RawOnly && draft_.meta.model>=0 && catalogModelIsExplicit(c.protocol,c.model) && c.model!=draft_.meta.model)
      return {LearnCode::Rejected,Reject::WrongModel,step_};
    if(step_==Step::Off) {
      if(s.state.power) return {LearnCode::Rejected,Reject::WrongPower,step_};
    } else {
      if(!s.state.power) return {LearnCode::Rejected,Reject::WrongPower,step_};
      if(!s.state.celsius || s.state.mode!=Mode::Cool)
        return {LearnCode::Rejected,Reject::NotCoolCelsius,step_};
      if(!near(s.state.degrees,expectedTemperature())) return {LearnCode::Rejected,Reject::WrongTemperature,step_};
      if(s.state.fan!=expectedFan()) return {LearnCode::Rejected,Reject::WrongFan,step_};
    }
  }
  if(draft_.meta.sampleCount>=kMaxSamples) return {LearnCode::Rejected,Reject::BadEnvelope,step_};
  Sample &saved=draft_.samples[draft_.meta.sampleCount++];
  saved=s; saved.tag=tagFor(step_); saved.userLabelled=labelled;
  if(s.state.power) {
    draft_.meta.learnedTemperatures|=tempBit(static_cast<int>(lroundf(s.state.degrees)));
    draft_.meta.learnedFans|=fanBit(s.state.fan);
  }
  hasAccepted_=true; lastAccepted_=now; stepStarted_=now;
  if(step_==Step::On) step_=Step::Up1;
  else if(step_==Step::Up1) step_=Step::Up2;
  else if(step_==Step::Up2) step_=Step::Down1;
  else if(step_==Step::Down1) step_=Step::Down2;
  else if(step_==Step::Down2) { step_=Step::FanChoice; return {LearnCode::FanDecision,Reject::None,step_}; }
  else if(step_==Step::FanLow) step_=Step::FanMedium;
  else if(step_==Step::FanMedium) step_=Step::FanHigh;
  else if(step_==Step::FanHigh) step_=Step::FanAuto;
  else if(step_==Step::FanAuto) step_=Step::Off;
  else if(step_==Step::Off) {
    draft_.meta.stage=Stage::Learned; step_=Step::Complete;
    return {LearnCode::Completed,Reject::None,step_};
  }
  return {LearnCode::Accepted,Reject::None,step_};
}
bool LearningWizard::chooseFans(bool enable,uint32_t now) {
  if(step_!=Step::FanChoice) return false;
  step_=enable ? Step::FanLow : Step::Off; stepStarted_=now;
  if(enable && draft_.meta.backend==Backend::RawOnly) draft_.meta.fanMask=15;
  return true;
}
void LearningWizard::cancel() { step_=Step::Cancelled; pending_=false; pause_=Pause::None; }
}
