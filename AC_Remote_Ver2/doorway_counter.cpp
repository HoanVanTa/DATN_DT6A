#include "doorway_counter.h"

#include <algorithm>
#include <cmath>

namespace smartir {
namespace {
constexpr int kMinDoorRange = 100, kMaxDoorRange = 1100;
constexpr unsigned kMinBackground = 40, kClearFrames = 3, kMinCluster = 3;

bool usable(int depth, unsigned status, unsigned targets) {
  return targets && (status == 5 || status == 9) && depth >= 20 && depth <= 4000;
}

int side(float point) { return point < 2.5f ? -1 : point > 4.5f ? 1 : 0; }
}  // namespace

void DoorwayCounter::PassageAxis::observe(float position) {
  const int current = side(position);
  if (!hits) {
    first = current;
    start = position;
  } else if (last && current == -last) {
    skipped = true;
  }
  middle |= current == 0;
  last = current;
  end = position;
  ++hits;
}

void DoorwayCounter::load(const DoorBaseline &baseline) {
  if (baseline.version != DoorBaseline::kVersion || baseline.doorway > 1 ||
      baseline.columns > 1 || baseline.lowToHigh > 1) return;
  unsigned known = 0;
  for (uint16_t depth : baseline.distance) {
    if (depth && (depth < 20 || depth > 4000)) return;
    known += depth != 0;
  }
  state_.config = {baseline.doorway != 0, baseline.columns != 0, baseline.lowToHigh != 0};
  if (known < kMinBackground) return;
  state_.baseline = baseline;
  state_.backgroundZones = known;
}

void DoorwayCounter::event(DoorEventKind kind, DoorIssue issue, uint32_t now, int count) {
  auto &s = state_;
  if (s.eventCount == DoorState::kEvents) {
    std::move(s.events + 1, s.events + s.eventCount, s.events);
    --s.eventCount;
  }
  s.events[s.eventCount++] = {kind, issue, ++nextEvent_, now, s.track, count};
}

void DoorwayCounter::invalidate(DoorIssue issue, uint32_t now) {
  if (!state_.roomValid) return;
  state_.roomValid = false;
  state_.issue = issue;
  event(DoorEventKind::Uncertain, issue, now, -1);
}

void DoorwayCounter::resetPassage() {
  axes_[0] = {};
  axes_[1] = {};
  state_.track = 0;
  state_.trailSize = 0;
  state_.pending = false;
  blocked_ = false;
  fragmentedFrames_ = 0;
}

void DoorwayCounter::interrupt(uint32_t now) {
  invalidate(DoorIssue::SignalGap, now);
  if (state_.trial == DoorTrial::Waiting || state_.trial == DoorTrial::Tracking) state_.trial = DoorTrial::Failed;
  state_.quality = DoorQuality::Waiting;
  state_.calibration = state_.inView = -1;
  state_.gateClear = false;
  state_.foreground = 0;
  emptyFrames_ = 0;
  seen_ = false;
  resetPassage();
}

void DoorwayCounter::expire(uint32_t now) {
  if (seen_ && !fresh(now)) interrupt(now);
  if ((state_.trial == DoorTrial::Waiting || state_.trial == DoorTrial::Tracking) &&
      now - trialStarted_ >= 30000) state_.trial = DoorTrial::Failed;
}

bool DoorwayCounter::calibrate(bool guided, uint32_t now) {
  if (!fresh(now) || state_.calibration >= 0) return false;
  invalidate(DoorIssue::Recalibrated, now);
  state_.baseline = {};
  state_.backgroundZones = 0;
  state_.backgroundFailed = false;
  if (guided) state_.config.doorway = false;
  state_.trial = DoorTrial::None;
  state_.quality = DoorQuality::Calibrating;
  state_.gateClear = false;
  state_.inView = -1;
  state_.calibration = 0;
  emptyFrames_ = 0;
  resetPassage();
  return true;
}

void DoorwayCounter::finishCalibration() {
  for (unsigned z = 0; z < 64; ++z) {
    auto *samples = calibration_[z];
    std::sort(samples, samples + kCalibrationFrames);
    const auto *first = std::upper_bound(samples, samples + kCalibrationFrames, 0);
    const size_t n = samples + kCalibrationFrames - first;
    if (n < 30) continue;
    const unsigned spread = first[(n - 1) * 9 / 10] - first[(n - 1) / 10];
    if (spread >= 150) continue;
    state_.baseline.distance[z] = first[n / 2];
    state_.baseline.spread[z] = spread;
    ++state_.backgroundZones;
  }
  if (state_.backgroundZones < kMinBackground) {
    state_.baseline = {};
    state_.backgroundZones = 0;
    state_.backgroundFailed = true;
  }
  state_.calibration = -1;
}

bool DoorwayCounter::beginTrial(uint32_t now) {
  if (!fresh(now) || !state_.gateClear || state_.trial == DoorTrial::Waiting || state_.trial == DoorTrial::Tracking) return false;
  auto config = state_.config;
  config.doorway = false;
  configure(config, now);
  trialStarted_ = now;
  state_.trial = DoorTrial::Waiting;
  return true;
}

bool DoorwayCounter::applyTrial() {
  if (state_.trial != DoorTrial::Ready || !state_.gateClear) return false;
  configure(state_.trialConfig, lastFrame_);
  return true;
}

void DoorwayCounter::configure(DoorConfig config, uint32_t now) {
  const auto previous = state_.config;
  state_.trial = DoorTrial::None;
  if (config.doorway == previous.doorway && config.columns == previous.columns && config.lowToHigh == previous.lowToHigh) return;
  invalidate(DoorIssue::ConfigChanged, now);
  state_.config = config;
  state_.gateClear = false;
  emptyFrames_ = 0;
  resetPassage();
}

bool DoorwayCounter::initialize(unsigned count, uint32_t now) {
  if (count > 200 || !fresh(now) || !state_.config.doorway || !state_.gateClear) return false;
  state_.room = count;
  state_.roomValid = true;
  state_.issue = DoorIssue::None;
  state_.entered = state_.exited = 0;
  ++state_.revision;
  event(DoorEventKind::Initialize, DoorIssue::None, now, count);
  return true;
}

void DoorwayCounter::observe(DoorPoint point, uint32_t now) {
  if (state_.trailSize) {
    const auto &previous = state_.trail[state_.trailSize - 1];
    const float row = point.row - previous.row, col = point.col - previous.col;
    if (row * row + col * col > 10.0f || std::abs(int(point.depth) - previous.depth) > 450) {
      if (state_.config.doorway || state_.trial == DoorTrial::Tracking) {
        blocked_ = true;
        state_.quality = DoorQuality::Ambiguous;
        state_.inView = -1;
        invalidate(DoorIssue::Incomplete, now);
        if (state_.trial == DoorTrial::Tracking) state_.trial = DoorTrial::Failed;
        return;
      }
      resetPassage();
    }
  }
  if (!state_.track) state_.track = ++nextTrack_;
  if (state_.trailSize == DoorState::kTrail) {
    std::move(state_.trail + 1, state_.trail + state_.trailSize, state_.trail);
    --state_.trailSize;
  }
  state_.trail[state_.trailSize++] = point;
  axes_[0].observe(point.row);
  axes_[1].observe(point.col);
  if (state_.trial == DoorTrial::Waiting) state_.trial = DoorTrial::Tracking;
}

void DoorwayCounter::finishPassage(uint32_t now) {
  if (!blocked_ && state_.trial == DoorTrial::Tracking) {
    const float rowTravel = std::abs(axes_[0].end - axes_[0].start);
    const float colTravel = std::abs(axes_[1].end - axes_[1].start);
    const bool columns = colTravel > rowTravel;
    const auto &axis = axes_[columns];
    if (axis.crossed() && std::max(rowTravel, colTravel) > 1.5f * std::min(rowTravel, colTravel)) {
      state_.trialConfig = {true, columns, axis.first == -1};
      state_.trial = DoorTrial::Ready;
    } else {
      state_.trial = DoorTrial::Failed;
    }
  }
  if (!blocked_ && state_.roomValid && state_.track) {
    const auto &axis = axes_[state_.config.columns];
    if (axis.crossed()) {
      const bool entering = (axis.first == -1) == state_.config.lowToHigh;
      if (entering && state_.room == 200) invalidate(DoorIssue::CountLimit, now);
      else if (!entering && state_.room == 0) invalidate(DoorIssue::ExitAtZero, now);
      else {
        if (entering) { ++state_.room; ++state_.entered; }
        else { --state_.room; ++state_.exited; }
        event(entering ? DoorEventKind::Enter : DoorEventKind::Exit, DoorIssue::None, now, state_.room);
      }
    } else if (axis.skipped || !axis.first || axis.last != axis.first) {
      invalidate(DoorIssue::Incomplete, now);
    }
  }
  resetPassage();
}

void DoorwayCounter::sample(const int16_t (&range)[64], const uint8_t (&status)[64],
                            const uint8_t (&targets)[64], uint32_t now) {
  expire(now);
  lastFrame_ = now;
  seen_ = true;
  auto &s = state_;
  s.validZones = 0;
  unsigned validBaseline = 0, nearZones = 0;
  unsigned knownHalf[2] = {}, validHalf[2] = {};
  const bool doorRange = s.config.doorway || s.trial == DoorTrial::Waiting ||
                         s.trial == DoorTrial::Tracking || s.trial == DoorTrial::Ready;
  uint64_t foreground = 0;
  for (unsigned z = 0; z < 64; ++z) {
    const int depth = range[z];
    const bool valid = usable(depth, status[z], targets[z]);
    s.validZones += valid;
    if (s.calibration >= 0) {
      calibration_[z][s.calibration] = valid && status[z] == 5 ? depth : 0;
      continue;
    }
    const int background = s.baseline.distance[z];
    if (!background) continue;
    const unsigned half = (s.config.columns ? z % 8 : z / 8) >= 4;
    ++knownHalf[half];
    if (!valid) continue;
    ++validHalf[half];
    ++validBaseline;
    const uint64_t bit = UINT64_C(1) << z;
    const int on = std::max(150, 2 * s.baseline.spread[z]);
    const int threshold = s.foreground & bit ? on * 2 / 3 : on;
    if (background - depth < threshold) continue;
    if (doorRange && depth < kMinDoorRange) ++nearZones;
    else if (!doorRange || depth <= kMaxDoorRange) foreground |= bit;
  }
  s.foreground = foreground;
  if (s.calibration >= 0) {
    if (++s.calibration == kCalibrationFrames) finishCalibration();
    return;
  }
  if (!s.backgroundZones) {
    s.quality = DoorQuality::Uncalibrated;
    return;
  }
  if (validBaseline * 10 < s.backgroundZones * 7 || (s.config.doorway &&
      (knownHalf[0] < 12 || knownHalf[1] < 12 || validHalf[0] * 2 < knownHalf[0] || validHalf[1] * 2 < knownHalf[1]))) {
    invalidate(DoorIssue::LowQuality, now);
    if (s.trial == DoorTrial::Tracking) s.trial = DoorTrial::Failed;
    s.quality = DoorQuality::LowQuality;
    s.inView = -1;
    s.gateClear = false;
    s.foreground = 0;
    emptyFrames_ = 0;
    resetPassage();
    return;
  }

  // Join only nearby cells that agree in depth. An unknown baseline cell cannot
  // bridge two independent objects.
  DoorPoint largest{};
  unsigned clusters = 0, largestArea = 0;
  uint64_t remaining = foreground;
  while (remaining) {
    uint8_t queue[64];
    queue[0] = __builtin_ctzll(remaining);
    remaining &= ~(UINT64_C(1) << queue[0]);
    unsigned area = 1, rows = 0, cols = 0, depthSum = 0;
    for (unsigned i = 0; i < area; ++i) {
      const int z = queue[i], row = z / 8, col = z % 8;
      rows += row;
      cols += col;
      depthSum += range[z];
      for (int r = std::max(0, row - 1); r <= std::min(7, row + 1); ++r) {
        for (int c = std::max(0, col - 1); c <= std::min(7, col + 1); ++c) {
          const int neighbor = 8 * r + c;
          const uint64_t bit = UINT64_C(1) << neighbor;
          if ((remaining & bit) && std::abs(range[z] - range[neighbor]) <= 240) {
            remaining &= ~bit;
            queue[area++] = neighbor;
          }
        }
      }
    }
    if (area < kMinCluster) continue;
    ++clusters;
    if (area > largestArea) {
      largestArea = area;
      largest = {float(rows) / area, float(cols) / area, uint16_t(depthSum / area)};
    }
  }

  const bool fragmented = nearZones >= kMinCluster || (!clusters && __builtin_popcountll(foreground) >= kMinCluster);
  s.quality = fragmented ? DoorQuality::Fragmented : clusters > 1 && doorRange ? DoorQuality::Ambiguous : DoorQuality::Good;
  s.inView = s.quality == DoorQuality::Good ? int(clusters) : -1;
  if (!clusters && !fragmented) {
    s.gateClear = ++emptyFrames_ >= kClearFrames;
    if (s.gateClear) {
      emptyFrames_ = kClearFrames;
      finishPassage(now);
    }
    return;
  }
  emptyFrames_ = 0;
  if (s.gateClear) ++s.activity;
  s.gateClear = false;
  s.pending = doorRange;
  fragmentedFrames_ = fragmented ? fragmentedFrames_ + 1 : 0;
  if (s.quality == DoorQuality::Ambiguous || fragmentedFrames_ >= 2) {
    blocked_ = true;
    invalidate(s.quality == DoorQuality::Ambiguous ? DoorIssue::Multiple : DoorIssue::Incomplete, now);
    if (s.trial == DoorTrial::Tracking || s.trial == DoorTrial::Waiting) s.trial = DoorTrial::Failed;
  }
  if (!blocked_ && !fragmented && clusters == 1) observe(largest, now);
  else if (!doorRange) resetPassage();
}

}  // namespace smartir
