#include "status_display.h"
#include "people_sensor.h"
#include "radar_sensor.h"
#include "smartir_app.h"
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <WiFi.h>
#include <Wire.h>
#include <freertos/queue.h>
#include <freertos/task.h>

namespace smartir {
namespace {
constexpr uint32_t kDisplayIntervalMs = 250;
constexpr uint32_t kRoomIntervalMs = 5000;
constexpr uint32_t kDisplayRetryMs = 2000;
constexpr uint32_t kIrMessageMs = 1500;
constexpr uint32_t kBusClockHz = 100000;
constexpr uint8_t kDisplayWidth = 128;
constexpr uint8_t kDisplayHeight = 64;
constexpr uint8_t kColumnWidth = kDisplayWidth / 2;
constexpr uint8_t kPageCount = kDisplayHeight / 8;
constexpr size_t kPixelsPerWrite = 31;
constexpr uint8_t kRoomDataPin = 15;

// Wire1 (GPIO41/42) is used only by the OLED.
Adafruit_SSD1306 display(kDisplayWidth, kDisplayHeight, &Wire1, -1, kBusClockHz, kBusClockHz);
DHT roomSensor(kRoomDataPin, DHT11);
struct RoomReading {
  float temperature;
  float humidity;
};
StaticQueue_t roomQueueBuffer;
uint8_t roomQueueStorage[sizeof(RoomReading)];
QueueHandle_t roomQueue;
RoomReading roomReading{NAN, NAN};
bool busReady = false, displayInitialized = false, ready = false, showIr = false;
uint8_t displayAddress = 0, displayError = 0, nextPage = kPageCount;
const char *roomState = "waiting";
uint32_t lastRefresh = 0, lastDisplayAttempt = 0, framesSent = 0;
uint32_t lastIrSequence = 0, lastIrAt = 0;
struct Screen {
  char profile[10] = "CHON HS";
  char mode[5] = "TAY";
  char wifi[8] = "WiFi --";
  char people[4] = "--";
  char command[6] = "--";
  char room[22] = "PHONG --C --%RH";
  char entered[11] = {};
  char exited[11] = {};
  char footer[22] = {};
};
Screen previousScreen;

uint8_t probe(uint8_t address) {
  Wire1.beginTransmission(address);
  return Wire1.endTransmission();
}

uint8_t writeDisplay(uint8_t control, const uint8_t *bytes, size_t size) {
  Wire1.beginTransmission(displayAddress);
  const bool queued = Wire1.write(control) == 1 && Wire1.write(bytes, size) == size;
  const uint8_t error = Wire1.endTransmission();
  return queued ? error : 1;
}

void initializeDisplay() {
  displayAddress = 0;
  for (const uint8_t address : {0x3c, 0x3d}) {
    displayError = probe(address);
    if (displayError == 0) {
      displayAddress = address;
      break;
    }
  }
  if (!displayAddress) return;
  if (!display.begin(SSD1306_SWITCHCAPVCC, displayAddress, false, false)) {
    displayError = 1;
    return;
  }

  const uint8_t horizontalMode[] = {SSD1306_MEMORYMODE, 0};
  displayError = writeDisplay(0x00, horizontalMode, sizeof(horizontalMode));
  displayInitialized = displayError == 0;
}

void sendDisplayPage(uint32_t now) {
  const uint8_t bounds[] = {SSD1306_COLUMNADDR, 0, kDisplayWidth - 1,
                            SSD1306_PAGEADDR, nextPage, nextPage};
  displayError = writeDisplay(0x00, bounds, sizeof(bounds));
  const uint8_t *pixels = display.getBuffer() + nextPage * kDisplayWidth;
  for (size_t col = 0; col < kDisplayWidth && displayError == 0; col += kPixelsPerWrite) {
    const size_t size = min(kPixelsPerWrite, static_cast<size_t>(kDisplayWidth) - col);
    displayError = writeDisplay(0x40, pixels + col, size);
  }
  if (displayError != 0) {
    displayInitialized = ready = false;
    nextPage = kPageCount;
    lastDisplayAttempt = now;
  } else if (++nextPage == kPageCount) {
    ++framesSent;
    ready = true;
  }
}

void roomSensorTask(void *) {
  roomSensor.begin();
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(kRoomIntervalMs));
    // The library reuses the same DHT11 frame for the second value.
    const RoomReading reading{roomSensor.readTemperature(), roomSensor.readHumidity()};
    xQueueOverwrite(roomQueue, &reading);
  }
}

bool roomReadingValid() {
  return isfinite(roomReading.temperature) && isfinite(roomReading.humidity);
}

void updateRoomReading() {
  if (xQueueReceive(roomQueue, &roomReading, 0) == pdPASS) {
    roomState = roomReadingValid() ? "ok" : "read_failed";
  }
}

void drawText(int x, int y, const char *text, uint8_t size = 1) {
  display.setTextSize(size);
  display.setCursor(x, y);
  display.print(text);
}

void drawCenteredText(int left, int width, int y, const char *text, uint8_t size = 1) {
  const int textWidth = static_cast<int>(strlen(text)) * 6 * size;
  drawText(left + (width - textWidth) / 2, y, text, size);
}

void formatCrossings(char (&text)[11], const char *label, unsigned count) {
  constexpr unsigned kMaxDisplayed = 99999;
  snprintf(text, sizeof(text), "%s %u%s", label, min(count, kMaxDisplayed),
           count > kMaxDisplayed ? "+" : "");
}
}

void statusDisplayBegin() {
  const uint32_t now = millis();
  roomQueue = xQueueCreateStatic(1, sizeof(RoomReading), roomQueueStorage, &roomQueueBuffer);
  // Keep the DHT pulse timing off the IR loop. The SR05 task has higher priority on core 0.
  const BaseType_t roomTaskStarted = xTaskCreatePinnedToCore(
      roomSensorTask, "dht11", 3072, nullptr, tskIDLE_PRIORITY, nullptr, 0);
  if (roomTaskStarted != pdPASS) roomState = "task_failed";

  busReady = Wire1.begin(41, 42, kBusClockHz);
  if (!busReady) return;
  Wire1.setTimeOut(25);
  display.setTextWrap(false);
  display.setTextSize(1);
  lastDisplayAttempt = now - kDisplayRetryMs;
}

bool statusDisplayReady() { return ready; }

void printRoomI2cStatus() {
  if (!Serial) return;
  Serial.printf("{\"type\":\"room_i2c\",\"bus_ready\":%s,\"oled_address\":%u,\"oled_error\":%u,"
                "\"frames_sent\":%lu,\"room_sensor\":\"dht11\",\"room_gpio\":%u,\"room_status\":\"%s\"",
                busReady ? "true" : "false", displayAddress, displayError,
                static_cast<unsigned long>(framesSent), kRoomDataPin, roomState);
  if (roomReadingValid()) {
    Serial.printf(",\"temperature_c\":%.2f,\"humidity_pct\":%.2f",
                  roomReading.temperature, roomReading.humidity);
  }
  if (ready) {
    Serial.printf(",\"screen\":{\"profile\":\"%s\",\"mode\":\"%s\",\"wifi\":\"%s\","
                  "\"people\":\"%s\",\"command\":\"%s\",\"room\":\"%s\","
                  "\"entered\":\"%s\",\"exited\":\"%s\",\"footer\":\"%s\"}",
                  previousScreen.profile, previousScreen.mode, previousScreen.wifi, previousScreen.people,
                  previousScreen.command, previousScreen.room, previousScreen.entered,
                  previousScreen.exited, previousScreen.footer);
  }
  Serial.println('}');
}

void statusDisplayTick(const SmartIrApp &app) {
  updateRoomReading();
  if (!busReady) return;

  const uint32_t now = millis();
  const auto &tx = app.lastTransmission();
  if (tx.sequence != lastIrSequence) {
    lastIrSequence = tx.sequence;
    if (tx.success) {
      lastIrAt = now;
      showIr = true;
    }
  }
  if (showIr && now - lastIrAt >= kIrMessageMs) showIr = false;
  if (!displayInitialized && now - lastDisplayAttempt >= kDisplayRetryMs) {
    lastDisplayAttempt = now;
    initializeDisplay();
  }
  if (!displayInitialized) return;
  // Transfer one page per loop so web and IR work can run between pages.
  if (nextPage < kPageCount) {
    sendDisplayPage(now);
    return;
  }
  if (now - lastRefresh < kDisplayIntervalMs) return;
  lastRefresh = now;

  Screen screen;
  const auto *profile = app.activeMetadata();
  if (app.configuring()) {
    strcpy(screen.profile, "THIET LAP");
  } else if (profile) {
    snprintf(screen.profile, sizeof(screen.profile), "HS %u", static_cast<unsigned>(profile->slot) + 1);
    const auto &state = app.runtimeState();
    if (state.powerKnown && !state.desired.power) {
      strcpy(screen.command, "TAT");
    } else if (state.powerKnown && state.targetKnown) {
      const float degrees = state.desired.degrees;
      const bool whole = fabsf(degrees - roundf(degrees)) < 0.05f || degrees >= 100;
      snprintf(screen.command, sizeof(screen.command), whole ? "%.0f%c" : "%.1f%c",
               degrees, state.desired.celsius ? 'C' : 'F');
    } else if (state.powerKnown) {
      strcpy(screen.command, "BAT");
    }
  }
  if (app.occupancyEnabled()) strcpy(screen.mode, "AUTO");

  const auto door = peopleOccupancy();
  const int radar = radarSensorPresence();
  const bool countValid = door.ready && door.countValid && door.count >= 0;
  if (countValid) snprintf(screen.people, sizeof(screen.people), "%d", door.count);
  formatCrossings(screen.entered, "VAO", door.entered);
  formatCrossings(screen.exited, "RA", door.exited);

  if (roomReadingValid()) {
    snprintf(screen.room, sizeof(screen.room), "PHONG %.1fC %.0f%%RH",
             roomReading.temperature, roomReading.humidity);
  }

  const char *notice;
  if (showIr) {
    notice = "DA PHAT IR";
  } else if (app.configuring()) {
    notice = "THAO TAC TREN WEB";
  } else if (!door.ready) {
    notice = "KIEM TRA A/B";
  } else if (!countValid) {
    notice = "MO TAB DEM NGUOI";
  } else if (door.count == 0 && radar > 0) {
    notice = "RADAR VAN CO NGUOI";
  } else if (!door.clear) {
    notice = "CUA CHUA TRONG";
  } else if (radar < 0) {
    notice = "RADAR CHUA RO";
  } else {
    notice = radar > 0 ? "RADAR CO NGUOI" : "RADAR BAO TRONG";
  }
  strcpy(screen.footer, notice);

  if (WiFi.status() == WL_CONNECTED) strcpy(screen.wifi, "WiFi OK");

  if (ready && memcmp(&screen, &previousScreen, sizeof(screen)) == 0) return;

  display.clearDisplay();
  display.fillRect(0, 0, kDisplayWidth, 11, SSD1306_WHITE);
  display.setTextColor(SSD1306_BLACK);
  drawText(2, 2, screen.profile);
  drawText(57, 2, screen.mode);
  drawText(84, 2, screen.wifi);
  display.setTextColor(SSD1306_WHITE);
  display.drawFastVLine(kColumnWidth - 1, 13, 24, SSD1306_WHITE);
  drawCenteredText(0, kColumnWidth - 1, 13, "SO NGUOI");
  drawCenteredText(kColumnWidth, kColumnWidth, 13, "LENH DH");
  drawCenteredText(0, kColumnWidth - 1, 21, screen.people, 2);
  drawCenteredText(kColumnWidth, kColumnWidth, 21, screen.command, 2);
  display.drawFastHLine(0, 37, kDisplayWidth, SSD1306_WHITE);
  drawCenteredText(0, kDisplayWidth, 39, screen.room);
  drawCenteredText(0, kColumnWidth, 47, screen.entered);
  drawCenteredText(kColumnWidth, kColumnWidth, 47, screen.exited);
  display.drawFastHLine(0, 55, kDisplayWidth, SSD1306_WHITE);
  drawCenteredText(0, kDisplayWidth, 57, screen.footer);
  nextPage = 0;
  previousScreen = screen;
}
}
