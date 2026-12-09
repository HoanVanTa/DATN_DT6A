#pragma once

#include <stddef.h>
#include <stdint.h>

namespace smartir {

struct DoorConfig {
  bool doorway = false;
  bool columns = false;
  bool lowToHigh = true;
};

struct DoorBaseline {
  static constexpr uint32_t kVersion = 1;
  uint32_t version = kVersion;
  uint16_t distance[64] = {};
  uint8_t spread[64] = {};
  uint8_t doorway = 0, columns = 0, lowToHigh = 1;
};

enum class DoorQuality { Waiting, Uncalibrated, Calibrating, Good, LowQuality, Ambiguous, Fragmented };
enum class DoorTrial { None, Waiting, Tracking, Ready, Failed };
enum class DoorIssue { None, SignalGap, LowQuality, Multiple, Incomplete, ExitAtZero, CountLimit, Recalibrated, ConfigChanged };
enum class DoorEventKind { Initialize, Enter, Exit, Uncertain };

struct DoorPoint {
  float row, col;
  uint16_t depth;
};

struct DoorEvent {
  DoorEventKind kind;
  DoorIssue issue;
  uint32_t id, at, track;
  int count;
};

struct DoorState {
  static constexpr size_t kTrail = 14, kEvents = 8;
  DoorConfig config, trialConfig;
  DoorQuality quality = DoorQuality::Waiting;
  DoorTrial trial = DoorTrial::None;
  DoorIssue issue = DoorIssue::None;
  DoorBaseline baseline;
  uint64_t foreground = 0;
  uint32_t revision = 0, track = 0, activity = 0;
  unsigned entered = 0, exited = 0, validZones = 0, backgroundZones = 0;
  int room = -1, inView = -1, calibration = -1;
  bool roomValid = false, gateClear = false, pending = false, backgroundFailed = false;
  DoorPoint trail[kTrail] = {};
  size_t trailSize = 0;
  DoorEvent events[kEvents] = {};
  size_t eventCount = 0;
};

class DoorwayCounter {
 public:
  static constexpr uint32_t kGapMs = 450;
  static constexpr size_t kCalibrationFrames = 45;

  void load(const DoorBaseline &baseline);
  void sample(const int16_t (&range)[64], const uint8_t (&status)[64], const uint8_t (&targets)[64], uint32_t now);
  void interrupt(uint32_t now);
  void expire(uint32_t now);
  bool calibrate(bool guided, uint32_t now);
  bool beginTrial(uint32_t now);
  bool applyTrial();
  void configure(DoorConfig config, uint32_t now);
  bool initialize(unsigned count, uint32_t now);
  const DoorState &state() const { return state_; }

 private:
  struct PassageAxis {
    int first = 0, last = 0;
    unsigned hits = 0;
    bool middle = false, skipped = false;
    float start = 0, end = 0;

    void observe(float position);
    bool crossed() const { return first && last == -first && middle && hits >= 3 && !skipped; }
  };

  void finishCalibration();
  void observe(DoorPoint point, uint32_t now);
  void finishPassage(uint32_t now);
  void resetPassage();
  void invalidate(DoorIssue issue, uint32_t now);
  void event(DoorEventKind kind, DoorIssue issue, uint32_t now, int count);
  bool fresh(uint32_t now) const { return seen_ && now - lastFrame_ <= kGapMs; }

  DoorState state_;
  uint16_t calibration_[64][kCalibrationFrames] = {};
  PassageAxis axes_[2];
  uint32_t lastFrame_ = 0, trialStarted_ = 0, nextTrack_ = 0, nextEvent_ = 0;
  unsigned emptyFrames_ = 0, fragmentedFrames_ = 0;
  bool seen_ = false, blocked_ = false;
};

}  // namespace smartir
