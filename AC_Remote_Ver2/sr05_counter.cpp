#include "sr05_counter.h"
#include <algorithm>
#include <cstdlib>

namespace smartir {
namespace {
constexpr uint16_t kMinDistanceMm = 20, kMaxDistanceMm = 4000;
constexpr uint16_t kMinBaselineMm = 500, kBaselineToleranceMm = 40;
constexpr unsigned kBackgroundInliers = 15;
constexpr uint32_t kClearMs = 140, kPassageMs = 20000, kCalibrationMs = 8000;
constexpr unsigned kMaxPeople = 200;

bool validDistance(uint16_t mm) { return mm >= kMinDistanceMm && mm <= kMaxDistanceMm; }
bool validBaseline(uint16_t mm) { return mm >= kMinBaselineMm && mm <= kMaxDistanceMm; }
}  // namespace

void Sr05Counter::loadBaseline(uint16_t a, uint16_t b) {
  if (validBaseline(a) && validBaseline(b)) { baseline[0] = a; baseline[1] = b; }
}

bool Sr05Counter::setHandTest(bool enabled) {
  if (calibration >= 0) return false;
  if (handTest_ == enabled) return true;
  handTest_ = enabled;
  startHandCount_ = enabled;
  roomValid = false;
  room = -1;
  entered = exited = eventCount = 0;
  issue = Issue::None;
  resetPassage();
  ++revision;
  return true;
}

bool Sr05Counter::calibrate(uint32_t now) {
  if (handTest_ || !fresh(now) || validZones != 2 || !gateClear || pending || calibration >= 0)
    return false;
  calibration = 0;
  nextBackground_ = 0;
  calibrationStarted_ = now;
  calibrationFailed = false;
  return true;
}

bool Sr05Counter::initialize(unsigned count, uint32_t now) {
  if (count > kMaxPeople || !fresh(now) || validZones != 2 || !gateClear || pending)
    return false;
  room = static_cast<int>(count);
  startHandCount_ = false;
  roomValid = true;
  armed_ = true;
  issue = Issue::None;
  entered = exited = eventCount = 0;
  ++revision;
  event(EventKind::Initialize, now);
  return true;
}

void Sr05Counter::sampleBackground(uint16_t a, uint16_t b) {
  backgroundSamples_[0][nextBackground_] = a;
  backgroundSamples_[1][nextBackground_] = b;
  nextBackground_ = (nextBackground_ + 1) % kCalibrationSamples;
  if (calibration < static_cast<int>(kCalibrationSamples)) ++calibration;
  if (calibration < static_cast<int>(kCalibrationSamples)) return;

  uint16_t sorted[2][kCalibrationSamples];
  std::copy_n(backgroundSamples_[0], kCalibrationSamples, sorted[0]);
  std::copy_n(backgroundSamples_[1], kCalibrationSamples, sorted[1]);
  std::sort(sorted[0], sorted[0] + kCalibrationSamples);
  std::sort(sorted[1], sorted[1] + kCalibrationSamples);
  const uint16_t centerA = sorted[0][kCalibrationSamples / 2];
  const uint16_t centerB = sorted[1][kCalibrationSamples / 2];
  if (!validBaseline(centerA) || !validBaseline(centerB)) return;
  unsigned inliers = 0;
  for (unsigned i = 0; i < kCalibrationSamples; ++i) {
    const uint16_t left = backgroundSamples_[0][i], right = backgroundSamples_[1][i];
    if (validBaseline(left) && validBaseline(right) &&
        std::abs(static_cast<int>(left) - centerA) <= kBaselineToleranceMm &&
        std::abs(static_cast<int>(right) - centerB) <= kBaselineToleranceMm) ++inliers;
  }
  if (inliers >= kBackgroundInliers) {
    baseline[0] = centerA;
    baseline[1] = centerB;
    calibration = -1;
  }
}

void Sr05Counter::sample(uint16_t a, uint16_t b, uint32_t now) {
  expire(now);
  if (!seen_) lastValid_ = now;
  seen_ = true;
  lastSample_ = now;
  validZones = validDistance(a) + validDistance(b);
  if (now - lastValid_ > kGapMs) {
    rejectPassage(Issue::SignalGap, now);
    resetPassage();
  }
  if (validZones != 2) {
    // Wait for a valid pair before settling a passage or confirming a clear gate.
    gateClear = clearTiming_ = false;
    near_[0] = (occupied & A) ? 2 : 0;
    near_[1] = (occupied & B) ? 2 : 0;
    return;
  }
  lastValid_ = now;
  const uint16_t distance[2] = {a, b};

  unsigned mask = 0;
  bool anyNear = false;
  for (unsigned i = 0; i < 2; ++i) {
    const unsigned bit = 1u << i;
    const uint16_t mm = distance[i];
    // A valid closer echo can hold a confirmed zone until the object moves away.
    const bool wasOccupied = (occupied & bit) != 0;
    const bool detected = handTest_ ? mm < kHandTestLimitMm
                                    : mm <= kDoorwayMaxMm && (mm >= kDoorwayMinMm || wasOccupied);
    if (detected) {
      anyNear = true;
      if (near_[i] < 2) ++near_[i];
      if (near_[i] == 2) mask |= bit;
    } else {
      near_[i] = 0;
    }
  }
  // Close an unmatched side before a newly occupied zone can start the next passage.
  if (pending && !sawBothSides_ && clearTiming_ && now - clearSince_ >= kFollowMs) pending = false;
  occupied = static_cast<Zone>(mask);
  if (occupied != Clear) {
    if (clearTiming_) ++activity;
    clearTiming_ = false;
  } else if (!anyNear && !clearTiming_) {
    clearTiming_ = true;
    clearSince_ = now;
  }
  gateClear = !anyNear && clearTiming_ && now - clearSince_ >= kClearMs;
  if (calibration >= 0 && gateClear && !pending && validBaseline(a) && validBaseline(b))
    sampleBackground(a, b);
  if (!armed_) {
    if (gateClear) {
      armed_ = true;
      if (startHandCount_) initialize(0, now);
    }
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

  if (gateClear && sawBothSides_) {
    pending = false;
    if (first_ == Both || last_ == Both) {
      rejectPassage(Issue::Ambiguous, now);
    } else if (first_ != last_ && roomValid) {
      const bool entering = first_ == A;
      const bool outsideRange = entering ? room == kMaxPeople : room == 0;
      if (!handTest_ || !outsideRange) {
        if (entering) ++entered;
        else ++exited;
      }
      if (outsideRange) rejectPassage(entering ? Issue::CountLimit : Issue::ExitAtZero, now);
      else {
        room += entering ? 1 : -1;
        issue = Issue::None;
        ++revision;
        event(entering ? EventKind::Enter : EventKind::Exit, now);
      }
    }
  } else if (now - started_ >= kPassageMs) {
    rejectPassage(Issue::TimedOut, now);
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
  rejectPassage(Issue::SignalGap, now);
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

void Sr05Counter::rejectPassage(Issue why, uint32_t now) {
  if (!roomValid) return;
  if (handTest_ && why == Issue::SignalGap && !pending && !near_[0] && !near_[1]) return;
  issue = why;
  // A bench test only counts completed gestures. Rejecting one preserves the test total.
  if (!handTest_) roomValid = false;
  ++revision;
  event(handTest_ ? EventKind::Discarded : EventKind::Uncertain, now, why);
}

void Sr05Counter::event(EventKind kind, uint32_t now, Issue why) {
  if (eventCount == kEvents) {
    for (unsigned i = 1; i < kEvents; ++i) events[i - 1] = events[i];
    --eventCount;
  }
  events[eventCount++] = {kind, why, ++eventId_, now, passageId_, roomValid ? room : -1};
}

}  // namespace smartir
