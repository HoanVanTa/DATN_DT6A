#pragma once
#include "ac_types.h"
#include "profile_catalog.h"
namespace smartir {
enum class DiscoveryState : uint8_t { Idle, Prepare, Ready, Feedback, Matched, Exhausted, Cancelled };
using SupportedProtocol = bool(*)(int16_t);
class DiscoverySession {
 public:
  explicit DiscoverySession(Profile &draft):draft_(draft) {}
  bool begin(uint8_t slot,const char *selector,const char *name,SupportedProtocol supported);
  bool readyOff();
  bool canTry() const {return state_==DiscoveryState::Ready;}
  bool markSent();
  bool feedback(bool matched);
  bool retry();
  void cancel() {state_=DiscoveryState::Cancelled;}
  bool active() const {return state_==DiscoveryState::Prepare || state_==DiscoveryState::Ready || state_==DiscoveryState::Feedback;}
  DiscoveryState state() const {return state_;}
  uint16_t trial() const {return frequencyIndex_*count_+index_+1;}
  uint16_t totalTrials() const {return count_*5;}
  const CatalogEntry *candidate() const;
 private:
  Profile &draft_;
  uint8_t candidates_[64] = {};
  uint8_t count_=0,index_=0,frequencyIndex_=0;
  DiscoveryState state_=DiscoveryState::Idle;
  void prepareCandidate();
};
}
