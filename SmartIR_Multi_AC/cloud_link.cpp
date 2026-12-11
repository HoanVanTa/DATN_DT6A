#include "cloud_link.h"

#if __has_include("cloud_private.h")
#include "cloud_private.h"
#include "cloud_root_ca.h"
#include "command_planner.h"
#include "people_sensor.h"
#include "radar_sensor.h"
#include "smartir_app.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_system.h>
#include <time.h>

namespace smartir {
namespace {
constexpr uint32_t kPollMs = 12000;
constexpr size_t kReportSize = 640;
constexpr char kPlaceholder[] = "replace-with-a-new-random-device-key";

struct Report { char json[kReportSize]; };
struct RemoteCommand {
  char id[33];
  char action[6];
  int value;
  int slot;
  unsigned long generation;
  unsigned long expiresAt;
};
struct Ack {
  char id[33];
  char code[49];
  bool sent;
};

QueueHandle_t reports, commands, acks;
char boot[17];

const char *jsonBool(bool value) { return value ? "true" : "false"; }

String quote(const char *value) {
  String result = "\"";
  for (; *value; ++value) {
    if (*value == '"' || *value == '\\') result += '\\';
    if (static_cast<unsigned char>(*value) >= 32) result += *value;
  }
  return result + '"';
}

bool translate(const RemoteCommand &remote, Command &command) {
  if (!strcmp(remote.action, "on") && remote.value == 0) command = {Action::PowerOn};
  else if (!strcmp(remote.action, "off") && remote.value == 0) command = {Action::PowerOff};
  else if (!strcmp(remote.action, "temp") && remote.value >= 17 && remote.value <= 30)
    command = {Action::SetTemp, remote.value};
  else if (!strcmp(remote.action, "fan") && remote.value >= 0 && remote.value <= 3)
    command = {Action::SetFan, remote.value};
  else return false;
  return true;
}

void addCommand(const String &line) {
  RemoteCommand command{};
  char trailing;
  if (line.length() > 96 ||
      sscanf(line.c_str(), "%32[0-9a-f] %5[a-z] %d %d %lu %lu%c", command.id, command.action,
             &command.value, &command.slot, &command.generation, &command.expiresAt, &trailing) != 6 ||
      strlen(command.id) != 32) return;
  xQueueOverwrite(commands, &command);
}

void syncCloud(void *) {
  bool clockStarted = false;
  for (;;) {
    if (WiFi.status() == WL_CONNECTED) {
      if (!clockStarted) {
        configTime(0, 0, "pool.ntp.org", "time.google.com");
        clockStarted = true;
      }
      Report report{};
      if (time(nullptr) >= 1735689600 && xQueuePeek(reports, &report, 0) == pdTRUE) {
        Ack ack{};
        const bool haveAck = xQueuePeek(acks, &ack, 0) == pdTRUE;
        String body = String("{\"report\":") + report.json;
        if (haveAck) {
          body += ",\"ack\":{\"id\":" + quote(ack.id) + ",\"code\":" + quote(ack.code) +
                  ",\"sent\":" + jsonBool(ack.sent) + "}";
        }
        body += '}';
        WiFiClientSecure tls;
        tls.setCACert(kCloudRootCa);
        tls.setHandshakeTimeout(5);
        HTTPClient http;
        http.setConnectTimeout(3000);
        http.setTimeout(3000);
        if (http.begin(tls, SMARTIR_CLOUD_URL)) {
          http.addHeader("Content-Type", "application/json");
          http.addHeader("Authorization", String("Bearer ") + SMARTIR_CLOUD_KEY);
          const int status = http.POST(body);
          if ((status == 200 || status == 204) && haveAck) xQueueReceive(acks, &ack, 0);
          if (status == 200) addCommand(http.getString());
          http.end();
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(kPollMs));
  }
}

void executeRemote(SmartIrApp &app, const RemoteCommand &remote) {
  Ack ack{};
  strlcpy(ack.id, remote.id, sizeof(ack.id));
  const char *code = "profile_changed";
  const auto *profile = app.activeProfile();
  Command command{Action::PowerOff};
  if (remote.expiresAt <= static_cast<unsigned long>(time(nullptr))) {
    code = "expired";
  } else if (profile && !app.configuring() &&
             profile->meta.slot == remote.slot && profile->meta.generation == remote.generation &&
             translate(remote, command)) {
    CommandPlan plan;
    const PlanError error = planCommand(*profile, app.runtimeState(), command, &plan);
    if (error != PlanError::None) {
      code = planErrorCode(error);
    } else {
      CommandReply reply;
      app.execute(command, &reply);
      ack.sent = reply.irSent;
      code = reply.code;
    }
  }
  strlcpy(ack.code, code, sizeof(ack.code));
  xQueueOverwrite(acks, &ack);
}

void publishReport(const SmartIrApp &app) {
  const auto *profile = app.activeMetadata();
  const auto &runtime = app.runtimeState();
  const auto door = peopleOccupancy();
  const int radar = radarSensorPresence();
  const unsigned fan = static_cast<unsigned>(runtime.desired.fan);
  String json;
  json.reserve(kReportSize);
  json = String("{\"boot\":") + quote(boot) + ",\"profile\":" + quote(profile ? profile->name : "");
  json += ",\"slot\":" + String(profile ? int(profile->slot) : -1);
  json += ",\"generation\":" + String(profile ? profile->generation : 0);
  json += ",\"minimum\":" + String(profile ? profile->minTemp : 17);
  json += ",\"maximum\":" + String(profile ? profile->maxTemp : 30);
  json += ",\"count\":" + (door.ready && door.countValid && door.count >= 0 ? String(door.count) : "null");
  json += ",\"radar\":" + String(radar < 0 ? "null" : jsonBool(radar != 0));
  json += ",\"target\":" + (runtime.targetKnown ? String(runtime.desired.degrees, 1) : "null");
  json += ",\"power\":" + String(runtime.powerKnown ? jsonBool(runtime.desired.power) : "null");
  json += ",\"fan\":" + (runtime.targetKnown && fan < 4 ? String(fan) : "null");
  json += ",\"auto\":" + String(jsonBool(app.occupancyEnabled()));
  json += ",\"configuring\":" + String(jsonBool(app.configuring())) + "}";
  Report report{};
  if (json.length() < sizeof(report.json)) {
    strlcpy(report.json, json.c_str(), sizeof(report.json));
    xQueueOverwrite(reports, &report);
  }
}
}

void cloudBegin() {
  if (strncmp(SMARTIR_CLOUD_URL, "https://", 8) ||
      strlen(SMARTIR_CLOUD_KEY) < 32 || !strcmp(SMARTIR_CLOUD_KEY, kPlaceholder)) return;
  snprintf(boot, sizeof(boot), "%08lx%08lx", static_cast<unsigned long>(esp_random()),
           static_cast<unsigned long>(esp_random()));
  reports = xQueueCreate(1, sizeof(Report));
  commands = xQueueCreate(1, sizeof(RemoteCommand));
  acks = xQueueCreate(1, sizeof(Ack));
  if (reports && commands && acks && xTaskCreate(syncCloud, "smartir-cloud", 12288, nullptr, 1, nullptr) == pdPASS)
    return;
  for (QueueHandle_t queue : {reports, commands, acks}) if (queue) vQueueDelete(queue);
  reports = commands = acks = nullptr;
  Serial.println("[CLOUD] Khong du bo nho de khoi dong ket noi.");
}

void cloudTick(SmartIrApp &app) {
  if (!reports) return;
  static uint32_t lastReport = millis() - 500;
  RemoteCommand command{};
  const bool haveCommand = xQueueReceive(commands, &command, 0) == pdTRUE;
  if (haveCommand) executeRemote(app, command);
  if (haveCommand || millis() - lastReport >= 500) {
    publishReport(app);
    lastReport = millis();
  }
}
}
#else
namespace smartir {
void cloudBegin() {}
void cloudTick(SmartIrApp &) {}
}
#endif
