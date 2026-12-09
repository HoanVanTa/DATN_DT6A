#include "ir_adapter.h"
#include "coolix_waveform.h"
#include "daikin152_profile.h"
#include "src/IRremoteESP8266/IRutils.h"
#include "src/IRremoteESP8266/ir_Coolix.h"
namespace smartir {
static constexpr uint8_t kIrIndicatorPin = 7;

static Fan normalizeFan(stdAc::fanspeed_t f) {
  switch(f) {
    case stdAc::fanspeed_t::kAuto:return Fan::Auto;
    case stdAc::fanspeed_t::kMin:case stdAc::fanspeed_t::kLow:return Fan::Low;
    case stdAc::fanspeed_t::kMedium:return Fan::Medium;
    case stdAc::fanspeed_t::kMediumHigh:case stdAc::fanspeed_t::kHigh:case stdAc::fanspeed_t::kMax:return Fan::High;
    default:return Fan::Unknown;
  }
}
AcState fromNative(const stdAc::state_t &s) {
  AcState out;
  out.power=s.power;out.degrees=s.degrees;out.celsius=s.celsius;
  out.sensorDegrees=s.sensorTemperature;out.sleep=s.sleep;out.clock=s.clock;
  out.mode=s.mode==stdAc::opmode_t::kCool ? Mode::Cool:Mode::Other;
  out.fan=normalizeFan(s.fanspeed);out.nativeFan=static_cast<uint8_t>(s.fanspeed);
  out.swingV=static_cast<int8_t>(s.swingv);out.swingH=static_cast<int8_t>(s.swingh);
  out.flags=(s.quiet?1:0)|(s.turbo?2:0)|(s.econo?4:0)|(s.light?8:0)|
            (s.filter?16:0)|(s.clean?32:0)|(s.beep?64:0)|(s.iFeel?128:0);
  return out;
}
stdAc::state_t toNative(const AcState &s,int16_t protocol,int16_t model) {
  stdAc::state_t out;
  IRac::initState(&out);
  out.protocol=static_cast<decode_type_t>(protocol);out.model=model;
  out.power=s.power;out.mode=stdAc::opmode_t::kCool;out.degrees=s.degrees;out.celsius=s.celsius;
  // Common fan labels are translated by each protocol's IRac implementation.
  const stdAc::fanspeed_t fans[]={stdAc::fanspeed_t::kAuto,stdAc::fanspeed_t::kLow,stdAc::fanspeed_t::kMedium,stdAc::fanspeed_t::kHigh};
  out.fanspeed=s.fan<Fan::Unknown ? fans[static_cast<uint8_t>(s.fan)] : stdAc::fanspeed_t::kAuto;
  // Keep decoded Min/Max sublevels during a temperature change. The four UI
  // labels group some of the common API's finer fan steps together.
  if(s.nativeFan<=static_cast<uint8_t>(stdAc::fanspeed_t::kLastFanspeedEnum) &&
     normalizeFan(static_cast<stdAc::fanspeed_t>(s.nativeFan))==s.fan)
    out.fanspeed=static_cast<stdAc::fanspeed_t>(s.nativeFan);
  out.sensorTemperature=s.sensorDegrees;out.sleep=s.sleep;out.clock=s.clock;
  out.swingv=static_cast<stdAc::swingv_t>(s.swingV);out.swingh=static_cast<stdAc::swingh_t>(s.swingH);
  out.quiet=s.flags&1;out.turbo=s.flags&2;out.econo=s.flags&4;out.light=s.flags&8;
  out.filter=s.flags&16;out.clean=s.flags&32;out.beep=s.flags&64;out.iFeel=s.flags&128;
  return out;
}
void IrAdapter::begin() {
  pinMode(kIrIndicatorPin, OUTPUT);
  digitalWrite(kIrIndicatorPin, LOW);
  rawSender_.begin();
  receiver_.setUnknownThreshold(12);receiver_.setTolerance(25);receiver_.enableIRIn(true);
}
bool IrAdapter::nativeSupported(int16_t p) const {return p>=0 && IRac::isProtocolSupported(static_cast<decode_type_t>(p));}
bool IrAdapter::read(Capture &out,const ProfileMeta *profile,const AcState *previous) {
  if(!receiver_.decode(&result_)) return false;
  memset(&out,0,sizeof(out));out.protocol=-1;out.model=-1;out.sample.state=AcState{};
  out.sample.rawCount=result_.rawlen ? result_.rawlen-1:0;
  out.overflow=result_.overflow || out.sample.rawCount>kMaxRaw;
  out.sample.wireProtocol=static_cast<int16_t>(result_.decode_type);
  out.sample.bits=result_.bits;
  if(!hasACState(result_.decode_type)) out.sample.value=result_.value;
  if(!out.overflow) {
    for(uint16_t i=0;i<out.sample.rawCount;++i) {
      const uint32_t us=static_cast<uint32_t>(result_.rawbuf[i+1])*kRawTick;
      out.sample.raw[i]=us;out.sample.durationUs+=us;
    }
    out.sample.hash=rawHash(out.sample.raw,out.sample.rawCount);
  }
  stdAc::state_t state,prev;
  if(!out.overflow && result_.decode_type==UNKNOWN) {
    uint8_t bytes[19];
    if(decodeDaikin152Capture(out.sample.raw,out.sample.rawCount,bytes)) {
      result_.decode_type=DAIKIN152;result_.bits=152;memcpy(result_.state,bytes,sizeof(bytes));
      out.sample.wireProtocol=DAIKIN152;out.sample.bits=152;out.sample.value=0;
    } else if(daikin152Prefix(out.sample.raw,out.sample.rawCount) || daikin152Prefix(out.sample.raw,out.sample.rawCount,25,50)) {
      if(out.sample.rawCount<kDaikin152CaptureIntervals) out.incomplete=1;
      else out.invalidFrame=1;
    }
  }
  IRac::initState(&state);IRac::initState(&prev);
  if(previous && profile) prev=toNative(*previous,profile->protocol,profile->model);
  const bool decoded=IRAcUtils::decodeToState(&result_,&state,previous && profile ? &prev:nullptr);
  if(decoded) {
    out.protocol=static_cast<int16_t>(state.protocol);out.model=state.model;
    out.sample.state=fromNative(state);
    out.sample.semantic=state.command==stdAc::ac_command_t::kControlCommand;
    out.auxiliary=!out.sample.semantic;
    out.nativeSupported=nativeSupported(out.protocol);
  }
  receiver_.resume();return true;
}
bool IrAdapter::sendRaw(const uint32_t *us,uint16_t count,uint16_t hz,uint8_t duty) {
  if(!count || count>kMaxRaw || hz<20000 || hz>60000 || duty<10 || duty>50) return false;
  for(uint16_t i=0;i<count;++i) if(!us[i] || (!(i&1) && us[i]>UINT16_MAX)) return false;
  lastTx_.rawCount=count;lastTx_.carrierHz=hz;lastTx_.duty=duty;
  IRsend::clearCarrierOverride();
  if(calibratedHz_!=hz) {calibratedOffset_=rawSender_.calibrate(hz);calibratedHz_=hz;delay(180);}
  rawSender_.enableIROut(hz,duty);
  for(uint16_t i=0;i<count;++i) {
    if(i&1) rawSender_.space(us[i]);else rawSender_.mark(static_cast<uint16_t>(us[i]));
  }
  rawSender_.space(100000);return true;
}
bool IrAdapter::prepareCoolix(Profile &p) {
  if(p.meta.backend==Backend::RawOnly || p.meta.protocol!=COOLIX) return false;
  const Sample *on=findSample(p,SampleTag::On);
  uint32_t code;
  if(!on || !readMeasuredPacket(on->raw,on->rawCount,&code) || code!=on->value) return false;
  p.meta.backend=Backend::CoolixMeasured;p.meta.carrierHz=38000;p.meta.duty=33;
  // 38kHz is a protocol/default replay setting, not a carrier measurement.
  p.meta.rawCarrierConfigured=1;return true;
}
bool IrAdapter::recoverProfile(Profile &p) {return recoverDaikin152Profile(p,fromNative);}
bool IrAdapter::sendCoolix(const Profile &p,const CommandPlan &plan,const Command &command) {
  const Sample *on=findSample(p,SampleTag::On);
  if(!on) return false;
  // A learned ON frame also carries temperature/fan. Replaying it after the
  // target changed would silently reset the machine to the learned baseline.
  // The imported legacy ON remains explicit and marks its target unknown.
  const bool exactOn=command.action==Action::PowerOn &&
      (p.meta.evidenceSource==2 || sameClimate(on->state,plan.desired));
  const Sample *exact=exactOn ? on :
                      command.action==Action::PowerOff ? findSample(p,SampleTag::Off):nullptr;
  const bool validOff=command.action!=Action::PowerOff ||
      (exact && exact->semantic && !exact->state.power && exact->value==kCoolixOff);
  if(exact && validOff && buildMeasuredReplay(exact->raw,exact->rawCount,exact->value,workspace_)) {
    lastTx_.route=command.action==Action::PowerOff ? "coolix_learned_off":"coolix_learned_on";
    lastTx_.value=exact->value;lastTx_.packets=2;
    return sendRaw(workspace_,199,p.meta.carrierHz,p.meta.duty);
  }
  uint32_t original;
  if(!readMeasuredPacket(on->raw,on->rawCount,&original)) return false;
  IRCoolixAC encoder(txPin_);
  encoder.setRaw(original);
  encoder.setMode(kCoolixCool);
  encoder.setTemp(static_cast<uint8_t>(lroundf(plan.desired.degrees)));
  const auto state=toNative(plan.desired,p.meta.protocol,p.meta.model);
  encoder.setFan(encoder.convertFan(state.fanspeed),false);
  if(!plan.desired.power) encoder.off();
  // Use the first validated measured packet and repeat it. No noisy tail is sent.
  if(!buildMeasuredReplay(on->raw,on->rawCount,original,workspace_)) return false;
  // Safe in-place generation: changed spaces do not affect marks/headers; use a
  // separate stable source packet to avoid recomputing means from modified bits.
  if(!buildMeasuredWaveform(workspace_,199,encoder.getRaw(),workspace_)) return false;
  lastTx_.route="coolix_generated";lastTx_.value=encoder.getRaw();lastTx_.packets=2;
  return sendRaw(workspace_,199,p.meta.carrierHz,p.meta.duty);
}
bool IrAdapter::send(const Profile &p,const RuntimeState &runtime,const CommandPlan &plan,const Command &command) {
  const uint32_t sequence=lastTx_.sequence+1;
  lastTx_=TransmissionDiagnostics{};lastTx_.sequence=sequence;
  lastTx_.protocol=p.meta.protocol;lastTx_.power=plan.desired.power;
  receiver_.disableIRIn();IRsend::clearCarrierOverride();bool ok=false;
  if(p.meta.backend==Backend::RawOnly && plan.rawSample>=0 && plan.rawSample<p.meta.sampleCount) {
    lastTx_.route="raw_sample";
    const auto &sample=p.samples[plan.rawSample];
    ok=sendRaw(sample.raw,sample.rawCount,p.meta.carrierHz,p.meta.duty);
  } else if(p.meta.backend==Backend::CoolixMeasured) ok=sendCoolix(p,plan,command);
  else if(p.meta.protocol==DAIKIN152 && p.meta.backend==Backend::Native) {
    const auto desired=toNative(plan.desired,p.meta.protocol,p.meta.model);
    bool exact=false;
    if(buildCapturedDaikin152(p,desired,workspace_,&exact)) {
      lastTx_.route=exact ? (desired.power ? "daikin152_learned_on":"daikin152_learned_off") : "daikin152_measured_generated";
      lastTx_.packets=1;
      ok=sendRaw(workspace_,kDaikin152CaptureIntervals,p.meta.carrierHz ? p.meta.carrierHz:kDaikin152Freq,p.meta.duty ? p.meta.duty:50);
    } else {
      // Keep the normal native encoder for catalog trials and other recognized
      // DAIKIN152 models without a validated measured timing template.
      lastTx_.route="native_encoder";lastTx_.carrierHz=kDaikin152Freq;lastTx_.duty=50;
      if(calibratedHz_!=kDaikin152Freq) {calibratedOffset_=rawSender_.calibrate(kDaikin152Freq);calibratedHz_=kDaikin152Freq;delay(180);}
      if(IRsend::setCarrierOverride(kDaikin152Freq,50,calibratedOffset_))
        ok=nativeSender_.sendAc(desired,nullptr);
    }
  }
  else if(nativeSupported(p.meta.protocol)) {
    lastTx_.route="native_encoder";lastTx_.carrierHz=p.meta.carrierHz;lastTx_.duty=p.meta.duty;
    const auto desired=toNative(plan.desired,p.meta.protocol,p.meta.model);
    const auto previous=toNative(runtime.desired,p.meta.protocol,p.meta.model);
    const uint16_t calibrationHz=p.meta.carrierHz ? p.meta.carrierHz:38000;
    if(calibratedHz_!=calibrationHz) {
      calibratedOffset_=rawSender_.calibrate(calibrationHz);calibratedHz_=calibrationHz;delay(180);
    }
    if(IRsend::setCarrierOverride(p.meta.carrierHz,p.meta.duty,calibratedOffset_)) {
      ok=nativeSender_.sendAc(desired,runtime.powerKnown ? &previous:nullptr);
    }
  }
  IRsend::clearCarrierOverride();
  lastTx_.success=ok;
  rawSender_.space(0);
  // Use the existing RX guard interval for one visible pulse per successful send.
  if (ok) digitalWrite(kIrIndicatorPin, HIGH);
  delay(60);
  if (ok) digitalWrite(kIrIndicatorPin, LOW);
  receiver_.enableIRIn(true);receiver_.resume();return ok;
}
}
