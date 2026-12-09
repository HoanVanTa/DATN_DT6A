#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <vl53l8cx_api.h>

// ST ULD with project-local I2C callbacks. Each transfer is bounded and every
// read chunk explicitly addresses its register; no global library edits.
class BenchTof {
 public:
  BenchTof() {
    device.platform.address = VL53L8CX_DEFAULT_I2C_ADDRESS;
    device.platform.handle = &device.platform;
    device.platform.Write = write;
    device.platform.Read = read;
    device.platform.Wait = wait;
  }
  void begin() {}
  uint8_t is_alive(uint8_t *alive) { return vl53l8cx_is_alive(&device, alive); }
  uint8_t init() { return vl53l8cx_init(&device); }
  uint8_t set_resolution(uint8_t v) { return vl53l8cx_set_resolution(&device, v); }
  uint8_t set_ranging_frequency_hz(uint8_t v) { return vl53l8cx_set_ranging_frequency_hz(&device, v); }
  uint8_t set_ranging_mode(uint8_t v) { return vl53l8cx_set_ranging_mode(&device, v); }
  uint8_t start_ranging() { return vl53l8cx_start_ranging(&device); }
  uint8_t check_data_ready(uint8_t *ready) { return vl53l8cx_check_data_ready(&device, ready); }
  uint8_t get_ranging_data(VL53L8CX_ResultsData *data) { return vl53l8cx_get_ranging_data(&device, data); }

 private:
  VL53L8CX_Configuration device = {};
  static constexpr uint32_t CHUNK = 32;

  static uint8_t address(void *handle) {
    return static_cast<VL53L8CX_Platform *>(handle)->address >> 1;
  }
  static uint8_t wait(void *, uint32_t ms) { delay(ms); return 0; }
  static uint8_t write(void *handle, uint16_t reg, uint8_t *data, uint32_t size) {
    for (uint32_t offset = 0; offset < size;) {
      const uint8_t count = size - offset > CHUNK ? CHUNK : size - offset;
      const uint16_t current = reg + offset;
      Wire.beginTransmission(address(handle));
      Wire.write(static_cast<uint8_t>(current >> 8));
      Wire.write(static_cast<uint8_t>(current));
      const size_t accepted = Wire.write(data + offset, count);
      const uint8_t status = Wire.endTransmission(true);
      if (status || accepted != count) {
        Serial.printf("I2C_WRITE_FAIL reg=0x%04X status=%u accepted=%u/%u\n",
                      current, status, (unsigned)accepted, count);
        return status ? status : 255;
      }
      offset += count;
    }
    return 0;
  }
  static uint8_t read(void *handle, uint16_t reg, uint8_t *data, uint32_t size) {
    for (uint32_t offset = 0; offset < size;) {
      const uint8_t count = size - offset > CHUNK ? CHUNK : size - offset;
      const uint16_t current = reg + offset;
      Wire.beginTransmission(address(handle));
      Wire.write(static_cast<uint8_t>(current >> 8));
      Wire.write(static_cast<uint8_t>(current));
      const uint8_t status = Wire.endTransmission(false);
      if (status) {
        Serial.printf("I2C_READ_ADDRESS_FAIL reg=0x%04X status=%u\n", current, status);
        return status;
      }
      const size_t received = Wire.requestFrom(address(handle), count, true);
      if (received != count) {
        while (Wire.available()) Wire.read();
        Serial.printf("I2C_SHORT_READ reg=0x%04X received=%u/%u\n", current, (unsigned)received, count);
        return 255;
      }
      for (uint8_t i = 0; i < count; ++i) data[offset + i] = Wire.read();
      offset += count;
    }
    return 0;
  }
};
