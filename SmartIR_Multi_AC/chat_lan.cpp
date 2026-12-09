#include "chat_lan.h"
#include "people_sensor.h"
#include <WiFi.h>
#include <esp_system.h>

#if __has_include("chat_wifi_private.h")
#include "chat_wifi_private.h"
#endif

namespace smartir {
namespace {
String quote(const char *value) {
  String out = "\"";
  for (const unsigned char *p = reinterpret_cast<const unsigned char *>(value); *p; ++p) {
    if (*p == '"' || *p == '\\') out += '\\';
    if (*p < 32) {
      char escape[7];
      snprintf(escape, sizeof(escape), "\\u%04x", static_cast<unsigned>(*p));
      out += escape;
    } else {
      out += static_cast<char>(*p);
    }
  }
  return out + '"';
}

const char *boolean(bool value) { return value ? "true" : "false"; }

bool integer(const String &value, int minimum, int maximum, int &result) {
  if (value.isEmpty() || value.length() > 6) return false;
  char *end;
  const long parsed = strtol(value.c_str(), &end, 10);
  if (*end || parsed < minimum || parsed > maximum) return false;
  result = static_cast<int>(parsed);
  return true;
}

struct SetupAction {
  const char *action;
  const char *command;
  const char *success;
};
constexpr SetupAction setupActions[] = {
  {"init", "storage init CONFIRM", "STORAGE_READY"},
  {"learn_ready", "learn ready", "LEARN_PROMPT"},
  {"learn_retry", "learn retry", "LEARN_PROMPT"},
  {"learn_save", "learn save", "PROFILE_LEARNED_SAVED"},
  {"learn_fans", "learn fans", "LEARN_PROMPT"},
  {"learn_skip", "learn skip", "LEARN_PROMPT"},
  {"learn_accept", "learn accept", "LEARN"},
  {"learn_reject", "learn reject", "LEARN_PROMPT"},
  {"discover_ready", "discover ready off", "DISCOVERY_CANDIDATE"},
  {"discover_try", "discover try", "DISCOVERY_FEEDBACK"},
  {"discover_yes", "discover yes", "PROFILE_MATCHED_SAVED"},
  {"discover_no", "discover no", "DISCOVERY_CANDIDATE"},
  {"discover_retry", "discover retry", "DISCOVERY_PREPARE"},
  {"discover_save", "discover save", "PROFILE_MATCHED_SAVED"},
  {"sync_on", "sync on", "USER_STATE_SYNCED"},
  {"sync_off", "sync off", "USER_STATE_SYNCED"},
};
}

void ChatLan::begin() {
#if defined(SMARTIR_WIFI_SSID) && defined(SMARTIR_WIFI_PASSWORD) && defined(SMARTIR_CHAT_KEY)
  if (strlen(SMARTIR_CHAT_KEY) < 16 || !strlen(SMARTIR_WIFI_SSID) ||
      !strcmp(SMARTIR_CHAT_KEY, "replace-with-your-own-long-key")) return;
  char id[17];
  snprintf(id, sizeof(id), "%08lx%08lx", static_cast<unsigned long>(esp_random()),
           static_cast<unsigned long>(esp_random()));
  bootId_ = id;
  const char *headers[] = {"X-AC-Key"};
  server_.collectHeaders(headers, 1);
  server_.on("/api/status", HTTP_GET, [this] { if (authorize()) status(); });
  server_.on("/api/door-auto", HTTP_POST, [this] {
    if (!authorize()) return;
    const String enabled = server_.arg("enabled");
    if (server_.arg("boot_id") != bootId_ || (enabled != "true" && enabled != "false")) {
      reply(400, "{\"message\":\"Trạng thái hoặc phiên ESP32 không hợp lệ.\"}");
      return;
    }
    auto policy = app_.occupancyPolicy();
    bool save = false;
    const struct { const char *name; uint16_t OccupancyPolicy::*field; } fields[] = {
        {"small_max", &OccupancyPolicy::smallMax}, {"medium_max", &OccupancyPolicy::mediumMax},
        {"small_temp", &OccupancyPolicy::smallTemp}, {"medium_temp", &OccupancyPolicy::mediumTemp},
        {"large_temp", &OccupancyPolicy::largeTemp}, {"stable_seconds", &OccupancyPolicy::stableSeconds},
        {"cooldown_seconds", &OccupancyPolicy::cooldownSeconds}, {"empty_seconds", &OccupancyPolicy::emptySeconds},
    };
    for (const auto &field : fields) if (server_.hasArg(field.name)) {
      int value;
      if (!integer(server_.arg(field.name), 1, 3600, value)) {
        reply(400, "{\"message\":\"Giá trị quy tắc tự động không hợp lệ.\"}");
        return;
      }
      policy.*(field.field) = value;
      save = true;
    }
    if (server_.hasArg("empty_off")) {
      const String value = server_.arg("empty_off");
      if (value != "true" && value != "false") {
        reply(400, "{\"message\":\"Chọn có hoặc không tắt khi phòng trống.\"}");
        return;
      }
      policy.emptyOff = value == "true";
      save = true;
    }
    if (const char *error = app_.configureOccupancy(policy, enabled == "true", save))
      reply(400, "{\"message\":" + quote(error) + "}");
    else reply(200, app_.occupancyJson());
  });
  server_.on("/api/people", HTTP_GET, [this] {
    if (!authorize()) return;
    const String after = server_.arg("after");
    char *end;
    const unsigned long long sequence = strtoull(after.c_str(), &end, 10);
    if ((after.length() && (after[0] < '0' || after[0] > '9' || *end)) || sequence > UINT32_MAX) {
      reply(400, "{\"message\":\"Số thứ tự khung đo không hợp lệ.\"}");
      return;
    }
    reply(200, peopleSensorJson(static_cast<uint32_t>(sequence), app_.configuring()));
  });
  server_.on("/api/people", HTTP_POST, [this] {
    if (!authorize()) return;
    const char *error = peopleSensorCommand(server_.arg("action"), server_.arg("mode"),
        server_.arg("number"), app_.configuring());
    if (error) reply(400, "{\"message\":" + quote(error) + "}");
    else reply(200, "{\"ok\":true}");
  });
  server_.on("/api/profiles", HTTP_GET, [this] { if (authorize()) profiles(); });
  server_.on("/api/command", HTTP_POST, [this] { if (authorize()) command(); });
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(SMARTIR_WIFI_SSID, SMARTIR_WIFI_PASSWORD);
  configured_ = true;
#endif
}

void ChatLan::tick() {
  if (!configured_) return;
  if (WiFi.status() != WL_CONNECTED) {
    if (listening_) {
      server_.stop();
      listening_ = false;
    }
    return;
  }
  if (!listening_) {
    server_.begin();
    listening_ = true;
    Serial.printf("[CHAT] http://%s:8080\n", WiFi.localIP().toString().c_str());
  }
  server_.handleClient();
}

void ChatLan::reply(int statusCode, const String &json) {
  server_.sendHeader("Cache-Control", "no-store");
  server_.send(statusCode, "application/json; charset=utf-8", json);
}

bool ChatLan::authorize() {
#ifdef SMARTIR_CHAT_KEY
  const String key = server_.header("X-AC-Key");
  constexpr size_t size = sizeof(SMARTIR_CHAT_KEY) - 1;
  unsigned mismatch = key.length() != size;
  if (!mismatch) {
    for (size_t i = 0; i < size; ++i) mismatch |= key[i] ^ SMARTIR_CHAT_KEY[i];
  }
  if (!mismatch) return true;
#endif
  reply(401, "{\"message\":\"API key ESP32 không hợp lệ.\"}");
  return false;
}

void ChatLan::status() {
  const auto *profile = app_.activeMetadata();
  const auto &runtime = app_.runtimeState();
  const auto &event = app_.lastUiEvent();
  String json = "{\"firmware\":\"smartir-multi-ac-chat-1\",\"boot_id\":" + quote(bootId_.c_str());
  json += ",\"door_auto\":" + app_.occupancyJson();
  json += ",\"storage_ready\":" + String(boolean(app_.storageReady()));
  json += ",\"configuring\":" + String(boolean(app_.configuring()));
  json += ",\"phase\":" + quote(app_.setupPhase());
  json += ",\"learning_start_temperature\":" + String(app_.learningStartTemperature());
  json += ",\"learning_fan\":" + String(app_.learningFan());
  json += ",\"learning_expected_fan\":" + String(app_.learningExpectedFan());
  json += ",\"state\":{\"power\":" + String(runtime.powerKnown ? boolean(runtime.desired.power) : "null");
  json += ",\"temperature\":" + (runtime.targetKnown ? String(runtime.desired.degrees, 1) : String("null"));
  json += ",\"slot\":" + String(profile ? static_cast<int>(profile->slot) : -1);
  json += ",\"profile\":" + quote(profile ? profile->name : "");
  json += ",\"fan\":" + (runtime.targetKnown ? String(static_cast<unsigned>(runtime.desired.fan)):String("null"));
  json += ",\"raw_needs_carrier\":" + String(boolean(profile && profile->backend == Backend::RawOnly && !profile->rawCarrierConfigured));
  json += "},\"capabilities\":";
  if(!profile) json += "null";
  else {
    const bool raw=profile->backend==Backend::RawOnly;
    const char *backend=raw ? "raw":profile->backend==Backend::CoolixMeasured ? "coolix_measured":"native";
    const char *powerPolicy=raw ? "raw_observed_only":profile->requiresPreviousPower ? "needs_power_sync":"protocol_encoder";
    json += "{\"backend\":" + quote(backend) + ",\"protocol_id\":" + String(profile->protocol);
    json += ",\"model\":" + String(profile->model) + ",\"temp_min\":" + String(profile->minTemp);
    json += ",\"evidence_source\":" + String(profile->evidenceSource) + ",\"generation\":" + String(profile->generation);
    json += ",\"sample_count\":" + String(profile->sampleCount);
    json += ",\"temp_max\":" + String(profile->maxTemp) + ",\"fan_mask\":" + String(profile->fanMask);
    json += ",\"can_generate_climate\":" + String(boolean(!raw));
    json += ",\"power_policy\":" + quote(powerPolicy) + ",\"automatic_retries\":false";
    json += ",\"raw_needs_carrier\":" + String(boolean(raw && !profile->rawCarrierConfigured));
    json += ",\"baseline\":{\"temperature\":" + String(profile->baseline.degrees,1);
    json += ",\"fan\":" + String(static_cast<unsigned>(profile->baseline.fan)) + "}";
    json += ",\"states\":[";
    // Only RAW needs a list: native commands are validated by protocol limits.
    if(raw) {
      const auto *active=app_.activeProfile();
      if(active) for(uint8_t i=0;i<active->meta.sampleCount;++i) {
        const auto &s=active->samples[i];if(i) json += ',';
        json += "{\"power\":" + String(boolean(s.state.power)) + ",\"temperature\":" + String(s.state.degrees,1);
        json += ",\"fan\":" + String(static_cast<unsigned>(s.state.fan)) + "}";
      }
    }
    json += "]}";
  }
  const auto &tx=app_.lastTransmission();
  char valueHex[9];snprintf(valueHex,sizeof(valueHex),"%06lX",static_cast<unsigned long>(tx.value));
  json += ",\"tx\":{\"sequence\":" + String(tx.sequence) + ",\"route\":" + quote(tx.route);
  json += ",\"protocol_id\":" + String(tx.protocol) + ",\"power\":" + String(boolean(tx.power));
  json += ",\"raw_count\":" + String(tx.rawCount) + ",\"packets\":" + String(tx.packets);
  json += ",\"value_hex\":" + quote(valueHex) + ",\"carrier_hz\":" + String(tx.carrierHz);
  json += ",\"duty\":" + String(tx.duty) + ",\"completed\":" + String(boolean(tx.success)) + "}";
  json += ",\"event\":{\"code\":" + quote(event.code) + ",\"message\":" + quote(event.message);
  json += ",\"step\":" + quote(stepCode(event.step)) + ",\"sequence\":" + String(event.sequence);
  json += ",\"expected_temperature\":" + String(event.expectedTemp) + "}";
  const auto &capture=app_.learningCapture();
  const auto &envelope=capture.envelope;
  json += ",\"capture\":{\"sequence\":" + String(capture.sequence);
  json += ",\"age_ms\":" + String(capture.sequence ? millis()-capture.capturedAt:0);
  json += ",\"step\":" + quote(stepCode(capture.step)) + ",\"reason\":" + quote(rejectCode(capture.reason));
  json += ",\"envelope_issue\":" + quote(envelope.failure());
  json += ",\"raw_count\":" + String(envelope.rawCount) + ",\"duration_us\":" + String(envelope.durationUs);
  json += ",\"tiny_count\":" + String(envelope.tinyCount) + ",\"zero_count\":" + String(envelope.zeroCount);
  json += ",\"max_mark_us\":" + String(envelope.maxMarkUs) + ",\"overflow\":" + String(boolean(envelope.overflow));
  json += ",\"wire_protocol\":" + String(capture.wireProtocol) + ",\"bits\":" + String(capture.bits);
  json += ",\"semantic\":" + String(boolean(capture.semantic)) + ",\"decoded\":";
  if(!capture.semantic) json += "null";
  else {
    json += "{\"power\":" + String(boolean(capture.observed.power));
    json += ",\"temperature\":" + String(capture.observed.degrees,1);
    json += ",\"fan\":" + String(static_cast<unsigned>(capture.observed.fan));
    json += ",\"cool\":" + String(boolean(capture.observed.mode==Mode::Cool));
    json += ",\"celsius\":" + String(boolean(capture.observed.celsius)) + "}";
  }
  json += "}}";
  reply(200, json);
}

void ChatLan::profiles() {
  String json = "{\"profiles\":[";
  bool first = true;
  for (uint8_t slot = 0; slot < kProfileSlots; ++slot) {
    ProfileMeta profile;
    if (!app_.storageReady() || !app_.profileMetadata(slot, profile)) continue;
    if (!first) json += ',';
    first = false;
    json += "{\"slot\":" + String(slot) + ",\"name\":" + quote(profile.name);
    json += ",\"generation\":" + String(profile.generation) + "}";
  }
  reply(200, json + "]}");
}

void ChatLan::command() {
  const String id = server_.arg("request_id");
  const String action = server_.arg("action");
  const String value = server_.arg("value");
  const String selector = server_.arg("selector");
  const String name = server_.arg("name");
  const String slot = server_.arg("slot");
  const String sequence = server_.arg("sequence");
  const String startTemperature=server_.arg("start_temperature");
  if (id.isEmpty() || id.length() > 64 || action.length() > 32 || value.length() > 16 ||
      selector.length() > 31 || name.length() > 47 || slot.length() > 4 || sequence.length() > 10 || startTemperature.length()>2 ||
      server_.arg("boot_id") != bootId_) {
    reply(400, "{\"message\":\"Yêu cầu hoặc phiên ESP32 không hợp lệ.\"}");
    return;
  }
  const String payload = quote(action.c_str()) + quote(value.c_str()) + quote(selector.c_str()) +
                         quote(name.c_str()) + quote(slot.c_str()) + quote(sequence.c_str()) + quote(startTemperature.c_str());
  if (id == lastId_) {
    if (payload == lastPayload_) reply(200, lastReply_);
    else reply(409, "{\"message\":\"Mã yêu cầu đã được dùng.\"}");
    return;
  }

  const auto &runtime = app_.runtimeState();
  const auto *profile = app_.activeMetadata();
  int number = 0;
  bool ok = false, sent = false;
  const char *message = "Lệnh hoặc giá trị chưa hợp lệ.";
  Command control{Action::PowerOff, 0};
  bool validControl = false;
  const bool climate = action == "power" || action == "temperature" ||
                       action == "adjust_temperature" || action == "fan";
  if (climate) {
    if (!profile || slot != String(profile->slot)) {
      message = "Hồ sơ đang chọn đã đổi hoặc chưa có hồ sơ.";
    } else if (action == "power" && (value == "true" || value == "false")) {
      control.action = value == "true" ? Action::PowerOn : Action::PowerOff;
      validControl = true;
    } else if (action == "temperature" && integer(value, 16, 30, number)) {
      control = {Action::SetTemp, number};
      validControl = true;
    } else if (action == "adjust_temperature" && integer(value, -5, 5, number) && number) {
      if (!runtime.targetKnown) {
        message = "Hãy đặt nhiệt độ tuyệt đối trước, ví dụ đặt 26 độ.";
      } else {
        const float target = runtime.desired.degrees + number;
        if (target == static_cast<int>(target)) {
          control = {Action::SetTemp, static_cast<int>(target)};
          validControl = true;
        } else {
          message = "Hãy đặt một mức nhiệt độ nguyên trước.";
        }
      }
    } else if (action == "fan" && integer(value, 0, 3, number)) {
      control = {Action::SetFan, number};
      validControl = true;
    }
    if (validControl) {
      CommandReply result;
      ok = app_.execute(control, &result);
      sent = result.irSent;
      message = app_.lastUiEvent().message;
    }
  } else if (sequence != String(app_.lastUiEvent().sequence)) {
    message = "Bước thiết lập đã thay đổi. Đọc hướng dẫn mới rồi thử lại.";
  } else if (action == "setup_start" && integer(slot, 0, kProfileSlots - 1, number)) {
    int start=26;
    if(startTemperature.isEmpty() || integer(startTemperature,kAppMin,kAppMax-2,start))
      ok = app_.setupStart(number, selector.c_str(), name.c_str(),start);
    message = app_.lastUiEvent().message;
  } else if (action == "remote_yes" || action == "remote_no") {
    ok = app_.setupRemote(action == "remote_yes");
    message = app_.lastUiEvent().message;
  } else if (action == "cancel_setup") {
    app_.cancelSetup();
    ok = true;
    message = app_.lastUiEvent().message;
  } else if (action == "raw_config" && profile && slot == String(profile->slot) &&
             integer(value, 20000, 60000, number)) {
    char line[48];
    snprintf(line, sizeof(line), "profile raw-config %u %d 33", static_cast<unsigned>(profile->slot), number);
    app_.handleLine(line);
    ok = !strcmp(app_.lastUiEvent().code, "RAW_CONFIG_SAVED");
    message = app_.lastUiEvent().message;
  } else if(action == "delete" && integer(slot,0,kProfileSlots-1,number)) {
    ProfileMeta current;
    if(app_.profileMetadata(number,current) && value==String(current.generation) && name==current.name)
      ok=app_.deleteProfile(number,current.generation,name.c_str());
    else {reply(409,"{\"message\":\"Hồ sơ đã thay đổi. Tải lại danh sách trước khi xóa.\"}");return;}
    message=app_.lastUiEvent().message;
  } else if ((action == "select" || action == "import_funiki") && integer(slot, 0, kProfileSlots - 1, number)) {
    char line[48];
    snprintf(line, sizeof(line), "profile %s %d", action == "select" ? "select" : "import-funiki", number);
    app_.handleLine(line);
    const auto &event = app_.lastUiEvent();
    ok = !strcmp(event.code, action == "select" ? "PROFILE_SELECTED" : "FUNIKI_IMPORTED");
    message = event.message;
  } else {
    for (const auto &entry : setupActions) {
      if (action != entry.action) continue;
      char line[32];
      snprintf(line, sizeof(line), "%s", entry.command);
      const uint32_t before = app_.lastUiEvent().sequence;
      app_.handleLine(line);
      const auto &event = app_.lastUiEvent();
      const bool changed = before != event.sequence;
      ok = changed && (!strcmp(event.code, entry.success) ||
           (action == "discover_no" && !strcmp(event.code, "DISCOVERY_EXHAUSTED")) ||
           (action == "learn_accept" && (!strcmp(event.code, "LEARN_PROMPT") ||
              !strcmp(event.code, "LEARN_FAN_CHOICE") || !strcmp(event.code, "PROFILE_LEARNED_SAVED"))));
      sent = ok && action == "discover_try";
      message = changed ? event.message : "ESP32 đang chờ đúng bước hướng dẫn.";
      break;
    }
  }
  lastId_ = id;
  lastPayload_ = payload;
  lastReply_ = "{\"ok\":" + String(boolean(ok)) + ",\"ir_sent\":" + String(boolean(sent));
  lastReply_ += ",\"status\":" + quote(sent ? "sent" : "updated");
  lastReply_ += ",\"message\":" + quote(message) + ",\"request_id\":" + quote(id.c_str());
  lastReply_ += ",\"boot_id\":" + quote(bootId_.c_str()) + "}";
  reply(200, lastReply_);
}
}
