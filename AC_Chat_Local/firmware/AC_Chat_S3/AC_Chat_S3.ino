// ESP32-S3 Wi-Fi -> learned infrared AC commands. Arduino core 3.x.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include "src/ir/IRremoteESP8266.h"
#include "src/ir/IRrecv.h"
#include "src/ir/IRsend.h"
#include <new>
#if __has_include("config.h")
#include "config.h"
#else
#include "config.example.h"
#endif
#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Select ESP32S3 Dev Module."
#endif

constexpr uint16_t kMaxTimings = 4096;
WebServer server(80);
Preferences storage;
IRrecv receiver(IR_RX_PIN, 4096, 50, true);
IRsend transmitter(IR_TX_PIN, false, true);
decode_results decoded;
String bootId, learning, lastLearn;
int powerTarget = -1, temperatureTarget = -1, lastLearnOk = -1;
uint32_t learningAt = 0, lastTx = 0, lastWifiAttempt = 0;
bool sentBefore = false, storageReady = false;
struct CachedReply { String id, body, reply; int code = 200; };
CachedReply replies[8];
uint8_t replyPosition = 0;

bool validId(const String &id) {
  if (id.length() < 1 || id.length() > 48) return false;
  for (char c : id) if (!isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
  return true;
}
bool validSlot(const String &slot) {
  if (slot == "off") return true;
  if (slot.length() != 7 || !slot.startsWith("cool_") || !isDigit(slot[5]) || !isDigit(slot[6])) return false;
  int t = slot.substring(5).toInt();
  return t >= 16 && t <= 30;
}
bool hasSlot(const String &slot) {
  size_t size = storage.getBytesLength(slot.c_str());
  return size >= 2 && size % 2 == 0 && size <= kMaxTimings * sizeof(uint16_t);
}
void addState(JsonDocument &doc) {
  JsonObject state = doc["state"].to<JsonObject>();
  if (powerTarget < 0) state["power"] = nullptr;
  else state["power"] = (powerTarget == 1);
  if (temperatureTarget < 0) state["temperature"] = nullptr;
  else state["temperature"] = temperatureTarget;
  state["room_temperature"] = nullptr; // No temperature sensor in this standalone version.
  if (learning.length()) state["learning"] = learning;
  else state["learning"] = nullptr;
  if (lastLearn.length()) state["last_learn"] = lastLearn;
  else state["last_learn"] = nullptr;
  if (lastLearnOk < 0) state["last_learn_ok"] = nullptr;
  else state["last_learn_ok"] = (lastLearnOk == 1);
  JsonArray slots = state["learned_slots"].to<JsonArray>();
  if (storageReady) {
    if (hasSlot("off")) slots.add("off");
    for (int t = 16; t <= 30; t++) {
      String slot = "cool_" + String(t);
      if (hasSlot(slot)) slots.add(slot);
    }
  }
}
void sendJson(int code, JsonDocument &doc) {
  String output; serializeJson(doc, output);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json; charset=utf-8", output);
}
void errorResponse(int code, const char *message) {
  JsonDocument doc; doc["ok"] = false; doc["message"] = message;
  sendJson(code, doc);
}
bool authorize() {
  if (server.header("X-AC-Key") != API_KEY) {
    errorResponse(401, "API key khong dung."); return false;
  }
  return true;
}
void statusHandler() {
  if (!authorize()) return;
  JsonDocument doc;
  doc["firmware"] = "ac-chat-1"; doc["boot_id"] = bootId;
  doc["uptime_ms"] = millis(); doc["storage_ready"] = storageReady;
  doc["ip"] = WiFi.localIP().toString();
  addState(doc); sendJson(200, doc);
}
void cancelLearning() { learning = ""; receiver.pause(); }

// Read first, transmit second. Failed reads never claim that IR was sent.
bool transmitSlot(const String &slot) {
  size_t bytes = storage.getBytesLength(slot.c_str());
  if (!hasSlot(slot)) return false;
  uint16_t *raw = new(std::nothrow) uint16_t[bytes / 2];
  if (!raw) return false;
  if (storage.getBytes(slot.c_str(), raw, bytes) != bytes) { delete[] raw; return false; }
  receiver.pause();
  transmitter.sendRaw(raw, bytes / 2, IR_CARRIER_KHZ);
  delete[] raw;
  lastTx = millis(); sentBefore = true;
  return true;
}
void commandHandler() {
  if (!authorize()) return;
  String body = server.arg("plain");
  if (body.length() == 0 || body.length() > 512) return errorResponse(400, "JSON qua dai hoac rong.");
  JsonDocument doc;
  if (deserializeJson(doc, body, DeserializationOption::NestingLimit(3)) || !doc.is<JsonObject>())
    return errorResponse(400, "JSON khong hop le.");
  String id = doc["request_id"] | "";
  if (!validId(id) || String(doc["boot_id"] | "") != bootId)
    return errorResponse(409, "Phien ESP32 da thay doi hoac request_id khong hop le. Doc trang thai truoc.");
  for (auto &cached : replies) {
    if (cached.id != id) continue;
    if (cached.body != body) return errorResponse(409, "request_id da duoc dung voi lenh khac.");
    server.send(cached.code, "application/json; charset=utf-8", cached.reply); return;
  }
  if (!storageReady) return errorResponse(503, "Khong mo duoc bo nho NVS.");
  String action = doc["action"] | "";
  if (learning.length() && action != "cancel_learn")
    return errorResponse(409, "Dang hoc remote. Huy hoc hoac cho hoc xong.");
  String result = "sent", slot;
  int nextTemp = temperatureTarget, nextPower = powerTarget;
  if (action == "learn") {
    if (!doc["value"].is<const char *>()) return errorResponse(400, "Ten ma hoc khong hop le.");
    slot = doc["value"].as<String>();
    if (!validSlot(slot)) return errorResponse(400, "Chi hoc off hoac cool_16..cool_30.");
    learning = slot; lastLearn = slot; lastLearnOk = -1; learningAt = millis();
    receiver.resume(); result = "learning";
  } else if (action == "cancel_learn") {
    cancelLearning(); lastLearnOk = 0; result = "cancelled";
  } else {
    if (action == "power") {
      if (!doc["value"].is<bool>()) return errorResponse(400, "power phai la boolean.");
      nextPower = doc["value"].as<bool>() ? 1 : 0;
      if (nextPower && nextTemp < 0) nextTemp = 26;
      slot = nextPower ? "cool_" + String(nextTemp) : "off";
    } else if (action == "temperature" || action == "adjust_temperature") {
      if (!doc["value"].is<int>()) return errorResponse(400, "Nhiet do phai la so nguyen.");
      int value = doc["value"].as<int>();
      if (action == "adjust_temperature") {
        if (value == 0 || value < -5 || value > 5) return errorResponse(400, "Delta phai la -5..-1 hoac 1..5.");
        if (nextTemp < 0) return errorResponse(409, "Chua biet nhiet do dat. Hay dat 26 do truoc.");
        nextTemp += value;
      } else nextTemp = value;
      if (nextTemp < 16 || nextTemp > 30) return errorResponse(400, "Nhiet do ho tro 16..30 C.");
      nextPower = 1; slot = "cool_" + String(nextTemp);
    } else return errorResponse(400, "Lenh khong ho tro.");
    if (!hasSlot(slot)) return errorResponse(409, "Chua hoc ma nay. Dung Hoc remote goc de hoc dung nhiet do hoac ma TAT.");
    if (sentBefore && millis() - lastTx < 1500) return errorResponse(429, "Cho it nhat 1.5 giay giua hai lan phat IR.");
    if (!transmitSlot(slot)) return errorResponse(500, "Khong doc/phat duoc ma IR. Trang thai yeu cau chua thay doi.");
    temperatureTarget = nextTemp; powerTarget = nextPower;
  }
  JsonDocument reply;
  reply["ok"] = true; reply["request_id"] = id; reply["boot_id"] = bootId;
  reply["status"] = result; reply["ir_sent"] = (result == "sent");
  reply["physical_confirmation"] = false;
  addState(reply);
  String output; serializeJson(reply, output);
  auto &cached = replies[replyPosition];
  cached.id = id; cached.body = body; cached.reply = output; cached.code = 200;
  replyPosition = (replyPosition + 1) % 8;
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", output);
}

void pollLearning() {
  if (!learning.length()) return;
  if (millis() - learningAt >= 20000) {
    Serial.println("LEARN TIMEOUT"); lastLearnOk = 0; cancelLearning(); return;
  }
  if (!receiver.decode(&decoded)) return;
  if (decoded.overflow) { lastLearnOk = 0; cancelLearning(); Serial.println("LEARN OVERFLOW"); return; }
  if (decoded.rawlen < 68) { receiver.resume(); return; } // Ignore short noise.
  uint32_t count = 0;
  for (uint16_t i = 1; i < decoded.rawlen; i++) {
    uint32_t us = uint32_t(decoded.rawbuf[i]) * kRawTick;
    count += 1 + (us ? ((us - 1) / 65535UL) * 2 : 0);
  }
  if (!count || count > kMaxTimings) { lastLearnOk = 0; cancelLearning(); return; }
  uint16_t *raw = new(std::nothrow) uint16_t[count];
  if (!raw) { lastLearnOk = 0; cancelLearning(); return; }
  uint16_t pos = 0;
  for (uint16_t i = 1; i < decoded.rawlen; i++) {
    uint32_t us = uint32_t(decoded.rawbuf[i]) * kRawTick;
    while (us > 65535UL) { raw[pos++] = 65535; raw[pos++] = 0; us -= 65535UL; }
    raw[pos++] = uint16_t(us);
  }
  size_t bytes = count * sizeof(uint16_t);
  lastLearnOk = storage.putBytes(learning.c_str(), raw, bytes) == bytes ? 1 : 0;
  Serial.printf("LEARN %s: %s (%lu timings)\n", learning.c_str(), lastLearnOk ? "SAVED" : "FAILED", static_cast<unsigned long>(count));
  delete[] raw; cancelLearning();
}

void setup() {
  Serial.begin(115200);
  if (strlen(API_KEY) < 16 || String(API_KEY).startsWith("REPLACE_") || String(WIFI_SSID).startsWith("YOUR_")) {
    Serial.println("Fill Wi-Fi and API_KEY in config.h before use.");
    while (true) delay(1000);
  }
  bootId = String(esp_random(), HEX) + String(esp_random(), HEX);
  storageReady = storage.begin("ac_chat", false);
  transmitter.begin(); receiver.enableIRIn(); receiver.pause();
  WiFi.mode(WIFI_STA); WiFi.setAutoReconnect(true); WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  const char *headers[] = {"X-AC-Key"}; server.collectHeaders(headers, 1);
  server.on("/api/status", HTTP_GET, statusHandler);
  server.on("/api/command", HTTP_POST, commandHandler);
  server.onNotFound([] { errorResponse(404, "Not found"); });
  server.begin();
  Serial.println("AC Chat S3: connecting Wi-Fi. RX=GPIO4 TX=GPIO5 by default.");
}
void loop() {
  static bool connected = false;
  bool nowConnected = WiFi.status() == WL_CONNECTED;
  if (nowConnected && !connected) Serial.printf("AC Chat IP: http://%s\n", WiFi.localIP().toString().c_str());
  connected = nowConnected;
  if (!nowConnected && millis() - lastWifiAttempt > 15000) {
    lastWifiAttempt = millis(); WiFi.reconnect();
  }
  server.handleClient(); pollLearning(); delay(2);
}
