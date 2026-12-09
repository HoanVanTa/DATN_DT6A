#include "learning_wizard.h"
#include "command_planner.h"
#include "profile_store.h"
#include "profile_catalog.h"
#include "discovery.h"
#include "capture_diagnostics.h"
#include "ld2410c.h"
#include "doorway_counter.h"
#include "sr05_counter.h"
#include "occupancy_control.h"
#include <IRremoteESP8266.h>
#include <cassert>
#include <cstring>
#include <iostream>
#include <vector>
using namespace smartir;

static void testSr05Doorway() {
  constexpr uint16_t far = 850, near = 390;
  Sr05Counter door;
  uint32_t now = 0;
  auto feed = [&](uint16_t a, uint16_t b, unsigned pairs) {
    while (pairs--) { now += 100; door.sample(a, b, now); }
  };
  feed(far, far, 1);
  assert(!door.initialize(0, now) && door.calibrate(now));
  feed(far, near, 1);  // A moving reading must not enter the empty background.
  feed(far, far, Sr05Counter::kCalibrationSamples + 3);
  assert(door.baseline[0] == far && door.baseline[1] == far && door.initialize(0, now));

  feed(near, far, 2);
  feed(near, near, 2);
  feed(far, near, 2);
  assert(door.pending && door.room == 0);
  feed(far, far, 3);
  assert(door.roomValid && door.room == 1 && door.entered == 1 && door.exited == 0);

  feed(far, near, 2);
  feed(far, far, 6);  // The two beams need not overlap.
  feed(near, far, 2);
  feed(far, far, 3);
  assert(door.roomValid && door.room == 0 && door.entered == 1 && door.exited == 1);

  feed(near, far, 2);
  feed(far, far, 20);  // A only: withdraw without reaching B.
  feed(near, far, 2);
  feed(near, near, 2);
  feed(far, near, 2);
  feed(near, far, 2);  // Reach B, but return through A before clearing.
  feed(far, far, 3);
  assert(door.roomValid && door.room == 0 && door.entered == 1 && door.exited == 1);

  feed(near, near, 2);
  feed(far, far, 3);
  assert(!door.roomValid && door.issue == Sr05Counter::Issue::Ambiguous);
  assert(door.initialize(1, now));
  feed(near, far, 2);
  feed(0, far, 1);
  assert(!door.roomValid && door.issue == Sr05Counter::Issue::SignalGap);
  feed(far, far, 3);
  assert(door.initialize(1, now));
  feed(0, far, 4);
  feed(far, far, 1);
  assert(!door.roomValid && door.issue == Sr05Counter::Issue::SignalGap);
}

static void testRadar() {
  Ld2410cDecoder decoder;
  RadarReport report;
  std::vector<uint8_t> normal = {
      0xf4, 0xf3, 0xf2, 0xf1, 0x0d, 0x00, 0x02, 0xaa, 0x02, 0x51, 0x00, 0x00,
      0x00, 0x00, 0x3b, 0x00, 0x00, 0x55, 0x00, 0xf8, 0xf7, 0xf6, 0xf5};
  const std::vector<uint8_t> engineering = {
      0xf4, 0xf3, 0xf2, 0xf1, 0x23, 0x00, 0x01, 0xaa, 0x03, 0x1e, 0x00, 0x3c,
      0x00, 0x00, 0x39, 0x00, 0x00, 0x08, 0x08, 0x3c, 0x22, 0x05, 0x03, 0x03,
      0x04, 0x03, 0x06, 0x05, 0x00, 0x00, 0x39, 0x10, 0x13, 0x06, 0x06, 0x08,
      0x04, 0x60, 0x01, 0x55, 0x00, 0xf8, 0xf7, 0xf6, 0xf5};
  const auto feed = [&](const std::vector<uint8_t>& frame) {
    for (size_t i = 0; i + 1 < frame.size(); ++i) assert(!decoder.feed(frame[i], report));
    if (!decoder.feed(frame.back(), report)) return -1;
    return report.target >= 0 ? report.target : -2;
  };
  assert(feed({0xf4, 0xf3, 0xf2, 0xf1, 0xff, 0xff, 0xf4}) == -1);
  assert(feed(normal) == 2);
  assert(report.moving.distanceCm == 81 && report.stationary.energy == 59);
  assert(feed(engineering) == 3);
  assert(report.moving.distanceCm == 30 && report.moving.energy == 60);
  normal.back() = 0;
  assert(feed(normal) == -1);
  normal.back() = 0xf5;
  normal[8] = 4;
  assert(feed(normal) == -2);
  normal[8] = 0;
  assert(feed(normal) == 0);

  RadarPresence radar;
  for (uint32_t now = 100; now < 5100; now += 100) radar.observe(0, now);
  assert(radar.snapshot(5099).presence == -1);
  radar.observe(0, 5100);
  const auto clear = radar.snapshot(5100);
  assert(clear.presence == 0);
  radar.observe(1, 5200);
  assert(radar.snapshot(5200).presence == -1);
  assert(radar.snapshot(5200).revision != clear.revision);
  for (uint32_t now = 5300; now <= 5800; now += 100) radar.observe(2, now);
  assert(radar.snapshot(5800).presence == 1);
  radar.observe(-2, 5900);
  assert(radar.snapshot(5900).target == -1);
  radar.observe(0, 6000);
  assert(radar.snapshot(6900).target == -1);
  radar.observe(0, 12000);
  assert(radar.snapshot(12000).presence == -1);
  radar.observe(3, 12100);
  radar.observe(3, 12450);
  radar.observe(3, 12800);
  assert(radar.snapshot(12800).presence == -1);
  radar.observe(2, 12900);
  assert(radar.snapshot(12900).presence == 1);
  assert(radar.snapshot(13400).presence == -1);
  std::cout << "PASS LD2410C normal and engineering reports, invalid data, settling and loss\n";
}

static void testDoorway() {
  DoorwayCounter door;
  constexpr uint32_t framePeriodMs = 200;  // Production VL53L8CX cadence at 5 Hz.
  uint32_t now = 100;
  const auto frame = [&](int column = -1, bool multiple = false) {
    int16_t depth[64];
    uint8_t status[64], targets[64];
    for (unsigned z = 0; z < 64; ++z) {
      depth[z] = 1900;
      status[z] = 5;
      targets[z] = 1;
    }
    if (column >= 0) for (int row = 2; row <= 4; ++row) depth[8 * row + column] = 500;
    if (multiple) for (int row = 2; row <= 4; ++row) depth[8 * row + 7] = 800;
    now += framePeriodMs;
    door.sample(depth, status, targets, now);
  };
  const auto clear = [&] { for (int i = 0; i < 3; ++i) frame(); };
  const auto walk = [&](std::initializer_list<int> path) { for (int column : path) frame(column); clear(); };
  frame();
  assert(door.calibrate(true, now));
  for (unsigned i = 0; i < 45; ++i) frame();
  clear();
  assert(door.state().backgroundZones == 64 && door.state().gateClear);
  assert(door.beginTrial(now));
  walk({0, 1, 2, 3, 4, 5, 6, 7});
  assert(door.state().trial == DoorTrial::Ready && door.state().trialConfig.columns);
  assert(door.applyTrial());
  clear();
  assert(door.initialize(0, now));
  // Frames can be processed for minutes without any HTTP or USB consumers.
  for (int i = 0; i < 1200; ++i) frame();
  walk({0, 1, 3, 4, 6, 7});
  assert(door.state().roomValid && door.state().room == 1 && door.state().entered == 1);
  walk({7, 6, 4, 3, 5, 6, 7});
  assert(door.state().roomValid && door.state().room == 1 && door.state().exited == 0);
  walk({7, 6, 4, 3, 2, 0});
  assert(door.state().roomValid && door.state().room == 0 && door.state().exited == 1);
  walk({7, 6, 4, 3, 2, 0});
  assert(!door.state().roomValid && door.state().issue == DoorIssue::ExitAtZero);
  assert(door.initialize(1, now));
  frame(0, true);
  assert(!door.state().roomValid && door.state().issue == DoorIssue::Multiple);
  clear();
  assert(door.initialize(1, now));
  frame(0); frame(3);
  now += DoorwayCounter::kGapMs + 1;
  frame(6);
  assert(!door.state().roomValid && door.state().issue == DoorIssue::SignalGap);

  DoorwayCounter restarted;
  auto setup = door.state().baseline;
  setup.doorway = setup.columns = 1;
  restarted.load(setup);
  assert(restarted.state().backgroundZones == 64 && restarted.state().config.doorway);
  assert(!restarted.state().roomValid && restarted.state().room == -1);
  std::cout << "PASS offline 5 Hz doorway calibration, direction, entry, exit, turn, overlap, frame loss and reboot\n";
}

static void testAutonomousAc() {
  DoorwayCounter door;
  DoorBaseline baseline;
  baseline.doorway = baseline.columns = 1;
  for (auto &depth : baseline.distance) depth = 1900;
  door.load(baseline);
  OccupancyControl control;
  RuntimeState ac;
  ac.powerKnown = 1;  // Appliance starts off.
  uint32_t now = UINT32_MAX - 1000;  // Exercise timing across millis wraparound.
  std::vector<Command> sent;
  const auto tick = [&](bool ready) {
    const auto &s = door.state();
    const DoorObservation observed{ready, s.roomValid, s.gateClear && !s.pending && s.quality == DoorQuality::Good,
                                   s.room, s.revision, s.activity};
    Command command{Action::PowerOff};
    if (!control.evaluate(observed, ac, now, command)) return;
    sent.push_back(command);
    ac.desired.power = command.action == Action::SetTemp;
    if (ac.desired.power) { ac.desired.degrees = command.value; ac.targetKnown = 1; }
    control.result(true, now);
  };
  const auto frame = [&](int column) {
    int16_t depth[64];
    uint8_t status[64], targets[64];
    for (unsigned z = 0; z < 64; ++z) { depth[z] = 1900; status[z] = 5; targets[z] = 1; }
    if (column >= 0) for (int row = 2; row <= 4; ++row) depth[8 * row + column] = 500;
    now += 200;
    door.sample(depth, status, targets, now);
    tick(true);
  };
  const auto emptyFrames = [&](unsigned n) { while (n--) frame(-1); };
  const auto walk = [&](bool entering) {
    for (int c : {0, 1, 3, 4, 6, 7}) frame(entering ? c : 7 - c);
    emptyFrames(3);
  };
  emptyFrames(3);
  assert(door.initialize(0, now));
  walk(true);
  emptyFrames(160);
  assert(sent.empty());  // Disabled on boot, even with valid people counts.
  control.arm();
  emptyFrames(149);
  assert(sent.empty());
  emptyFrames(3);
  assert(sent.size() == 1 && sent.back().action == Action::SetTemp && sent.back().value == 27);
  walk(true);
  walk(true);
  emptyFrames(150);
  assert(door.state().room == 3 && sent.size() == 1);  // Cooldown before switching to 26 C.
  emptyFrames(900);
  assert(sent.size() == 2 && sent.back().value == 26);
  for (int i = 0; i < 3; ++i) walk(false);
  emptyFrames(1490);
  assert(door.state().room == 0 && sent.size() == 2);
  walk(true);   // Someone returns before empty timeout.
  walk(false);  // A new vacancy must get the full timeout.
  emptyFrames(1499);
  assert(sent.size() == 2);
  emptyFrames(2);
  assert(sent.size() == 3 && sent.back().action == Action::PowerOff);
  emptyFrames(1000);
  assert(sent.size() == 3);
  ac.desired.power = 1;
  now += DoorwayCounter::kGapMs + 1;
  door.expire(now);
  tick(false);
  emptyFrames(1600);
  assert(!door.state().roomValid && sent.size() == 3);  // A gap may hide a crossing; no inferred zero.
  control.result(false, now);
  assert(!control.enabled && control.reason == OccupancyControl::Reason::Failed);
  std::cout << "PASS doorway frames to standalone IR decisions, stability, cooldown, re-entry, and stale data\n";
}

// Synthetic semantic inputs test the state machine, not a hardware capture.
static Capture input(float degrees,bool power=true,Fan fan=Fan::Auto) {
  Capture c;
  c.protocol=COOLIX; c.nativeSupported=1; c.sample.semantic=1;
  c.sample.state.degrees=degrees; c.sample.state.power=power;
  c.sample.state.fan=fan; c.sample.rawCount=199;
  for(int i=0;i<199;++i) c.sample.raw[i]=(i&1) ? 550 : 550;
  c.sample.raw[0]=4400; c.sample.raw[1]=4400; c.sample.raw[99]=5200;
  c.sample.hash=rawHash(c.sample.raw,199);
  return c;
}
struct MemoryStore:ByteStore {
  std::vector<uint8_t> data[kProfileSlots][2];
  size_t failAfter=static_cast<size_t>(-1);
  size_t size(uint8_t slot,uint8_t copy) override {return data[slot][copy].size();}
  bool read(uint8_t slot,uint8_t copy,size_t offset,void *out,size_t count) override {
    auto &v=data[slot][copy]; if(offset>v.size() || count>v.size()-offset) return false;
    memcpy(out,v.data()+offset,count); return true;
  }
  bool write(uint8_t slot,uint8_t copy,const RecordHeader &h,const Profile &p) override {
    auto &v=data[slot][copy]; v.clear();
    const auto append=[&](const void *source,size_t n) {
      const size_t allowed=failAfter>v.size() ? failAfter-v.size() : 0;
      const size_t take=n<allowed ? n:allowed;
      const auto *bytes=static_cast<const uint8_t*>(source);
      v.insert(v.end(),bytes,bytes+take); return take==n;
    };
    return append(&h,sizeof(h)) && append(&p,sizeof(p));
  }
  bool erase(uint8_t slot,uint8_t copy) override {data[slot][copy].clear();return true;}
};

int main() {
  testRadar();
  testSr05Doorway();
  testDoorway();
  testAutonomousAc();
  for(Fan baseline:{Fan::Auto,Fan::Low,Fan::Medium,Fan::High}) {
    Profile prepared;LearningWizard learning(prepared);
    assert(learning.begin(0,"auto","Any initial fan",0,26) && learning.ready(0));
    assert(learning.feed(input(26,true,baseline),1000).code==LearnCode::Accepted);
    assert(prepared.meta.baseline.fan==baseline && learning.expectedFan()==baseline);
    const Fan changed=baseline==Fan::Auto ? Fan::Medium:Fan::Auto;
    assert(learning.feed(input(27,true,changed),2000).reason==Reject::WrongFan);
    for(auto pair:{std::pair<int,int>{27,2000},{28,3000},{27,4000}})
      assert(learning.feed(input(pair.first,true,baseline),pair.second).code==LearnCode::Accepted);
    assert(learning.feed(input(26,true,baseline),5000).code==LearnCode::FanDecision);
    assert(learning.chooseFans(false,5000));
    assert(learning.feed(input(26,false,baseline),6000).code==LearnCode::Completed);
    assert(prepared.meta.baseline.fan==baseline && prepared.meta.backend==Backend::Native);
  }
  // A decoded family without a common encoder remains RAW-only, but its
  // observed fixed fan is still a supported learned setting, not always Auto.
  for(Fan baseline:{Fan::Low,Fan::Medium,Fan::High}) {
    Profile prepared;LearningWizard learning(prepared);
    assert(learning.begin(0,"auto","Decoded RAW fixed fan",0,26) && learning.ready(0));
    const int degrees[]={26,27,28,27,26,26};
    for(int step=0;step<6;++step) {
      auto capture=input(degrees[step],step!=5,baseline);
      capture.protocol=DAIKIN312;capture.nativeSupported=0;
      capture.sample.wireProtocol=DAIKIN312;capture.sample.bits=312;
      const auto result=learning.feed(capture,(step+1)*1000);
      if(step==4) {
        assert(result.code==LearnCode::FanDecision && learning.chooseFans(false,5000));
      } else assert(result.code==(step==5 ? LearnCode::Completed:LearnCode::Accepted));
    }
    assert(prepared.meta.sampleCount==6 && prepared.meta.backend==Backend::RawOnly);
    assert(prepared.meta.baseline.fan==baseline && prepared.meta.fanMask==fanBit(baseline));
    assert(prepared.meta.learnedFans==fanBit(baseline));
    RuntimeState runtime;CommandPlan plan;
    assert(planCommand(prepared,runtime,{Action::SetFan,static_cast<int>(baseline)},&plan)==PlanError::RawCarrierUnknown);
    prepared.meta.carrierHz=38000;prepared.meta.duty=33;prepared.meta.rawCarrierConfigured=1;
    assert(planCommand(prepared,runtime,{Action::SetFan,static_cast<int>(baseline)},&plan)==PlanError::None);
    assert(plan.rawSample>=0 && prepared.samples[plan.rawSample].state.fan==baseline);
    assert(planCommand(prepared,runtime,{Action::SetTemp,26},&plan)==PlanError::None && plan.rawSample>=0);
    for(Fan other:{Fan::Auto,Fan::Low,Fan::Medium,Fan::High})
      if(other!=baseline)
        assert(planCommand(prepared,runtime,{Action::SetFan,static_cast<int>(other)},&plan)==PlanError::FanUnsupported);
  }
  {
    Profile prepared;LearningWizard learning(prepared);
    assert(!learning.begin(0,"auto","Invalid start",0,29));
    assert(learning.begin(0,"auto","Start 26",0));
    assert(learning.expectedTemperature()==26 && learning.ready(0));
    auto partial=input(26);partial.sample.semantic=0;partial.incomplete=1;
    assert(learning.feed(partial,1000).reason==Reject::IncompleteFrame);
    partial.incomplete=0;partial.invalidFrame=1;
    assert(learning.feed(partial,1000).reason==Reject::InvalidFrame && !learning.rawPending());
    assert(learning.feed(input(25),1000).reason==Reject::WrongTemperature);
    assert(learning.feed(input(26),1000).code==LearnCode::Accepted);
    for(auto pair:{std::pair<int,int>{27,2000},{28,3000},{27,4000}})
      assert(learning.feed(input(pair.first),pair.second).code==LearnCode::Accepted);
    assert(learning.feed(input(26),5000).code==LearnCode::FanDecision);
    assert(learning.chooseFans(false,5000));
    assert(learning.feed(input(26,false),6000).code==LearnCode::Completed);
    assert(prepared.meta.baseline.degrees==26);
    assert(learning.begin(0,"auto","Custom start",0,27) && learning.expectedTemperature()==27);
    assert(learning.begin(0,"auto","RAW 26",0) && learning.ready(0));
    auto raw=input(26);raw.sample.semantic=0;raw.nativeSupported=0;
    assert(learning.feed(raw,1000).code==LearnCode::NeedsRawConfirmation);
    assert(learning.acceptRaw(1000).code==LearnCode::Accepted);
    assert(prepared.meta.baseline.degrees==26 && prepared.meta.backend==Backend::RawOnly);
    assert(prepared.meta.baseline.fan==Fan::Auto && prepared.meta.fanMask==fanBit(Fan::Auto));
  }
  {
    auto capture=input(25);
    assert(!strcmp(inspectEnvelope(capture).failure(),"none"));
    capture.sample.rawCount=12;
    assert(!strcmp(inspectEnvelope(capture).failure(),"raw_count"));
    capture=input(25);capture.sample.raw[2]=0;
    assert(!strcmp(inspectEnvelope(capture).failure(),"zero_interval"));
    capture=input(25);capture.sample.raw[2]=70000;
    assert(!strcmp(inspectEnvelope(capture).failure(),"long_mark"));
    capture=input(25);
    for(int i=0;i<30;++i) capture.sample.raw[i]=50;
    assert(!strcmp(inspectEnvelope(capture).failure(),"short_pulses"));
    capture.overflow=1;
    assert(!strcmp(inspectEnvelope(capture).failure(),"overflow"));
  }
  {
    Profile duplicateDraft;
    LearningWizard duplicateWizard(duplicateDraft);
    assert(duplicateWizard.begin(0,"auto","Double power press",0,25) && duplicateWizard.ready(0));
    assert(duplicateWizard.feed(input(25),1000).code==LearnCode::Accepted);
    assert(duplicateWizard.feed(input(25,false),1100).code==LearnCode::Waiting);
    assert(duplicateWizard.feed(input(25,false),1800).reason==Reject::WrongPower);
    assert(duplicateWizard.step()==Step::Up1 && duplicateDraft.meta.sampleCount==1);
    assert(duplicateWizard.feed(input(26),2500).code==LearnCode::Accepted);
  }
  Profile draft;
  LearningWizard w(draft);
  assert(w.begin(0,"auto","Phong khach",100,25));
  assert(w.feed(input(25),100).reason==Reject::NotReady);
  assert(w.ready(100));
  auto wrong=input(25); wrong.overflow=1;
  assert(w.feed(wrong,1000).reason==Reject::Overflow && w.step()==Step::On);
  wrong=input(25); wrong.sample.state.mode=Mode::Other;
  assert(w.feed(wrong,1000).reason==Reject::NotCoolCelsius);
  assert(w.feed(input(29),1000).reason==Reject::WrongTemperature);
  assert(w.feed(input(25),1000).code==LearnCode::Accepted);
  assert(!strcmp(draft.meta.catalogId,"coolix")); // no false brand inference
  assert(w.feed(input(26),1100).code==LearnCode::Waiting); // held-key repeat guard
  assert(w.feed(input(27),2000).reason==Reject::WrongTemperature && w.step()==Step::Up1);
  assert(w.feed(input(26),2000).code==LearnCode::Accepted);
  wrong=input(27); wrong.protocol=DAIKIN;
  assert(w.feed(wrong,3000).reason==Reject::WrongProtocol);
  assert(w.feed(input(27),3000).code==LearnCode::Accepted);
  assert(w.feed(input(26),4000).code==LearnCode::Accepted);
  assert(w.feed(input(25),5000).code==LearnCode::FanDecision);
  assert(w.chooseFans(true,5000));
  assert(w.feed(input(25,true,Fan::High),6000).reason==Reject::WrongFan);
  assert(w.feed(input(25,true,Fan::Low),6000).code==LearnCode::Accepted);
  assert(w.feed(input(25,true,Fan::Medium),7000).code==LearnCode::Accepted);
  assert(w.feed(input(25,true,Fan::High),8000).code==LearnCode::Accepted);
  assert(w.feed(input(25,true,Fan::Auto),9000).code==LearnCode::Accepted);
  assert(w.feed(input(25),10000).reason==Reject::WrongPower);
  assert(w.feed(input(25,false),10000).code==LearnCode::Completed);
  assert(draft.meta.sampleCount==10 && draft.meta.stage==Stage::Learned && !draft.meta.verifiedFeatures);
  assert(validProfile(draft));
  RuntimeState runtime; CommandPlan plan;
  assert(planCommand(draft,runtime,{Action::TempUp},&plan)==PlanError::UnknownTarget);
  assert(planCommand(draft,runtime,{Action::SetTemp,16},&plan)==PlanError::TemperatureRange);
  assert(planCommand(draft,runtime,{Action::SetTemp,31},&plan)==PlanError::TemperatureRange);
  runtime.targetKnown=1; runtime.desired=draft.meta.baseline; runtime.desired.flags=37;
  runtime.desired.fan=Fan::High;
  runtime.desired.nativeFan=5;
  assert(planCommand(draft,runtime,{Action::SetTemp,26},&plan)==PlanError::None);
  assert(plan.desired.fan==Fan::High && plan.desired.nativeFan==5 && plan.desired.flags==37 && near(plan.desired.degrees,26));
  runtime.desired=plan.desired;
  // Native profiles encode an absolute target outside the 25/26/27 learning
  // samples in one plan, preserving the chosen fan and auxiliary flags.
  assert(planCommand(draft,runtime,{Action::SetTemp,18},&plan)==PlanError::None);
  assert(near(plan.desired.degrees,18) && plan.desired.power && plan.desired.fan==Fan::High);
  assert(plan.desired.nativeFan==5 && plan.desired.flags==37 && near(runtime.desired.degrees,26));
  assert(planCommand(draft,runtime,{Action::SetFan,static_cast<int>(Fan::Low)},&plan)==PlanError::None);
  assert(near(plan.desired.degrees,26) && plan.desired.fan==Fan::Low && plan.desired.nativeFan==255);
  draft.meta.requiresPreviousPower=1;
  assert(planCommand(draft,runtime,{Action::PowerOn},&plan)==PlanError::PreviousPowerUnknown);
  draft.meta.requiresPreviousPower=0;

  // Two copies survive interruption at every important record boundary.
  MemoryStore memory; ProfileStore store(memory); Profile loaded;
  assert(store.save(draft) && draft.meta.generation==1);
  for(size_t cut: {size_t(0),size_t(1),sizeof(RecordHeader)-1,sizeof(RecordHeader)+10,
                   sizeof(RecordHeader)+sizeof(Profile)/2,sizeof(RecordHeader)+sizeof(Profile)-1}) {
    MemoryStore interrupted=memory; ProfileStore journal(interrupted); interrupted.failAfter=cut;
    snprintf(draft.meta.name,sizeof(draft.meta.name),"New name");
    assert(!journal.save(draft));
    assert(journal.load(0,loaded) && !strcmp(loaded.meta.name,"Phong khach") && loaded.meta.generation==1);
  }
  assert(store.save(draft) && draft.meta.generation==2);
  memory.data[0][1][sizeof(RecordHeader)+200]^=1;
  assert(store.load(0,loaded) && loaded.meta.generation==1); // CRC fallback
  // A valid header with a malicious oversized rawCount must also be rejected.
  Profile invalid=draft; invalid.samples[0].rawCount=kMaxRaw+1;
  assert(!store.save(invalid));

  assert(w.begin(1,"auto","Raw device",20000,25)); assert(w.ready(20000));
  auto raw=input(25); raw.sample.semantic=0; raw.protocol=-1; raw.nativeSupported=0;
  assert(w.feed(raw,21000).code==LearnCode::NeedsRawConfirmation && w.step()==Step::On);
  assert(w.acceptRaw(21000).code==LearnCode::Accepted);
  for(int i=0;i<4;++i) {
    assert(w.feed(raw,22000+i*1000).code==LearnCode::NeedsRawConfirmation);
    const auto result=w.acceptRaw(22000+i*1000);
    assert(result.code==(i==3 ? LearnCode::FanDecision : LearnCode::Accepted));
  }
  assert(w.chooseFans(false,26000));
  assert(w.feed(raw,27000).code==LearnCode::NeedsRawConfirmation);
  assert(w.acceptRaw(27000).code==LearnCode::Completed);
  assert(draft.meta.backend==Backend::RawOnly);
  runtime=RuntimeState{};
  assert(planCommand(draft,runtime,{Action::SetTemp,26},&plan)==PlanError::RawCarrierUnknown);
  draft.meta.carrierHz=38000; draft.meta.duty=33; draft.meta.rawCarrierConfigured=1;
  assert(planCommand(draft,runtime,{Action::SetTemp,26},&plan)==PlanError::None && plan.rawSample>=0);
  assert(planCommand(draft,runtime,{Action::SetTemp,24},&plan)==PlanError::RawCombinationMissing);
  assert(planCommand(draft,runtime,{Action::SetFan,1},&plan)==PlanError::FanUnsupported);
  // Timeout and cancellation never persist or replace an existing device.
  assert(w.begin(2,"auto","Timeout",0xFFFFFF00UL,25)); assert(w.ready(0xFFFFFF00UL));
  assert(!w.tick(0xFFFFFF00UL+1000));
  assert(w.tick(static_cast<uint32_t>(0xFFFFFF00UL+91000)));
  assert(w.paused() && w.feed(input(25),92000).reason==Reject::NotReady);
  assert(w.ready(93000)); w.cancel(); assert(!w.active() && w.step()==Step::Cancelled);
  // A brand hint can learn an OEM protocol; an exact template is a constraint.
  assert(w.begin(2,"Daikin","OEM test",0,25) && w.ready(0));
  assert(w.feed(input(25),1000).code==LearnCode::Accepted);
  assert(!strcmp(draft.meta.deviceHint,"Daikin") && !strcmp(draft.meta.catalogId,"coolix"));
  assert(w.begin(2,"daikin152","Exact template",0,25) && w.ready(0));
  assert(w.feed(input(25),1000).reason==Reject::WrongProtocol);
  size_t count; const auto *list=catalog(&count); assert(count>=40);
  for(size_t i=0;i<count;++i) for(size_t j=i+1;j<count;++j) assert(strcmp(list[i].id,list[j].id));
  ProfileMeta limits; limits.protocol=DAIKIN2; applyCatalogLimits(limits); assert(limits.minTemp==18);
  limits.protocol=KELON;applyCatalogLimits(limits);assert(limits.minTemp==18);
  assert(catalogHasSelector("Daikin") && catalogHasSelector("Mitsubishi_Heavy"));
  assert(catalogHasSelector("Mitsubishi") && catalogHasSelector("Beko"));
  assert(catalogSelectorMatches("brand:daikin",*findCatalog("daikin152")));
  assert(!catalogSelectorMatches("daikin",*findCatalog("daikin152")));
  assert(catalogHasSelector("RG10B(E)/BGEF") && catalogHasSelector("tac_09chsd"));
  assert(!catalogHasSelector("a") && !catalogHasSelector("ARC480A999"));
  assert(!catalogAcceptsProtocol("Daikin",COOLIX));
  DiscoverySession discovery(draft);
  assert(!discovery.begin(3,"Unknown_Brand","No codes",nullptr));
  assert(discovery.begin(3,"funiki_rg10b","Lost remote",nullptr));
  assert(!discovery.canTry() && !discovery.markSent());
  assert(discovery.readyOff() && discovery.canTry());
  assert(draft.meta.carrierHz==0 && discovery.trial()==1);
  assert(discovery.markSent() && !discovery.canTry());
  assert(!discovery.markSent()); // never auto-send again while waiting
  assert(discovery.retry() && discovery.state()==DiscoveryState::Prepare);
  assert(discovery.readyOff() && discovery.markSent());
  assert(discovery.feedback(false) && discovery.canTry() && draft.meta.carrierHz==38000);
  assert(discovery.markSent() && discovery.feedback(true));
  assert(!discovery.active() && !discovery.canTry() && draft.meta.stage==Stage::Matched);
  assert(draft.meta.sampleCount==0 && draft.meta.learnedTemperatures==0 && draft.meta.verifiedPower==1);
  assert(discovery.begin(4,"funiki_rg10b","No match",nullptr)); assert(discovery.readyOff());
  for(int trial=0;trial<5;++trial) {assert(discovery.markSent()); assert(discovery.feedback(false));}
  assert(discovery.state()==DiscoveryState::Exhausted && !discovery.canTry());
  const auto commonEncoder=[](int16_t p){return p!=DAIKIN312 && p!=KELON168;};
  assert(!discovery.begin(5,"daikin312","No common encoder",commonEncoder));
  assert(discovery.begin(5,"arc-480a5","Model on label",commonEncoder));
  assert(discovery.totalTrials()==5 && !strcmp(discovery.candidate()->id,"daikin152"));
  discovery.cancel();
  assert(discovery.begin(5,"Daikin","Multiple model search",commonEncoder));
  assert(discovery.totalTrials()==35 && discovery.readyOff());
  for(unsigned trial=1;trial<=7;++trial) {
    const auto *entry=discovery.candidate();
    assert(entry && !strcmp(entry->brand,"Daikin") && entry->protocol!=DAIKIN312);
    assert(discovery.trial()==trial && draft.meta.carrierHz==0);
    assert(discovery.markSent() && discovery.feedback(false));
  }
  assert(discovery.trial()==8 && draft.meta.carrierHz==38000 && !strcmp(discovery.candidate()->id,"daikin"));
  std::cout<<"PASS wizard native/RAW, rejected noise/order/model states, temperature/fan preservation, bounds, power sync, and interrupted-write recovery; "<<count<<" catalog candidates\n";
}
