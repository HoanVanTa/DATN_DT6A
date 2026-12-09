#include "sr05_counter.h"

namespace smartir {
namespace {
constexpr uint16_t kDetectMm = 250, kReleaseMm = 150, kMaxDistanceMm = 4000;
constexpr uint16_t kMinDistanceMm = 20, kMaxBaselineSpreadMm = 80;
constexpr uint32_t kClearMs = 200, kFollowMs = 1500, kPassageMs = 5000, kCalibrationMs = 5000;
constexpr unsigned kMaxPeople = 200;

bool validDistance(uint16_t mm) { return mm >= kMinDistanceMm && mm <= kMaxDistanceMm; }
bool validBaseline(uint16_t mm) { return mm >= 2 * kDetectMm && mm <= kMaxDistanceMm; }
}  // namespace

void Sr05Counter::loadBaseline(uint16_t a, uint16_t b) {
  if (validBaseline(a) && validBaseline(b)) { baseline[0] = a; baseline[1] = b; }
}

bool Sr05Counter::calibrate(uint32_t now) {
  if (!fresh(now) || validZones != 2 || calibration >= 0) return false;
  resetPassage();
  baseline[0] = baseline[1] = 0;
  calibration = 0;
  calibrationStarted_ = now;
  calibrationFailed = false;
  roomValid = false;
  room = -1;
  issue = Issue::None;
  ++revision;
  return true;
}

bool Sr05Counter::initialize(unsigned count, uint32_t now) {
  if (count > kMaxPeople || !fresh(now) || validZones != 2 || !baseline[0] || !gateClear || pending)
    return false;
  room = static_cast<int>(count);
  roomValid = true;
  issue = Issue::None;
  entered = exited = eventCount = 0;
  ++revision;
  event(EventKind::Initialize, now);
  return true;
}

void Sr05Counter::sample(uint16_t a, uint16_t b, uint32_t now) {
  expire(now);
  if (!seen_) lastValid_ = now;
  seen_ = true;
  lastSample_ = now;
  validZones = validDistance(a) + validDistance(b);
  if (roomValid && now - lastValid_ > kGapMs) {
    invalidate(Issue::SignalGap, now);
    resetPassage();
  }
  if (validZones != 2) {
    if (calibration >= 0) calibration = 0;
    if (pending || near_[0] || near_[1]) invalidate(Issue::SignalGap, now);
    resetPassage();
    return;
  }
  lastValid_ = now;
  const uint16_t distance[2] = {a, b};
  if (calibration >= 0) {
    for (unsigned i = 0; i < 2; ++i) {
      if (!calibration || distance[i] < minima_[i]) minima_[i] = distance[i];
      if (!calibration || distance[i] > maxima_[i]) maxima_[i] = distance[i];
    }
    if (!validBaseline(a) || !validBaseline(b) || maxima_[0] - minima_[0] > kMaxBaselineSpreadMm ||
        maxima_[1] - minima_[1] > kMaxBaselineSpreadMm) {
      calibration = 0;
    } else if (++calibration == kCalibrationSamples) {
      for (unsigned i = 0; i < 2; ++i) baseline[i] = (minima_[i] + maxima_[i]) / 2;
      calibration = -1;
    }
    return;
  }
  if (!baseline[0]) return;

  unsigned mask = 0;
  bool anyNear = false;
  for (unsigned i = 0; i < 2; ++i) {
    const unsigned bit = 1u << i;
    const bool wasOccupied = (occupied & bit) != 0;
    const int drop = baseline[i] - distance[i];
    if (drop >= (wasOccupied ? kReleaseMm : kDetectMm)) {
      anyNear = true;
      if (near_[i] < 2) ++near_[i];
      if (near_[i] == 2) mask |= bit;
    } else {
      near_[i] = 0;
    }
  }
  occupied = static_cast<Zone>(mask);
  if (anyNear) {
    if (clearTiming_) ++activity;
    clearTiming_ = false;
  } else if (!clearTiming_) {
    clearTiming_ = true;
    clearSince_ = now;
  }
  gateClear = clearTiming_ && now - clearSince_ >= kClearMs;
  if (!armed_) {
    if (gateClear) armed_ = true;
    return;
  }
  if (!pending) {
    if (occupied != Clear) {
      first_ = last_ = occupied;
      sawBothSides_ = occupied == Both;
      started_ = now;
      pending = true;
      ++passageId_;
    }
    return;
  }
  if (occupied == Both) {
    sawBothSides_ = true;
    last_ = Both;
  } else if (occupied != Clear) {
    sawBothSides_ |= occupied != first_;
    last_ = occupied;
  }

  if (gateClear && (sawBothSides_ || now - clearSince_ >= kFollowMs)) {
    pending = false;
    if (first_ == Both || last_ == Both) {
      invalidate(Issue::Ambiguous, now);
    } else if (first_ != last_ && roomValid) {
      const bool entering = first_ == A;
      if (!entering) ++exited;
      else ++entered;
      if (!entering && room == 0) invalidate(Issue::ExitAtZero, now);
      else if (entering && room == kMaxPeople) invalidate(Issue::CountLimit, now);
      else {
        room += entering ? 1 : -1;
        ++revision;
        event(entering ? EventKind::Enter : EventKind::Exit, now);
      }
    }
  } else if (now - started_ >= kPassageMs) {
    invalidate(Issue::TimedOut, now);
    resetPassage();
  }
}

void Sr05Counter::expire(uint32_t now) {
  if (calibration >= 0 && now - calibrationStarted_ >= kCalibrationMs) {
    calibration = -1;
    calibrationFailed = true;
  }
  if (seen_ && !fresh(now)) interrupt(now);
}

void Sr05Counter::interrupt(uint32_t now) {
  invalidate(Issue::SignalGap, now);
  if (calibration >= 0) { calibration = -1; calibrationFailed = true; }
  seen_ = false;
  validZones = 0;
  resetPassage();
}

void Sr05Counter::resetPassage() {
  armed_ = clearTiming_ = gateClear = pending = false;
  near_[0] = near_[1] = 0;
  occupied = Clear;
}

void Sr05Counter::invalidate(Issue why, uint32_t now) {
  if (!roomValid) return;
  issue = why;
  roomValid = false;
  ++revision;
  event(EventKind::Uncertain, now, why);
}

void Sr05Counter::event(EventKind kind, uint32_t now, Issue why) {
  if (eventCount == kEvents) {
    for (unsigned i = 1; i < kEvents; ++i) events[i - 1] = events[i];
    --eventCount;
  }
  events[eventCount++] = {kind, why, ++eventId_, now, passageId_, roomValid ? room : -1};
}

}  // namespace smartir
