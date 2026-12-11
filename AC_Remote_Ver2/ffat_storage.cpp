#include "ffat_storage.h"
#include <esp_partition.h>
#include <stdio.h>
namespace smartir {
bool FfatStorage::begin() {
  ready_=FFat.begin(false);
  if(ready_ && !FFat.exists("/smartir")) ready_=FFat.mkdir("/smartir");
  return ready_;
}
bool FfatStorage::initialize() {
  if(ready_) return true; // Never format an already mounted filesystem.
  const auto *partition=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_FAT,"ffat");
  if(!partition || partition->size<0x80000) return false;
  closeReader();
  if(!FFat.format(FFAT_WIPE_QUICK)) return false;
  return begin();
}
void FfatStorage::closeReader() {if(reader_) reader_.close();readerSlot_=readerCopy_=-1;}
void FfatStorage::path(char *out,size_t count,uint8_t slot,uint8_t copy) {
  snprintf(out,count,"/smartir/slot_%u_%c.bin",slot,copy ? 'b':'a');
}
bool FfatStorage::openReader(uint8_t slot,uint8_t copy) {
  if(!ready_ || slot>=kProfileSlots || copy>1) return false;
  if(reader_ && readerSlot_==slot && readerCopy_==copy) return true;
  closeReader(); char filename[40];path(filename,sizeof(filename),slot,copy);
  reader_=FFat.open(filename,FILE_READ);
  if(!reader_) return false;
  readerSlot_=slot;readerCopy_=copy;return true;
}
size_t FfatStorage::size(uint8_t slot,uint8_t copy) {return openReader(slot,copy) ? reader_.size() : 0;}
bool FfatStorage::read(uint8_t slot,uint8_t copy,size_t offset,void *out,size_t count) {
  if(!openReader(slot,copy) || offset>reader_.size() || count>reader_.size()-offset || !reader_.seek(offset)) return false;
  return reader_.read(static_cast<uint8_t*>(out),count)==count;
}
bool FfatStorage::write(uint8_t slot,uint8_t copy,const RecordHeader &header,const Profile &profile) {
  if(!ready_ || slot>=kProfileSlots || copy>1) return false;
  closeReader();char filename[40];path(filename,sizeof(filename),slot,copy);
  auto file=FFat.open(filename,FILE_WRITE);
  if(!file) return false;
  const bool ok=file.write(reinterpret_cast<const uint8_t*>(&header),sizeof(header))==sizeof(header) &&
                file.write(reinterpret_cast<const uint8_t*>(&profile),sizeof(profile))==sizeof(profile);
  file.flush();file.close();return ok;
}
bool FfatStorage::erase(uint8_t slot,uint8_t copy) {
  if(!ready_ || slot>=kProfileSlots || copy>1) return false;
  closeReader();char filename[40];path(filename,sizeof(filename),slot,copy);
  return !FFat.exists(filename) || FFat.remove(filename);
}
}
