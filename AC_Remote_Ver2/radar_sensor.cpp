#include "radar_sensor.h"
#include <Arduino.h>

namespace smartir {
namespace {
constexpr int kRadarRx = 1;
constexpr uint32_t kRadarBaud = 256000;
constexpr uint32_t kRadarFreshMs = 250;
portMUX_TYPE radarLock = portMUX_INITIALIZER_UNLOCKED;
RadarReading latest;
RadarReport latestReport;
uint32_t updatedAt = 0;

void radarTask(void *) {
  Ld2410cDecoder decoder;
  RadarPresence presence;
  RadarReport report;
  for (;;) {
    for (unsigned i = 0; i < 512 && Serial1.available(); ++i) {
      const int byte = Serial1.read();
      if (byte < 0) break;
      if (decoder.feed(static_cast<uint8_t>(byte), report))
        presence.observe(report.target, millis());
    }
    const uint32_t now = millis();
    const auto reading = presence.snapshot(now);
    portENTER_CRITICAL(&radarLock);
    latest = reading;
    latestReport = report;
    updatedAt = now;
    portEXIT_CRITICAL(&radarLock);
    delay(10);
  }
}

void targetJson(char (&out)[44], bool active, const RadarTarget &target) {
  if (active && target.distanceCm > 0 && target.energy > 0 && target.energy <= 100) {
    snprintf(out, sizeof(out), "{\"distance_cm\":%u,\"energy\":%u}",
             static_cast<unsigned>(target.distanceCm), static_cast<unsigned>(target.energy));
  } else {
    strcpy(out, "null");
  }
}
}  // namespace

void radarSensorBegin() {
  Serial1.setRxBufferSize(512);
  Serial1.begin(kRadarBaud, SERIAL_8N1, kRadarRx, -1);
  xTaskCreatePinnedToCore(radarTask, "ld2410c", 3072, nullptr, 1, nullptr, 0);
}

RadarReading radarSensorReading() {
  portENTER_CRITICAL(&radarLock);
  const RadarReading reading = latest;
  const uint32_t readAt = updatedAt;
  portEXIT_CRITICAL(&radarLock);
  if (!readAt || millis() - readAt > kRadarFreshMs) return {};
  return reading;
}

int radarSensorPresence() {
  return radarSensorReading().presence;
}

size_t radarSensorJson(char (&line)[256], const char *bootId, uint32_t sequence, uint32_t now) {
  portENTER_CRITICAL(&radarLock);
  const RadarReading reading = latest;
  const RadarReport report = latestReport;
  const uint32_t readAt = updatedAt;
  portEXIT_CRITICAL(&radarLock);
  const bool fresh = readAt != 0 && millis() - readAt <= kRadarFreshMs && reading.target >= 0;
  static constexpr const char *targets[] = {"0", "1", "2", "3"};
  char moving[44], stationary[44];
  targetJson(moving, fresh && (reading.target & 1), report.moving);
  targetJson(stationary, fresh && (reading.target & 2), report.stationary);
  const int length = snprintf(line, sizeof(line),
      "{\"type\":\"radar_frame\",\"boot_id\":\"%s\",\"seq\":%lu,\"t_ms\":%lu,"
      "\"revision\":%lu,\"target\":%s,\"present\":%s,\"moving\":%s,\"stationary\":%s}\n",
      bootId, static_cast<unsigned long>(sequence), static_cast<unsigned long>(now),
      static_cast<unsigned long>(reading.revision), fresh ? targets[reading.target] : "null",
      !fresh || reading.presence < 0 ? "null" : reading.presence ? "true" : "false",
      moving, stationary);
  return length > 0 && length < static_cast<int>(sizeof(line)) ? length : 0;
}

void radarSensorTick(const char *bootId) {
  static uint32_t lastSent = 0, sequence = 0;
  const uint32_t now = millis();
  if (now - lastSent < 200u || Serial.availableForWrite() < 256) return;
  char line[256];
  const size_t length = radarSensorJson(line, bootId, sequence + 1, now);
  if (length &&
      Serial.write(reinterpret_cast<const uint8_t *>(line), length) == static_cast<size_t>(length)) {
    ++sequence;
    lastSent = now;
  }
}
}  // namespace smartir
