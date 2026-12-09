#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace smartir {

struct RadarTarget {
  uint16_t distanceCm = 0;
  uint8_t energy = 0;
};

struct RadarReport {
  int target = -1;
  RadarTarget moving, stationary;
};

// Hi-Link LD2410C protocol v1.09, normal and engineering data reports.
class Ld2410cDecoder {
 public:
  bool feed(uint8_t byte, RadarReport &report) {
    static constexpr uint8_t header[] = {0xf4, 0xf3, 0xf2, 0xf1};
    static constexpr uint8_t footer[] = {0xf8, 0xf7, 0xf6, 0xf5};
    buffer_[used_++] = byte;
    while (used_) {
      const size_t prefix = used_ < sizeof(header) ? used_ : sizeof(header);
      if (memcmp(buffer_, header, prefix) == 0) {
        if (used_ < 6) break;
        const size_t payload = buffer_[4] | (static_cast<size_t>(buffer_[5]) << 8);
        if (payload == 13 || payload == 35) {
          const size_t end = 6 + payload;
          if (used_ < end + sizeof(footer)) break;
          if (buffer_[6] == (payload == 13 ? 2 : 1) && buffer_[7] == 0xaa &&
              buffer_[end - 2] == 0x55 && buffer_[end - 1] == 0 &&
              memcmp(buffer_ + end, footer, sizeof(footer)) == 0) {
            report = {};
            if (buffer_[8] <= 3) {
              report.target = buffer_[8];
              report.moving = {readDistance(buffer_ + 9), buffer_[11]};
              report.stationary = {readDistance(buffer_ + 12), buffer_[14]};
            }
            used_ -= end + sizeof(footer);
            memmove(buffer_, buffer_ + end + sizeof(footer), used_);
            // A diagnostic frame has target -1 and invalidates previous presence.
            return true;
          }
        }
      }
      memmove(buffer_, buffer_ + 1, --used_);
    }
    return false;
  }

 private:
  static uint16_t readDistance(const uint8_t *field) {
    return static_cast<uint16_t>(field[0] | (static_cast<unsigned>(field[1]) << 8));
  }

  uint8_t buffer_[45] = {};
  size_t used_ = 0;
};

struct RadarReading {
  int target = -1;
  int presence = -1;
  uint32_t revision = 0;
};

class RadarPresence {
 public:
  void observe(int target, uint32_t now) {
    expire(now);
    if (target < 0 || target > 3) {
      reset();
      return;
    }
    if (reading_.target < 0 || (target != 0) != (reading_.target != 0)) {
      since_ = now;
      reading_.presence = -1;
      observations_ = 0;
      ++reading_.revision;
    }
    last_ = now;
    reading_.target = target;
    // Wait for several separate UART reports as well as elapsed time.
    if (observations_ < 4 && (!observations_ || now - lastObservation_ >= 40u)) {
      ++observations_;
      lastObservation_ = now;
    }
    if (observations_ >= 4 && now - since_ >= (target ? 600u : 5000u))
      reading_.presence = target != 0;
  }

  RadarReading snapshot(uint32_t now) {
    expire(now);
    return reading_;
  }

 private:
  void expire(uint32_t now) {
    if (now - last_ > 450u) reset();
  }

  void reset() {
    if (reading_.target >= 0) ++reading_.revision;
    reading_.target = reading_.presence = -1;
  }

  RadarReading reading_;
  uint32_t last_ = 0, since_ = 0, lastObservation_ = 0;
  uint8_t observations_ = 0;
};

}  // namespace smartir
