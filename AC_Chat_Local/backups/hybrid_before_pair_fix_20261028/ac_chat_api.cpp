// Local chat transport only. The original hybrid driver owns all IR/NVS operations.
#include "ac_chat_api.h"
#include "ac_hybrid_driver.h"
#include "ac_mqtt_handler.h"
#include "ac_onboarding.h"
#include "ac_profile.h"
#include "ac_raw_store.h"
#include "ac_state_model.h"
#include "config.h"

#include <ArduinoJson.h>
#include <WebServer.h>
#include <WiFi.h>
#include <math.h>

namespace {
WebServer server(AC_CHAT_HTTP_PORT);
bool enabled = false, started = false, serialBusy = false;
bool powerKnown = false, temperatureKnown = false, hasSent = false;
uint32_t lastSend = 0, lastReconnect = 0;
AcClimateState observed;
String bootId, lastIp;
struct Reply { String id, body, json; int code = 200; };
Reply replies[8];
uint8_t replyPosition = 0;

bool validId(const String &value) {
  if (!value.length() || value.length() > 48) return false;
  for (char c : value)
    if (!isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
  return true;
}

void observeModel() {
  const auto &now = acStateModel.climate();
  if (now.power != observed.power) powerKnown = true;
  if (fabsf(now.tempC - observed.tempC) >= 0.5f) temperatureKnown = true;
  observed = now;
}

const char *modeName(stdAc::opmode_t mode) {
  switch (mode) {
    case stdAc::opmode_t::kCool: return "COOL";
    case stdAc::opmode_t::kDry: return "DRY";
    case stdAc::opmode_t::kFan: return "FAN";
    case stdAc::opmode_t::kHeat: return "HEAT";
    default: return "AUTO";
  }
}

void addState(JsonDocument &doc) {
  const auto &profile = acHybridDriver.profile();
  const auto &climate = acStateModel.climate();
  JsonObject state = doc["state"].to<JsonObject>();
  if (powerKnown) state["power"] = climate.power;
  else state["power"] = nullptr;
  if (temperatureKnown) state["temperature"] = climate.tempC;
  else state["temperature"] = nullptr;
  state["temperature_reference_known"] = temperatureKnown;
  state["room_temperature"] = nullptr;
  state["paired"] = acProfileStore.isPaired();
  state["profile"] = profile.mode == AcControlMode::kSemantic ? "semantic" :
                        profile.mode == AcControlMode::kRawFallback ? "raw" : "none";
  state["temperature_trusted"] = acProfileTempTrusted(profile);
  state["mode_name"] = modeName(climate.mode);
  state["fan_name"] = climate.fan == stdAc::fanspeed_t::kAuto ? "AUTO" : "Profile";
  state["pairing"] = acOnboarding.isActive();
  state["serial_learning"] = serialBusy;
  state["learning"] = nullptr;
  state["last_learn"] = nullptr;
  JsonArray slots = state["learned_slots"].to<JsonArray>();
  for (int t = AC_TEMP_MIN; t <= AC_TEMP_MAX; ++t) {
    String name = "cool_" + String(t);
    if (acRawStoreExists(name.c_str())) slots.add(name);
  }
}

void sendJson(int code, JsonDocument &doc) {
  String output; serializeJson(doc, output);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json; charset=utf-8", output);
}
void error(int code, const char *message) {
  JsonDocument doc; doc["ok"] = false; doc["message"] = message;
  sendJson(code, doc);
}
bool authorized() {
  if (server.header("X-AC-Key") == AC_CHAT_API_KEY) return true;
  error(401, "API key khong dung."); return false;
}
void statusHandler() {
  if (!authorized()) return;
  JsonDocument doc;
  doc["firmware"] = "iot-ir-ac-hybrid-chat-1";
  doc["base_firmware"] = DTG_FIRMWARE_VERSION;
  doc["boot_id"] = bootId;
  doc["uptime_ms"] = millis();
  doc["local_only"] = bool(AC_CHAT_LOCAL_ONLY);
  doc["physical_confirmation"] = false;
  doc["capabilities"]["learn"] = false;
  doc["capabilities"]["existing_profile"] = true;
  addState(doc); sendJson(200, doc);
}
void commandHandler() {
  if (!authorized()) return;
  String body = server.arg("plain");
  if (!body.length() || body.length() > 512) return error(400, "JSON qua dai hoac rong.");
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::NestingLimit(3)) || !doc.is<JsonObject>())
    return error(400, "JSON khong hop le.");
  String id = doc["request_id"] | "";
  if (!validId(id) || String(doc["boot_id"] | "") != bootId)
    return error(409, "Phien ESP32 da thay doi. Doc trang thai truoc khi gui lenh moi.");
  for (auto &entry : replies) {
    if (entry.id != id) continue;
    if (entry.body != body) return error(409, "request_id da duoc dung voi lenh khac.");
    server.send(entry.code, "application/json; charset=utf-8", entry.json); return;
  }
  if (serialBusy || acOnboarding.isActive()) return error(409, "Dang pair/hoc qua Serial. Cho hoan tat truoc khi dieu khien.");
  if (!acProfileStore.isPaired()) return error(409, "Chua co profile. Dung pair trong Serial nhu firmware goc.");
  String action = doc["action"] | "";
  AcClimateState target = acStateModel.climate();
  const auto &profile = acHybridDriver.profile();
  bool isPower = action == "power";
  if (isPower) {
    if (!doc["value"].is<bool>()) return error(400, "power phai la boolean.");
    target.power = doc["value"].as<bool>();
  } else if (action == "temperature" || action == "adjust_temperature") {
    if (!doc["value"].is<int>()) return error(400, "Nhiet do phai la so nguyen.");
    int value = doc["value"].as<int>();
    if (action == "adjust_temperature") {
      if (!temperatureKnown || fabsf(target.tempC - roundf(target.tempC)) > 0.01f)
        return error(409, "Chua biet moc nhiet do. Hay dat mot nhiet do tuyet doi truoc.");
      if (!value || value < -5 || value > 5) return error(400, "Delta phai la -5..-1 hoac 1..5.");
      value += static_cast<int>(roundf(target.tempC));
    }
    if (value < AC_TEMP_MIN || value > AC_TEMP_MAX) return error(400, "Nhiet do ho tro 16..30 C.");
    char slot[16]; snprintf(slot, sizeof(slot), "cool_%d", value);
    // The existing applyClimate may fall back to the generic ON frame when a
    // temperature slot is missing. Reject that case before emitting any IR.
    if (!(acProfileSemanticTrusted(profile) && acProfileTempTrusted(profile)) && !acRawStoreExists(slot))
      return error(409, "Chua co ma cho nhiet do nay. Dung Serial: learn cool_XX. Profile hien tai duoc giu nguyen.");
    target.power = true; target.tempC = value; target.mode = stdAc::opmode_t::kCool;
  } else return error(400, "HTTP chi ho tro power, temperature, adjust_temperature. Pair/hoc dung Serial cu.");
  if (hasSent && millis() - lastSend < 1500) return error(429, "Cho 1.5 giay giua hai lenh IR.");

  // Exactly the same entry points as the original Serial control.
  bool ok = isPower ? acHybridDriver.sendPower(target.power) : acHybridDriver.applyClimate(target);
  if (!ok) return error(409, "Hybrid driver khong thuc hien duoc lenh. Kiem tra profile/ma da hoc.");
  lastSend = millis(); hasSent = true;
  powerKnown = true;
  // A raw ON frame can restore an unknown temperature. Do not assume that the
  // previous numeric setpoint remains valid after power-on.
  if (isPower && target.power) temperatureKnown = false;
  if (!isPower) temperatureKnown = fabsf(acStateModel.climate().tempC - target.tempC) < 0.1f;
  observed = acStateModel.climate();
  acMqttPublishFullState();
  JsonDocument reply;
  reply["ok"] = temperatureKnown || isPower;
  reply["status"] = reply["ok"].as<bool>() ? "sent" : "partial";
  reply["message"] = "Driver da phat IR. Neu nhiet do khong khop, kiem tra ma raw/profile; khong tu gui lai.";
  reply["request_id"] = id; reply["boot_id"] = bootId;
  reply["ir_sent"] = true; reply["physical_confirmation"] = false;
  addState(reply);
  String output; serializeJson(reply, output);
  auto &entry = replies[replyPosition];
  entry.id = id; entry.body = body; entry.json = output; entry.code = 200;
  replyPosition = (replyPosition + 1) % 8;
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", output);
}
} // namespace

void acChatApiBegin() {
  enabled = AC_CHAT_ENABLED && strlen(AC_CHAT_API_KEY) >= 16 && !String(AC_CHAT_API_KEY).startsWith("REPLACE_");
  if (!enabled) { Serial.println(F("[CHAT] HTTP disabled: configure ac_chat_config.h.")); return; }
  bootId = String(esp_random(), HEX) + String(esp_random(), HEX);
  observed = acStateModel.climate();
  powerKnown = acHybridDriver.profile().hasLastState;
  temperatureKnown = powerKnown && acProfileTempTrusted(acHybridDriver.profile());
  const char *headers[] = {"X-AC-Key"}; server.collectHeaders(headers, 1);
  server.on("/api/status", HTTP_GET, statusHandler);
  server.on("/api/command", HTTP_POST, commandHandler);
  server.onNotFound([] { error(404, "Not found"); });
  Serial.println(F("[CHAT] HTTP waits for Wi-Fi; existing IR profile retained."));
}

void acChatApiPoll(bool serialLearnPending) {
  if (!enabled) return;
  serialBusy = serialLearnPending;
  observeModel();
  if (WiFi.status() != WL_CONNECTED) {
#if AC_CHAT_LOCAL_ONLY
    if (millis() - lastReconnect >= 15000) { lastReconnect = millis(); WiFi.reconnect(); }
#endif
    return;
  }
  if (!started) { server.begin(); started = true; }
  String ip = WiFi.localIP().toString();
  if (ip != lastIp) {
    lastIp = ip;
    Serial.printf("[CHAT] API: http://%s:%u\n", ip.c_str(), AC_CHAT_HTTP_PORT);
  }
  server.handleClient();
}
