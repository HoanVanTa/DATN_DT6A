#pragma once
#include "ac_types.h"
#include "daikin152_capture.h"
#include "profile_catalog.h"
#include "src/IRremoteESP8266/ir_Daikin.h"
#include <stdio.h>
#include <algorithm>
namespace smartir {
inline bool daikin152Sample(const Sample &sample,uint8_t *state) {
  return decodeDaikin152Capture(sample.raw,sample.rawCount,state) ||
         decodeDaikin152Capture(sample.raw,sample.rawCount,state,25,50);
}
// Recover only actual decoded evidence. Require two distinct ON setpoints and
// an OFF packet; user-assigned RAW labels alone never establish a protocol.
template<typename Convert>
bool recoverDaikin152Profile(Profile &p,Convert convert) {
  if(p.meta.backend!=Backend::RawOnly || !validProfile(p)) return false;
  uint32_t onTemps=0;bool offSeen=false;AcState baseline;uint8_t bytes[19];
  for(uint8_t i=0;i<p.meta.sampleCount;++i) {
    const auto &sample=p.samples[i];if(!daikin152Sample(sample,bytes)) continue;
    IRDaikin152 native(0);native.setRaw(bytes);const auto decoded=convert(native.toCommon());
    if(!validState(decoded) || decoded.mode!=Mode::Cool || !decoded.celsius || decoded.fan==Fan::Unknown ||
       !near(decoded.degrees,sample.state.degrees) || decoded.power!=sample.state.power) return false;
    if(decoded.power) onTemps|=tempBit(static_cast<int>(lroundf(decoded.degrees)));
    else {offSeen=true;baseline=decoded;}
  }
  if(!offSeen || !onTemps || !(onTemps&(onTemps-1))) return false;
  uint8_t count=0;uint8_t learnedFans=0;
  for(uint8_t i=0;i<p.meta.sampleCount;++i) {
    if(!daikin152Sample(p.samples[i],bytes)) continue;
    IRDaikin152 native(0);native.setRaw(bytes);const auto decoded=convert(native.toCommon());
    if(count!=i) p.samples[count]=p.samples[i];
    auto &sample=p.samples[count++];sample.state=decoded;sample.semantic=1;sample.userLabelled=0;
    sample.wireProtocol=DAIKIN152;sample.bits=152;sample.value=0;
    if(decoded.power) learnedFans|=fanBit(decoded.fan);
  }
  p.meta.sampleCount=count;
  p.meta.protocol=DAIKIN152;p.meta.model=-1;p.meta.modelInferred=0;
  p.meta.backend=Backend::Native;p.meta.stage=Stage::Learned;p.meta.evidenceSource=3;
  p.meta.carrierHz=kDaikin152Freq;p.meta.duty=50;p.meta.rawCarrierConfigured=1;
  p.meta.requiresPreviousPower=0;p.meta.fanMask=15;p.meta.learnedFans=learnedFans;
  p.meta.learnedTemperatures=onTemps;baseline.power=1;p.meta.baseline=baseline;
  p.meta.verifiedPower=p.meta.verifiedFans=p.meta.verifiedFeatures=p.meta.verificationOrigin=0;
  p.meta.verifiedTemperatures=0;p.meta.priorTemperatureAdjustmentConfirmed=0;
  snprintf(p.meta.catalogId,sizeof(p.meta.catalogId),"daikin152");
  applyCatalogLimits(p.meta);
  return validProfile(p);
}
// Retain model-specific bytes from an actual checksummed packet, including
// ARC480A36 byte 17 and OFF-button flags that the common state cannot represent.
inline const Sample *capturedDaikin152Template(const Profile &p,bool power,uint8_t *bytes) {
  for(int pass=0;pass<2;++pass) for(uint8_t i=0;i<p.meta.sampleCount;++i) {
    const auto &sample=p.samples[i];
    if(!sample.semantic || (pass==0 && sample.state.power!=power)) continue;
    if(daikin152Sample(sample,bytes)) return &sample;
  }
  return nullptr;
}
inline bool encodeCapturedDaikin152(const Profile &p,const stdAc::state_t &desired,uint8_t *out) {
  uint8_t bytes[19];
  if(!capturedDaikin152Template(p,desired.power,bytes)) return false;
  IRDaikin152 native(0);native.setRaw(bytes);
  native.setPower(desired.power);native.setMode(native.convertMode(desired.mode));
  native.setTemp(static_cast<uint8_t>(lroundf(desired.degrees)));
  native.setFan(native.convertFan(desired.fanspeed));
  native.setSwingV(desired.swingv!=stdAc::swingv_t::kOff);
  native.setQuiet(desired.quiet);native.setPowerful(desired.turbo);native.setEcono(desired.econo);
  memcpy(out,native.getRaw(),19);return true;
}
inline uint32_t daikin152MeasuredSpace(const Sample &sample,const uint8_t *bytes,bool one) {
  uint32_t values[152];size_t count=0;
  for(size_t bit=0;bit<152;++bit)
    if(static_cast<bool>((bytes[bit/8]>>(bit%8))&1U)==one) values[count++]=sample.raw[15+bit*2];
  if(!count) return 0;
  std::sort(values,values+count);
  return (values[(count-1)/2]+values[count/2])/2;
}
// A supported protocol can still have a model-specific timing variant. Retain
// the learned leader, marks, header and footer; change only data spaces for
// bits whose desired value changes. Identical commands replay every interval.
// No unknown/partial/checksum-invalid frame may provide this timing template.
inline bool buildCapturedDaikin152(const Profile &p,const stdAc::state_t &desired,uint32_t *out,bool *exact=nullptr) {
  if(exact) *exact=false;
  if(!out || p.meta.protocol!=DAIKIN152) return false;
  uint8_t original[19],target[19];
  const Sample *sample=capturedDaikin152Template(p,desired.power,original);
  if(!sample || !encodeCapturedDaikin152(p,desired,target)) return false;
  const uint32_t zero=daikin152MeasuredSpace(*sample,original,false);
  const uint32_t one=daikin152MeasuredSpace(*sample,original,true);
  if(!zero || !one || one<=zero) return false;
  if(exact) *exact=!memcmp(original,target,19);
  if(out!=sample->raw) memcpy(out,sample->raw,kDaikin152CaptureIntervals*sizeof(uint32_t));
  for(size_t bit=0;bit<152;++bit) {
    const bool before=(original[bit/8]>>(bit%8))&1U,after=(target[bit/8]>>(bit%8))&1U;
    if(before!=after) out[15+bit*2]=after ? one:zero;
  }
  return true;
}
}
