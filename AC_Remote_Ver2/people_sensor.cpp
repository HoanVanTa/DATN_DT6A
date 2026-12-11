#include "people_sensor.h"
#include "board_history.h"
#include "radar_sensor.h"
#include "sr05_counter.h"
#include <Preferences.h>
#include <atomic>
#include <esp_system.h>
#include <freertos/queue.h>

namespace smartir {
namespace {
constexpr uint8_t kTrig[] = {11, 13};
constexpr uint8_t kEcho[] = {12, 14};
// Match the verified HC-SR04 bench setup in hand-test mode.
constexpr uint32_t kPingGapMs = 35, kHandPingGapMs = 70;
constexpr uint32_t kEchoTimeoutUs = 25000, kHandEchoTimeoutUs = 40000;
constexpr size_t kHistory = 5;
constexpr size_t kPendingPassages = 16;

struct Reading {
  uint16_t mm = 0;
  uint32_t us = 0;
  const char *status = "no_echo";
};

struct Frame {
  uint32_t sequence = 0, measured = 0;
  Reading readings[2];
};
struct PendingPassage {
  uint32_t at;
  int count;
  bool entering, handTest;
};
StaticQueue_t passageQueueBuffer;
uint8_t passageQueueStorage[kPendingPassages * sizeof(PendingPassage)];
QueueHandle_t passageQueue;
std::atomic<bool> passageOverflow{false};

Frame history[kHistory];
size_t nextFrame = 0, frameCount = 0;
StaticSemaphore_t frameMutex;
SemaphoreHandle_t frameLock;
std::atomic<bool> paused{false};
Sr05Counter counter;
Preferences preferences;
bool storageReady = false, setupSaveFailed = false, taskFailed = false;
char bootId[17] = {};

struct FrameGuard {
  FrameGuard() { xSemaphoreTake(frameLock, portMAX_DELAY); }
  ~FrameGuard() { xSemaphoreGive(frameLock); }
};

Reading measure(unsigned zone, bool handTest) {
  const uint8_t echo = kEcho[zone];
  if (digitalRead(echo) == HIGH) return {0, 0, "echo_high"};
  digitalWrite(kTrig[zone], HIGH);
  delayMicroseconds(12);
  digitalWrite(kTrig[zone], LOW);
  const uint32_t us = pulseIn(echo, HIGH, handTest ? kHandEchoTimeoutUs : kEchoTimeoutUs);
  if (!us) return {0, 0, digitalRead(echo) == HIGH ? "echo_high" : "no_echo"};
  if (us < 116 || us > 23200) return {0, us, "out_of_range"};
  return {static_cast<uint16_t>(us * 10 / 58), us, "ok"};
}

void sensorTask(void *) {
  uint32_t lastPing = millis() - kPingGapMs, sequence = 0, lastEvent = 0;
  unsigned zone = 0;
  bool handTest = false;
  Frame frame;
  for (;;) {
    if (paused.load()) {
      zone = 0;
      delay(kPingGapMs);
      continue;
    }
    {
      FrameGuard guard;
      if (handTest != counter.handTest()) {
        handTest = counter.handTest();
        zone = 0;
      }
    }
    const uint32_t gap = handTest ? kHandPingGapMs : kPingGapMs;
    const uint32_t elapsed = millis() - lastPing;
    if (elapsed < gap) {
      delay(gap - elapsed);
      continue;
    }
    lastPing = millis();
    frame.readings[zone] = measure(zone, handTest);
    if (zone == 1) {
      FrameGuard guard;
      if (!paused.load() && handTest == counter.handTest()) {
        frame.sequence = ++sequence;
        frame.measured = millis();
        const bool calibrating = counter.calibration >= 0;
        counter.sample(frame.readings[0].mm, frame.readings[1].mm, frame.measured);
        if (counter.eventCount) {
          const auto &event = counter.events[counter.eventCount - 1];
          if (event.id != lastEvent) {
            lastEvent = event.id;
            if (event.kind == Sr05Counter::EventKind::Enter || event.kind == Sr05Counter::EventKind::Exit) {
              const PendingPassage passage{event.at, event.count, event.kind == Sr05Counter::EventKind::Enter, handTest};
              if (xQueueSend(passageQueue, &passage, 0) != pdPASS) passageOverflow.store(true);
            }
          }
        }
        if (calibrating && counter.calibration < 0 && !counter.calibrationFailed)
          setupSaveFailed = !storageReady ||
              preferences.putBytes("baseline", counter.baseline, sizeof(counter.baseline)) != sizeof(counter.baseline);
        history[nextFrame] = frame;
        nextFrame = (nextFrame + 1) % kHistory;
        if (frameCount < kHistory) ++frameCount;
      }
    }
    zone ^= 1;
  }
}

const char *qualityName(const Sr05Counter &state, bool ready) {
  if (!ready) return "stale";
  if (state.validZones != 2) return "low_quality";
  return "good";
}

const char *issueName(Sr05Counter::Issue issue) {
  switch (issue) {
    case Sr05Counter::Issue::SignalGap: return "signal_gap";
    case Sr05Counter::Issue::Ambiguous: return "ambiguous_order";
    case Sr05Counter::Issue::TimedOut: return "lost_at_gate";
    case Sr05Counter::Issue::ExitAtZero: return "exit_at_zero";
    case Sr05Counter::Issue::CountLimit: return "count_limit";
    default: return nullptr;
  }
}

const char *boolean(bool value) { return value ? "true" : "false"; }

void nullable(String &json, int value) {
  if (value < 0) json += "null";
  else json += value;
}

size_t statusJson(char (&line)[256], const Sr05Counter &state, bool ready, bool learning, bool saveFailed) {
  const char *message = learning ? "paused_for_IR_learning" : taskFailed ? "sensor_task_memory_unavailable" :
      !ready ? "waiting_for_first_frame" : state.validZones != 2 ? "check_sr05_echo" :
      saveFailed ? "setup_save_failed" : "ranging";
  return snprintf(line, sizeof(line),
      "{\"type\":\"sensor_status\",\"firmware\":\"smartir-sr05-s3-1\",\"model\":\"sr05\",\"boot_id\":\"%s\","
      "\"ready\":%s,\"message\":\"%s\",\"sample_hz\":%u}", bootId, boolean(ready), message,
      static_cast<unsigned>(1000 / (2 * (state.handTest() ? kHandPingGapMs : kPingGapMs))));
}

size_t frameJson(char (&line)[256], const Frame &frame) {
  const Reading &a = frame.readings[0], &b = frame.readings[1];
  return snprintf(line, sizeof(line),
      "{\"type\":\"sr05_frame\",\"boot_id\":\"%s\",\"seq\":%lu,\"t_ms\":%lu,\"a_mm\":%u,\"b_mm\":%u,"
      "\"a_us\":%lu,\"b_us\":%lu,\"a_status\":\"%s\",\"b_status\":\"%s\"}",
      bootId, (unsigned long)frame.sequence, (unsigned long)frame.measured, a.mm, b.mm,
      (unsigned long)a.us, (unsigned long)b.us, a.status, b.status);
}

void edgeJson(String &json, const Sr05Counter &s, bool ready) {
  json += "{\"algorithm\":\"SR05 A/B\",\"quality\":\"";
  json += qualityName(s, ready);
  json += "\",\"message\":\"";
  if (s.calibrationFailed) {
    json += "Nền A/B chưa ổn định. Giữ cả hai vùng trống và kiểm tra mặt phản xạ.";
    if (s.baseline[0]) json += " Vẫn lưu mốc cũ.";
  }
  json += "\",\"config\":{\"mode\":\"doorway\",\"axis\":\"col\",\"entry_low_to_high\":true}";
  json += ",\"hand_test\":"; json += boolean(s.handTest());
  json += ",\"test_limit_mm\":"; json += Sr05Counter::kHandTestLimitMm;
  json += ",\"doorway_min_mm\":"; json += Sr05Counter::kDoorwayMinMm;
  json += ",\"doorway_max_mm\":"; json += Sr05Counter::kDoorwayMaxMm;
  json += ",\"doorway_follow_ms\":"; json += Sr05Counter::kFollowMs;
  json += ",\"room_count\":"; nullable(json, s.roomValid ? s.room : -1);
  json += ",\"last_room_count\":"; nullable(json, s.room);
  json += ",\"room_valid\":"; json += boolean(s.roomValid);
  json += ",\"room_issue\":";
  if (const char *issue = issueName(s.issue)) { json += '"'; json += issue; json += '"'; }
  else json += "null";
  json += ",\"room_revision\":"; json += s.revision;
  json += ",\"entered\":"; json += s.entered;
  json += ",\"exited\":"; json += s.exited;
  json += ",\"gate_clear\":"; json += boolean(s.gateClear);
  json += ",\"doorway_pending\":"; json += boolean(s.pending);
  json += ",\"valid_zones\":"; json += s.validZones;
  json += ",\"background_zones\":"; json += s.baseline[0] ? 2 : 0;
  json += ",\"baseline_optional\":true,\"passage_history\":true,\"background_a_mm\":"; nullable(json, s.baseline[0] ? s.baseline[0] : -1);
  json += ",\"background_b_mm\":"; nullable(json, s.baseline[1] ? s.baseline[1] : -1);
  json += ",\"calibration_frames\":"; nullable(json, s.calibration);
  json += ",\"calibration_target\":"; json += Sr05Counter::kCalibrationSamples;
  json += ",\"blocked_a\":"; json += boolean(s.occupied & Sr05Counter::A);
  json += ",\"blocked_b\":"; json += boolean(s.occupied & Sr05Counter::B);
  json += ",\"events\":[";
  for (unsigned i = 0; i < s.eventCount; ++i) {
    if (i) json += ',';
    const auto &event = s.events[i];
    using Kind = Sr05Counter::EventKind;
    const char *kind = event.kind == Kind::Enter ? "in" : event.kind == Kind::Exit ? "out" :
                       event.kind == Kind::Initialize ? "initialize" :
                       event.kind == Kind::Discarded ? "discarded" : "uncertain";
    json += "{\"kind\":\""; json += kind;
    json += "\",\"id\":"; json += event.id;
    json += ",\"t_ms\":"; json += event.at;
    json += ",\"track_id\":"; json += event.passage;
    json += ",\"count\":"; nullable(json, event.count);
    if (const char *reason = issueName(event.issue)) { json += ",\"reason\":\""; json += reason; json += '"'; }
    json += '}';
  }
  json += "]}";
}
}  // namespace

void peopleSensorBegin() {
  frameLock = xSemaphoreCreateMutexStatic(&frameMutex);
  for (unsigned zone = 0; zone < 2; ++zone) {
    pinMode(kTrig[zone], OUTPUT);
    digitalWrite(kTrig[zone], LOW);
    pinMode(kEcho[zone], INPUT_PULLDOWN);
  }
  storageReady = preferences.begin("people-sr05", false);
  uint16_t baseline[2] = {};
  if (storageReady && preferences.getBytesLength("baseline") == sizeof(baseline) &&
      preferences.getBytes("baseline", baseline, sizeof(baseline)) == sizeof(baseline))
    counter.loadBaseline(baseline[0], baseline[1]);
  if (storageReady && preferences.getBool("hand_test", false)) counter.setHandTest(true);
  Serial.setTxBufferSize(4096);
  snprintf(bootId, sizeof(bootId), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
  radarSensorBegin();
  passageQueue = xQueueCreateStatic(kPendingPassages, sizeof(PendingPassage), passageQueueStorage, &passageQueueBuffer);
  // Echo waits run outside the IR and HTTP loop.
  taskFailed = xTaskCreatePinnedToCore(sensorTask, "sr05", 4096, nullptr, 1, nullptr, 0) != pdPASS;
}

bool peoplePassageOverflow() { return passageOverflow.load(); }

void peopleSensorTick(bool learning, bool historyReady) {
  if (paused.exchange(learning) != learning) {
    FrameGuard guard;
    frameCount = 0;
    counter.interrupt(millis());
  }
  static uint32_t lastWriteFailure = 0;
  PendingPassage passage;
  if (historyReady && (!lastWriteFailure || millis() - lastWriteFailure >= 1000) &&
      xQueuePeek(passageQueue, &passage, 0) == pdPASS) {
    if (recordDoorwayPassage(passage.entering, passage.handTest, passage.count, passage.at)) {
      xQueueReceive(passageQueue, &passage, 0);
      lastWriteFailure = 0;
    } else {
      lastWriteFailure = millis();
    }
  }
  if (!Serial) return;
  radarSensorTick(bootId);
  static uint32_t sent = 0, lastStatus = 0, lastReading = 0;
  uint32_t now;
  Frame frame;
  bool ready;
  char status[256];
  size_t statusLength = 0;
  {
    FrameGuard guard;
    now = millis();
    ready = !learning && frameCount && counter.fresh(now);
    if (now - lastStatus >= 2000) statusLength = statusJson(status, counter, ready, learning, setupSaveFailed);
    if (ready) frame = history[(nextFrame + kHistory - 1) % kHistory];
  }
  if (statusLength && Serial.availableForWrite() > static_cast<int>(statusLength)) {
    Serial.println(status);
    lastStatus = now;
  }
  if (!ready || frame.sequence == sent || now - lastReading < 500) return;
  char line[256];
  const size_t n = frameJson(line, frame);
  if (Serial.availableForWrite() > static_cast<int>(n + 1)) {
    Serial.println(line);
    sent = frame.sequence;
    lastReading = now;
  }
}

DoorObservation peopleOccupancy() {
  FrameGuard guard;
  const uint32_t now = millis();
  counter.expire(now);
  return {!paused.load() && counter.pairFresh(now),
          counter.roomValid, counter.gateClear && !counter.pending, counter.room,
          counter.revision, counter.activity, counter.entered, counter.exited, counter.handTest()};
}

String peopleSensorJson(uint32_t after, bool learning) {
  static uint32_t radarSequence = 0;
  Frame frames[kHistory];
  Sr05Counter state;
  size_t count;
  bool ready, saveFailed;
  uint32_t now;
  {
    FrameGuard guard;
    now = millis();
    counter.expire(now);
    state = counter;
    ready = !learning && !paused.load() && counter.fresh(now);
    saveFailed = setupSaveFailed;
    count = ready ? frameCount : 0;
    const size_t oldest = (nextFrame + kHistory - count) % kHistory;
    for (size_t i = 0; i < count; ++i) frames[i] = history[(oldest + i) % kHistory];
  }

  char line[256];
  statusJson(line, state, ready, learning, saveFailed);
  String json;
  json.reserve(2500);
  json += "{\"t_ms\":"; json += now;
  json += ",\"sensor\":"; json += line;
  const size_t radarLength = radarSensorJson(line, bootId, ++radarSequence, now);
  json += ",\"radar\":"; json += radarLength ? line : "null";
  json += ",\"edge\":"; edgeJson(json, state, ready);
  json += ",\"frames\":[";
  bool hasFrame = false;
  for (size_t i = 0; i < count; ++i) {
    const auto &frame = frames[i];
    if ((after && (frame.sequence == after || frame.sequence - after >= 0x80000000u)) ||
        now - frame.measured > Sr05Counter::kGapMs) continue;
    if (hasFrame) json += ',';
    frameJson(line, frame);
    json += line;
    hasFrame = true;
  }
  json += "]}";
  return json;
}

const char *peopleSensorCommand(const String &action, const String &mode, const String &count, bool learning) {
  FrameGuard guard;
  if (learning || paused.load()) return "Hoàn tất thiết lập remote trước khi chỉnh bộ đếm.";
  const uint32_t now = millis();
  counter.expire(now);
  if (action == "hand_test") {
    if (mode != "on" && mode != "off") return "Chọn bật hoặc tắt chế độ thử bằng tay.";
    const bool enabled = mode == "on";
    const bool changed = counter.handTest() != enabled;
    if (!counter.setHandTest(enabled)) return "Chờ lấy nền hoàn tất rồi thử bằng tay.";
    if (changed) {
      frameCount = 0;
      setupSaveFailed = !storageReady || preferences.putBool("hand_test", enabled) != 1;
    }
  } else if (action == "calibrate") {
    if (counter.handTest()) return "Thoát thử bằng tay trước khi lấy nền đếm người.";
    if (mode != "guided" && mode != "keep") return "Cần xác nhận A và B đang trống để lấy nền.";
    if (!counter.calibrate(now)) return "Để A và B trống, chờ cả hai có số đo rồi thử lấy mốc cửa.";
    setupSaveFailed = false;
  } else if (action == "initialize") {
    if (!count.length() || count.length() > 3) return "Cần nhập số người từ 0 đến 200.";
    unsigned number = 0;
    for (size_t i = 0; i < count.length(); ++i) {
      if (count[i] < '0' || count[i] > '9') return "Cần nhập số người từ 0 đến 200.";
      number = number * 10 + count[i] - '0';
    }
    if (!counter.initialize(number, now))
      return "Để A và B trống rồi xác nhận số người từ 0 đến 200.";
  } else if (action == "configure" || action == "direction_start" || action == "direction_apply") {
    return "Chiều cố định: A ở ngoài, B ở trong. A → B là vào, B → A là ra.";
  } else {
    return "Lệnh bộ đếm không hợp lệ.";
  }
  return nullptr;
}
}  // namespace smartir

