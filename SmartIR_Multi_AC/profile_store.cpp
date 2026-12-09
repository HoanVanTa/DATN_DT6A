#include "profile_store.h"
namespace smartir {
uint32_t crc32Update(uint32_t crc,const void *data,size_t count) {
  const uint8_t *bytes=static_cast<const uint8_t*>(data);
  for(size_t i=0;i<count;++i) {
    crc^=bytes[i];
    for(int bit=0;bit<8;++bit) crc=(crc>>1)^((0U-(crc&1U))&0xEDB88320UL);
  }
  return crc;
}
bool ProfileStore::inspect(uint8_t slot,uint8_t copy,RecordHeader *h,ProfileMeta *meta) {
  if(slot>=kProfileSlots || io_.size(slot,copy)!=sizeof(RecordHeader)+sizeof(Profile)) return false;
  if(!io_.read(slot,copy,0,h,sizeof(*h)) || h->magic!=0x53495250UL || h->schema!=kSchema ||
     h->headerSize!=sizeof(RecordHeader) || h->payloadSize!=sizeof(Profile)) return false;
  ProfileMeta m;
  if(!io_.read(slot,copy,sizeof(RecordHeader),&m,sizeof(m)) || !validMeta(m) ||
     m.slot!=slot || m.generation!=h->generation) return false;
  for(uint8_t i=0;i<m.sampleCount;++i) {
    Sample sample;
    if(!io_.read(slot,copy,sizeof(RecordHeader)+offsetof(Profile,samples)+i*sizeof(Sample),
                 &sample,offsetof(Sample,raw)) || sample.rawCount>kMaxRaw ||
       sample.tag>SampleTag::FanAuto || !validState(sample.state)) return false;
  }
  uint8_t block[256]; uint32_t crc=0xFFFFFFFFUL;
  for(size_t position=0;position<sizeof(Profile);position+=sizeof(block)) {
    const size_t count=sizeof(Profile)-position<sizeof(block) ? sizeof(Profile)-position : sizeof(block);
    if(!io_.read(slot,copy,sizeof(RecordHeader)+position,block,count)) return false;
    crc=crc32Update(crc,block,count);
  }
  if((crc^0xFFFFFFFFUL)!=h->crc) return false;
  if(meta) *meta=m;
  return true;
}
int ProfileStore::best(uint8_t slot,RecordHeader headers[2],bool valid[2]) {
  valid[0]=inspect(slot,0,&headers[0]); valid[1]=inspect(slot,1,&headers[1]);
  if(!valid[0] && !valid[1]) return -1;
  if(!valid[0]) return 1;
  if(!valid[1]) return 0;
  return static_cast<int32_t>(headers[1].generation-headers[0].generation)>0 ? 1 : 0;
}
bool ProfileStore::load(uint8_t slot,Profile &out) {
  RecordHeader headers[2]; bool valid[2]; const int copy=best(slot,headers,valid);
  if(copy<0 || !io_.read(slot,copy,sizeof(RecordHeader),&out,sizeof(out))) return false;
  return validProfile(out);
}
bool ProfileStore::metadata(uint8_t slot,ProfileMeta &out) {
  RecordHeader headers[2]; bool valid[2]; const int copy=best(slot,headers,valid);
  return copy>=0 && io_.read(slot,copy,sizeof(RecordHeader),&out,sizeof(out));
}
bool ProfileStore::save(Profile &p) {
  if(!validProfile(p)) return false;
  RecordHeader headers[2]; bool valid[2]; const int current=best(p.meta.slot,headers,valid);
  const uint8_t copy=current<0 ? 0 : 1-current;
  const uint32_t previous=p.meta.generation;
  p.meta.generation=current<0 ? 1 : headers[current].generation+1;
  RecordHeader next;
  next.generation=p.meta.generation;
  next.crc=crc32Update(0xFFFFFFFFUL,&p,sizeof(p))^0xFFFFFFFFUL;
  if(!io_.write(p.meta.slot,copy,next,p)) {p.meta.generation=previous;return false;}
  RecordHeader verified;
  if(!inspect(p.meta.slot,copy,&verified)) {p.meta.generation=previous;return false;}
  return true;
}
bool ProfileStore::remove(uint8_t slot) {
  if(slot>=kProfileSlots) return false;
  const bool a=io_.erase(slot,0),b=io_.erase(slot,1);
  return a&&b;
}
}
