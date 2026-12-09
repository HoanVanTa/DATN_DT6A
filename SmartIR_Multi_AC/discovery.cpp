#include "discovery.h"
#include <stdio.h>
namespace smartir {
bool DiscoverySession::begin(uint8_t slot,const char *selector,const char *name,SupportedProtocol supported) {
  if(slot>=kProfileSlots || !selector || !name || !name[0] || strlen(name)>=sizeof(draft_.meta.name)) return false;
  size_t count;const auto *entries=catalog(&count);
  count_=0;
  for(size_t i=0;i<count && count_<sizeof(candidates_);++i) {
    const bool matches=catalogSelectorMatches(selector,entries[i]);
    if(matches && (!supported || supported(entries[i].protocol))) candidates_[count_++]=i;
  }
  if(!count_) return false;
  clearProfile(draft_);draft_.meta.slot=slot;
  snprintf(draft_.meta.name,sizeof(draft_.meta.name),"%s",name);
  snprintf(draft_.meta.deviceHint,sizeof(draft_.meta.deviceHint),"%s",selector);
  draft_.meta.stage=Stage::Candidate;draft_.meta.evidenceSource=1;
  draft_.meta.baseline.power=1;draft_.meta.baseline.degrees=25;
  draft_.meta.fanMask=15;index_=frequencyIndex_=0;state_=DiscoveryState::Prepare;
  prepareCandidate();return true;
}
const CatalogEntry *DiscoverySession::candidate() const {
  if(!count_) return nullptr;
  size_t count;const auto *entries=catalog(&count);
  return &entries[candidates_[index_]];
}
void DiscoverySession::prepareCandidate() {
  const auto *entry=candidate();if(!entry) return;
  const uint16_t frequencies[]={0,38000,36000,40000,33000};
  snprintf(draft_.meta.catalogId,sizeof(draft_.meta.catalogId),"%s",entry->id);
  draft_.meta.protocol=entry->protocol;draft_.meta.model=entry->model;
  draft_.meta.modelInferred=1;draft_.meta.requiresPreviousPower=entry->previousPower;
  draft_.meta.backend=Backend::Native;
  draft_.meta.carrierHz=frequencies[frequencyIndex_];draft_.meta.duty=frequencyIndex_ ? 33:0;
  applyCatalogLimits(draft_.meta);
}
bool DiscoverySession::readyOff() {
  if(state_!=DiscoveryState::Prepare) return false;
  state_=DiscoveryState::Ready;return true;
}
bool DiscoverySession::markSent() {
  if(state_!=DiscoveryState::Ready) return false;
  state_=DiscoveryState::Feedback;return true;
}
bool DiscoverySession::retry() {
  if(state_!=DiscoveryState::Feedback) return false;
  state_=DiscoveryState::Prepare;return true;
}
bool DiscoverySession::feedback(bool matched) {
  if(state_!=DiscoveryState::Feedback) return false;
  if(matched) {
    state_=DiscoveryState::Matched;draft_.meta.stage=Stage::Matched;
    draft_.meta.verifiedPower=1;draft_.meta.verifiedFeatures=static_cast<uint8_t>(Feature::Power);
    draft_.meta.verificationOrigin=1;return true;
  }
  if(++index_>=count_) {
    index_=0;
    if(++frequencyIndex_>=5) {state_=DiscoveryState::Exhausted;return true;}
  }
  prepareCandidate();state_=DiscoveryState::Ready;return true;
}
}
