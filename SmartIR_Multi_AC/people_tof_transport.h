#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <vl53l8cx_api.h>

// ST ULD with project-local I2C callbacks. Each transfer is bounded and every
// read chunk explicitly addresses its register; no global library edits.
class BenchTof {
 public:
  struct IoError {
    const char *operation = nullptr;
    uint16_t reg = 0;
    uint8_t actual = 0, expected = 0;
  };

  static constexpr uint8_t kAddress = VL53L8CX_DEFAULT_I2C_ADDRESS >> 1;

  BenchTof() {
    device.platform.address = VL53L8CX_DEFAULT_I2C_ADDRESS;
    device.platform.handle = this;
    device.platform.Write = write;
    device.platform.Read = read;
    device.platform.Wait = wait;
  }
  const IoError &ioError() const { return error; }
  uint8_t is_alive(uint8_t *alive) { return run(vl53l8cx_is_alive, alive); }
  uint8_t init() { return run(vl53l8cx_init); }
  uint8_t set_resolution(uint8_t v) { return run(vl53l8cx_set_resolution, v); }
  uint8_t set_ranging_frequency_hz(uint8_t v) { return run(vl53l8cx_set_ranging_frequency_hz, v); }
  uint8_t set_ranging_mode(uint8_t v) { return run(vl53l8cx_set_ranging_mode, v); }
  uint8_t start_ranging() { return run(vl53l8cx_start_ranging); }
  uint8_t check_data_ready(uint8_t *ready) { return run(vl53l8cx_check_data_ready, ready); }
  uint8_t get_ranging_data(VL53L8CX_ResultsData *data) { return run(vl53l8cx_get_ranging_data, data); }

 private:
  VL53L8CX_Configuration device = {};
  IoError error;
  static constexpr uint32_t CHUNK = 32;

  template<typename Operation, typename... Args>
  uint8_t run(Operation op, Args... args) {
    error = {};
    return op(&device, args...);
  }

  static constexpr uint8_t kIoFailure = VL53L8CX_STATUS_ERROR;

  static uint8_t wait(void *handle, uint32_t ms) {
    if (static_cast<BenchTof *>(handle)->error.operation) return kIoFailure;
    delay(ms);
    return 0;
  }

  static void selectRegister(uint16_t reg) {
    Wire.beginTransmission(kAddress);
    Wire.write(static_cast<uint8_t>(reg >> 8));
    Wire.write(static_cast<uint8_t>(reg));
  }

  static uint8_t write(void *handle, uint16_t reg, uint8_t *data, uint32_t size) {
    auto &io = static_cast<BenchTof *>(handle)->error;
    if (io.operation) return kIoFailure;
    for (uint32_t offset = 0; offset < size;) {
      const uint8_t count = size - offset > CHUNK ? CHUNK : size - offset;
      const uint16_t current = reg + offset;
      selectRegister(current);
      const uint8_t accepted = Wire.write(data + offset, count);
      const uint8_t status = Wire.endTransmission(true);
      if (status || accepted != count) {
        io = status ? IoError{"write_status", current, status, 0} :
                      IoError{"short_write", current, accepted, count};
        return kIoFailure;
      }
      offset += count;
    }
    return 0;
  }
  static uint8_t read(void *handle, uint16_t reg, uint8_t *data, uint32_t size) {
    auto &io = static_cast<BenchTof *>(handle)->error;
    if (io.operation) {
      memset(data, 0, size);
      return kIoFailure;
    }
    for (uint32_t offset = 0; offset < size;) {
      const uint8_t count = size - offset > CHUNK ? CHUNK : size - offset;
      const uint16_t current = reg + offset;
      selectRegister(current);
      const uint8_t status = Wire.endTransmission(false);
      if (status) {
        io = {"register_status", current, status, 0};
        memset(data, 0, size);
        return kIoFailure;
      }
      const uint8_t received = Wire.requestFrom(kAddress, count, true);
      if (received != count) {
        while (Wire.available()) Wire.read();
        io = {"short_read", current, received, count};
        // The ULD may parse this buffer even when the transfer failed.
        memset(data, 0, size);
        return kIoFailure;
      }
      for (uint8_t i = 0; i < count; ++i) data[offset + i] = Wire.read();
      offset += count;
    }
    return 0;
  }
};

