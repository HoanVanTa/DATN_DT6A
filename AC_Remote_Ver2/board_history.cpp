#include "board_history.h"
#include "profile_store.h"
#include <FFat.h>
#include <stddef.h>

namespace smartir {
namespace {
constexpr char kPath[] = "/smartir/history-v1.bin";
constexpr char kPassagesPath[] = "/smartir/passages-v1.bin";
constexpr char kHandPassagesPath[] = "/smartir/passages-hand-v1.bin";
constexpr uint32_t kCapacity = 256;
constexpr uint32_t kVisible = 24;
enum Kind : uint8_t { CommandEvent, RoomReturn, DoorEnter, DoorExit };
struct Event {
  uint32_t id = 0, epoch = 0, uptime = 0, seconds = 0;
  int16_t value = 0, people = -1;
  int8_t slot = -1;
  uint8_t automatic = 0, sent = 0, turnedOn = 0;
  uint8_t kind = CommandEvent, action = 0, handTest = 0, reserved = 0;
  uint32_t checksum = 0;
};

struct Journal {
  const char *path;
  uint32_t nextId = 0;
  bool writeFailed = false;
};
Journal climate{kPath}, doorwayPassages{kPassagesPath}, handPassages{kHandPassagesPath};
uint32_t clockSeconds = 0, clockAt = 0, vacantSince = 0;
int vacantSlot = -1;

uint32_t checksum(const Event &event) {
  return crc32Update(0xffffffffu, &event, offsetof(Event, checksum)) ^ 0xffffffffu;
}

bool readEvent(fs::File &file, uint32_t position, Event &event) {
  const uint32_t offset = position * sizeof(Event);
  return offset + sizeof(Event) <= file.size() && file.seek(offset) &&
      file.read(reinterpret_cast<uint8_t *>(&event), sizeof(event)) == sizeof(event) &&
      event.id && (event.id - 1) % kCapacity == position && event.checksum == checksum(event);
}

bool restoreIndex(Journal &journal) {
  if (journal.nextId) return true;
  if (!FFat.exists(journal.path)) {
    journal.nextId = 1;
    return true;
  }
  auto file = FFat.open(journal.path, FILE_READ);
  if (!file) return false;
  uint32_t greatest = 0;
  Event event;
  for (uint32_t slot = 0; slot < kCapacity && slot * sizeof(Event) < file.size(); ++slot) {
    if (readEvent(file, slot, event) && event.id > greatest) greatest = event.id;
  }
  journal.nextId = greatest + 1;
  return true;
}

bool append(Journal &journal, Event event, uint32_t at) {
  if (!restoreIndex(journal)) {
    journal.writeFailed = true;
    return false;
  }
  auto file = FFat.open(journal.path, FFat.exists(journal.path) ? "r+" : "w+");
  event.id = journal.nextId;
  const uint32_t now = millis();
  event.epoch = clockSeconds ? clockSeconds + (now - clockAt) / 1000 - (now - at) / 1000 : 0;
  event.uptime = at / 1000;
  event.checksum = checksum(event);
  const uint32_t offset = ((event.id - 1) % kCapacity) * sizeof(event);
  if (!file || !file.seek(offset) ||
      file.write(reinterpret_cast<const uint8_t *>(&event), sizeof(event)) != sizeof(event)) {
    journal.writeFailed = true;
    return false;
  }
  file.flush();
  ++journal.nextId;
  journal.writeFailed = false;
  return true;
}
}

void syncHistoryClock(uint32_t unixSeconds) {
  clockAt = millis();
  clockSeconds = unixSeconds;
}

void recordClimateCommand(const Command &command, bool automatic, bool handTest, bool sent, int people,
                          int slot, const RuntimeState &before, const RuntimeState &after) {
  Event event;
  event.action = static_cast<uint8_t>(command.action);
  event.handTest = handTest;
  event.value = command.value;
  event.automatic = automatic;
  event.sent = sent;
  event.people = people;
  event.slot = slot;
  event.turnedOn = sent && after.desired.power &&
      (command.action == Action::PowerOn || (before.powerKnown && !before.desired.power));
  if (sent && automatic && !handTest && command.action == Action::PowerOff && people == 0) {
    vacantSince = millis();
    vacantSlot = slot;
  } else if (sent && after.desired.power && slot == vacantSlot) {
    vacantSlot = -1;
  }
  append(climate, event, millis());
}

void recordRoomReturn(bool countValid, int people, int slot) {
  if (vacantSlot < 0) return;
  if (!countValid || slot != vacantSlot) {
    vacantSlot = -1;
    return;
  }
  if (!people) return;
  Event event;
  event.kind = RoomReturn;
  event.automatic = 1;
  event.people = people;
  event.slot = slot;
  event.seconds = (millis() - vacantSince) / 1000;
  vacantSlot = -1;
  append(climate, event, millis());
}

bool awaitingRoomReturn() { return vacantSlot >= 0; }

String climateHistoryJson(bool storageReady, uint32_t before) {
  if (!storageReady || !restoreIndex(climate)) return "{\"ready\":false}";
  auto file = FFat.open(kPath, FILE_READ);
  if (!file && FFat.exists(kPath)) return "{\"ready\":false}";
  uint32_t offCount = 0, waitSeconds = 0, visible = 0, lastVisible = 0, nextBefore = 0;
  String json = "{\"ready\":true,\"events\":[";
  json.reserve(4500);
  Event event;
  for (uint32_t age = 1; file && age < climate.nextId && age <= kCapacity; ++age) {
    const uint32_t id = climate.nextId - age;
    if (!readEvent(file, (id - 1) % kCapacity, event) || event.id != id) continue;
    if (event.kind == RoomReturn) waitSeconds += event.seconds;
    else if (event.automatic && !event.handTest && event.sent && event.action == static_cast<uint8_t>(Action::PowerOff)) ++offCount;
    if (before && id >= before) continue;
    if (visible >= kVisible) {
      nextBefore = lastVisible;
      continue;
    }
    lastVisible = id;
    if (visible++) json += ',';
    char entry[224];
    snprintf(entry, sizeof(entry),
        "{\"epoch\":%lu,\"uptime\":%lu,\"seconds\":%lu,\"value\":%d,\"people\":%d,\"slot\":%d,"
        "\"auto\":%s,\"hand_test\":%s,\"sent\":%s,\"turned_on\":%s,\"return\":%s,\"action\":%u}",
        static_cast<unsigned long>(event.epoch), static_cast<unsigned long>(event.uptime),
        static_cast<unsigned long>(event.seconds), event.value, event.people, event.slot,
        event.automatic ? "true" : "false", event.handTest ? "true" : "false", event.sent ? "true" : "false",
        event.turnedOn ? "true" : "false", event.kind == RoomReturn ? "true" : "false",
        static_cast<unsigned>(event.action));
    json += entry;
  }
  json += "],\"auto_offs\":"; json += offCount;
  json += ",\"vacant_seconds\":"; json += waitSeconds;
  json += ",\"next_before\":"; json += nextBefore;
  json += ",\"write_failed\":"; json += (climate.writeFailed ? "true}" : "false}");
  return json;
}

bool recordDoorwayPassage(bool entering, bool handTest, int count, uint32_t at) {
  Event event;
  event.kind = entering ? DoorEnter : DoorExit;
  event.people = count;
  event.handTest = handTest;
  return append(handTest ? handPassages : doorwayPassages, event, at);
}

String passageHistoryJson(bool storageReady, bool handTest, uint32_t before, bool lost) {
  auto &passages = handTest ? handPassages : doorwayPassages;
  if (!storageReady || !restoreIndex(passages)) return "{\"ready\":false}";
  auto file = FFat.open(passages.path, FILE_READ);
  if (!file && FFat.exists(passages.path)) return "{\"ready\":false}";
  uint32_t entered = 0, exited = 0, visible = 0, lastVisible = 0, nextBefore = 0;
  String json = "{\"ready\":true,\"events\":[";
  json.reserve(2300);
  Event event;
  for (uint32_t age = 1; file && age < passages.nextId && age <= kCapacity; ++age) {
    const uint32_t id = passages.nextId - age;
    if (!readEvent(file, (id - 1) % kCapacity, event) || event.id != id ||
        (event.kind != DoorEnter && event.kind != DoorExit) || event.handTest != handTest) continue;
    const bool entering = event.kind == DoorEnter;
    if (entering) ++entered;
    else ++exited;
    if (before && id >= before) continue;
    if (visible >= kVisible) {
      nextBefore = lastVisible;
      continue;
    }
    lastVisible = id;
    if (visible++) json += ',';
    char entry[128];
    snprintf(entry, sizeof(entry), "{\"id\":%lu,\"kind\":\"%s\",\"epoch\":%lu,\"count\":%d}",
        static_cast<unsigned long>(id), entering ? "in" : "out",
        static_cast<unsigned long>(event.epoch), event.people);
    json += entry;
  }
  json += "],\"entered\":"; json += entered;
  json += ",\"exited\":"; json += exited;
  json += ",\"next_before\":"; json += nextBefore;
  json += ",\"write_failed\":"; json += (passages.writeFailed || lost ? "true}" : "false}");
  return json;
}
}
