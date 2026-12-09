#pragma once
#include "ac_types.h"
namespace smartir {
struct RecordHeader {
  uint32_t magic = 0x53495250UL;
  uint32_t generation = 0;
  uint32_t payloadSize = sizeof(Profile);
  uint32_t crc = 0;
  uint16_t schema = kSchema, headerSize = sizeof(RecordHeader);
};
class ByteStore {
 public:
  virtual ~ByteStore() = default;
  virtual size_t size(uint8_t slot,uint8_t copy) = 0;
  virtual bool read(uint8_t slot,uint8_t copy,size_t offset,void *out,size_t count) = 0;
  virtual bool write(uint8_t slot,uint8_t copy,const RecordHeader &header,const Profile &profile) = 0;
  virtual bool erase(uint8_t slot,uint8_t copy) = 0;
};
uint32_t crc32Update(uint32_t crc,const void *data,size_t count);
class ProfileStore {
 public:
  explicit ProfileStore(ByteStore &io):io_(io) {}
  bool load(uint8_t slot,Profile &out);
  bool metadata(uint8_t slot,ProfileMeta &out);
  bool save(Profile &profile);
  bool remove(uint8_t slot);
 private:
  ByteStore &io_;
  bool inspect(uint8_t slot,uint8_t copy,RecordHeader *header,ProfileMeta *meta=nullptr);
  int best(uint8_t slot,RecordHeader headers[2],bool valid[2]);
};
}
