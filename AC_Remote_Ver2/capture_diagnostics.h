#pragma once
#include "learning_wizard.h"

namespace smartir {
// Read-only evidence about a captured frame. This never relaxes learning checks.
struct EnvelopeDiagnostics {
  uint16_t rawCount=0,tinyCount=0,zeroCount=0;
  uint32_t durationUs=0,maxMarkUs=0;
  bool overflow=false;
  const char *failure() const {
    if(overflow) return "overflow";
    if(rawCount<20 || rawCount>kMaxRaw) return "raw_count";
    if(zeroCount) return "zero_interval";
    if(maxMarkUs>UINT16_MAX) return "long_mark";
    if(durationUs<10000 || durationUs>1500000) return "duration";
    if(static_cast<uint32_t>(tinyCount)*10U>rawCount) return "short_pulses";
    return "none";
  }
};

inline EnvelopeDiagnostics inspectEnvelope(const Capture &capture) {
  EnvelopeDiagnostics out;
  out.rawCount=capture.sample.rawCount;
  out.overflow=capture.overflow;
  if(out.overflow || out.rawCount>kMaxRaw) return out;
  for(uint16_t i=0;i<out.rawCount;++i) {
    const uint32_t us=capture.sample.raw[i];
    out.durationUs+=us;
    out.tinyCount+=us<100;
    out.zeroCount+=us==0;
    if(!(i&1) && us>out.maxMarkUs) out.maxMarkUs=us;
  }
  return out;
}

struct LearningCaptureDiagnostics {
  EnvelopeDiagnostics envelope;
  uint32_t sequence=0,capturedAt=0;
  int16_t wireProtocol=-1;
  uint16_t bits=0;
  Step step=Step::Idle;
  LearnCode result=LearnCode::Waiting;
  Reject reason=Reject::None;
  bool semantic=false;
  AcState observed;
};
}
