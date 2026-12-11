#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

struct MeasuredSetting { int value; uint32_t code; bool fromRemote = true; };

inline const MeasuredSetting *findMeasured(const MeasuredSetting *entries, size_t count, int value) {
  for (size_t i = 0; i < count; ++i) if (entries[i].value == value) return &entries[i];
  return nullptr;
}

inline int identifyMeasured(const MeasuredSetting *entries, size_t count,
                            uint32_t code, uint32_t mask) {
  for (size_t i = 0; i < count; ++i)
    if ((entries[i].code & mask) == (code & mask)) return entries[i].value;
  return -1;
}

inline uint32_t replaceMeasuredField(uint32_t current, uint32_t measured, uint32_t mask) {
  return (current & ~mask) | (measured & mask);
}

// A Coolix packet has a header, six bytes (normal/inverted pairs), and a footer.
// All durations are actual receiver measurements; this parser also verifies parity.
inline bool readMeasuredPacket(const uint32_t *us, size_t length, uint32_t *code) {
  if (!us || length < 99 || us[0] < 2500 || us[0] > 6500 ||
      us[1] < 2500 || us[1] > 6500 || us[98] < 150 || us[98] > 1200) return false;
  uint8_t bytes[6] = {};
  for (size_t bit = 0; bit < 48; ++bit) {
    const uint32_t mark = us[2 + bit * 2], space = us[3 + bit * 2];
    if (mark < 150 || mark > 1200 || space < 150 || space > 2500) return false;
    bytes[bit / 8] = static_cast<uint8_t>((bytes[bit / 8] << 1) | (space > 1050));
  }
  for (size_t i = 0; i < 6; i += 2) if ((bytes[i] ^ bytes[i + 1]) != 255) return false;
  *code = (static_cast<uint32_t>(bytes[0]) << 16) |
          (static_cast<uint32_t>(bytes[2]) << 8) | bytes[4];
  return true;
}

inline bool measuredWireBit(uint32_t code, size_t bit) {
  const size_t wireByte = bit / 8;
  uint8_t value = static_cast<uint8_t>(code >> (16 - (wireByte / 2) * 8));
  if (wireByte & 1) value ^= 255;
  return (value >> (7 - bit % 8)) & 1;
}

// COOLIX-specific framing: replay two validated packets, never a truncated or
// noisy repeat tail. This is one protocol message, not a retry of a POWER key.
// Output must have room for 199 intervals and may alias source.
inline bool buildMeasuredReplay(const uint32_t *source,size_t count,
                                uint32_t expectedCode,uint32_t *output) {
  uint32_t first=0,second=0;
  if(!source || !output || !readMeasuredPacket(source,count,&first) || first!=expectedCode) return false;
  const uint32_t gap=count>99 && source[99]>=3500 && source[99]<=20000 ? source[99]:5244;
  if(count==199 && readMeasuredPacket(source+100,99,&second) && second==first && gap==source[99]) {
    memmove(output,source,199*sizeof(uint32_t));
    return true;
  }
  memmove(output,source,99*sizeof(uint32_t));
  output[99]=gap;
  memcpy(output+100,output,99*sizeof(uint32_t));
  return true;
}

// Start from the proven captured waveform. Change only data spaces whose bits
// differ, using the short/long spaces measured in the same packet. Marks, headers
// and inter-packet gaps remain unchanged. This keeps 38kHz/duty33 in the sender.
inline bool buildMeasuredWaveform(const uint32_t *source, size_t count,
                                  uint32_t targetCode, uint32_t *output) {
  if (!source || !output || (count != 99 && count != 199)) return false;
  uint32_t firstCode = 0;
  for (size_t start = 0; start < count; start += 100) {
    uint32_t original;
    if (!readMeasuredPacket(source + start, count - start, &original)) return false;
    if (!start) firstCode = original;
    else if (original != firstCode) return false;
    uint32_t sums[2] = {}, numbers[2] = {};
    for (size_t bit = 0; bit < 48; ++bit) {
      const bool value = measuredWireBit(original, bit);
      sums[value] += source[start + 3 + bit * 2];
      ++numbers[value];
    }
    if (!numbers[0] || !numbers[1]) return false;
  }
  if(output != source) memcpy(output, source, count * sizeof(uint32_t));
  for (size_t start = 0; start < count; start += 100) {
    uint32_t original;
    readMeasuredPacket(source + start, count - start, &original);
    uint32_t sums[2] = {}, numbers[2] = {};
    for (size_t bit = 0; bit < 48; ++bit) {
      const bool value = measuredWireBit(original, bit);
      sums[value] += source[start + 3 + bit * 2];
      ++numbers[value];
    }
    for (size_t bit = 0; bit < 48; ++bit) {
      const bool target = measuredWireBit(targetCode, bit);
      if (target != measuredWireBit(original, bit))
        output[start + 3 + bit * 2] = (sums[target] + numbers[target] / 2) / numbers[target];
    }
  }
  return true;
}
