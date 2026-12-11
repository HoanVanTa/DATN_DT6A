#pragma once

#include <stdint.h>

namespace smartir {

class Sr05Counter {
 public:
  static constexpr uint32_t kGapMs = 450;
  static constexpr uint32_t kFollowMs = 15000;
  static constexpr unsigned kCalibrationSamples = 21;
  static constexpr uint16_t kDoorwayMinMm = 30, kDoorwayMaxMm = 120;
  static constexpr uint16_t kHandTestLimitMm = 100;
  enum Zone : uint8_t { Clear, A, B, Both };
  enum class Issue { None, SignalGap, Ambiguous, TimedOut, ExitAtZero, CountLimit };
  enum class EventKind { Initialize, Enter, Exit, Uncertain, Discarded };
  struct Event {
    EventKind kind;
    Issue issue;
    uint32_t id, at, passage;
    int count;
  };

  void loadBaseline(uint16_t a, uint16_t b);
  bool setHandTest(bool enabled);
  bool handTest() const { return handTest_; }
  bool calibrate(uint32_t now);
  bool initialize(unsigned count, uint32_t now);
  void sample(uint16_t a, uint16_t b, uint32_t now);
  void expire(uint32_t now);
  void interrupt(uint32_t now);
  bool fresh(uint32_t now) const { return seen_ && now - lastSample_ <= kGapMs; }
  bool pairFresh(uint32_t now) const { return fresh(now) && now - lastValid_ <= kGapMs; }

  uint16_t baseline[2] = {};
  Zone occupied = Clear;
  unsigned validZones = 0, entered = 0, exited = 0;
  uint32_t revision = 0, activity = 0;
  bool gateClear = false, pending = false, roomValid = false, calibrationFailed = false;
  int room = -1, calibration = -1;
  Issue issue = Issue::None;
  static constexpr unsigned kEvents = 8;
  Event events[kEvents] = {};
  unsigned eventCount = 0;

 private:
  void resetPassage();
  void sampleBackground(uint16_t a, uint16_t b);
  void rejectPassage(Issue why, uint32_t now);
  void event(EventKind kind, uint32_t now, Issue why = Issue::None);

  uint16_t backgroundSamples_[2][kCalibrationSamples] = {};
  unsigned nextBackground_ = 0;
  uint8_t near_[2] = {};
  bool seen_ = false, armed_ = false, clearTiming_ = false, sawBothSides_ = false;
  bool handTest_ = false, startHandCount_ = false;
  uint32_t lastSample_ = 0, lastValid_ = 0, clearSince_ = 0, started_ = 0;
  uint32_t calibrationStarted_ = 0, eventId_ = 0, passageId_ = 0;
  Zone first_ = Clear, last_ = Clear;
};

}  // namespace smartir
