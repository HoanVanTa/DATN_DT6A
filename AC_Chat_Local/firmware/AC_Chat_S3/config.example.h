#pragma once
// Copy to config.h, then fill in your Wi-Fi and key. Do not publish config.h.
constexpr char WIFI_SSID[] = "YOUR_2_4_GHZ_WIFI";
constexpr char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";
// Generate a key on the PC: python -c "import secrets; print(secrets.token_hex(16))"
constexpr char API_KEY[] = "REPLACE_WITH_YOUR_RANDOM_KEY";
// ESP32-S3 only. Match these to your board and transistor circuit.
constexpr uint16_t IR_RX_PIN = 4;
constexpr uint16_t IR_TX_PIN = 5;
constexpr uint16_t IR_CARRIER_KHZ = 38;
