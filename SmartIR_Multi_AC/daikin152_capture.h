#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace smartir {
constexpr size_t kDaikin152CaptureBytes=19,kDaikin152CaptureIntervals=319;
inline bool daikin152Duration(uint32_t actual,int expected,uint8_t tolerance) {
  return expected>0 && static_cast<uint64_t>(actual)*100>=static_cast<uint64_t>(expected)*(100-tolerance) &&
         static_cast<uint64_t>(actual)*100<=static_cast<uint64_t>(expected)*(100+tolerance);
}
inline bool daikin152Prefix(const uint32_t *raw,size_t count,uint8_t tolerance=30,int excess=0) {
  if(!raw || count<14) return false;
  for(size_t i=0;i<5;++i)
    if(!daikin152Duration(raw[2*i],433+excess,tolerance) || !daikin152Duration(raw[2*i+1],433-excess,tolerance)) return false;
  return daikin152Duration(raw[10],433+excess,tolerance) && daikin152Duration(raw[11],25182-excess,tolerance) &&
         daikin152Duration(raw[12],3492+excess,tolerance) && daikin152Duration(raw[13],1718-excess,tolerance);
}
// Demodulator compensation for this family only. The regular receiver decoder
// keeps its existing tolerance. Require the complete leader/data/footer,
// Daikin signature and byte checksum before assigning native semantics.
inline bool decodeDaikin152Capture(const uint32_t *raw,size_t count,uint8_t *state,uint8_t tolerance=30,int excess=0) {
  if(!state || count<kDaikin152CaptureIntervals || !daikin152Prefix(raw,count,tolerance,excess) ||
     !daikin152Duration(raw[318],433+excess,tolerance)) return false;
  uint8_t decoded[kDaikin152CaptureBytes]={};
  for(size_t bit=0;bit<152;++bit) {
    if(!daikin152Duration(raw[14+bit*2],433+excess,tolerance)) return false;
    const uint32_t space=raw[15+bit*2];
    if(daikin152Duration(space,433-excess,tolerance)) continue;
    if(!daikin152Duration(space,1529-excess,tolerance)) return false;
    decoded[bit/8]|=1U<<(bit%8);
  }
  if(decoded[0]!=0x11 || decoded[1]!=0xDA || decoded[2]!=0x27 || decoded[15]!=0xC5) return false;
  uint8_t checksum=0;for(size_t i=0;i<18;++i) checksum+=decoded[i];
  if(checksum!=decoded[18]) return false;
  memcpy(state,decoded,sizeof(decoded));return true;
}
}
