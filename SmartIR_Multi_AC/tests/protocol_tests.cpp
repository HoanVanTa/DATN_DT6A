#include "ac_types.h"
#include "learning_wizard.h"
#include "coolix_waveform.h"
#include "factory_funiki_raw.h"
#include "fixtures/coolix_truncated_off.h"
#include "fixtures/daikin_arc480a36_capture.h"
#include "fixtures/daikin_arc480a36_auto_20261108.h"
#include "fixtures/daikin_arc480a36_relearned_20261108.h"
#include "daikin152_capture.h"
#include "daikin152_profile.h"
#include "profile_catalog.h"
#include <IRrecv.h>
#include <IRac.h>
#include <ir_Coolix.h>
#include <ir_Daikin.h>
#include <ir_Panasonic.h>
#include <ir_Gree.h>
#include <ir_Toshiba.h>
#include <ir_LG.h>
#ifdef SMARTIR_TEST_CATALOG
#include <ir_Haier.h>
#include <ir_Mitsubishi.h>
#include <ir_MitsubishiHeavy.h>
#include <ir_Samsung.h>
#include <ir_Sharp.h>
#include <ir_Electra.h>
#include <ir_Hitachi.h>
#include <ir_Kelvinator.h>
#endif
#include <cassert>
#include <memory>
#include <iostream>
using namespace smartir;

static AcState common(const stdAc::state_t &s) {
  AcState a;
  a.power=s.power;a.celsius=s.celsius;a.degrees=s.degrees;
  a.mode=s.mode==stdAc::opmode_t::kCool ? Mode::Cool:Mode::Other;
  a.fan=s.fanspeed==stdAc::fanspeed_t::kAuto ? Fan::Auto:
    s.fanspeed==stdAc::fanspeed_t::kMin || s.fanspeed==stdAc::fanspeed_t::kLow ? Fan::Low:
    s.fanspeed==stdAc::fanspeed_t::kMedium ? Fan::Medium:Fan::High;
  a.nativeFan=static_cast<uint8_t>(s.fanspeed);
  return a;
}
template<typename T> static void setRoundtripFan(T &ac,stdAc::fanspeed_t fan) {
  ac.setFan(ac.convertFan(fan));
}
#ifdef SMARTIR_TEST_CATALOG
static void setRoundtripFan(IRKelvinatorAC &ac,stdAc::fanspeed_t fan) {
  // Match IRac::kelvinator: the native fan enum already uses common values.
  ac.setFan(static_cast<uint8_t>(fan));
}
#endif
template<typename T> static void roundtrip(const char *name,IRrecv &decoder,stdAc::fanspeed_t fan=stdAc::fanspeed_t::kAuto,const char *selector="auto") {
  auto ac=std::make_unique<T>(5);
  auto profile=std::make_unique<Profile>();LearningWizard wizard(*profile);
  assert(wizard.begin(0,selector,name,0,25));assert(wizard.ready(0));
  const int degrees[]={25,26,27,26,25,25};
  stdAc::state_t previous;IRac::initState(&previous);
  int16_t learnedProtocol=-1,learnedModel=-1;
  Fan learnedFan=Fan::Unknown;
  for(int step=0;step<6;++step) {
    ac->setPower(true);ac->setMode(ac->convertMode(stdAc::opmode_t::kCool));
    ac->setTemp(degrees[step]);setRoundtripFan(*ac,fan);
    if(step==5) ac->setPower(false);
    ac->_irsend.reset();ac->send();ac->_irsend.makeDecodeResult();
    auto &result=ac->_irsend.capture;
    assert(decoder.decode(&result));
    stdAc::state_t state;
    assert(IRAcUtils::decodeToState(&result,&state,step ? &previous:nullptr));
    assert(state.power==(step!=5));
    // Some OFF frames omit/reset climate fields; the learner correctly checks
    // power only there, while all five powered samples must carry the target.
    if(step!=5) {
      assert(state.celsius && state.mode==stdAc::opmode_t::kCool);
      assert(near(state.degrees,degrees[step]));
    }
    if(!step) {
      learnedProtocol=state.protocol;learnedModel=state.model;learnedFan=common(state).fan;
    } else {
      assert(state.protocol==learnedProtocol);
      if(state.model>=0 && learnedModel>=0) assert(state.model==learnedModel);
    }
    previous=state;
    Capture capture;capture.protocol=state.protocol;capture.model=state.model;
    capture.nativeSupported=IRac::isProtocolSupported(state.protocol);
    capture.sample.semantic=state.command==stdAc::ac_command_t::kControlCommand;capture.sample.state=common(state);
    capture.sample.wireProtocol=result.decode_type;capture.sample.bits=result.bits;
    capture.sample.rawCount=result.rawlen-1;
    assert(capture.sample.rawCount<=kMaxRaw);
    for(uint16_t i=0;i<capture.sample.rawCount;++i) capture.sample.raw[i]=static_cast<uint32_t>(result.rawbuf[i+1])*kRawTick;
    auto learned=wizard.feed(capture,(step+1)*1000);
    if(step==4) {assert(learned.code==LearnCode::FanDecision);assert(wizard.chooseFans(false,5000));}
    else if(step==5) assert(learned.code==LearnCode::Completed);
    else assert(learned.code==LearnCode::Accepted);
    assert(profile->samples[step].semantic && !profile->samples[step].userLabelled);
    assert(profile->samples[step].state.power==(step!=5));
    assert(profile->samples[step].state.fan==common(state).fan);
    assert(near(profile->samples[step].state.degrees,state.degrees));
    if(step!=5) assert(profile->samples[step].state.fan==learnedFan);
  }
  assert(profile->meta.sampleCount==6 && profile->meta.stage==Stage::Learned);
  assert(profile->meta.protocol==learnedProtocol && profile->meta.baseline.fan==learnedFan);
  assert(profile->meta.learnedFans==fanBit(learnedFan));
  if(const auto *selected=findCatalog(selector))
    if(selected->model>=0) assert(profile->meta.model==selected->model);
  std::cout<<"PASS native encode/decode + guided learner: "<<name<<" ["<<selector<<"]"<<std::endl;
}
#ifdef SMARTIR_TEST_CATALOG
static void checkCatalogEncoders() {
  IRac sender(5);
  size_t count;const auto *entries=catalog(&count);
  size_t native=0,rawOnly=0;
  for(size_t i=0;i<count;++i) {
    const auto &entry=entries[i];
    const auto protocol=static_cast<decode_type_t>(entry.protocol);
    if(!IRac::isProtocolSupported(protocol)) {
      assert(protocol==DAIKIN312 || protocol==KELON168);++rawOnly;continue;
    }
    std::cout<<"Checking catalog encoder: "<<entry.id<<std::endl;
    stdAc::state_t previous;IRac::initState(&previous);
    previous.protocol=protocol;previous.model=entry.model;previous.power=false;
    previous.mode=stdAc::opmode_t::kCool;previous.degrees=25;previous.celsius=true;
    previous.fanspeed=stdAc::fanspeed_t::kAuto;
    auto target=previous;target.power=true;
    assert(sender.sendAc(target,&previous));
    previous=target;target.degrees=26;
    assert(sender.sendAc(target,&previous));
    ProfileMeta limits;limits.protocol=protocol;limits.model=entry.model;applyCatalogLimits(limits);
    previous=target;target.degrees=limits.minTemp;
    assert(sender.sendAc(target,&previous));
    previous=target;target.degrees=23;
    assert(sender.sendAc(target,&previous));
    previous=target;target.fanspeed=stdAc::fanspeed_t::kHigh;
    assert(sender.sendAc(target,&previous));
    previous=target;target.power=false;
    assert(sender.sendAc(target,&previous));
    ++native;
  }
  assert(native==60 && rawOnly==2 && native+rawOnly==count);
  std::cout<<"PASS catalog smoke test: "<<native<<" model templates dispatch ON/temp/fan/OFF through IRac; "
           <<rawOnly<<" excluded from no-remote trials (software only)"<<std::endl;
}
#endif
int main() {
  IRrecv decoder(4,2048,50,false);IRsendTest emitted(5);
  struct DaikinAutoFixture {const uint32_t *on,*off;uint32_t onHash,offHash,oneMedian;};
  for(const auto &fixture:{DaikinAutoFixture{kArc480A36AutoOn26,kArc480A36AutoOff26,0xB76441EB,0x01D6AC8B,1298},
                           DaikinAutoFixture{kArc480A36RelearnedOn26,kArc480A36RelearnedOff26,0x33EEF44D,0xA83CEACB,1261}}) {
    auto p=std::make_unique<Profile>();clearProfile(*p);
    p->meta.protocol=DAIKIN152;p->meta.backend=Backend::Native;p->meta.stage=Stage::Learned;
    p->meta.sampleCount=2;strcpy(p->meta.name,"Nha Hoan AUTO");
    const uint32_t *frames[]={fixture.on,fixture.off};
    uint8_t bytes[19];
    for(int i=0;i<2;++i) {
      auto &s=p->samples[i];s.semantic=1;s.rawCount=319;s.tag=i ? SampleTag::Off:SampleTag::On;
      memcpy(s.raw,frames[i],319*sizeof(uint32_t));s.hash=rawHash(s.raw,319);
      assert(decodeDaikin152Capture(s.raw,319,bytes));
      IRDaikin152 native(5);native.setRaw(bytes);s.state=common(native.toCommon());
    }
    assert(p->samples[0].hash==fixture.onHash && p->samples[1].hash==fixture.offHash);
    uint32_t waveform[319];bool exact=false;
    IRDaikin152 native(5);assert(daikin152Sample(p->samples[0],bytes));native.setRaw(bytes);
    auto desired=native.toCommon();uint8_t encoded[19];
    assert(encodeCapturedDaikin152(*p,desired,encoded) && !memcmp(bytes,encoded,19));
    assert(buildCapturedDaikin152(*p,desired,waveform,&exact) && exact);
    assert(!memcmp(waveform,fixture.on,sizeof(waveform)));
    // Prove the old native path changes only the timing, not the ON payload.
    native._irsend.reset();native.send();native._irsend.makeDecodeResult();
    assert(abs(static_cast<int>(native._irsend.capture.rawbuf[16]*kRawTick)-static_cast<int>(kDaikin152OneSpace))<kRawTick);
    assert(waveform[15]!=kDaikin152OneSpace && daikin152MeasuredSpace(p->samples[0],bytes,true)==fixture.oneMedian);
    for(int temp=18;temp<=30;++temp) for(auto fan:{stdAc::fanspeed_t::kAuto,stdAc::fanspeed_t::kLow,stdAc::fanspeed_t::kMedium,stdAc::fanspeed_t::kHigh}) {
      desired.power=true;desired.degrees=temp;desired.fanspeed=fan;
      assert(buildCapturedDaikin152(*p,desired,waveform,&exact));
      assert(exact==(temp==26 && fan==stdAc::fanspeed_t::kAuto));
      assert(decodeDaikin152Capture(waveform,319,encoded));native.setRaw(encoded);
      auto state=native.toCommon();assert(state.power && state.degrees==temp && state.fanspeed==fan);
      assert(encoded[17]==0x08 && !(encoded[16]&0x40));
      for(size_t i=0;i<319;++i)
        if(i<14 || !(i&1)) assert(waveform[i]==fixture.on[i]);
      uint16_t raw[319];for(size_t i=0;i<319;++i) raw[i]=waveform[i];
      emitted.reset();emitted.sendRaw(raw,319,38);emitted.makeDecodeResult();
      decoder.decode(&emitted.capture);
      // Match the live adapter: default SDK decode, then the family-scoped
      // signature/checksum fallback for this captured timing variant.
      if(emitted.capture.decode_type!=DAIKIN152) {
        uint32_t rendered[319];
        for(size_t i=0;i<319;++i) rendered[i]=emitted.capture.rawbuf[i+1]*kRawTick;
        assert(decodeDaikin152Capture(rendered,319,encoded));
        emitted.capture.decode_type=DAIKIN152;emitted.capture.bits=152;
        memcpy(emitted.capture.state,encoded,19);
      }
      stdAc::state_t check;assert(IRAcUtils::decodeToState(&emitted.capture,&check));
      assert(check.power && check.degrees==temp && check.fanspeed==fan);
    }
    desired.power=false;desired.degrees=26;desired.fanspeed=stdAc::fanspeed_t::kAuto;
    assert(buildCapturedDaikin152(*p,desired,waveform,&exact) && exact);
    assert(!memcmp(waveform,fixture.off,sizeof(waveform)));
    assert(decodeDaikin152Capture(waveform,319,encoded) && (encoded[16]&0x40) && encoded[17]==8);
    desired.power=true;desired.degrees=23;
    assert(buildCapturedDaikin152(*p,desired,p->samples[0].raw,&exact) && !exact);
    assert(decodeDaikin152Capture(p->samples[0].raw,319,encoded));native.setRaw(encoded);
    assert(native.getTemp()==23 && native.getPower()); // aliasing is supported
    p->samples[0].rawCount=207;p->samples[1].rawCount=207;
    assert(!buildCapturedDaikin152(*p,desired,waveform));
    std::cout<<"PASS actual AUTO ON/OFF replay is interval-identical; original payload unchanged; measured "<<fixture.oneMedian<<"us bit-one spaces; 52 measured generated states decode; model bytes and aliasing preserved"<<std::endl;
  }
  {
    uint8_t bytes[19];
    const uint32_t *frames[]={kArc480A36_1,kArc480A36_2,kArc480A36_5};
    const int expected[]={27,28,26};
    for(int i=0;i<3;++i) {
      assert(decodeDaikin152Capture(frames[i],319,bytes));
      IRDaikin152 native(5);native.setRaw(bytes);auto state=native.toCommon();
      assert(state.protocol==DAIKIN152 && state.degrees==expected[i] && state.power==(i!=2));
      assert(state.mode==stdAc::opmode_t::kCool && state.fanspeed==stdAc::fanspeed_t::kMedium);
    }
    assert(!decodeDaikin152Capture(kArc480A36_0,207,bytes));
    assert(!decodeDaikin152Capture(kArc480A36_3,193,bytes));
    assert(!decodeDaikin152Capture(kArc480A36_4,243,bytes));
    assert(daikin152Prefix(kArc480A36_0,207));
    uint32_t corrupted[319];memcpy(corrupted,kArc480A36_1,sizeof(corrupted));
    corrupted[15]=corrupted[15]>900 ? 433:1529;
    assert(!decodeDaikin152Capture(corrupted,319,bytes));
    std::cout<<"PASS physical ARC480A36: strict signatures/checksums, native 27/28/OFF26, reject truncated and mutated frames"<<std::endl;
    // Fresh learning must accept this actual remote's first decoded Medium
    // fan, independently of any previously repaired/stored profile.
    auto fresh=std::make_unique<Profile>();LearningWizard freshWizard(*fresh);
    assert(freshWizard.begin(2,"brand:Daikin","Fresh ARC480A36",0,27) && freshWizard.ready(0));
    for(int step=0;step<6;++step) {
      const uint32_t *raw=step==1 || step==3 ? kArc480A36_2:step==5 ? kArc480A36_5:kArc480A36_1;
      assert(decodeDaikin152Capture(raw,319,bytes));
      IRDaikin152 native(5);native.setRaw(bytes);
      if(step==2) native.setTemp(29); // Only this 29C frame is synthesized.
      Capture c;c.protocol=DAIKIN152;c.nativeSupported=1;c.sample.semantic=1;
      c.sample.state=common(native.toCommon());c.sample.rawCount=319;
      memcpy(c.sample.raw,raw,319*sizeof(uint32_t));
      if(step==2) {
        native._irsend.reset();native.send();native._irsend.makeDecodeResult();
        c.sample.rawCount=native._irsend.capture.rawlen-1;
        for(uint16_t i=0;i<c.sample.rawCount;++i) c.sample.raw[i]=native._irsend.capture.rawbuf[i+1]*kRawTick;
      }
      c.sample.hash=rawHash(c.sample.raw,c.sample.rawCount);
      auto learned=freshWizard.feed(c,(step+1)*1000);
      if(step==4) {assert(learned.code==LearnCode::FanDecision);assert(freshWizard.chooseFans(false,5000));}
      else assert(learned.code==(step==5 ? LearnCode::Completed:LearnCode::Accepted));
    }
    assert(fresh->meta.backend==Backend::Native && fresh->meta.protocol==DAIKIN152 && fresh->meta.baseline.fan==Fan::Medium);
    std::cout<<"PASS fresh Daikin learning from real 27/28/OFF captures plus generated 29C, Medium baseline, no recovery operation"<<std::endl;
    auto recovered=std::make_unique<Profile>();clearProfile(*recovered);
    recovered->meta.backend=Backend::RawOnly;recovered->meta.stage=Stage::Learned;
    strcpy(recovered->meta.name,"NHA HOAN");strcpy(recovered->meta.catalogId,"brand:Daikin");
    recovered->meta.slot=1;recovered->meta.sampleCount=6;recovered->meta.baseline.degrees=26;
    const uint32_t *all[]={kArc480A36_0,kArc480A36_1,kArc480A36_2,kArc480A36_3,kArc480A36_4,kArc480A36_5};
    const int lengths[]={207,319,319,193,243,319},degrees[]={26,27,28,27,26,26};
    for(int i=0;i<6;++i) {
      auto &s=recovered->samples[i];s.tag=static_cast<SampleTag>(i);s.rawCount=lengths[i];
      memcpy(s.raw,all[i],s.rawCount*sizeof(uint32_t));s.state.power=i!=5;s.state.degrees=degrees[i];
      s.userLabelled=1;s.hash=rawHash(s.raw,s.rawCount);
    }
    auto insufficient=std::make_unique<Profile>(*recovered);insufficient->meta.sampleCount=2;
    assert(!recoverDaikin152Profile(*insufficient,common) && insufficient->meta.backend==Backend::RawOnly);
    *insufficient=*recovered;insufficient->samples[2].raw[15]=433;
    assert(!recoverDaikin152Profile(*insufficient,common) && insufficient->meta.sampleCount==6);
    assert(recoverDaikin152Profile(*recovered,common));
    assert(recovered->meta.sampleCount==3 && recovered->meta.evidenceSource==3 && recovered->meta.backend==Backend::Native);
    assert(recovered->meta.baseline.degrees==26 && recovered->meta.baseline.fan==Fan::Medium);
    assert(!recovered->meta.verifiedFeatures && recovered->meta.minTemp==18 && recovered->meta.maxTemp==30);
    for(int degrees=18;degrees<=30;++degrees) for(auto fan:{stdAc::fanspeed_t::kAuto,stdAc::fanspeed_t::kLow,stdAc::fanspeed_t::kMedium,stdAc::fanspeed_t::kHigh}) {
      IRDaikin152 native(5);native.setRaw(bytes);auto desired=native.toCommon();
      desired.power=true;desired.mode=stdAc::opmode_t::kCool;desired.degrees=degrees;desired.fanspeed=fan;
      assert(encodeCapturedDaikin152(*recovered,desired,bytes));native.setRaw(bytes);
      assert(native.getRaw()[17]==0x08 && native.getTemp()==degrees && native.getPower());
      native._irsend.reset();native.send();native._irsend.makeDecodeResult();
      assert(decoder.decode(&native._irsend.capture) && native._irsend.capture.decode_type==DAIKIN152);
      assert(IRDaikin152::validChecksum(native._irsend.capture.state));
      stdAc::state_t check;assert(IRAcUtils::decodeToState(&native._irsend.capture,&check));
      assert(check.power && check.degrees==degrees && check.fanspeed==fan);
    }
    IRDaikin152 native(5);native.setRaw(bytes);auto off=native.toCommon();off.power=false;
    assert(encodeCapturedDaikin152(*recovered,off,bytes));native.setRaw(bytes);
    assert(!native.getPower() && (native.getRaw()[16]&0x40) && native.getRaw()[17]==0x08);
    assert(!recoverDaikin152Profile(*recovered,common)); // already native is never rewritten
    std::cout<<"PASS RAW recovery keeps 3 proven samples, drops 3 partial frames, preserves ARC480A36 bytes, encodes 52 native temp/fan states plus OFF"<<std::endl;
  }
  // Match existing Funiki waveform at every supported temperature and fan.
  uint32_t separate[199],inplace[199];
  // A semantically decoded capture can have a truncated repeat. OFF must use
  // its own complete first packet, not the ON template or the noisy tail.
  uint32_t offReplay[199],singleReplay[199];
  assert(buildMeasuredReplay(kTruncatedOff107,107,kCoolixOff,offReplay));
  assert(!memcmp(offReplay,kTruncatedOff107,99*sizeof(uint32_t)));
  assert(!memcmp(offReplay+100,kTruncatedOff107,99*sizeof(uint32_t)));
  assert(offReplay[99]==5222);
  uint32_t offFirst=0,offSecond=0;
  assert(readMeasuredPacket(offReplay,199,&offFirst) && readMeasuredPacket(offReplay+100,99,&offSecond));
  assert(offFirst==kCoolixOff && offSecond==kCoolixOff);
  uint16_t offRaw[199];for(size_t i=0;i<199;++i) offRaw[i]=offReplay[i];
  emitted.reset();emitted.sendRaw(offRaw,199,38);emitted.makeDecodeResult();
  assert(decoder.decode(&emitted.capture) && emitted.capture.decode_type==COOLIX && emitted.capture.value==kCoolixOff);
  assert(buildMeasuredReplay(kTruncatedOff107,99,kCoolixOff,singleReplay) && singleReplay[99]==5244);
  assert(!buildMeasuredReplay(kTruncatedOff107,107,0xB2BFC0,singleReplay));
  assert(!buildMeasuredReplay(kTruncatedOff107,98,kCoolixOff,singleReplay));
  assert(buildMeasuredReplay(kCapturedOffUs,199,kCoolixOff,singleReplay));
  assert(!memcmp(singleReplay,kCapturedOffUs,sizeof(singleReplay)));
  std::cout<<"PASS learned OFF truncated repeat: retain original OFF timing, rebuild two OFF packets, discard noisy tail, preserve full captures"<<std::endl;
  auto coolix=std::make_unique<IRCoolixAC>(5);
  for(int degrees=17;degrees<=30;++degrees) for(auto fan:{kCoolixFanAuto,kCoolixFanMin,kCoolixFanMed,kCoolixFanMax}) {
    coolix->setRaw(0xB2BFC0);coolix->setTemp(degrees);coolix->setFan(fan,false);
    const uint32_t code=coolix->getRaw();
    assert(buildMeasuredWaveform(kCapturedOnUs,199,code,separate));
    memcpy(inplace,kCapturedOnUs,sizeof(inplace));assert(buildMeasuredWaveform(inplace,199,code,inplace));
    assert(!memcmp(separate,inplace,sizeof(inplace)));
    uint16_t raw[199];for(int i=0;i<199;++i) raw[i]=inplace[i];
    emitted.reset();emitted.sendRaw(raw,199,38);emitted.makeDecodeResult();
    assert(decoder.decode(&emitted.capture) && emitted.capture.decode_type==COOLIX && emitted.capture.value==code);
  }
  assert(!IRsend::setCarrierOverride(19000,33,0));
  assert(!IRsend::setCarrierOverride(38000,51,0));
  assert(IRsend::setCarrierOverride(33000,33,0));
  coolix->_irsend.reset();coolix->send();
  assert(coolix->_irsend.freq[0]==33000 && coolix->_irsend.duty[0]==33);
  IRsend::clearCarrierOverride();coolix->_irsend.reset();coolix->send();
  assert(coolix->_irsend.freq[0]==38000 && coolix->_irsend.duty[0]==50);
  // A timing-only override must retain a family's own configured carrier.
  auto panasonic=std::make_unique<IRPanasonicAc>(5);
  panasonic->setModel(kPanasonicLke);panasonic->on();panasonic->setTemp(25);
  assert(IRsend::setCarrierOverride(0,0,0));
  panasonic->_irsend.reset();panasonic->send();
  assert(panasonic->_irsend.freq[0]==kPanasonicFreq);
  IRsend::clearCarrierOverride();
  // IRac previously ignored Toshiba model B and silently encoded model A.
  // Reuse the one decoder: IRrecv's host-test buffer is shared globally.
  IRac api(5);
  api._utReceiver=std::shared_ptr<IRrecv>(&decoder,[](IRrecv *){});
  for(auto model:{kToshibaGenericRemote_A,kToshibaGenericRemote_B}) {
    stdAc::state_t desired,decoded;IRac::initState(&desired);
    desired.protocol=TOSHIBA_AC;desired.model=model;desired.power=true;
    desired.mode=stdAc::opmode_t::kCool;desired.degrees=25;desired.celsius=true;
    desired.fanspeed=stdAc::fanspeed_t::kAuto;
    assert(api.sendAc(desired));assert(api._lastDecodeResults);
    assert(IRAcUtils::decodeToState(api._lastDecodeResults.get(),&decoded));
    assert(decoded.model==model && decoded.power && decoded.degrees==25);
  }
  std::cout<<"PASS native default carrier and IRac Toshiba model A/B regression"<<std::endl;
  roundtrip<IRCoolixAC>("COOLIX",decoder);
  roundtrip<IRDaikinESP>("DAIKIN",decoder);
  roundtrip<IRPanasonicAc>("PANASONIC_AC",decoder);
  roundtrip<IRGreeAC>("GREE",decoder);
  roundtrip<IRToshibaAC>("TOSHIBA_AC",decoder);
  roundtrip<IRLgAc>("LG",decoder);
  for(auto fan:{stdAc::fanspeed_t::kLow,stdAc::fanspeed_t::kMedium,stdAc::fanspeed_t::kHigh}) {
    roundtrip<IRDaikin152>("DAIKIN152 fixed fan",decoder,fan);
    roundtrip<IRCoolixAC>("COOLIX fixed fan",decoder,fan);
    roundtrip<IRDaikinESP>("DAIKIN fixed fan",decoder,fan);
    roundtrip<IRPanasonicAc>("PANASONIC fixed fan",decoder,fan);
    roundtrip<IRGreeAC>("GREE fixed fan",decoder,fan);
    roundtrip<IRToshibaAC>("TOSHIBA fixed fan",decoder,fan);
    roundtrip<IRLgAc>("LG fixed fan",decoder,fan);
  }
#ifdef SMARTIR_TEST_CATALOG
  roundtrip<IRHaierAC176>("HAIER_AC176",decoder);
  // Real protocol encoder output passes the common decoder, native state
  // conversion and all six learner steps through brand and exact-ID routes.
  roundtrip<IRSamsungAc>("SAMSUNG_AC",decoder);
  roundtrip<IRSamsungAc>("SAMSUNG_AC brand",decoder,stdAc::fanspeed_t::kAuto,"brand:Samsung");
  roundtrip<IRSamsungAc>("SAMSUNG_AC exact",decoder,stdAc::fanspeed_t::kMedium,"samsung");
  roundtrip<IRMitsubishiAC>("MITSUBISHI_AC",decoder);
  roundtrip<IRMitsubishiAC>("MITSUBISHI_AC brand",decoder,stdAc::fanspeed_t::kAuto,"brand:Mitsubishi Electric");
  roundtrip<IRMitsubishiAC>("MITSUBISHI_AC exact",decoder,stdAc::fanspeed_t::kLow,"mitsubishi_electric");
  roundtrip<IRMitsubishi136>("MITSUBISHI136 exact",decoder,stdAc::fanspeed_t::kMedium,"mitsubishi136");
  roundtrip<IRMitsubishi112>("MITSUBISHI112 exact",decoder,stdAc::fanspeed_t::kHigh,"mitsubishi112");
  roundtrip<IRMitsubishiHeavy152Ac>("MITSUBISHI_HEAVY152",decoder,stdAc::fanspeed_t::kAuto,"mitsubishi_heavy152");
  roundtrip<IRMitsubishiHeavy88Ac>("MITSUBISHI_HEAVY88",decoder,stdAc::fanspeed_t::kAuto,"brand:Mitsubishi Heavy");
  roundtrip<IRSharpAc>("SHARP_AC",decoder);
  roundtrip<IRSharpAc>("SHARP_AC brand",decoder,stdAc::fanspeed_t::kAuto,"brand:Sharp");
  roundtrip<IRSharpAc>("SHARP_AC exact",decoder,stdAc::fanspeed_t::kLow,"sharp_a907");
  roundtrip<IRElectraAc>("ELECTRA_AC",decoder);
  roundtrip<IRElectraAc>("ELECTRA_AC brand",decoder,stdAc::fanspeed_t::kMedium,"brand:Electra");
  roundtrip<IRElectraAc>("ELECTRA_AC exact",decoder,stdAc::fanspeed_t::kHigh,"electra");
  roundtrip<IRHaierAC160>("HAIER_AC160 exact",decoder,stdAc::fanspeed_t::kAuto,"haier160");
  roundtrip<IRHitachiAc>("HITACHI_AC",decoder,stdAc::fanspeed_t::kAuto,"brand:Hitachi");
  roundtrip<IRHitachiAc424>("HITACHI_AC424 exact",decoder,stdAc::fanspeed_t::kAuto,"hitachi424");
  // A decoder/encoder family need not have a catalog model for automatic
  // learning. The profile records the observed protocol without inventing one.
  roundtrip<IRKelvinatorAC>("KELVINATOR auto",decoder);
  auto haier=std::make_unique<IRHaierAC176>(5);
  haier->setModel(V9014557_B);haier->setPower(true);
  haier->_irsend.reset();haier->send();haier->_irsend.makeDecodeResult();
  assert(decoder.decode(&haier->_irsend.capture));
  stdAc::state_t haierState;
  assert(IRAcUtils::decodeToState(&haier->_irsend.capture,&haierState));
  assert(haierState.protocol==HAIER_AC176 && haierState.model==V9014557_B);
  checkCatalogEncoders();
#endif
  std::cout<<"PASS 56 Funiki combinations, in-place waveform generation, bounded carrier override and reset; software tests, no physical IR\n";
}
