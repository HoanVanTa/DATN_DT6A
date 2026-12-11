#pragma once
#include "command_planner.h"
#include "transmission_diagnostics.h"
#include "src/IRremoteESP8266/IRrecv.h"
#include "src/IRremoteESP8266/IRsend.h"
#include "src/IRremoteESP8266/IRac.h"
namespace smartir {
class IrAdapter {
 public:
  IrAdapter(uint16_t rx=4,uint16_t tx=5):receiver_(rx,2048,50,true),rawSender_(tx),nativeSender_(tx),txPin_(tx) {}
  void begin();
  void clearCapture() { receiver_.resume(); }
  bool read(Capture &out,const ProfileMeta *profile,const AcState *previous);
  bool send(const Profile &profile,const RuntimeState &runtime,const CommandPlan &plan,const Command &command);
  bool nativeSupported(int16_t protocol) const;
  bool prepareCoolix(Profile &profile);
  bool recoverProfile(Profile &profile);
  const TransmissionDiagnostics &lastTransmission() const {return lastTx_;}
  void setPreviousDecoderUnknown() {}
 private:
  IRrecv receiver_;
  IRsend rawSender_;
  IRac nativeSender_;
  uint16_t txPin_,calibratedHz_=0;
  int8_t calibratedOffset_=0;
  decode_results result_;
  TransmissionDiagnostics lastTx_;
  uint32_t workspace_[kMaxRaw];
  bool sendRaw(const uint32_t *durations,uint16_t count,uint16_t hz,uint8_t duty);
  bool sendCoolix(const Profile &p,const CommandPlan &plan,const Command &command);
};
stdAc::state_t toNative(const AcState &state,int16_t protocol,int16_t model);
AcState fromNative(const stdAc::state_t &state);
}
