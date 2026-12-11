#include "smartir_app.h"
#include "board_history.h"
#include "board_network.h"
#include "factory_funiki.h"
#include "people_sensor.h"
#include "radar_sensor.h"
#include "status_display.h"
#include "src/IRremoteESP8266/IRutils.h"
#include <stdio.h>
#include <stdlib.h>
namespace smartir {
static void jsonString(const char *text) {
  Serial.print('"');
  for(const unsigned char *p=reinterpret_cast<const unsigned char*>(text);*p;++p) {
    if(*p=='"' || *p=='\\') {Serial.print('\\');Serial.write(*p);}
    else if(*p<32) Serial.printf("\\u%04x",*p);
    else Serial.write(*p);
  }
  Serial.print('"');
}
static const char *fanName(Fan f) {
  const char *names[]={"auto","low","medium","high","unknown"};
  return f<=Fan::Unknown ? names[static_cast<uint8_t>(f)]:"unknown";
}
static int fanValue(const char *s) {
  for(int i=0;i<4;++i) if(!strcmp(s,fanName(static_cast<Fan>(i)))) return i;
  return -1;
}
static bool number(const char *text,int low,int high,int *out) {
  if(!text || !*text) return false;
  char *end;const long n=strtol(text,&end,10);
  if(*end || n<low || n>high) return false;
  *out=static_cast<int>(n);return true;
}
static bool joinedName(char **parts,int first,int count,char *out,size_t capacity) {
  out[0]=0;size_t used=0;
  for(int i=first;i<count;++i) {
    const size_t length=strlen(parts[i]);
    if(used+length+(used?1:0)>=capacity) return false;
    if(used) out[used++]=' ';
    memcpy(out+used,parts[i],length+1);used+=length;
  }
  return used>0;
}
static bool protocolAvailable(int16_t p) {return p>=0 && IRac::isProtocolSupported(static_cast<decode_type_t>(p));}
static const char *stageName(Stage s) {
  const char *names[]={"empty","candidate","learned_from_remote","matched_without_remote","verified_basic"};
  return s<=Stage::Verified ? names[static_cast<uint8_t>(s)]:"invalid";
}
static const char *backendName(Backend b) {
  return b==Backend::RawOnly ? "raw_only": b==Backend::CoolixMeasured ? "coolix_measured":"native_protocol";
}

void SmartIrApp::emit(const char *code,const char *message) {
  snprintf(event_.code,sizeof(event_.code),"%s",code);
  snprintf(event_.message,sizeof(event_.message),"%s",message);
  event_.step=wizard_.step();event_.expectedTemp=lroundf(wizard_.expectedTemperature());
  event_.slot=wizard_.active() || discovery_.active() ? draft_.meta.slot : hasProfile_ ? active_.meta.slot:-1;
  ++event_.sequence;
  if(sink_) sink_(event_,sinkContext_);
  if(Serial) {
    Serial.print(F("{\"type\":\"ui\",\"code\":"));jsonString(code);
    Serial.print(F(",\"message\":"));jsonString(event_.message);
    Serial.printf(",\"step\":\"%s\",\"slot\":%d,\"expected_temp\":%d,\"sequence\":%lu}\n",
                  stepCode(event_.step),event_.slot,event_.expectedTemp,static_cast<unsigned long>(event_.sequence));
  }
}
void SmartIrApp::begin() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  // A connected USB cable does not mean a host is reading CDC logs. A full
  // debug TX buffer must never stall IR acknowledgements or the HTTP loop.
  Serial.setTxTimeoutMs(0);
#endif
  ir_.begin();
  preferencesReady_=preferences_.begin("smartir3_idx",false);
  OccupancyPolicy savedPolicy;
  if (preferencesReady_ && preferences_.getBytesLength("door-auto-v1") == sizeof(savedPolicy) &&
      preferences_.getBytes("door-auto-v1", &savedPolicy, sizeof(savedPolicy)) == sizeof(savedPolicy) &&
      savedPolicy.valid()) occupancy_.policy = savedPolicy;
  if(files_.begin()) {
    const uint8_t slot=preferencesReady_ ? preferences_.getUChar("selected",255):255;
    if(slot<kProfileSlots) selectProfile(slot);
    if(!hasProfile_) emit("DEVICE_REQUIRED","Chọn hãng/dòng máy trước. Gõ catalog để xem danh sách, rồi setup start <ô 0-7> <hãng hoặc mã> <tên máy>.");
  } else emit("STORAGE_NEEDS_INIT","Bộ nhớ hồ sơ chưa mở được. Lần đầu dùng: storage init CONFIRM. Lệnh này khởi tạo/xóa phân vùng hồ sơ FFat.");
  if(Serial) Serial.println(F("SmartIR Multi-AC v3.0 | RX4 TX5 | 115200 Newline | help | no automatic IR at boot"));
}
void SmartIrApp::restoreOccupancy() {
  rememberOccupancy_ = preferencesReady_ && preferences_.getBool("door-auto-on", false);
  if (!rememberOccupancy_ || !hasProfile_) return;
  if (const char *error = configureOccupancy(occupancy_.policy, true, false))
    emit("DOOR_AUTO_ERROR", error);
}
void SmartIrApp::tick() {
  while(Serial.available()) {
    const char c=static_cast<char>(Serial.read());
    if(c=='\n' || c=='\r') {
      line_[lineLength_]=0;
      if(lineLength_ && !lineOverflow_) handleLine(line_);
      else if(lineOverflow_) emit("INPUT_TOO_LONG","Lệnh quá dài; chưa thực hiện.");
      lineLength_=0;lineOverflow_=false;
    } else if(!lineOverflow_) {
      if(lineLength_>=sizeof(line_)-1) lineOverflow_=true;
      else line_[lineLength_++]=c;
    }
  }
  if(wizard_.tick(millis())) emit("LEARN_TIMEOUT","Hết thời gian chờ. Kiểm tra đầu thu và hướng remote; gõ learn retry để tiếp tục đúng bước đang học.");
  const ProfileMeta *meta=nullptr;const AcState *previous=nullptr;
  if(wizard_.active()) {
    if(draft_.meta.sampleCount) {meta=&draft_.meta;previous=&draft_.samples[draft_.meta.sampleCount-1].state;}
  } else if(hasProfile_) {
    meta=&active_.meta;
    if(runtime_.targetKnown || runtime_.powerKnown) previous=&runtime_.desired;
  }
  if(ir_.read(capture_,meta,previous)) {
    if(wizard_.active()) {
      const Step capturedStep=wizard_.step();
      const auto result=wizard_.feed(capture_,millis());
      if(result.code!=LearnCode::Waiting && !(result.code==LearnCode::Rejected && result.reason==Reject::NotReady)) {
        learningCapture_.envelope=inspectEnvelope(capture_);
        learningCapture_.sequence++;
        learningCapture_.capturedAt=millis();
        learningCapture_.wireProtocol=capture_.sample.wireProtocol;
        learningCapture_.bits=capture_.sample.bits;
        learningCapture_.semantic=capture_.sample.semantic;
        learningCapture_.observed=capture_.sample.state;
        learningCapture_.step=capturedStep;
        learningCapture_.result=result.code;
        learningCapture_.reason=result.reason;
      }
      learned(result);
    }
    else if(hasProfile_ && !discovery_.active() && capture_.sample.semantic && !capture_.overflow && capture_.protocol==active_.meta.protocol &&
            (capture_.model<0 || active_.meta.model<0 || capture_.model==active_.meta.model)) {
      if (occupancy_.enabled) stopOccupancy(OccupancyControl::Reason::Manual);
      occupancy_.noteManualIr(millis());
      if(active_.meta.requiresPreviousPower && !runtime_.powerKnown) {
        if(static_cast<uint32_t>(millis()-lastRxLog_)>1000) {lastRxLog_=millis();emit("POWER_SYNC_REQUIRED","Giao thức cần trạng thái bật/tắt trước đó. Quan sát máy rồi dùng sync on/off; một mã toggle đơn lẻ không cho biết chắc trạng thái.");}
        return;
      }
      runtime_.desired=capture_.sample.state;runtime_.powerKnown=1;
      runtime_.targetKnown=runtime_.desired.mode==Mode::Cool && runtime_.desired.celsius;
      canVerify_=false;
      if(static_cast<uint32_t>(millis()-lastRxLog_)>1000) {lastRxLog_=millis();emit("REMOTE_STATE_OBSERVED","Đã đọc trạng thái remote của hồ sơ đang chọn. Đây là trạng thái lệnh, không phải phản hồi của điều hòa.");}
    }
  }
  delay(1);
}
bool SmartIrApp::setupStart(uint8_t slot,const char *selector,const char *name,uint8_t startTemperature) {
  if(setupBusy()) {emit("SETUP_BUSY","Đang thiết lập hoặc còn hồ sơ chưa lưu. Lưu lại hoặc dùng learn cancel trước khi tạo hồ sơ khác.");return false;}
  if(!files_.ready()) {emit("STORAGE_NOT_READY","Khởi tạo bộ nhớ hồ sơ trước khi học: storage init CONFIRM.");return false;}
  if(slot>=kProfileSlots || startTemperature<kAppMin || startTemperature+2>kAppMax || !selector || !*selector || strlen(selector)>=sizeof(setupSelector_) || !name || !*name || strlen(name)>=sizeof(setupName_)) {
    emit("SETUP_ARGUMENTS","Ô hồ sơ từ 0 đến 7; chọn hãng/mã trong catalog; tên tối đa 47 byte.");return false;
  }
  setupSlot_=slot;snprintf(setupSelector_,sizeof(setupSelector_),"%s",selector);
  setupStartTemperature_=startTemperature;
  learningCapture_=LearningCaptureDiagnostics{};
  snprintf(setupName_,sizeof(setupName_),"%s",name);remoteChoice_=true;draftSaved_=false;
  wizard_.cancel();discovery_.cancel();canVerify_=false;runtime_.targetKnown=runtime_.powerKnown=0;
  emit("REMOTE_CHOICE","Bạn còn remote gốc không? Gõ setup remote yes để học, hoặc setup remote no để tìm bộ mã theo hãng/dòng máy.");return true;
}
bool SmartIrApp::setupRemote(bool hasRemote) {
  if(!remoteChoice_) {emit("DEVICE_REQUIRED","Chọn hãng/dòng máy bằng setup start trước.");return false;}
  if(hasRemote) {
    // Unknown brands can be explicitly learned through automatic protocol detection.
    const char *selector=catalogHasSelector(setupSelector_) || !strcmp(setupSelector_,"auto") ? setupSelector_:"auto";
    if(!wizard_.begin(setupSlot_,selector,setupName_,millis(),setupStartTemperature_)) {emit("LEARN_START_FAILED","Chưa bắt đầu học được; kiểm tra tên hãng/mã và tên hồ sơ.");return false;}
    snprintf(draft_.meta.deviceHint,sizeof(draft_.meta.deviceHint),"%s",setupSelector_);
    remoteChoice_=false;prompt();return true;
  }
  if(!discovery_.begin(setupSlot_,setupSelector_,setupName_,protocolAvailable)) {
    emit("NO_CATALOG_CANDIDATE","Chưa có bộ mã phát phù hợp với dòng máy đã nhập. Cần model rõ hơn hoặc remote để học; không tự gán mã khác hãng.");return false;
  }
  remoteChoice_=false;discoveryPrompt();return true;
}
void SmartIrApp::prompt() {
  char text[224];const int temp=lroundf(wizard_.expectedTemperature());
  const char *code="LEARN_PROMPT";
  switch(wizard_.step()) {
    case Step::Prepare:snprintf(text,sizeof(text),"Chuẩn bị remote: COOL, %d°C; quạt AUTO nếu có. Bot đọc mức quạt thực tế ở lệnh bật. Tắt bằng OFF/POWER, hướng vào đầu thu cách 0,5–1 m, rồi gõ learn ready.",temp);break;
    case Step::On:snprintf(text,sizeof(text),"Bấm nút bật làm mát: COOL nếu có nút COOL riêng, hoặc POWER/ON. Không bấm nút ON/OFF trong TIMER. Bấm một lần, không giữ.");break;
    case Step::Up1:case Step::Up2:snprintf(text,sizeof(text),"Bấm tăng nhiệt độ một lần để màn hình remote hiện %d°C. Giữ COOL và mức quạt %s đã đọc ở lệnh bật.",temp,fanName(wizard_.expectedFan()));break;
    case Step::Down1:case Step::Down2:snprintf(text,sizeof(text),"Bấm giảm nhiệt độ một lần để màn hình remote hiện %d°C. Giữ COOL và mức quạt %s đã đọc ở lệnh bật.",temp,fanName(wizard_.expectedFan()));break;
    case Step::FanChoice:code="LEARN_FAN_CHOICE";snprintf(text,sizeof(text),"Đã đối chiếu tăng/giảm. Học quạt thêm: learn fans. Bỏ qua quạt: learn skip.");break;
    case Step::FanLow:case Step::FanMedium:case Step::FanHigh:case Step::FanAuto: {
      const char *speed=wizard_.step()==Step::FanLow ? "THẤP":wizard_.step()==Step::FanMedium ? "VỪA":wizard_.step()==Step::FanHigh ? "CAO":"AUTO";
      snprintf(text,sizeof(text),"Bấm FAN đến mức %s, giữ nhiệt độ %d°C và COOL. Nếu có nhiều nấc, bấm chậm đến đúng mức.",speed,temp);break;
    }
    case Step::Off:snprintf(text,sizeof(text),"Bấm nút tắt OFF riêng hoặc POWER tùy remote, không dùng OFF trong TIMER. Hồ sơ cũ chỉ được thay sau khi học xong và lưu thành công.");break;
    default:snprintf(text,sizeof(text),"Luồng học đã dừng; gõ status để xem trạng thái.");break;
  }
  emit(code,text);
}
void SmartIrApp::learned(const LearnResult &r) {
  if(r.code==LearnCode::Waiting) return;
  if(r.code==LearnCode::Rejected) {
    // Keep the timeout/preparation event visible instead of replacing it with
    // not_ready each time a remote is pressed while the wizard is paused.
    if(r.reason==Reject::NotReady) return;
    if(static_cast<uint32_t>(millis()-lastRxLog_)<1000) return;
    lastRxLog_=millis();char text[224];
    snprintf(text,sizeof(text),"Chưa nhận đúng mẫu: %s. Vẫn chờ bước %s, nhiệt độ dự kiến %.0f°C. Kiểm tra nguồn/đầu thu nếu lặp lại.",rejectCode(r.reason),stepCode(r.step),wizard_.expectedTemperature());
    emit("LEARN_REJECTED",text);return;
  }
  if(r.code==LearnCode::NeedsRawConfirmation) {
    emit("RAW_CONFIRM_REQUIRED","Chưa giải mã được trạng thái. Chỉ gõ learn accept nếu màn hình remote đúng bước yêu cầu; learn reject để thu lại. RAW chỉ phát lại trạng thái đã thu.");return;
  }
  if(r.code==LearnCode::Completed) {ir_.prepareCoolix(draft_);saveDraft(false);return;}
  prompt();
}
bool SmartIrApp::saveDraft(bool fromDiscovery) {
  if(draftSaved_) {emit("PROFILE_ALREADY_SAVED","Hồ sơ này đã được lưu.");return true;}
  if((!fromDiscovery && wizard_.step()!=Step::Complete) || (fromDiscovery && discovery_.state()!=DiscoveryState::Matched)) return false;
  if(!store_.save(draft_)) {emit("PROFILE_SAVE_FAILED","Chưa lưu được hồ sơ; dữ liệu cũ vẫn còn. Kiểm tra bộ nhớ rồi gõ learn save hoặc discover save để thử lưu lại.");return false;}
  active_=draft_;hasProfile_=true;runtime_=RuntimeState{};
  runtime_.desired=active_.meta.baseline;runtime_.desired.power=fromDiscovery;
  runtime_.powerKnown=1;runtime_.targetKnown=1;canVerify_=false;draftSaved_=true;
  if(preferencesReady_) preferences_.putUChar("selected",active_.meta.slot);
  emit(fromDiscovery ? "PROFILE_MATCHED_SAVED":"PROFILE_LEARNED_SAVED",
       fromDiscovery ? "Đã lưu cấu hình người dùng xác nhận bật được máy. Nhiệt độ/quạt cần thử riêng; không phát thêm tự động.":
       "Đã lưu hồ sơ qua mất điện. Các mẫu đã học chưa phải xác nhận máy nhận lệnh. Hướng LED vào điều hòa và thử từng lệnh rồi xác nhận.");
  return true;
}
bool SmartIrApp::selectProfile(uint8_t slot) {
  if(setupBusy()) {emit("SETUP_BUSY","Dừng thiết lập trước khi đổi hồ sơ.");return false;}
  if(!store_.load(slot,draft_)) {emit("PROFILE_NOT_FOUND","Không đọc được hồ sơ hợp lệ ở ô đã chọn.");return false;}
  if(hasProfile_ && active_.meta.slot==slot && active_.meta.generation==draft_.meta.generation) {
    emit("PROFILE_SELECTED","Hồ sơ này đang được sử dụng.");return true;
  }
  if (occupancy_.enabled) stopOccupancy(OccupancyControl::Reason::ProfileChanged);
  active_=draft_;
  hasProfile_=true;runtime_=RuntimeState{};canVerify_=false;
  if(preferencesReady_) preferences_.putUChar("selected",slot);
  emit("PROFILE_SELECTED","Đã chọn hồ sơ. Chưa biết trạng thái máy sau khởi động; nhập nhiệt độ tuyệt đối hoặc đồng bộ trạng thái khi cần.");return true;
}
bool SmartIrApp::deleteProfile(uint8_t slot,uint32_t generation,const char *name) {
  if(setupBusy()) {emit("SETUP_BUSY","Dừng hoặc lưu phiên học trước khi xóa hồ sơ.");return false;}
  ProfileMeta current;
  if(!store_.metadata(slot,current)) {emit("PROFILE_NOT_FOUND","Hồ sơ này không còn tồn tại.");return false;}
  if(current.generation!=generation || !name || strcmp(current.name,name)) {
    emit("PROFILE_CHANGED","Hồ sơ đã thay đổi. Tải lại danh sách và chọn đúng hồ sơ cần xóa.");return false;
  }
  if(!store_.remove(slot)) {emit("PROFILE_DELETE_FAILED","Chưa xóa được hồ sơ.");return false;}
  if(hasProfile_ && active_.meta.slot==slot) {
    hasProfile_=false;runtime_=RuntimeState{};canVerify_=false;
    if(preferencesReady_) preferences_.putUChar("selected",255);
  }
  emit("PROFILE_DELETED","Đã xóa hồ sơ đã chọn. Bạn có thể tạo hồ sơ mới ở ô trống.");return true;
}
bool SmartIrApp::execute(const Command &c,CommandReply *reply) {
  if (occupancy_.enabled) stopOccupancy(OccupancyControl::Reason::Manual);
  return sendCommand(c, reply);
}

bool SmartIrApp::sendCommand(const Command &c,CommandReply *reply,int autoPeople,bool handTest) {
  const RuntimeState before = runtime_;
  CommandReply result;
  if(setupBusy()) result.code="setup_in_progress";
  else if(!hasProfile_) result.code="no_active_profile";
  else {
    CommandPlan plan;
    const auto error=planCommand(active_,runtime_,c,&plan);
    if(error!=PlanError::None) result.code=planErrorCode(error);
    else if(!ir_.send(active_,runtime_,plan,c)) result.code="ir_send_not_supported_or_invalid";
    else {
      runtime_.desired=plan.desired;runtime_.targetKnown=runtime_.powerKnown=1;
      if(c.action==Action::PowerOn && active_.meta.evidenceSource==2) runtime_.targetKnown=0;
      lastCommand_=c;lastPlan_=plan;canVerify_=true;
      result.ok=result.irSent=true;result.code="sent";result.sequence=++txSequence_;
      if (autoPeople < 0) occupancy_.noteManualIr(millis());
      emit("IR_SENT","Đã gửi một lệnh IR. Quan sát điều hòa; thiết bị không có phản hồi xác nhận từ máy. Chưa phát lệnh tiếp theo.");
    }
  }
  if(!result.ok) emit(result.code,!strcmp(result.code,"previous_power_unknown") ?
      "Chưa biết máy đang bật/tắt cho giao thức này. Quan sát máy rồi gõ sync on hoặc sync off; lệnh đồng bộ không phát IR.":
      !strcmp(result.code,"target_unknown") ? "Chưa biết nhiệt độ mục tiêu. Nhập temp 25 trước khi dùng temp + hoặc temp -.":
      !strcmp(result.code,"raw_combination_not_learned") ? "Chưa học đúng tổ hợp nhiệt độ/quạt này. RAW không tự ghép hay suy ra mã mới.":
      "Lệnh chưa được thực hiện. Xem mã lỗi và status; chưa phát IR.");
  if (files_.ready())
    recordClimateCommand(c, autoPeople >= 0, handTest, result.irSent, autoPeople,
                         hasProfile_ ? active_.meta.slot : -1, before, runtime_);
  if(reply) *reply=result;
  return result.ok;
}

bool SmartIrApp::saveOccupancyEnabled(bool enabled) {
  if (enabled == rememberOccupancy_) return true;
  if (!preferencesReady_ || !preferences_.putBool("door-auto-on", enabled)) return false;
  rememberOccupancy_ = enabled;
  return true;
}

void SmartIrApp::stopOccupancy(OccupancyControl::Reason reason) {
  occupancy_.stop(reason);
  saveOccupancyEnabled(false);
}

const char *SmartIrApp::configureOccupancy(const OccupancyPolicy &policy,bool enable,bool savePolicy) {
  if (!policy.valid()) return "Kiểm tra ngưỡng số người, nhiệt độ (17–30°C) và thời gian chờ.";
  if (enable) {
    if (setupBusy() || !hasProfile_) return "Chọn hồ sơ điều hòa và hoàn tất thiết lập trước khi bật tự động.";
    const auto door = peopleOccupancy();
    if (door.handTest && !occupancy_.enabled && (!door.ready || !door.countValid || !door.clear))
      return "Để A/B trống và xác nhận số người trước khi bật AUTO.";
    CommandPlan plan;
    for (int temp : {policy.smallTemp, policy.mediumTemp, policy.largeTemp}) {
      const auto error = planCommand(active_, runtime_, {Action::SetTemp, temp}, &plan);
      if (error == PlanError::PreviousPowerUnknown) return "Đồng bộ trạng thái bật/tắt thực tế của máy trước khi bật tự động.";
      if (error != PlanError::None) return "Hồ sơ chưa hỗ trợ đủ ba mức nhiệt với quạt hiện tại. Kiểm tra hồ sơ hoặc sửa quy tắc.";
    }
    if (policy.emptyOff && planCommand(active_, runtime_, {Action::PowerOff}, &plan) != PlanError::None)
      return "Hồ sơ chưa phát được lệnh tắt. Kiểm tra hồ sơ hoặc bỏ tùy chọn tự tắt.";
  }
  if (savePolicy && (!preferencesReady_ || preferences_.putBytes("door-auto-v1", &policy, sizeof(policy)) != sizeof(policy)))
    return "Không lưu được quy tắc trên ESP32. Thử lại sau khi kiểm tra bộ nhớ.";
  if (!saveOccupancyEnabled(enable && !peopleOccupancy().handTest))
    return "Không lưu được trạng thái AUTO trên ESP32.";
  occupancy_.policy = policy;
  if (enable) {
    occupancySlot_ = active_.meta.slot;
    occupancyGeneration_ = active_.meta.generation;
    occupancy_.arm();
  } else occupancy_.stop(OccupancyControl::Reason::Off);
  return nullptr;
}

int SmartIrApp::minimumCoolingTarget(int people) const {
  if (!hasProfile_) return kAppMin;
  return active_.meta.backend == Backend::RawOnly ? occupancy_.policy.baseTemperature(people) : active_.meta.minTemp;
}

int SmartIrApp::coolingTarget(int people) const {
  const int target = occupancy_.coolingTarget(people, roomCoolingTemperature(), minimumCoolingTarget(people));
  if (hasProfile_ && active_.meta.backend != Backend::RawOnly && target > active_.meta.maxTemp)
    return active_.meta.maxTemp;
  return target;
}

void SmartIrApp::occupancyTick() {
  if (awaitingRoomReturn()) {
    const auto door = peopleOccupancy();
    recordRoomReturn(!door.handTest && door.ready && door.countValid, door.count,
                     hasProfile_ ? active_.meta.slot : -1);
  }
  if (!occupancy_.enabled) return;
  if (!hasProfile_ || setupBusy() || active_.meta.slot != occupancySlot_ || active_.meta.generation != occupancyGeneration_) {
    stopOccupancy(OccupancyControl::Reason::ProfileChanged);
    return;
  }
  const auto door = peopleOccupancy();
  const auto radar = !door.handTest && door.countValid && door.count == 0 ? radarSensorReading() : RadarReading{};
  const uint32_t now = millis();
  Command command{Action::PowerOff};
  if (!occupancy_.evaluate(door, radar, runtime_, now, command,
                           roomCoolingTemperature(), minimumCoolingTarget(door.count))) return;
  const bool sent = sendCommand(command, nullptr, door.count, door.handTest);
  occupancy_.result(sent, millis(), door.handTest);
  if (sent) emit("DOOR_AUTO_IR_SENT", "AUTO theo số người và nhiệt độ phòng đã phát IR. Điều hòa chưa gửi phản hồi xác nhận.");
  else saveOccupancyEnabled(false);
}

String SmartIrApp::occupancyJson() const {
  const auto &p = occupancy_.policy;
  char json[768];
  snprintf(json, sizeof(json),
      "{\"enabled\":%s,\"adaptive_cooling\":true,\"occupancy_priority\":true,\"temperature_cooldown_seconds\":%u,"
      "\"manual_handoff_cooldown_seconds\":%u,"
      "\"reason\":\"%s\",\"room_count\":%d,\"target_temperature\":%d,\"wait_seconds\":%lu,"
      "\"policy\":{\"small_max\":%u,\"medium_max\":%u,\"small_temp\":%u,\"medium_temp\":%u,\"large_temp\":%u,"
      "\"stable_seconds\":%u,\"cooldown_seconds\":%u,\"empty_seconds\":%u,\"empty_off\":%s}}",
      occupancy_.enabled ? "true" : "false", unsigned(kTemperatureCooldownSeconds),
      unsigned(kManualToAutoCooldownSeconds),
      occupancy_.reasonText(), occupancy_.count, occupancy_.target,
      static_cast<unsigned long>(occupancy_.waitingSeconds), p.smallMax, p.mediumMax, p.smallTemp, p.mediumTemp,
      p.largeTemp, p.stableSeconds, p.cooldownSeconds, p.emptySeconds, p.emptyOff ? "true" : "false");
  return String(json);
}

void SmartIrApp::discoveryPrompt() {
  char text[224];
  if(discovery_.state()==DiscoveryState::Prepare) {
    emit("DISCOVERY_PREPARE","Cấp điện và để điều hòa đang tắt; hướng LED vào mắt nhận. Xác nhận máy đang tắt bằng discover ready off. Chưa có IR nào được phát.");return;
  }
  if(discovery_.state()==DiscoveryState::Feedback) {
    emit("DISCOVERY_FEEDBACK","Máy đã bật chưa? discover yes = đã bật; discover no = chưa nhận; discover retry = kiểm tra lại máy đang tắt rồi thử cùng cấu hình. Không tự chạy tiếp.");return;
  }
  if(discovery_.state()==DiscoveryState::Exhausted) {
    emit("DISCOVERY_EXHAUSTED","Đã hết ứng viên trong phạm vi đã chọn. Cần model rõ hơn, kiểm tra mạch phát, hoặc remote để học. Chưa có hồ sơ được xác nhận.");return;
  }
  const auto *entry=discovery_.candidate();
  if(!entry) return;
  if(draft_.meta.carrierHz)
    snprintf(text,sizeof(text),"Ứng viên %u/%u: %s, model %d, tần số yêu cầu %u Hz, duty %u%%. Gõ discover try để phát đúng một lệnh ON.",discovery_.trial(),discovery_.totalTrials(),entry->id,entry->model,draft_.meta.carrierHz,draft_.meta.duty);
  else snprintf(text,sizeof(text),"Ứng viên %u/%u: %s, model %d, cấu hình sóng mang của giao thức. Gõ discover try để phát đúng một lệnh ON.",discovery_.trial(),discovery_.totalTrials(),entry->id,entry->model);
  emit("DISCOVERY_CANDIDATE",text);
}
bool SmartIrApp::discoveryTry() {
  if(!discovery_.canTry()) {emit("DISCOVERY_NOT_READY","Xác nhận đang tắt hoặc trả lời lần thử trước trước khi phát tiếp.");return false;}
  RuntimeState previous;previous.desired=draft_.meta.baseline;previous.desired.power=0;previous.powerKnown=1;
  CommandPlan plan;plan.desired=draft_.meta.baseline;plan.desired.power=1;
  const bool sent=ir_.send(draft_,previous,plan,{Action::PowerOn});
  if(!sent) {emit("DISCOVERY_SEND_FAILED","Bộ mã chưa phát được; chưa coi là đã thử thành công. Có thể hủy và kiểm tra cấu hình.");return false;}
  occupancy_.noteManualIr(millis());
  discovery_.markSent();++txSequence_;discoveryPrompt();return true;
}
void SmartIrApp::showProfile(const Profile &p,bool raw) {
  if(!Serial) return;
  Serial.printf("{\"type\":\"%s\",\"schema\":%u,\"slot\":%u,\"name\":",raw?"profile_export":"profile",p.meta.schema,p.meta.slot);jsonString(p.meta.name);
  Serial.print(F(",\"device_hint\":"));jsonString(p.meta.deviceHint);
  Serial.print(F(",\"catalog_id\":"));jsonString(p.meta.catalogId);
  Serial.printf(",\"protocol\":\"%s\",\"protocol_id\":%d,\"model\":%d,\"model_inferred\":%s,\"backend\":\"%s\",\"stage\":\"%s\",\"evidence_source\":%u,\"carrier_measured\":false,\"carrier_hz\":%u,\"duty\":%u,\"temp_min\":%d,\"temp_max\":%d,\"fan_mask\":%u,\"learned_temps\":%lu,\"learned_fans\":%u,\"verified_power\":%u,\"verified_temps\":%lu,\"verified_fans\":%u,\"verification_origin\":%u,\"generation\":%lu,\"sample_count\":%u",
    typeToString(static_cast<decode_type_t>(p.meta.protocol)).c_str(),p.meta.protocol,p.meta.model,p.meta.modelInferred?"true":"false",backendName(p.meta.backend),stageName(p.meta.stage),p.meta.evidenceSource,
    p.meta.carrierHz,p.meta.duty,p.meta.minTemp,p.meta.maxTemp,p.meta.fanMask,static_cast<unsigned long>(p.meta.learnedTemperatures),p.meta.learnedFans,
    p.meta.verifiedPower,static_cast<unsigned long>(p.meta.verifiedTemperatures),p.meta.verifiedFans,p.meta.verificationOrigin,static_cast<unsigned long>(p.meta.generation),p.meta.sampleCount);
  Serial.printf(",\"prior_temperature_adjustment_confirmed\":%s",p.meta.priorTemperatureAdjustmentConfirmed?"true":"false");
  if(raw) {
    Serial.print(F(",\"samples\":["));
    for(uint8_t i=0;i<p.meta.sampleCount;++i) {
      const auto &s=p.samples[i];if(i) Serial.print(',');
      Serial.printf("{\"tag\":%u,\"power\":%s,\"degrees\":%.2f,\"fan\":\"%s\",\"semantic\":%s,\"user_labelled\":%s,\"wire_protocol\":%d,\"bits\":%u,\"value_hex\":\"%llX\",\"raw_hash\":\"%08lX\",\"raw_us\":[",
        static_cast<unsigned>(s.tag),s.state.power?"true":"false",s.state.degrees,fanName(s.state.fan),s.semantic?"true":"false",s.userLabelled?"true":"false",s.wireProtocol,s.bits,
        static_cast<unsigned long long>(s.value),static_cast<unsigned long>(s.hash));
      for(uint16_t j=0;j<s.rawCount;++j) {if(j) Serial.print(',');Serial.print(s.raw[j]);}
      Serial.print(F("]}"));
    }
    Serial.print(']');
  }
  Serial.println('}');
}
void SmartIrApp::showStatus() {
  if(!Serial) return;
  Serial.printf("{\"type\":\"status\",\"firmware\":\"smartir-multi-ac-3.0\",\"storage_ready\":%s,\"active_slot\":%d,\"learning\":%s,\"learning_step\":\"%s\",\"discovering\":%s,\"tx_sequence\":%lu,\"target_known\":%s,\"previous_power_known\":%s,\"target\":{\"power\":%s,\"temperature\":%.1f,\"fan\":\"%s\"},\"physical_acknowledged\":false,\"wifi_integrated\":true,\"oled_integrated\":%s}\n",
    files_.ready()?"true":"false",hasProfile_?active_.meta.slot:-1,wizard_.active()?"true":"false",stepCode(wizard_.step()),discovery_.active()?"true":"false",static_cast<unsigned long>(txSequence_),
    runtime_.targetKnown?"true":"false",runtime_.powerKnown?"true":"false",runtime_.desired.power?"true":"false",runtime_.desired.degrees,fanName(runtime_.desired.fan),
    statusDisplayReady()?"true":"false");
  if(hasProfile_) showProfile(active_,false);
}
void SmartIrApp::showProfiles() {
  if(!Serial) return;
  for(uint8_t slot=0;slot<kProfileSlots;++slot) {
    ProfileMeta m;
    if(store_.metadata(slot,m)) {
      Serial.printf("{\"type\":\"profile_summary\",\"slot\":%u,\"name\":",slot);jsonString(m.name);
      Serial.printf(",\"stage\":\"%s\",\"protocol_id\":%d,\"model\":%d}\n",stageName(m.stage),m.protocol,m.model);
    }
  }
}
void SmartIrApp::showCatalog(const char *selector) {
  if(!Serial) return;
  size_t count;const auto *list=catalog(&count);
  for(size_t i=0;i<count;++i) if(!selector || catalogSelectorMatches(selector,list[i])) {
    const auto &c=list[i];
    Serial.print(F("{\"type\":\"catalog\",\"id\":"));jsonString(c.id);Serial.print(F(",\"brand\":"));jsonString(c.brand);
    Serial.print(F(",\"model_hint\":"));jsonString(c.modelHint);
    Serial.printf(",\"protocol\":\"%s\",\"model\":%d,\"native_supported\":%s,\"verified_on_this_device\":false,\"source_file\":\"%s\"}\n",
                  typeToString(static_cast<decode_type_t>(c.protocol)).c_str(),c.model,ir_.nativeSupported(c.protocol)?"true":"false",c.sourceFile);
  }
}
void SmartIrApp::verify(const char *feature,bool success) {
  const char *expected=lastPlan_.feature==Feature::Power ? "power":lastPlan_.feature==Feature::Temperature ? "temp":"fan";
  if(setupBusy() || !hasProfile_ || !canVerify_ || strcmp(feature,expected)) {emit("VERIFY_NOT_APPLICABLE","Chỉ xác nhận chức năng của lệnh IR vừa phát cho hồ sơ đang chọn.");return;}
  canVerify_=false;
  if(!success) {emit("DEVICE_DID_NOT_RESPOND","Đã ghi nhận người dùng báo máy chưa nhận đúng. Không đánh dấu chức năng này đã kiểm chứng.");return;}
  if(lastPlan_.feature==Feature::Power) active_.meta.verifiedPower|=lastCommand_.action==Action::PowerOn ? 1:2;
  else if(lastPlan_.feature==Feature::Temperature) active_.meta.verifiedTemperatures|=tempBit(lroundf(lastPlan_.desired.degrees));
  else active_.meta.verifiedFans|=fanBit(lastPlan_.desired.fan);
  active_.meta.verificationOrigin=1;
  active_.meta.verifiedFeatures=(active_.meta.verifiedPower?1:0)|(active_.meta.verifiedTemperatures?2:0)|(active_.meta.verifiedFans?4:0);
  const uint32_t t=active_.meta.verifiedTemperatures;
  if(active_.meta.verifiedPower==3 && t && (t&(t-1))) active_.meta.stage=Stage::Verified;
  if(!store_.save(active_)) emit("VERIFY_SAVE_FAILED","Đã nhận xác nhận nhưng chưa lưu được; kiểm tra bộ nhớ hồ sơ.");
  else emit("USER_VERIFIED_SAVED","Đã lưu xác nhận của người dùng cho lệnh vừa thử. Các chức năng khác giữ trạng thái kiểm chứng riêng.");
}
void SmartIrApp::cancelSetup() {
  wizard_.cancel();discovery_.cancel();remoteChoice_=false;
  canVerify_=false;runtime_.targetKnown=runtime_.powerKnown=0;
  emit("SETUP_CANCELLED","Đã hủy thiết lập; hồ sơ đã lưu giữ nguyên. Không phát thêm IR. Trạng thái mục tiêu cần được đồng bộ lại khi điều khiển.");
}
void SmartIrApp::handleLine(char *line) {
  char *args[16];int n=0;char *save=nullptr;
  for(char *token=strtok_r(line," \t",&save);token;token=strtok_r(nullptr," \t",&save)) {
    if(n==16) {emit("TOO_MANY_ARGUMENTS","Lệnh có quá nhiều phần.");return;}args[n++]=token;
  }
  if(!n) return;
  if (n == 2 && !strcmp(args[0], "auto")) {
    if (!strcmp(args[1], "status")) {
      if (Serial) Serial.println(occupancyJson());
    } else if (!strcmp(args[1], "on") || !strcmp(args[1], "off")) {
      const char *error = configureOccupancy(occupancy_.policy, !strcmp(args[1], "on"), false);
      emit(error ? "DOOR_AUTO_ERROR" : "DOOR_AUTO_UPDATED", error ? error : occupancy_.reasonText());
    } else emit("INPUT_INVALID", "Dùng auto on, auto off hoặc auto status.");
    return;
  }
  int a=0,b=0,c=0;
  if(n==4 && !strcmp(args[0],"profile") && !strcmp(args[1],"recover") && number(args[2],0,7,&a) && !strcmp(args[3],"CONFIRM")) {
    if(setupBusy()) {emit("SETUP_BUSY","Dừng thiết lập trước khi khôi phục hồ sơ đã lưu.");return;}
    if(!store_.load(a,draft_) || !ir_.recoverProfile(draft_)) {
      emit("PROFILE_RECOVERY_NOT_PROVEN","Chưa có đủ hai mức ON và OFF giải mã đúng checksum để khôi phục. Hồ sơ cũ giữ nguyên.");return;
    }
    if(!store_.save(draft_)) {emit("PROFILE_RECOVERY_SAVE_FAILED","Chưa lưu được bản khôi phục; bản hồ sơ cũ vẫn còn.");return;}
    if(hasProfile_ && active_.meta.slot==a) {active_=draft_;runtime_=RuntimeState{};canVerify_=false;}
    emit("PROFILE_RECOVERED","Đã khôi phục DAIKIN152 từ các mẫu đủ khung và đúng checksum. Mẫu thiếu được loại khỏi bản native. Chưa xác nhận phản ứng điều hòa.");return;
  }
  if(n==1 && !strcmp(args[0],"network")) {
    const auto ip = boardNetworkAddress();
    const auto mode = boardNetwork();
    if(Serial) Serial.printf("{\"type\":\"network\",\"connected\":%s,\"ip\":\"%s\",\"mode\":\"%s\"}\n",
      ip != IPAddress() ? "true" : "false",ip.toString().c_str(),
      mode == BoardNetwork::Station ? "station" : mode == BoardNetwork::AccessPoint ? "access_point" :
      mode == BoardNetwork::Connecting ? "connecting" : mode == BoardNetwork::Unavailable ? "unavailable" : "disabled");
    return;
  }
  if(n==1 && !strcmp(args[0],"help")) {
    if(Serial) Serial.println(F("catalog [brand/model/id] | storage init CONFIRM | setup start SLOT SELECTOR NAME | setup remote yes/no | learn ready/retry/fans/skip/accept/reject/cancel/save/status | discover ready off | discover try/yes/no/retry/cancel/save/status | profiles | profile select/show/export/delete SLOT [CONFIRM] | profile import-funiki SLOT | profile raw-config SLOT HZ DUTY | power on/off | temp N/+/- | fan auto/low/medium/high | sync on/off | verify power/temp/fan yes/no | status"));
    return;
  }
  if(n==1 && !strcmp(args[0],"status")) {showStatus();return;}
  if(n==1 && !strcmp(args[0],"i2c")) {printRoomI2cStatus();return;}
  if(!strcmp(args[0],"catalog") && n<=2) {showCatalog(n==2?args[1]:nullptr);return;}
  if(n==3 && !strcmp(args[0],"storage") && !strcmp(args[1],"init") && !strcmp(args[2],"CONFIRM")) {
    if(setupBusy()) {emit("SETUP_BUSY","Dừng thiết lập trước khi khởi tạo bộ nhớ.");return;}
    const bool initialized=files_.initialize();
    emit(initialized?"STORAGE_READY":"STORAGE_INIT_FAILED",initialized?"Bộ nhớ sẵn sàng. Chọn hãng/dòng máy với catalog rồi setup start.":"Không khởi tạo được. Chọn bảng phân vùng có FFat và nạp lại theo hướng dẫn.");return;
  }
  if(n>=5 && !strcmp(args[0],"setup") && !strcmp(args[1],"start") && number(args[2],0,7,&a)) {
    char name[48];if(joinedName(args,4,n,name,sizeof(name))) setupStart(a,args[3],name);
    else emit("INVALID_NAME","Tên hồ sơ trống hoặc dài quá 47 byte.");return;
  }
  if(n==3 && !strcmp(args[0],"setup") && !strcmp(args[1],"remote") && (!strcmp(args[2],"yes") || !strcmp(args[2],"no"))) {setupRemote(!strcmp(args[2],"yes"));return;}
  if(n==2 && !strcmp(args[0],"learn")) {
    if(!strcmp(args[1],"cancel")) {cancelSetup();return;}
    if(!strcmp(args[1],"ready") || !strcmp(args[1],"retry")) {
      if(wizard_.ready(millis())) {ir_.clearCapture();prompt();}
      else emit("LEARN_NOT_READY","Bắt đầu thu ở bước chuẩn bị hoặc khi đang tạm dừng.");
      return;
    }
    if(!strcmp(args[1],"reposition")) {
      if(wizard_.pauseForReposition()) emit("LEARN_REPOSITION", "Đã tạm dừng thu để đưa remote về trạng thái trước đó.");
      else emit("LEARN_NOT_READY", "Chỉ chuẩn bị thu lại khi đang học một mẫu remote.");
      return;
    }
    if(!strcmp(args[1],"fans") || !strcmp(args[1],"skip")) {if(wizard_.chooseFans(!strcmp(args[1],"fans"),millis())) prompt();else emit("LEARN_NOT_READY","Chưa đến bước chọn học quạt.");return;}
    if(!strcmp(args[1],"accept")) {learned(wizard_.acceptRaw(millis()));return;}
    if(!strcmp(args[1],"reject")) {wizard_.discardRaw();prompt();return;}
    if(!strcmp(args[1],"save")) {if(!saveDraft(false)) emit("LEARN_NOT_COMPLETE","Chưa học xong để lưu.");return;}
    if(!strcmp(args[1],"status")) {prompt();return;}
  }
  if(n>=2 && !strcmp(args[0],"discover")) {
    if(n==3 && !strcmp(args[1],"ready") && !strcmp(args[2],"off")) {if(discovery_.readyOff()) discoveryPrompt();else emit("DISCOVERY_NOT_READY","Chưa ở bước xác nhận máy đang tắt.");return;}
    if(n==2 && !strcmp(args[1],"try")) {discoveryTry();return;}
    if(n==2 && (!strcmp(args[1],"yes") || !strcmp(args[1],"no"))) {
      if(!discovery_.feedback(!strcmp(args[1],"yes"))) emit("DISCOVERY_NOT_READY","Chưa có lần phát đang chờ phản hồi.");
      else if(discovery_.state()==DiscoveryState::Matched) saveDraft(true);else discoveryPrompt();return;
    }
    if(n==2 && !strcmp(args[1],"retry")) {if(discovery_.retry()) discoveryPrompt();else emit("DISCOVERY_NOT_READY","Chưa có lần thử để lặp lại.");return;}
    if(n==2 && !strcmp(args[1],"cancel")) {cancelSetup();return;}
    if(n==2 && !strcmp(args[1],"save")) {if(!saveDraft(true)) emit("DISCOVERY_NOT_COMPLETE","Chưa có ứng viên được xác nhận để lưu.");return;}
    if(n==2 && !strcmp(args[1],"status")) {discoveryPrompt();return;}
  }
  if(n==1 && !strcmp(args[0],"profiles")) {showProfiles();return;}
  if(n>=3 && !strcmp(args[0],"profile") && number(args[2],0,7,&a)) {
    if(setupBusy()) {emit("SETUP_BUSY","Lưu hoặc hủy thiết lập trước khi thao tác hồ sơ.");return;}
    if(n==3 && !strcmp(args[1],"select")) {selectProfile(a);return;}
    if(n==3 && (!strcmp(args[1],"show") || !strcmp(args[1],"export"))) {
      if(store_.load(a,draft_)) showProfile(draft_,!strcmp(args[1],"export"));else emit("PROFILE_NOT_FOUND","Không có hồ sơ hợp lệ ở ô này.");return;
    }
    if(n==3 && !strcmp(args[1],"import-funiki")) {
      makeFactoryFuniki(draft_,a);
      if(store_.save(draft_)) {selectProfile(a);emit("FUNIKI_IMPORTED","Đã nhập mẫu Funiki đã dùng ở phiên trước. Xác nhận trước đây là dữ liệu nhập lại; bản đa hồ sơ vẫn cần thử trên thiết bị.");}
      else emit("PROFILE_SAVE_FAILED","Chưa nhập được; kiểm tra bộ nhớ.");return;
    }
    if(n==4 && !strcmp(args[1],"delete") && !strcmp(args[3],"CONFIRM")) {
      ProfileMeta meta;
      if(store_.metadata(a,meta)) deleteProfile(a,meta.generation,meta.name);
      else emit("PROFILE_NOT_FOUND","Không có hồ sơ hợp lệ ở ô này.");return;
    }
    if(n==5 && !strcmp(args[1],"raw-config") && number(args[3],20000,60000,&b) && number(args[4],10,50,&c)) {
      if(!store_.load(a,draft_) || draft_.meta.backend!=Backend::RawOnly) {emit("RAW_PROFILE_REQUIRED","Chỉ đặt raw-config cho hồ sơ RAW.");return;}
      draft_.meta.carrierHz=b;draft_.meta.duty=c;draft_.meta.rawCarrierConfigured=1;
      if(store_.save(draft_)) {if(hasProfile_ && active_.meta.slot==a) selectProfile(a);emit("RAW_CONFIG_SAVED","Đã lưu tần số/duty yêu cầu. Đây không phải tần số đo được từ remote; cần thử và xác nhận.");}
      else emit("PROFILE_SAVE_FAILED","Chưa lưu được cấu hình RAW.");return;
    }
  }
  if(n==3 && !strcmp(args[0],"verify") && (!strcmp(args[2],"yes") || !strcmp(args[2],"no"))) {verify(args[1],!strcmp(args[2],"yes"));return;}
  if(n==2 && !strcmp(args[0],"sync") && (!strcmp(args[1],"on") || !strcmp(args[1],"off"))) {
    if(!hasProfile_ || setupBusy()) {emit("PROFILE_REQUIRED","Chọn hồ sơ và kết thúc thiết lập trước.");return;}
    if (occupancy_.enabled) stopOccupancy(OccupancyControl::Reason::Manual);
    if(!runtime_.targetKnown) runtime_.desired=active_.meta.baseline;
    runtime_.desired.power=!strcmp(args[1],"on");runtime_.powerKnown=1;canVerify_=false;
    emit("USER_STATE_SYNCED","Đã ghi trạng thái bật/tắt do người dùng cung cấp; không phát IR và không giả định biết nhiệt độ hiện tại.");return;
  }
  if(n==2 && !strcmp(args[0],"power") && (!strcmp(args[1],"on") || !strcmp(args[1],"off"))) {execute({!strcmp(args[1],"on")?Action::PowerOn:Action::PowerOff},nullptr);return;}
  if(n==2 && !strcmp(args[0],"temp")) {
    if(!strcmp(args[1],"+") || !strcmp(args[1],"-")) {execute({args[1][0]=='+'?Action::TempUp:Action::TempDown},nullptr);return;}
    if(number(args[1],-100,100,&a)) {execute({Action::SetTemp,a},nullptr);return;}
  }
  if(n==2 && !strcmp(args[0],"fan") && fanValue(args[1])>=0) {execute({Action::SetFan,fanValue(args[1])},nullptr);return;}
  emit("INVALID_COMMAND","Lệnh chưa đúng. Gõ help để xem lệnh; chưa phát IR.");
}
}
