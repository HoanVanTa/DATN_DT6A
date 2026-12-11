#pragma once
#include "profile_store.h"
#include <FFat.h>
namespace smartir {
class FfatStorage:public ByteStore {
 public:
  bool begin();
  bool initialize(); // Only called by explicit `storage init CONFIRM`.
  bool ready() const {return ready_;}
  size_t size(uint8_t slot,uint8_t copy) override;
  bool read(uint8_t slot,uint8_t copy,size_t offset,void *out,size_t count) override;
  bool write(uint8_t slot,uint8_t copy,const RecordHeader &header,const Profile &profile) override;
  bool erase(uint8_t slot,uint8_t copy) override;
 private:
  bool ready_=false;
  fs::File reader_;
  int readerSlot_=-1,readerCopy_=-1;
  void closeReader();
  void path(char *out,size_t size,uint8_t slot,uint8_t copy);
  bool openReader(uint8_t slot,uint8_t copy);
};
}
