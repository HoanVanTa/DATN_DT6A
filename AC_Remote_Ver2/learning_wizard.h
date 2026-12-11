#pragma once
#include "ac_types.h"
#include "profile_catalog.h"
namespace smartir {
enum class LearnCode : uint8_t { Waiting, Accepted, NeedsRawConfirmation, FanDecision, Completed, Rejected, TimedOut };
enum class Reject : uint8_t { None, NotReady, Overflow, BadEnvelope, WrongProtocol, WrongModel, NotCoolCelsius, WrongTemperature, WrongFan, WrongPower, UnknownState, PendingConfirmation, IncompleteFrame, InvalidFrame };
struct LearnResult { LearnCode code; Reject reason = Reject::None; Step step = Step::Idle; };

class LearningWizard {
 public:
  explicit LearningWizard(Profile &draft): draft_(draft) {}
  bool begin(uint8_t slot, const char *catalogId, const char *name, uint32_t now, uint8_t startTemperature=26);
  uint8_t startTemperature() const {return startTemperature_;}
  bool ready(uint32_t now);
  bool pauseForReposition();
  LearnResult feed(const Capture &capture, uint32_t now);
  LearnResult acceptRaw(uint32_t now);
  void discardRaw() { pending_ = false; }
  bool chooseFans(bool enable, uint32_t now);
  void cancel();
  bool tick(uint32_t now);
  bool active() const;
  bool paused() const { return pause_ != Pause::None; }
  bool repositioning() const { return pause_ == Pause::Reposition; }
  bool rawPending() const { return pending_; }
  Step step() const { return step_; }
  float expectedTemperature() const;
  Fan expectedFan() const;
  const Sample *pendingSample() const { return pending_ ? &pendingCapture_.sample : nullptr; }
 private:
  Profile &draft_;
  Capture pendingCapture_;
  const CatalogEntry *selected_ = nullptr;
  char selector_[32] = {};
  Step step_ = Step::Idle;
  uint32_t stepStarted_ = 0, lastAccepted_ = 0;
  enum class Pause : uint8_t { None, Timeout, Reposition };
  Pause pause_ = Pause::None;
  bool pending_ = false, hasAccepted_ = false;
  uint8_t startTemperature_=26;
  bool captureStep() const;
  LearnResult accept(const Capture &capture, bool manuallyLabelled, uint32_t now);
};
const char *stepCode(Step step);
const char *rejectCode(Reject reason);
}
