#include "command_planner.h"
#include "occupancy_control.h"
#include "sr05_counter.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace smartir;

namespace {
constexpr uint16_t kFar = 850, kNear = 90;
const char *jsonBool(bool value) { return value ? "true" : "false"; }

class Scenario {
 public:
  explicit Scenario(unsigned smallMax) {
    control.policy.smallMax = smallMax;
    assert(control.policy.valid());
    strcpy(profile.meta.name, "Test");
    strcpy(profile.meta.catalogId, "test");
    profile.meta.stage = Stage::Matched;
    ac.powerKnown = ac.targetKnown = 1;
    ac.desired.degrees = 28;
    feed(kFar, kFar, 3);
    assert(door.calibrate(now));
    idle(Sr05Counter::kCalibrationSamples + 3);
  }

  void initialize() {
    assert(door.initialize(0, now));
    control.arm();
    idle(1);
  }

  void feed(uint16_t a, uint16_t b, unsigned samples) {
    while (samples--) {
      now += 100;
      lastA = a;
      lastB = b;
      door.sample(a, b, now);
      const DoorObservation observed{door.pairFresh(now), door.roomValid,
          door.gateClear && !door.pending, door.room, door.revision, door.activity,
          door.entered, door.exited};
      const int present = door.room > 0 ? 1 : 0;
      const RadarReading radar{present, present, 1};
      Command command{Action::PowerOff};
      if (!control.evaluate(observed, radar, ac, now, command)) continue;
      CommandPlan plan;
      assert(planCommand(profile, ac, command, &plan) == PlanError::None);
      ac.desired = plan.desired;
      ++transmissions;
      txAt = now;
      control.result(true, now);
    }
  }

  void idle(unsigned frames) { feed(kFar, kFar, frames); }
  void walk(bool entering) {
    feed(entering ? kNear : kFar, entering ? kFar : kNear, 2);
    feed(kNear, kNear, 2);
    feed(entering ? kFar : kNear, entering ? kNear : kFar, 2);
    idle(3);
  }

  void report(const char *name) const {
    printf("{\"stage\":\"%s\",\"t_ms\":%u,\"a_mm\":%u,\"b_mm\":%u,"
           "\"room\":%d,\"room_valid\":%s,\"room_issue\":%s,\"gate_clear\":%s,\"entered\":%u,\"exited\":%u,"
           "\"revision\":%u,\"tx\":%u,\"tx_at\":%u,\"power\":%s,\"temperature\":%.1f,"
           "\"auto_count\":%d,\"target\":%d,\"wait_seconds\":%u,\"reason\":\"%s\"}\n",
           name, now, lastA, lastB, door.room, jsonBool(door.roomValid),
           door.issue == Sr05Counter::Issue::SignalGap ? "\"signal_gap\"" : "null", jsonBool(door.gateClear),
           door.entered, door.exited, door.revision, transmissions, txAt, jsonBool(ac.desired.power),
           ac.desired.degrees, control.count, control.target, control.waitingSeconds, control.reasonText());
  }

  Sr05Counter door;
  OccupancyControl control;
  RuntimeState ac;
  unsigned transmissions = 0;

 private:
  Profile profile;
  uint32_t now = 0, txAt = 0;
  uint16_t lastA = 0, lastB = 0;
};
}

int main() {
  Scenario raisesTemperature(2);
  raisesTemperature.initialize();
  raisesTemperature.ac.desired.power = 1;
  raisesTemperature.ac.desired.mode = Mode::Cool;
  raisesTemperature.ac.desired.celsius = 1;
  raisesTemperature.ac.desired.degrees = 26;
  raisesTemperature.walk(true);
  assert(raisesTemperature.door.room == 1 && raisesTemperature.transmissions == 0);
  for (unsigned seconds = 0; seconds < 31; ++seconds) {
    raisesTemperature.feed(kFar, 0, 1);  // One echo miss while the gate is otherwise clear.
    raisesTemperature.idle(9);
  }
  assert(raisesTemperature.transmissions == 1 && raisesTemperature.ac.desired.degrees == 27);
  raisesTemperature.report("raises_from_26_to_27");

  Scenario defaults(2);
  defaults.initialize();
  defaults.walk(true);
  defaults.idle(310);
  defaults.walk(true);
  defaults.idle(2000);
  assert(defaults.door.room == 2 && defaults.transmissions == 1 && defaults.ac.desired.degrees == 27);
  defaults.report("default_second");

  Scenario scenario(1);
  scenario.report("ready");
  scenario.initialize();
  scenario.idle(400);
  assert(scenario.door.room == 0 && !scenario.ac.desired.power && scenario.transmissions == 0);
  scenario.report("empty");
  scenario.walk(true);
  assert(scenario.door.room == 1 && scenario.transmissions == 0);
  scenario.report("first_wait");
  scenario.idle(80);
  assert(scenario.transmissions == 1 && scenario.ac.desired.power && scenario.ac.desired.degrees == 27);
  scenario.report("first_auto");
  scenario.walk(true);
  scenario.idle(5);
  assert(scenario.door.room == 2 && scenario.transmissions == 1 &&
         scenario.control.reason == OccupancyControl::Reason::Cooldown);
  scenario.report("second_wait");
  scenario.idle(100);
  assert(scenario.transmissions == 2 && scenario.ac.desired.power && scenario.ac.desired.degrees == 26);
  scenario.report("second_auto");
  scenario.walk(false);
  scenario.walk(false);
  scenario.idle(100);
  assert(scenario.door.room == 0 && scenario.door.exited == 2 && scenario.transmissions == 2);
  scenario.report("empty_wait");
  scenario.idle(3000);
  assert(scenario.transmissions == 3 && !scenario.ac.desired.power);
  scenario.report("empty_off");
  scenario.feed(kNear, kFar, 2);
  scenario.feed(0, kFar, 1);
  assert(scenario.door.roomValid && scenario.door.pending && scenario.transmissions == 3);
  scenario.report("echo_brief");
  scenario.feed(0, kFar, 4);
  assert(!scenario.door.roomValid && scenario.transmissions == 3);
  scenario.report("echo_loss");
}
