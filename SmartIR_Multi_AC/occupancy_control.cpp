#include "occupancy_control.h"

namespace smartir {

bool OccupancyPolicy::valid() const {
  const auto temperature = [](uint16_t value) { return value >= kAppMin && value <= kAppMax; };
  return smallMax >= 1 && smallMax < mediumMax && mediumMax <= 199 &&
         temperature(smallTemp) && temperature(mediumTemp) && temperature(largeTemp) &&
         stableSeconds >= 15 && stableSeconds <= 300 && cooldownSeconds >= 120 &&
         cooldownSeconds <= 1800 && emptySeconds >= 180 && emptySeconds <= 3600 && emptyOff <= 1;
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

bool OccupancyControl::evaluate(const DoorObservation &door, const RuntimeState &ac, uint32_t now, Command &out) {
  if (!enabled) return false;
  if (!door.ready) { wait(Reason::WaitingSensor); return false; }
  if (!door.countValid || door.count < 0 || door.count > 200) { wait(Reason::WaitingCount); return false; }
  if (!door.clear) { wait(Reason::WaitingDoor); return false; }

  if (!stable_ || count != door.count || revision_ != door.revision || activity_ != door.activity) {
    stable_ = true;
    since_ = now;
    revision_ = door.revision;
    activity_ = door.activity;
  }
  count = door.count;
  target = !count ? -1 : count <= policy.smallMax ? policy.smallTemp :
           count <= policy.mediumMax ? policy.mediumTemp : policy.largeTemp;
  waitingSeconds = 0;
  if (!count && !policy.emptyOff) { reason = Reason::EmptyHold; return false; }
  const uint32_t delayMs = 1000u * (count ? policy.stableSeconds : policy.emptySeconds);
  const uint32_t elapsed = now - since_;
  if (elapsed < delayMs) {
    waitingSeconds = (delayMs - elapsed + 999u) / 1000u;
    reason = Reason::Stabilizing;
    return false;
  }
  if (ac.powerKnown && (!count ? !ac.desired.power : ac.desired.power && ac.targetKnown &&
                         ac.desired.mode == Mode::Cool && ac.desired.celsius && near(ac.desired.degrees, target))) {
    reason = Reason::AlreadyRequested;
    return false;
  }
  const uint32_t cooldownMs = 1000u * policy.cooldownSeconds;
  if (haveIr_ && now - lastIr_ < cooldownMs) {
    waitingSeconds = (cooldownMs - (now - lastIr_) + 999u) / 1000u;
    reason = Reason::Cooldown;
    return false;
  }
  out = !count ? Command{Action::PowerOff} : Command{Action::SetTemp, target};
  return true;
}

void OccupancyControl::result(bool sent, uint32_t now) {
  if (sent) { noteIr(now); reason = Reason::Sent; }
  else stop(Reason::Failed);
}

const char *OccupancyControl::reasonText() const {
  switch (reason) {
    case Reason::WaitingSensor: return "Chờ số đo hợp lệ từ cả A và B. Giữ nguyên điều hòa.";
    case Reason::WaitingCount: return "Chưa xác nhận được số người trong phòng. Kiểm tra Đếm người và xác nhận lại số ban đầu.";
    case Reason::WaitingDoor: return "Chờ lượt qua cửa kết thúc và vùng cửa trống.";
    case Reason::Stabilizing: return "Chờ số người trong phòng ổn định.";
    case Reason::EmptyHold: return "Phòng trống; quy tắc đang giữ nguyên điều hòa.";
    case Reason::Cooldown: return "Đang chờ đủ thời gian giữa hai lệnh IR.";
    case Reason::AlreadyRequested: return "Trạng thái yêu cầu đã đúng; không phát lại IR.";
    case Reason::Sent: return "ESP32 đã phát IR, chưa có xác nhận từ điều hòa.";
    case Reason::Manual: return "Đã dừng tự động vì vừa điều khiển hoặc đồng bộ thủ công.";
    case Reason::ProfileChanged: return "Đã dừng tự động vì hồ sơ điều hòa hoặc phiên thiết lập thay đổi.";
    case Reason::Failed: return "Đã dừng tự động vì chưa phát được lệnh IR. Kiểm tra hồ sơ rồi bật lại.";
    default: return "Đang tắt tự động trên ESP32.";
  }
}

}  // namespace smartir
