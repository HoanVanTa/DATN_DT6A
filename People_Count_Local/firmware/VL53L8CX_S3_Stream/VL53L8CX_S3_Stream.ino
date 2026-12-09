// Sensor-only USB streamer. The PC owns calibration and counting.
#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>
#include "TofTransport.h"

BenchTof tof;
VL53L8CX_ResultsData ranges;
char bootId[17];
bool ranging = false;
uint32_t sequence = 0, lastFrame = 0, lastStatus = 0, lastRetry = 0;
uint8_t errors = 0;

void statusPacket(const char *message) {
  Serial.printf("{\"type\":\"sensor_status\",\"firmware\":\"tof-stream-s3-1\",\"boot_id\":\"%s\",\"ready\":%s,\"message\":\"%s\",\"sample_hz\":5}\n",
                bootId, ranging ? "true" : "false", message);
}

void clearBus() {
  pinMode(8, INPUT);
  pinMode(9, OUTPUT_OPEN_DRAIN); digitalWrite(9, HIGH);
  delay(2);
  for (uint8_t i = 0; i < 9; ++i) {
    digitalWrite(9, LOW); delayMicroseconds(10);
    digitalWrite(9, HIGH); delayMicroseconds(10);
  }
  pinMode(8, OUTPUT_OPEN_DRAIN); digitalWrite(8, LOW);
  delayMicroseconds(10); digitalWrite(9, HIGH); delayMicroseconds(10);
  digitalWrite(8, HIGH); delayMicroseconds(10);
  pinMode(8, INPUT); pinMode(9, INPUT);
}

bool startSensor() {
  uint8_t alive = 0, error = 255;
  for (uint8_t attempt = 0; attempt < 3; ++attempt) {
    Wire.end(); clearBus(); Wire.setBufferSize(256);
    Wire.begin(8, 9, 100000); Wire.setTimeOut(100); delay(100);
    error = tof.is_alive(&alive);
    if (!error && alive) break;
    delay(100);
  }
  if (error || !alive) { statusPacket("sensor_not_found"); return false; }
  statusPacket("loading_sensor_firmware");
  if (tof.init()) { statusPacket("init_failed"); return false; }
  if (tof.set_resolution(VL53L8CX_RESOLUTION_8X8) ||
      tof.set_ranging_frequency_hz(5) ||
      tof.set_ranging_mode(VL53L8CX_RANGING_MODE_CONTINUOUS) ||
      tof.start_ranging()) { statusPacket("ranging_start_failed"); return false; }
  lastFrame = millis(); errors = 0;
  return true;
}

void framePacket() {
  Serial.printf("{\"type\":\"tof_frame\",\"boot_id\":\"%s\",\"seq\":%lu,\"t_ms\":%lu,\"distance_mm\":[",
                bootId, (unsigned long)++sequence, (unsigned long)millis());
  for (uint8_t z = 0; z < 64; ++z) {
    if (z) Serial.print(',');
    Serial.print(ranges.distance_mm[z * VL53L8CX_NB_TARGET_PER_ZONE]);
  }
  Serial.print("],\"target_status\":[");
  for (uint8_t z = 0; z < 64; ++z) {
    if (z) Serial.print(',');
    Serial.print(ranges.target_status[z * VL53L8CX_NB_TARGET_PER_ZONE]);
  }
  Serial.print("],\"nb_target_detected\":[");
  for (uint8_t z = 0; z < 64; ++z) {
    if (z) Serial.print(',');
    Serial.print(ranges.nb_target_detected[z]);
  }
  Serial.println("]}");
}

void setup() {
  Serial.begin(115200);
  uint32_t started = millis();
  while (!Serial && millis() - started < 5000) delay(10);
  snprintf(bootId, sizeof(bootId), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
  ranging = startSensor();
  lastRetry = millis();
  statusPacket(ranging ? "ranging_ready" : "check_sensor_power_and_I2C");
}

void loop() {
  // No IR, Wi-Fi, persistent writes or control commands in this firmware.
  while (Serial.available()) Serial.read();
  if (!ranging) {
    if (millis() - lastRetry > 15000) {
      ranging = startSensor(); lastRetry = millis();
      statusPacket(ranging ? "ranging_ready" : "check_sensor_power_and_I2C");
    }
  } else {
    uint8_t ready = 0;
    uint8_t error = tof.check_data_ready(&ready);
    if (!error && ready) {
      error = tof.get_ranging_data(&ranges);
      if (!error) { framePacket(); lastFrame = millis(); errors = 0; }
    }
    if (error) ++errors;
    if (errors > 20 || millis() - lastFrame > 4000) {
      ranging = false; lastRetry = millis();
      statusPacket("no_fresh_frame_check_I2C");
    }
  }
  if (millis() - lastStatus > 2000) {
    lastStatus = millis(); statusPacket(ranging ? "ranging" : "sensor_not_ready");
  }
  delay(2);
}
