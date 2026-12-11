#pragma once
#include "learning_wizard.h"
#include "discovery.h"
#include "ffat_storage.h"
#include "ir_adapter.h"
#include "capture_diagnostics.h"
#include "occupancy_control.h"
#include <Preferences.h>
namespace smartir {
struct UiEvent {
  char code[40] = {}, message[224] = {};
  Step step = Step::Idle;
  int8_t slot = -1;
  int16_t expectedTemp = -1;
  uint32_t sequence = 0;
};
using UiSink=void(*)(const UiEvent &,void *);
struct CommandReply {
  bool ok=false,irSent=false;
  const char *code="not_executed";
  uint32_t sequence=0;
};

class SmartIrApp {
 public:
  SmartIrApp():store_(files_),wizard_(draft_),discovery_(draft_) {}
  void begin();
  void restoreOccupancy();
  void tick();
  void handleLine(char *line);
  void setUiSink(UiSink sink,void *context=nullptr) {sink_=sink;sinkContext_=context;}
  const UiEvent &lastUiEvent() const {return event_;}
  const LearningCaptureDiagnostics &learningCapture() const {return learningCapture_;}
  const TransmissionDiagnostics &lastTransmission() const {return ir_.lastTransmission();}
  bool execute(const Command &command,CommandReply *reply);
  void occupancyTick();
  String occupancyJson() const;
  int coolingTarget(int people) const;
  bool occupancyEnabled() const { return occupancy_.enabled; }
  const OccupancyPolicy &occupancyPolicy() const {return occupancy_.policy;}
  const char *configureOccupancy(const OccupancyPolicy &policy,bool enable,bool savePolicy);
  // Future HTTP/chatbot and OLED adapters use this same application state.
  bool setupStart(uint8_t slot,const char *selector,const char *name,uint8_t startTemperature=26);
  uint8_t learningStartTemperature() const {return wizard_.active() ? wizard_.startTemperature():setupStartTemperature_;}
  bool setupRemote(bool hasRemote);
  int learningFan() const {return wizard_.active() && draft_.meta.sampleCount ? static_cast<int>(draft_.meta.baseline.fan):-1;}
  int learningExpectedFan() const {return static_cast<int>(wizard_.expectedFan());}
  bool deleteProfile(uint8_t slot,uint32_t generation,const char *name);
  void cancelSetup();
  bool hasProfile() const {return hasProfile_;}
  const ProfileMeta *activeMetadata() const {return hasProfile_ ? &active_.meta:nullptr;}
  const Profile *activeProfile() const {return hasProfile_ ? &active_:nullptr;}
  const RuntimeState &runtimeState() const {return runtime_;}
  bool storageReady() const {return files_.ready();}
  bool profileMetadata(uint8_t slot, ProfileMeta &metadata) {return store_.metadata(slot, metadata);}
  bool configuring() const {return setupBusy();}
  const char *setupPhase() const {
    if (remoteChoice_) return "remote_choice";
    if (pendingDraft()) return discovery_.state() == DiscoveryState::Matched ? "discover_save" : "learn_save";
    if (wizard_.active()) {
      if (wizard_.repositioning()) return "learn_reposition";
      if (wizard_.paused()) return "learn_retry";
      if (wizard_.rawPending()) return "learn_raw";
      return stepCode(wizard_.step());
    }
    switch (discovery_.state()) {
      case DiscoveryState::Prepare: return "discover_ready";
      case DiscoveryState::Ready: return "discover_try";
      case DiscoveryState::Feedback: return "discover_feedback";
      default: return "idle";
    }
  }
 private:
  FfatStorage files_;
  ProfileStore store_;
  Preferences preferences_;
  bool preferencesReady_=false;
  IrAdapter ir_;
  Profile active_,draft_;
  Capture capture_;
  LearningCaptureDiagnostics learningCapture_;
  LearningWizard wizard_;
  DiscoverySession discovery_;
  RuntimeState runtime_;
  OccupancyControl occupancy_;
  bool rememberOccupancy_=false;
  uint8_t occupancySlot_=255;
  uint32_t occupancyGeneration_=0;
  UiEvent event_;
  UiSink sink_=nullptr;void *sinkContext_=nullptr;
  char line_[192]={};size_t lineLength_=0;bool lineOverflow_=false;
  char setupSelector_[32]={},setupName_[48]={};uint8_t setupSlot_=0;
  uint8_t setupStartTemperature_=26;
  bool remoteChoice_=false,hasProfile_=false,draftSaved_=false,canVerify_=false;
  Command lastCommand_{Action::PowerOff};CommandPlan lastPlan_;
  uint32_t txSequence_=0,lastRxLog_=0;
  void emit(const char *code,const char *message);
  bool sendCommand(const Command &command,CommandReply *reply,int autoPeople=-1,bool handTest=false);
  bool saveOccupancyEnabled(bool enabled);
  void stopOccupancy(OccupancyControl::Reason reason);
  int minimumCoolingTarget(int people) const;
  void prompt();
  void discoveryPrompt();
  void learned(const LearnResult &result);
  bool saveDraft(bool fromDiscovery);
  bool selectProfile(uint8_t slot);
  void showStatus();
  void showProfiles();
  void showCatalog(const char *selector);
  void showProfile(const Profile &profile,bool includeRaw);
  void verify(const char *feature,bool success);
  bool discoveryTry();
  bool pendingDraft() const {return !draftSaved_ && (wizard_.step()==Step::Complete || discovery_.state()==DiscoveryState::Matched);}
  bool setupBusy() const {return wizard_.active() || discovery_.active() || remoteChoice_ || pendingDraft();}
};
}
