#include "chat_lan.h"
#include "people_sensor.h"
#include <WiFi.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include "board_history.h"
#include "status_display.h"

#if __has_include("chat_wifi_private.h")
#include "chat_wifi_private.h"
#endif

namespace smartir {
namespace {
constexpr uint32_t kStationTimeoutMs = 15000;
constexpr uint32_t kAccessPointRetryMs = 5000;
const IPAddress kAccessPointIp(192, 168, 4, 1);
const IPAddress kAccessPointMask(255, 255, 255, 0);
BoardNetwork network = BoardNetwork::Disabled;
char accessPointPassword[11] = {};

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

bool apiKeyMatches(WebServer &server) {
#ifdef SMARTIR_CHAT_KEY
  const String key = server.header("X-AC-Key");
  constexpr size_t size = sizeof(SMARTIR_CHAT_KEY) - 1;
  if (size < 16 || !strcmp(SMARTIR_CHAT_KEY, "replace-with-your-own-long-key") || key.length() != size) return false;
  unsigned mismatch = 0;
  for (size_t i = 0; i < size; ++i) mismatch |= key[i] ^ SMARTIR_CHAT_KEY[i];
  return mismatch == 0;
#else
  return false;
#endif
}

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
  {"learn_reposition", "learn reposition", "LEARN_REPOSITION"},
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

BoardNetwork boardNetwork() { return network; }

IPAddress boardNetworkAddress() {
  if (network == BoardNetwork::Station) return WiFi.localIP();
  if (network == BoardNetwork::AccessPoint) return WiFi.softAPIP();
  return IPAddress();
}

const char *boardAccessPointPassword() { return accessPointPassword; }

void ChatLan::begin() {
#if defined(SMARTIR_CHAT_KEY)
  if (strlen(SMARTIR_CHAT_KEY) < 16 || !strcmp(SMARTIR_CHAT_KEY, "replace-with-your-own-long-key")) return;
  char id[17];
  snprintf(id, sizeof(id), "%08lx%08lx", static_cast<unsigned long>(esp_random()),
           static_cast<unsigned long>(esp_random()));
  bootId_ = id;
  const char *headers[] = {"X-AC-Key"};
  server_.collectHeaders(headers, 1);
  server_.on("/api/board/history", HTTP_GET, [this] {
    if (!authorize()) return;
    const String value = server_.arg("before");
    char *end;
    const auto before = strtoull(value.c_str(), &end, 10);
    if (*end || before > UINT32_MAX) {
      reply(400, "{\"message\":\"Vị trí lịch sử không hợp lệ.\"}");
      return;
    }
    reply(200, climateHistoryJson(app_.storageReady(), static_cast<uint32_t>(before)));
  });
  server_.on("/api/board/passages", HTTP_GET, [this] {
    if (!authorize()) return;
    const String mode = server_.arg("mode");
    const String value = server_.arg("before");
    char *end;
    const auto before = strtoull(value.c_str(), &end, 10);
    if ((mode != "doorway" && mode != "hand") ||
        (value.length() && (value[0] < '0' || value[0] > '9' || *end)) || before > UINT32_MAX) {
      reply(400, "{\"message\":\"Bộ lọc lịch sử lượt qua cửa không hợp lệ.\"}");
      return;
    }
    reply(200, passageHistoryJson(app_.storageReady(), mode == "hand", static_cast<uint32_t>(before),
                                 peoplePassageOverflow()));
  });
  server_.on("/api/board/time", HTTP_POST, [this] {
    if (!authorize()) return;
    const String value = server_.arg("unix_seconds");
    char *end;
    const auto epoch = strtoull(value.c_str(), &end, 10);
    if (!value.length() || *end || epoch < 1704067200ULL || epoch >= 4102444800ULL) {
      reply(400, "{\"message\":\"Thời gian không hợp lệ.\"}");
      return;
    }
    syncHistoryClock(static_cast<uint32_t>(epoch));
    reply(200, "{\"ok\":true}");
  });
  server_.on("/api/status", HTTP_GET, [this] { if (authorize()) status(); });
  server_.on("/api/door-auto", HTTP_POST, [this] {
    if (!authorize()) return;
    const String enabled = server_.arg("enabled");
    const bool changeMode = server_.hasArg("enabled");
    if (server_.arg("boot_id") != bootId_ || (changeMode && enabled != "true" && enabled != "false")) {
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
    if (!changeMode && !save) {
      reply(400, "{\"message\":\"Chọn chế độ hoặc nhập quy tắc AUTO.\"}");
      return;
    }
    if (const char *error = app_.configureOccupancy(policy,
        changeMode ? enabled == "true" : app_.occupancyEnabled(), save))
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
    const String action = server_.arg("action");
    const String mode = server_.arg("mode");
    const bool handModeChanged = action == "hand_test" && peopleOccupancy().handTest != (mode == "on");
    const char *error = peopleSensorCommand(action, mode,
        server_.arg("number"), app_.configuring());
    if (error) reply(400, "{\"message\":" + quote(error) + "}");
    else {
      if (handModeChanged) app_.configureOccupancy(app_.occupancyPolicy(), false, false);
      reply(200, "{\"ok\":true}");
    }
  });
  server_.on("/api/profiles", HTTP_GET, [this] { if (authorize()) profiles(); });
  server_.on("/api/command", HTTP_POST, [this] { if (authorize()) command(); });
  WiFi.persistent(false);
  enabled_ = true;
#if defined(SMARTIR_WIFI_SSID) && defined(SMARTIR_WIFI_PASSWORD)
  if (strlen(SMARTIR_WIFI_SSID) && strcmp(SMARTIR_WIFI_SSID, "your-wifi")) {
    WiFi.setHostname(kBoardHostname);
    if (WiFi.mode(WIFI_STA)) {
      WiFi.setAutoReconnect(true);
      WiFi.begin(SMARTIR_WIFI_SSID, SMARTIR_WIFI_PASSWORD);
      network = BoardNetwork::Connecting;
      networkChangedAt_ = millis();
      if (Serial) Serial.printf("[CHAT] Connecting to %s (2.4 GHz)\n", SMARTIR_WIFI_SSID);
      return;
    }
  }
#endif
  startAccessPoint();
#endif
}

void ChatLan::startAccessPoint() {
  WiFi.setAutoReconnect(false);
  // Leave STA mode so reconnect scans cannot interrupt the demo hotspot.
  bool started = WiFi.mode(WIFI_AP);
  if (started) {
    if (!accessPointPassword[0]) {
      constexpr char alphabet[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";
      static_assert(sizeof(alphabet) == 33, "Use a 32-character password alphabet");
      for (size_t i = 0; i < sizeof(accessPointPassword) - 1; ++i) {
        accessPointPassword[i] = alphabet[esp_random() & 31U];
      }
    }
    started = WiFi.softAPConfig(kAccessPointIp, kAccessPointIp, kAccessPointMask) &&
              WiFi.softAP(kBoardAccessPoint, accessPointPassword, 1, false, 4) &&
              WiFi.softAPIP() == kAccessPointIp;
  }
  network = started ? BoardNetwork::AccessPoint : BoardNetwork::Unavailable;
  if (!started) WiFi.mode(WIFI_OFF);
  networkChangedAt_ = millis();
  if (Serial) Serial.println(started ? "[CHAT] Demo hotspot active. See OLED for Wi-Fi password."
                                     : "[CHAT] Demo hotspot failed. Will retry.");
}

void ChatLan::updateNetwork() {
  const uint32_t now = millis();
  if (network == BoardNetwork::Station || network == BoardNetwork::Connecting) {
    if (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress()) {
      network = BoardNetwork::Station;
    } else if (network == BoardNetwork::Station) {
      network = BoardNetwork::Connecting;
      networkChangedAt_ = now;
    } else if (now - networkChangedAt_ >= kStationTimeoutMs) {
      if (Serial) Serial.printf("[CHAT] Wi-Fi timed out before IPv4 (status=%u)\n", unsigned(WiFi.status()));
      startAccessPoint();
    }
  } else if (network == BoardNetwork::Unavailable && now - networkChangedAt_ >= kAccessPointRetryMs) {
    startAccessPoint();
  }
}

void ChatLan::tick() {
  if (!enabled_) return;
  updateNetwork();
  const IPAddress ip = boardNetworkAddress();
  if (ip == IPAddress()) {
    if (listening_) {
      server_.stop();
      listening_ = false;
    }
    return;
  }
  if (!listening_) {
    server_.begin();
    listening_ = true;
    if (Serial) Serial.printf("[CHAT] ESP32 API: http://%s:%u\n", ip.toString().c_str(), unsigned(kBoardPort));
  }
  server_.handleClient();
}

void ChatLan::reply(int statusCode, const String &json) {
  server_.sendHeader("Cache-Control", "no-store");
  server_.send(statusCode, "application/json; charset=utf-8", json);
}

bool ChatLan::localClient() {
  const IPAddress ip = boardNetworkAddress();
  const uint32_t mask = network == BoardNetwork::AccessPoint ? kAccessPointMask : WiFi.subnetMask();
  const auto client = server_.client();
  const IPAddress remote = client.remoteIP();
  return mask && client.localIP() == ip &&
         (uint32_t(remote) & mask) == (uint32_t(ip) & mask);
}

bool ChatLan::authorize() {
  if (!localClient()) {
    reply(403, "{\"message\":\"Truy cập API ESP32 từ cùng mạng nội bộ.\"}");
    return false;
  }
  if (apiKeyMatches(server_)) return true;
  reply(401, "{\"message\":\"Khóa API ESP32 không hợp lệ.\"}");
  return false;
}

void ChatLan::status() {
  const auto *profile = app_.activeMetadata();
  const auto &runtime = app_.runtimeState();
  const auto &event = app_.lastUiEvent();
  String json = "{\"firmware\":\"smartir-multi-ac-chat-1\",\"activity_history\":true,\"boot_id\":" + quote(bootId_.c_str());
  json += ",\"door_auto\":" + app_.occupancyJson();
  json += ",\"room_conditions\":" + roomConditionsJson(app_);
  json += ",\"storage_ready\":" + String(boolean(app_.storageReady()));
  json += ",\"configuring\":" + String(boolean(app_.configuring()));
  json += ",\"phase\":" + quote(app_.setupPhase());
  json += ",\"learning_reposition_supported\":true";
  json += ",\"learning_reposition_all_steps\":true";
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
  json += '}';
  if (server_.arg("view") == "board") {
    const uint32_t internal = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    char heap[112];
    snprintf(heap, sizeof(heap), ",\"heap\":{\"free\":%u,\"minimum\":%u,\"largest\":%u}",
        static_cast<unsigned>(heap_caps_get_free_size(internal)),
        static_cast<unsigned>(heap_caps_get_minimum_free_size(internal)),
        static_cast<unsigned>(heap_caps_get_largest_free_block(internal)));
    json += heap;
    json += ",\"room_sensor\":" + quote(roomSensorStatus());
  }
  json += '}';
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
