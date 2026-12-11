#include "occupancy_control.h"
#include <algorithm>

namespace smartir {
namespace {
constexpr uint32_t kHandTestStableMs = 2000;
constexpr uint32_t kHandTestCooldownMs = 5000;
constexpr uint32_t kStartConfirmMs = 8000;
constexpr int kAdaptiveFloor = 23;
constexpr float kHeatBoostOn = 3.0f, kHeatBoostOff = 1.5f;
}

bool OccupancyPolicy::valid() const {
  const auto temperature = [](uint16_t value) { return value >= kAppMin && value <= kAppMax; };
  return smallMax >= 1 && smallMax < mediumMax && mediumMax <= 199 &&
         temperature(smallTemp) && temperature(mediumTemp) && temperature(largeTemp) &&
         stableSeconds >= 5 && stableSeconds <= 300 && cooldownSeconds >= 120 &&
         cooldownSeconds <= 1800 && emptySeconds >= 180 && emptySeconds <= 3600 && emptyOff <= 1;
}

int OccupancyPolicy::baseTemperature(int people) const {
  return people <= smallMax ? smallTemp : people <= mediumMax ? mediumTemp : largeTemp;
}

int OccupancyControl::coolingTarget(int people, float roomC, int minimum) const {
  if (people <= 0) return -1;
  const int base = policy.baseTemperature(people);
  const int extraPeople = std::max(0, people - (policy.mediumMax + 1));
  const int crowdDrop = std::min(2, (extraPeople + 2) / 3);
  const int floor = std::max(minimum, std::min(kAdaptiveFloor, base));
  const int crowdTarget = std::max(floor, base - crowdDrop);
  const bool wasBoosted = enabled && count == people && target > 0 && target < crowdTarget;
  const bool needsBoost = std::isfinite(roomC) &&
      roomC >= crowdTarget + (wasBoosted ? kHeatBoostOff : kHeatBoostOn);
  return std::max(floor, crowdTarget - (needsBoost ? 1 : 0));
}

void OccupancyControl::wait(Reason why) {
  stable_ = false;
  count = target = -1;
  waitingSeconds = 0;
  reason = why;
}

void OccupancyControl::arm() {
  enabled = true;
  wait(Reason::WaitingSensor);
}

void OccupancyControl::stop(Reason why) {
  enabled = false;
  wait(why);
}

bool OccupancyControl::evaluate(const DoorObservation &door, const RadarReading &radar,
                                const RuntimeState &ac, uint32_t now, Command &out,
                                float roomC, int minimum) {
  if (!enabled) return false;
  if (!door.ready || !door.countValid || door.count < 0 || door.count > 200) {
    wait(!door.ready ? Reason::WaitingSensor : Reason::WaitingCount);
    return false;
  }
  if (!door.clear) {
    // A lone echo can temporarily block the gate. Restart stability only
    // after confirmed activity, a changed count, or lost sensor validity.
    reason = Reason::WaitingDoor;
    waitingSeconds = 0;
    return false;
  }
  const bool starting = door.count > 0 && (!ac.powerKnown || !ac.desired.power);
  const bool realZero = !door.handTest && door.count == 0;
  if (realZero && (radar.target > 0 || radar.presence > 0)) {
    wait(Reason::RadarOccupied);
    count = 0;
    return false;
  }
  const bool vacancy = realZero && policy.emptyOff;
  if (vacancy && (!ac.powerKnown || ac.desired.power) && (radar.target != 0 || radar.presence != 0)) {
    wait(Reason::WaitingRadar);
    count = 0;
    return false;
  }

  const int nextTarget = coolingTarget(door.count, roomC, minimum);
  if (starting && std::isfinite(roomC) && roomC <= nextTarget + kCoolingMarginC) {
    wait(Reason::RoomComfortable);
    count = door.count;
    target = nextTarget;
    return false;
  }
  if (!stable_ || count != door.count || target != nextTarget ||
      revision_ != door.revision || activity_ != door.activity ||
      (vacancy && radarRevision_ != radar.revision)) {
    stable_ = true;
    since_ = now;
    revision_ = door.revision;
    activity_ = door.activity;
    radarRevision_ = radar.revision;
  }
  count = door.count;
  target = nextTarget;
  waitingSeconds = 0;
  if (!count && !policy.emptyOff) { reason = Reason::EmptyHold; return false; }
  if (!count && !ac.powerKnown) { reason = Reason::EmptyHold; return false; }
  if (ac.powerKnown && (!count ? !ac.desired.power : ac.desired.power && ac.targetKnown &&
                         ac.desired.mode == Mode::Cool && ac.desired.celsius && near(ac.desired.degrees, target))) {
    reason = Reason::AlreadyRequested;
    return false;
  }
  const uint32_t delayMs = door.handTest ? kHandTestStableMs
      : starting ? kStartConfirmMs : 1000u * (count ? policy.stableSeconds : policy.emptySeconds);
  const uint32_t elapsed = now - since_;
  const uint32_t stabilityLeft = elapsed < delayMs ? delayMs - elapsed : 0;
  const bool changesPower = starting || count == 0;
  const bool resumingAfterManual = !door.handTest && starting && !lastIrWasRoomAuto_;
  const uint32_t cooldownSeconds = resumingAfterManual ? kManualToAutoCooldownSeconds
      : changesPower ? policy.cooldownSeconds : kTemperatureCooldownSeconds;
  const uint32_t cooldownMs = door.handTest ? kHandTestCooldownMs
      : 1000u * cooldownSeconds;
  const uint32_t sinceIr = now - lastIr_;
  const uint32_t cooldownLeft = haveIr_ && sinceIr < cooldownMs ? cooldownMs - sinceIr : 0;
  if (stabilityLeft || cooldownLeft) {
    waitingSeconds = (std::max(stabilityLeft, cooldownLeft) + 999u) / 1000u;
    reason = cooldownLeft > stabilityLeft ? (resumingAfterManual ? Reason::HandoffCooldown : Reason::Cooldown)
        : starting ? Reason::ConfirmingEntry : Reason::Stabilizing;
    return false;
  }
  out = !count ? Command{Action::PowerOff} : Command{Action::SetTemp, target};
  return true;
}

void OccupancyControl::result(bool sent, uint32_t now, bool handTest) {
  if (sent) {
    haveIr_ = true;
    lastIr_ = now;
    lastIrWasRoomAuto_ = !handTest;
    reason = Reason::Sent;
  }
  else stop(Reason::Failed);
}

const char *OccupancyControl::reasonText() const {
  switch (reason) {
    case Reason::WaitingSensor: return "Chờ số đo hợp lệ từ cả A và B. Giữ nguyên điều hòa.";
    case Reason::WaitingCount: return "Xác nhận số người trong phòng khi A/B trống.";
    case Reason::WaitingDoor: return "Chờ lượt qua cửa kết thúc và vùng cửa trống.";
    case Reason::WaitingRadar: return "A/B đếm 0. Chờ radar xác nhận phòng trống trước khi tắt máy.";
    case Reason::RadarOccupied: return "A/B báo 0 nhưng radar thấy người. AUTO giữ trạng thái điều hòa.";
    case Reason::RoomComfortable: return "Phòng đã đủ mát. AUTO chờ đến khi cần làm mát.";
    case Reason::ConfirmingEntry: return "Đang kiểm tra số người và mức làm mát trước khi bật máy.";
    case Reason::Stabilizing: return count == 0 ? "Đang chờ phòng trống ổn định trước khi tắt máy."
                                                : "Chờ số người và mức nhiệt đặt ổn định.";
    case Reason::EmptyHold: return "Phòng trống; quy tắc đang giữ nguyên điều hòa.";
    case Reason::Cooldown: return "Đang chờ đủ thời gian giữa hai lệnh IR.";
    case Reason::HandoffCooldown: return "Đang chờ khoảng nghỉ ngắn trước lần bật AUTO đầu tiên.";
    case Reason::AlreadyRequested: return count == 0 ? "Đang giữ yêu cầu tắt." : "Đang giữ mức nhiệt đã đặt.";
    case Reason::Sent: return "ESP32 đã phát IR, chưa có xác nhận từ điều hòa.";
    case Reason::Manual: return "Đã dừng tự động vì vừa điều khiển hoặc đồng bộ thủ công.";
    case Reason::ProfileChanged: return "Đã dừng tự động vì hồ sơ điều hòa hoặc phiên thiết lập thay đổi.";
    case Reason::Failed: return "Đã dừng tự động vì chưa phát được lệnh IR. Kiểm tra hồ sơ rồi bật lại.";
    default: return "Đang tắt tự động trên ESP32.";
  }
}

}  // namespace smartir
