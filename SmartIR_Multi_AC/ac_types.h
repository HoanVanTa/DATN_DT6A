#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

namespace smartir {
constexpr uint16_t kSchema = 1;
constexpr uint8_t kProfileSlots = 8;
constexpr uint16_t kMaxRaw = 1024;
constexpr uint8_t kMaxSamples = 10;
constexpr int8_t kAppMin = 17, kAppMax = 30;
enum class Backend : uint8_t { Native, CoolixMeasured, RawOnly };
enum class Stage : uint8_t { Empty, Candidate, Learned, Matched, Verified };
enum class Mode : uint8_t { Cool, Other };
enum class Fan : uint8_t { Auto, Low, Medium, High, Unknown };
enum class Feature : uint8_t { Power = 1, Temperature = 2, Fan = 4 };
enum class Step : uint8_t { Idle, Prepare, On, Up1, Up2, Down1, Down2, FanChoice, FanLow, FanMedium, FanHigh, FanAuto, Off, Complete, Cancelled };
enum class SampleTag : uint8_t { On, Up1, Up2, Down1, Down2, Off, FanLow, FanMedium, FanHigh, FanAuto };

struct AcState {
  float degrees = 25;
  float sensorDegrees = -1000;
  int16_t sleep = -1, clock = -1;
  uint16_t flags = 0;  // quiet,turbo,econo,light,filter,clean,beep,iFeel
  uint8_t power = 0, celsius = 1;
  Mode mode = Mode::Cool;
  Fan fan = Fan::Auto;
  int8_t swingV = -1, swingH = -1;
  uint8_t nativeFan = 255; // decoded common fan value; 255 = use requested label
};

struct Sample {
  AcState state;
  uint64_t value = 0;
  uint32_t hash = 0;
  uint32_t durationUs = 0;
  int16_t wireProtocol = -1;
  uint16_t bits = 0, rawCount = 0;
  uint8_t semantic = 0, userLabelled = 0;
  SampleTag tag = SampleTag::On;
  uint8_t reserved = 0;
  uint32_t raw[kMaxRaw] = {};
};

struct ProfileMeta {
  char name[48] = {};
  char catalogId[32] = {};
  char deviceHint[64] = {}; // user's brand/model input, never inferred from protocol
  uint32_t generation = 0;
  uint32_t learnedTemperatures = 0; // bit N-17
  uint32_t verifiedTemperatures = 0;
  int16_t protocol = -1, model = -1;
  uint16_t schema = kSchema, carrierHz = 0;
  uint8_t slot = 0, duty = 0;
  int8_t minTemp = kAppMin, maxTemp = kAppMax;
  uint8_t fanMask = 1, learnedFans = 0, verifiedFeatures = 0, sampleCount = 0;
  uint8_t verifiedPower = 0, verifiedFans = 0;
  uint8_t verificationOrigin = 0; // 0 none, 1 user report in this app, 2 imported baseline
  uint8_t evidenceSource = 0; // 0 wizard, 1 trial, 2 factory, 3 recovered checksummed frames
  Backend backend = Backend::Native;
  Stage stage = Stage::Empty;
  uint8_t requiresPreviousPower = 0, modelInferred = 0;
  uint8_t rawCarrierConfigured = 0, priorTemperatureAdjustmentConfirmed = 0;
  AcState baseline;
};

struct Profile {
  ProfileMeta meta;
  Sample samples[kMaxSamples];
};

struct Capture {
  Sample sample;
  int16_t protocol = -1, model = -1;
  uint8_t overflow = 0, nativeSupported = 0, auxiliary = 0;
  uint8_t incomplete = 0;
  uint8_t invalidFrame = 0;
};

struct RuntimeState {
  AcState desired;
  uint8_t targetKnown = 0, powerKnown = 0;
};

enum class Action : uint8_t { PowerOn, PowerOff, SetTemp, TempUp, TempDown, SetFan };
struct Command { Action action; int value = 0; };

inline bool near(float a, float b) { return isfinite(a) && isfinite(b) && fabsf(a-b) < .15f; }
inline uint8_t fanBit(Fan fan) { return fan < Fan::Unknown ? 1U << static_cast<uint8_t>(fan) : 0; }
inline uint32_t tempBit(int value) { return value >= kAppMin && value <= kAppMax ? 1UL << (value-kAppMin) : 0; }
inline bool validState(const AcState &s) {
  return isfinite(s.degrees) && s.degrees >= -50 && s.degrees <= 100 &&
         isfinite(s.sensorDegrees) && s.power <= 1 && s.celsius <= 1 &&
         s.mode <= Mode::Other && s.fan <= Fan::Unknown;
}
inline bool sameClimate(const AcState &a, const AcState &b) {
  return a.power == b.power && a.mode == b.mode && a.celsius == b.celsius &&
         a.fan == b.fan && near(a.degrees,b.degrees);
}
inline uint32_t rawHash(const uint32_t *raw, size_t count) {
  uint32_t hash = 2166136261UL;
  for (size_t i=0; i<count; ++i) hash = (hash ^ raw[i]) * 16777619UL;
  return hash;
}
inline bool validMeta(const ProfileMeta &m) {
  return m.schema == kSchema && m.slot < kProfileSlots && m.sampleCount <= kMaxSamples &&
         m.backend <= Backend::RawOnly && m.stage <= Stage::Verified &&
         m.minTemp >= kAppMin && m.maxTemp <= kAppMax && m.minTemp <= m.maxTemp &&
         (!m.carrierHz || (m.carrierHz>=20000 && m.carrierHz<=60000)) &&
         (!m.duty || (m.duty>=10 && m.duty<=50)) &&
         m.name[0] && m.catalogId[0] && memchr(m.name,0,sizeof(m.name)) && memchr(m.catalogId,0,sizeof(m.catalogId)) &&
         memchr(m.deviceHint,0,sizeof(m.deviceHint)) &&
         validState(m.baseline);
}
inline bool validProfile(const Profile &p) {
  if (!validMeta(p.meta)) return false;
  for (uint8_t i=0; i<p.meta.sampleCount; ++i)
    if (p.samples[i].rawCount > kMaxRaw || !validState(p.samples[i].state) ||
        p.samples[i].tag > SampleTag::FanAuto) return false;
  return true;
}
inline const Sample *findSample(const Profile &p, SampleTag tag) {
  for (uint8_t i=0; i<p.meta.sampleCount; ++i) if (p.samples[i].tag == tag) return &p.samples[i];
  return nullptr;
}
inline void clearProfile(Profile &p) {
  // Avoid a 40KB temporary on the ESP32 loop task stack.
  memset(&p,0,sizeof(p));
  p.meta=ProfileMeta{};
  for(auto &sample:p.samples) sample.state=AcState{};
}
}
