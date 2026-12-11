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
  constexpr uint16_t far = 850, near = 90;
  Sr05Counter door;
  uint32_t now = 0;
  auto feed = [&](uint16_t a, uint16_t b, unsigned pairs) {
    while (pairs--) { now += 100; door.sample(a, b, now); }
  };
  feed(far, far, 1);
  assert(!door.initialize(0, now));
  feed(far, far, 2);
  assert(door.calibrate(now));
  feed(far, near, 1);  // A moving reading must not enter the empty background.
  feed(far, far, Sr05Counter::kCalibrationSamples + 3);
  assert(door.baseline[0] == far && door.baseline[1] == far && door.initialize(0, now));

  feed(29, 121, 3);  // Both readings are outside the counting range.
  feed(121, 29, 3);
  assert(door.gateClear && !door.pending && door.room == 0);

  feed(30, far, 2);
  assert(door.occupied == Sr05Counter::A);
  feed(30, 120, 2);
  assert(door.occupied == Sr05Counter::Both);
  feed(far, 120, 2);
  assert(door.occupied == Sr05Counter::B && door.pending && door.room == 0);
  feed(far, far, 3);
  assert(door.roomValid && door.room == 1 && door.entered == 1 && door.exited == 0);

  feed(far, near, 2);
  feed(far, far, 6);  // The two beams need not overlap.
  feed(near, far, 2);
  feed(far, far, 3);
  assert(door.roomValid && door.room == 0 && door.entered == 1 && door.exited == 1);

  feed(near, far, 2);
  feed(far, far, 160);  // A only: withdraw and wait beyond the follow window.
  assert(!door.pending && door.roomValid && door.room == 0);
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
  feed(25, far, 1);
  assert(door.occupied == Sr05Counter::A && door.pending);
  feed(0, far, 2);
  assert(door.roomValid && door.room == 1 && door.pending && !door.gateClear);
  feed(near, near, 2);
  feed(far, near, 2);
  feed(far, far, 3);
  assert(door.roomValid && door.room == 2 && door.entered == 1);

  feed(near, far, 2);
  feed(0, far, 4);
  assert(door.roomValid && door.room == 2 && door.pending && !door.gateClear);
  feed(far, far, 1);
  assert(!door.roomValid && door.room == 2 && !door.pending && door.issue == Sr05Counter::Issue::SignalGap);
}

static void testSr05DelayedPassage() {
  constexpr uint16_t far = 850, near = 90;
  for (bool handTest : {false, true}) {
    Sr05Counter door;
    assert(door.setHandTest(handTest));
    uint32_t now = 0;
    const auto feed = [&](uint16_t a, uint16_t b, unsigned pairs) {
      while (pairs--) { now += 100; door.sample(a, b, now); }
    };
    feed(far, far, 4);
    assert(door.initialize(0, now));

    feed(near, far, 2);
    feed(far, far, 100);  // Valid clear readings for 10 seconds after A.
    assert(door.gateClear && door.pending && door.room == 0);
    feed(far, near, 2);
    assert(door.pending && door.room == 0);
    feed(far, far, 3);
    assert(door.roomValid && door.room == 1 && door.entered == 1);

    feed(far, near, 102);  // The first zone can also remain occupied during the delay.
    feed(near, far, 2);
    feed(far, far, 3);
    assert(door.roomValid && door.room == 0 && door.exited == 1);

    feed(near, far, 2);
    feed(far, far, 150);
    assert(door.pending && door.roomValid && door.room == 0);
    feed(far, near, 2);
    feed(far, far, 160);
    assert(!door.pending && door.roomValid && door.room == 0 && door.entered == 1 && door.exited == 1);
  }
  std::cout << "PASS delayed A/B passages at 10 seconds, both modes and directions, and one-sided expiry\n";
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

static void testSr05BackgroundNoise() {
  Sr05Counter door;
  uint32_t now = 0;
  const auto sample = [&](uint16_t a, uint16_t b) {
    now += 70;
    door.sample(a, b, now);
  };
  sample(860, 1520); sample(860, 1520); sample(860, 1520);
  assert(door.calibrate(now));
  for (unsigned i = 0; i < 21; ++i) {
    const uint16_t echoes[] = {0, 42, 275, 1850};
    sample(860 + i % 5, i % 4 == 0 ? echoes[(i / 4) % 4] : 1520 + i % 7);
  }
  for (unsigned i = 0; i < 24; ++i) sample(862, 1520);
  assert(door.calibration < 0 && door.baseline[0] >= 860 && door.baseline[1] >= 1520);
  sample(862, 1520); sample(862, 1520); sample(862, 1520);
  assert(door.initialize(0, now));
  const auto activity = door.activity;
  sample(862, 120);
  assert(!door.gateClear && !door.pending && door.activity == activity);
  sample(862, 1520);
  assert(door.gateClear && door.room == 0 && door.activity == activity);
  sample(862, 0);
  assert(door.pairFresh(now) && !door.gateClear && door.roomValid);
  for (unsigned i = 0; i < 7; ++i) sample(862, 0);
  assert(!door.pairFresh(now) && !door.roomValid);
  sample(862, 1520);

  const auto oldA = door.baseline[0], oldB = door.baseline[1];
  sample(862, 1520); sample(862, 1520);
  assert(door.initialize(4, now));
  assert(door.calibrate(now));
  for (unsigned i = 0; i < 120; ++i) sample(860, i % 2 ? 870 : 1500);
  assert(door.calibrationFailed && door.baseline[0] == oldA && door.baseline[1] == oldB);
  assert(door.roomValid && door.room == 4);
}

static void testSr05CountWithoutBaseline() {
  Sr05Counter door;
  uint32_t now = 0;
  const auto sample = [&](uint16_t a, uint16_t b, unsigned pairs) {
    while (pairs--) { now += 70; door.sample(a, b, now); }
  };
  const auto clear = [&] { sample(870, 1500, 4); };
  const auto enter = [&] { sample(85, 1500, 2); sample(870, 85, 2); clear(); };
  clear();
  assert(!door.baseline[0] && !door.roomValid && door.initialize(4, now));
  enter();
  assert(door.room == 5 && door.entered == 1);
  assert(door.calibrate(now));
  enter();
  assert(door.room == 6 && door.entered == 2 && door.calibration >= 0);
  sample(870, 1500, Sr05Counter::kCalibrationSamples);
  assert(door.baseline[0] == 870 && door.roomValid && door.room == 6);
  sample(870, 85, 2); sample(85, 1500, 2); clear();
  assert(door.room == 5 && door.exited == 1);
  std::cout << "PASS A/B counts in both directions before and during optional baseline capture\n";
}

static void testHandTestDoorAndAuto() {
  Sr05Counter counter;
  OccupancyControl control;
  control.arm();
  RuntimeState ac;
  ac.powerKnown = ac.targetKnown = ac.desired.celsius = 1;
  ac.desired.power = 0;
  ac.desired.mode = Mode::Cool;
  ac.desired.degrees = 26;
  uint32_t now = 0;
  unsigned commands = 0;
  auto feed = [&](uint16_t a, uint16_t b, unsigned samples) {
    while (samples--) {
      now += 70;
      counter.sample(a, b, now);
      const DoorObservation door{counter.pairFresh(now), counter.roomValid,
          counter.gateClear && !counter.pending, counter.room, counter.revision,
          counter.activity, counter.entered, counter.exited, counter.handTest()};
      Command outgoing{Action::PowerOff};
      const RadarReading realRadar = (now / 70) % 2 ? RadarReading{3, 1, now} : RadarReading{0, 0, now};
      if (!control.evaluate(door, realRadar, ac, now, outgoing)) continue;
      assert(outgoing.action == Action::SetTemp || outgoing.action == Action::PowerOff);
      ac.desired.power = outgoing.action == Action::SetTemp;
      if (ac.desired.power) ac.desired.degrees = outgoing.value;
      ++commands;
      control.result(true, now);
    }
  };
  constexpr uint16_t farA = 840, farB = 1520, hand = 99;
  assert(counter.setHandTest(true));
  feed(farA, farB, 4);
  assert(counter.roomValid && counter.room == 0 && !counter.calibrate(now));
  feed(100, farB, 4);
  feed(farA, 100, 4);
  feed(110, 110, 4);
  assert(counter.room == 0 && !counter.pending && commands == 0);
  const auto sweep = [&](bool entering) {
    feed(entering ? hand : farA, entering ? farB : hand, 3);
    feed(entering ? farA : hand, entering ? hand : farB, 3);
    feed(farA, farB, 5);
  };
  sweep(true);
  assert(counter.room == 1 && commands == 0);
  feed(farA, farB, 32);
  assert(commands == 1 && ac.desired.power && ac.desired.degrees == 27);
  sweep(true);
  sweep(true);
  assert(counter.room == 3 && commands == 1);
  feed(farA, farB, 74);
  assert(commands == 2 && ac.desired.degrees == 26);
  sweep(false);
  assert(counter.room == 2);
  feed(farA, farB, 74);
  assert(commands == 3 && ac.desired.degrees == 27);
  sweep(false);
  sweep(false);
  feed(farA, farB, 74);
  assert(counter.room == 0 && commands == 4 && !ac.desired.power);
  control.stop(OccupancyControl::Reason::Manual);
  sweep(true);
  feed(farA, farB, 74);
  assert(commands == 4 && control.reason == OccupancyControl::Reason::Manual);
  control.arm();
  feed(farA, farB, 32);
  assert(commands == 5 && ac.desired.power && ac.desired.degrees == 27);
  counter.loadBaseline(farA, farB);
  assert(counter.setHandTest(false) && !counter.roomValid);
  assert(counter.baseline[0] == farA && counter.baseline[1] == farB);
  std::cout << "PASS hand-test AUTO starts and stops from A/B, plus manual override and explicit rearming\n";
}

static void testHandTestEchoDropout() {
  Sr05Counter door;
  uint32_t now = 0;
  const auto feed = [&](uint16_t a, uint16_t b, unsigned pairs) {
    while (pairs--) { now += 140; door.sample(a, b, now); }
  };
  constexpr uint16_t clear = 100, near = 99;
  assert(door.setHandTest(true));
  feed(clear, clear, 2);
  assert(door.roomValid && door.room == 0);
  feed(near, clear, 2);
  feed(0, clear, 2);
  assert(door.pending && door.roomValid && !door.gateClear && door.room == 0);
  feed(clear, near, 2);
  feed(clear, clear, 2);
  assert(door.roomValid && door.room == 1 && door.entered == 1);

  feed(clear, near, 2);
  feed(clear, 0, 4);
  assert(!door.pending && !door.gateClear && door.roomValid && door.room == 1);
  assert(door.issue == Sr05Counter::Issue::SignalGap && door.exited == 0);
  assert(door.events[door.eventCount - 1].kind == Sr05Counter::EventKind::Discarded);
  feed(clear, clear, 2);
  feed(clear, near, 150);
  assert(door.roomValid && door.room == 1 && !door.gateClear);
  assert(door.issue == Sr05Counter::Issue::TimedOut);
  feed(clear, clear, 2);
  feed(clear, near, 2);
  feed(near, clear, 2);
  feed(clear, clear, 2);
  assert(door.roomValid && door.room == 0 && door.exited == 1);
  assert(door.issue == Sr05Counter::Issue::None);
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
                                   s.room, s.revision, s.activity, s.entered, s.exited};
    Command command{Action::PowerOff};
    const RadarReading radar = s.room > 0 ? RadarReading{1, 1, 2} : RadarReading{0, 0, 1};
    if (!control.evaluate(observed, radar, ac, now, command)) return;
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
  walk(false);
  control.arm();
  emptyFrames(3);
  walk(true);
  emptyFrames(35);
  assert(sent.empty());
  emptyFrames(8);
  assert(sent.size() == 1 && sent.back().action == Action::SetTemp && sent.back().value == 27);
  walk(true);
  walk(true);
  emptyFrames(10);
  assert(door.state().room == 3 && sent.size() == 1);  // Cooldown before switching to 26 C.
  emptyFrames(50);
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

static void testRadarVacancy() {
  using Reason = OccupancyControl::Reason;
  DoorObservation door{true, true, true, 0};
  RuntimeState ac;
  ac.powerKnown = ac.desired.power = 1;
  OccupancyControl control;
  Command command{Action::PowerOff};
  const auto check = [&](const RadarReading &radar, uint32_t now) {
    return control.evaluate(door, radar, ac, now, command);
  };
  control.arm();
  assert(!check({}, 0) && control.reason == Reason::WaitingRadar);
  assert(!check({2, 1, 1}, 400000) && control.reason == Reason::RadarOccupied);
  assert(!check({0, -1, 2}, 406000) && control.reason == Reason::WaitingRadar);
  assert(!check({0, 0, 2}, 410000));
  assert(!check({1, -1, 3}, 709999) && control.reason == Reason::RadarOccupied);
  assert(!check({0, 0, 4}, 716000));
  assert(!check({0, 0, 6}, 1016000));  // Radar changed between evaluations.
  assert(!check({}, 1315999) && control.reason == Reason::WaitingRadar);
  assert(!check({0, 0, 8}, 1322000));
  assert(!check({0, 0, 8}, 1621999));
  assert(check({0, 0, 8}, 1622000) && command.action == Action::PowerOff);

  control.arm();
  control.policy.emptyOff = false;
  assert(!check({}, 1700000) && control.reason == Reason::EmptyHold);
  door.count = 1;
  assert(!check({}, 1800000));
  assert(check({}, 1830000) && command.action == Action::SetTemp && command.value == 27);
  std::cout << "PASS AUTO requires confirmed continuous radar vacancy for power off\n";
}

static void testRadarOnlyAtZero() {
  using Reason = OccupancyControl::Reason;
  OccupancyControl control;
  control.arm();
  DoorObservation door{true, false, true, -1};
  RuntimeState ac;
  Command command{Action::PowerOff};
  assert(!control.evaluate(door, {0, 0, 1}, ac, 41000, command) && control.reason == Reason::WaitingCount);
  assert(!control.evaluate(door, {2, 1, 2}, ac, 42000, command) && control.reason == Reason::WaitingCount);
  door.countValid = true;
  door.count = 0;
  assert(!control.evaluate(door, {0, 0, 2}, ac, 400000, command));  // Never send OFF for an unknown state at boot.
  assert(!control.evaluate(door, {2, 1, 3}, ac, 400200, command) && control.reason == Reason::RadarOccupied);
  door.count = 3;
  assert(!control.evaluate(door, {1, -1, 4}, ac, 401000, command, 31.5f));
  assert(control.reason == Reason::ConfirmingEntry && control.target == 25);
  assert(!control.evaluate(door, {}, ac, 408999, command, 31.5f));
  assert(control.evaluate(door, {0, 0, 5}, ac, 409000, command, 31.5f));
  assert(command.action == Action::SetTemp && command.value == 25);
  ac.powerKnown = ac.targetKnown = ac.desired.power = ac.desired.celsius = 1;
  ac.desired.mode = Mode::Cool;
  ac.desired.degrees = command.value;
  control.result(true, 409000);
  door.count = 6;
  assert(!control.evaluate(door, {2, 1, 6}, ac, 411000, command, 31.5f));
  assert(control.reason == Reason::Cooldown && control.waitingSeconds == 8 && control.target == 23);
  assert(!control.evaluate(door, {1, -1, 7}, ac, 418999, command, 31.5f));
  assert(control.evaluate(door, {}, ac, 419000, command, 31.5f));
  assert(command.action == Action::SetTemp && command.value == 23);
  std::cout << "PASS radar only checks a confirmed zero; three and six people still cool on schedule\n";
}

static void testAutoEchoNoise() {
  OccupancyControl control;
  control.policy.stableSeconds = 30;
  control.arm();
  DoorObservation door{true, true, true, 1};
  RadarReading radar;
  RuntimeState ac;
  ac.powerKnown = ac.targetKnown = ac.desired.power = ac.desired.celsius = 1;
  ac.desired.mode = Mode::Cool;
  ac.desired.degrees = 26;
  Command command{Action::PowerOff};
  assert(!control.evaluate(door, radar, ac, 1000, command));
  door.clear = false;
  assert(!control.evaluate(door, radar, ac, 30990, command));
  door.clear = true;
  assert(control.evaluate(door, radar, ac, 31000, command) && command.action == Action::SetTemp && command.value == 27);
  control.arm();
  assert(!control.evaluate(door, radar, ac, 32000, command));
  door.clear = false;
  ++door.activity;
  assert(!control.evaluate(door, radar, ac, 61990, command));
  door.clear = true;
  assert(!control.evaluate(door, radar, ac, 62000, command));
  assert(control.evaluate(door, radar, ac, 92000, command) && command.value == 27);
}

static void testAdaptiveCooling() {
  OccupancyControl control;
  assert(control.coolingTarget(2, 29.0f) == 27);
  assert(control.coolingTarget(2, 32.0f) == 26);
  assert(control.coolingTarget(5, NAN) == 25);
  assert(control.coolingTarget(6, NAN) == 24 && control.coolingTarget(8, NAN) == 24);
  assert(control.coolingTarget(9, 34.0f) == 23);
  assert(control.coolingTarget(8, 32.0f, 25) == 25);

  DoorObservation door{true, true, true, 8};
  const RadarReading occupied{1, 1, 1};
  RuntimeState ac;
  ac.powerKnown = ac.targetKnown = ac.desired.power = ac.desired.celsius = 1;
  ac.desired.mode = Mode::Cool;
  ac.desired.degrees = 27;
  Command command{Action::PowerOff};
  control.arm();
  assert(!control.evaluate(door, occupied, ac, 1000, command, 32.0f) && control.target == 23);
  assert(!control.evaluate(door, occupied, ac, 5999, command, 26.0f) && control.target == 23);
  assert(control.evaluate(door, occupied, ac, 6000, command, 26.0f) && command.value == 23);
  control.result(true, 6000);
  ac.desired.degrees = 23;
  assert(!control.evaluate(door, occupied, ac, 7000, command, 25.4f) && control.target == 24);
  assert(control.reason == OccupancyControl::Reason::Cooldown && control.waitingSeconds == 9);
  assert(!control.evaluate(door, occupied, ac, 15999, command, 26.0f));
  assert(control.reason == OccupancyControl::Reason::Cooldown && control.target == 24);
  assert(control.evaluate(door, occupied, ac, 16000, command, 26.0f) && command.value == 24);
  ac.desired.degrees = 24;
  ++door.revision;
  assert(!control.evaluate(door, occupied, ac, 17000, command, 26.0f));
  assert(control.reason == OccupancyControl::Reason::AlreadyRequested && control.waitingSeconds == 0);

  OccupancyControl startup;
  startup.arm();
  door.count = 0;
  ac.desired.power = false;
  assert(!startup.evaluate(door, {0, 0, 0}, ac, 1000, command, 27.0f));
  door.count = 2;
  ++door.entered;
  assert(!startup.evaluate(door, occupied, ac, 2000, command, 27.4f));
  assert(startup.reason == OccupancyControl::Reason::RoomComfortable);
  assert(!startup.evaluate(door, occupied, ac, 3000, command, 31.0f));
  assert(startup.evaluate(door, occupied, ac, 11000, command, 31.0f) && command.value == 26);
  std::cout << "PASS adaptive cooling, crowded-room bands, profile limits, hysteresis, and warm-room start\n";
}

static void testManualAutoHandoff() {
  using Reason = OccupancyControl::Reason;
  OccupancyControl control;
  DoorObservation door{true, true, true, 1};
  RuntimeState ac;
  ac.powerKnown = 1;
  ac.desired.power = 0;
  Command command{Action::PowerOff};
  const auto evaluate = [&](uint32_t now) { return control.evaluate(door, {}, ac, now, command, 32.3f); };

  control.noteManualIr(1000);  // User turned the machine off before confirming one person.
  control.arm();
  assert(!evaluate(1000) && control.reason == Reason::HandoffCooldown && control.waitingSeconds == 10);
  assert(!evaluate(10999));
  assert(evaluate(11000) && command.action == Action::SetTemp && command.value == 26);

  control.result(true, 40000, true);  // Last transmission during the A/B hand test.
  control.arm();
  assert(!evaluate(40000) && control.reason == Reason::HandoffCooldown);
  assert(evaluate(50000) && command.value == 26);

  control.result(true, 100000);  // An OFF requested by room AUTO retains its configured interval.
  control.arm();
  assert(!evaluate(100000) && control.reason == Reason::Cooldown && control.waitingSeconds == 180);
  assert(!evaluate(279999));
  assert(evaluate(280000) && command.value == 26);
  std::cout << "PASS manual and bench AUTO handoff uses the short wait; room AUTO keeps its power interval\n";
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

static void testCaptureReposition() {
  Profile profile;
  LearningWizard wizard(profile);
  assert(wizard.begin(0, "auto", "Retry temperature", 0, 26));
  assert(!wizard.pauseForReposition() && wizard.ready(0));
  assert(wizard.pauseForReposition() && wizard.feed(input(26), 100).reason == Reject::NotReady);
  assert(wizard.ready(500) && wizard.step() == Step::On);
  assert(wizard.feed(input(26), 1000).code == LearnCode::Accepted);
  Capture fragment = input(27);
  fragment.sample.rawCount = 15;
  assert(wizard.feed(fragment, 2000).reason == Reject::BadEnvelope);
  assert(wizard.pauseForReposition() && wizard.repositioning() && wizard.paused());
  assert(!wizard.pauseForReposition() && !wizard.tick(95000));
  assert(wizard.feed(input(26), 95000).reason == Reject::NotReady);
  assert(wizard.feed(input(27), 96000).reason == Reject::NotReady);
  assert(profile.meta.sampleCount == 1 && wizard.step() == Step::Up1);
  assert(wizard.ready(97000) && !wizard.paused());
  assert(wizard.feed(input(27), 98000).code == LearnCode::Accepted && wizard.step() == Step::Up2);
  assert(wizard.feed(input(28), 99000).code == LearnCode::Accepted && wizard.step() == Step::Down1);
  assert(wizard.tick(190000) && wizard.paused() && !wizard.repositioning());
  assert(wizard.pauseForReposition() && wizard.repositioning());
  assert(wizard.feed(input(28), 191000).reason == Reject::NotReady);
  assert(wizard.ready(192000));
  assert(wizard.feed(input(27), 193000).code == LearnCode::Accepted && wizard.step() == Step::Down2);
  assert(profile.meta.sampleCount == 4);
  assert(wizard.feed(input(26), 194000).code == LearnCode::FanDecision);
  assert(!wizard.pauseForReposition() && wizard.chooseFans(true, 195000));
  uint32_t now = 196000;
  for(Fan fan : {Fan::Low, Fan::Medium, Fan::High, Fan::Auto}) {
    const Step step = wizard.step();
    const auto sample = input(26, true, fan);
    assert(wizard.pauseForReposition() && wizard.feed(sample, now).reason == Reject::NotReady);
    assert(wizard.ready(now) && wizard.step() == step);
    assert(wizard.feed(sample, now + 1000).code == LearnCode::Accepted);
    now += 2000;
  }
  assert(wizard.step() == Step::Off && wizard.pauseForReposition());
  assert(wizard.feed(input(26, false), now).reason == Reject::NotReady);
  assert(wizard.ready(now) && wizard.feed(input(26, false), now + 1000).code == LearnCode::Completed);
  assert(!wizard.pauseForReposition());
  std::cout << "PASS repositioning ignores IR while preserving power, temperature and fan steps\n";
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
  testSr05DelayedPassage();
  testSr05BackgroundNoise();
  testSr05CountWithoutBaseline();
  testHandTestDoorAndAuto();
  testHandTestEchoDropout();
  testDoorway();
  testAutonomousAc();
  testRadarVacancy();
  testRadarOnlyAtZero();
  testAutoEchoNoise();
  testAdaptiveCooling();
  testManualAutoHandoff();
  testCaptureReposition();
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
