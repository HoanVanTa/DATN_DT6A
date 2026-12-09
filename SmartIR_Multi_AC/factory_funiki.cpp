#include "factory_funiki.h"
#include "factory_funiki_raw.h"
#include "src/IRremoteESP8266/IRremoteESP8266.h"
#include <stdio.h>
namespace smartir {
void makeFactoryFuniki(Profile &p,uint8_t slot) {
  clearProfile(p);
  snprintf(p.meta.name,sizeof(p.meta.name),"Funiki da thu");
  snprintf(p.meta.catalogId,sizeof(p.meta.catalogId),"funiki_rg10b");
  snprintf(p.meta.deviceHint,sizeof(p.meta.deviceHint),"Funiki RG10B(E)/BGEF");
  p.meta.slot=slot;p.meta.protocol=COOLIX;p.meta.model=-1;
  p.meta.backend=Backend::CoolixMeasured;p.meta.stage=Stage::Learned;
  p.meta.carrierHz=38000;p.meta.duty=33;p.meta.rawCarrierConfigured=1;
  p.meta.fanMask=15;p.meta.learnedFans=1;
  p.meta.learnedTemperatures=tempBit(25)|tempBit(26);
  p.meta.baseline.power=1;p.meta.baseline.degrees=25;p.meta.baseline.mode=Mode::Cool;
  p.meta.sampleCount=2;
  auto &on=p.samples[0];on.tag=SampleTag::On;on.state=p.meta.baseline;
  on.state.mode=Mode::Other; // original ON was AUTO, not COOL
  on.value=0xB21FC8;on.semantic=1;on.wireProtocol=COOLIX;on.bits=24;
  on.rawCount=sizeof(kCapturedOnUs)/sizeof(kCapturedOnUs[0]);
  memcpy(on.raw,kCapturedOnUs,sizeof(kCapturedOnUs));on.hash=kCapturedOnHash;on.durationUs=kCapturedOnDuration;
  auto &off=p.samples[1];off.tag=SampleTag::Off;off.state=p.meta.baseline;off.state.power=0;
  off.value=0xB27BE0;off.semantic=1;off.wireProtocol=COOLIX;off.bits=24;
  off.rawCount=sizeof(kCapturedOffUs)/sizeof(kCapturedOffUs[0]);
  memcpy(off.raw,kCapturedOffUs,sizeof(kCapturedOffUs));off.hash=kCapturedOffHash;off.durationUs=kCapturedOffDuration;
  // Keep prior user evidence separate from new multi-profile hardware testing.
  // The earlier user report confirms adjustment in general, without naming
  // individually verified setpoints. Decoded 25/26 captures are separate evidence.
  p.meta.verifiedPower=3;p.meta.priorTemperatureAdjustmentConfirmed=1;
  p.meta.verificationOrigin=2;
  p.meta.evidenceSource=2;
  p.meta.verifiedFeatures=static_cast<uint8_t>(Feature::Power);
}
}
