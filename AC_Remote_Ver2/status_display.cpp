#include "status_display.h"
#include "people_sensor.h"
#include "board_network.h"
#include "radar_sensor.h"
#include "smartir_app.h"
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_timer.h>
#include <freertos/queue.h>
#include <freertos/task.h>

namespace smartir {
namespace {
constexpr uint32_t kDisplayIntervalMs = 250;
constexpr uint32_t kRoomIntervalMs = 5000;
constexpr uint32_t kRoomFreshMs = 3 * kRoomIntervalMs;
constexpr uint32_t kDisplayRetryMs = 2000;
constexpr uint32_t kIrMessageMs = 1500;
constexpr uint32_t kAddressMs = 30000;
constexpr uint32_t kDemoReminderMs = 8000;
constexpr uint32_t kBusClockHz = 100000;
constexpr uint8_t kDisplayWidth = 128;
constexpr uint8_t kDisplayHeight = 64;
constexpr uint8_t kColumnWidth = kDisplayWidth / 2;
constexpr uint8_t kPageCount = kDisplayHeight / 8;
constexpr size_t kPixelsPerWrite = 31;
constexpr gpio_num_t kRoomDataPin = GPIO_NUM_15;
constexpr uint32_t kDhtPulseLimitUs = 140;

// Wire1 (GPIO41/42) is used only by the OLED.
Adafruit_SSD1306 display(kDisplayWidth, kDisplayHeight, &Wire1, -1, kBusClockHz, kBusClockHz);
portMUX_TYPE roomPulseLock = portMUX_INITIALIZER_UNLOCKED;
struct RoomReading {
  float temperature;
  float humidity;
};
StaticQueue_t roomQueueBuffer;
uint8_t roomQueueStorage[sizeof(RoomReading)];
QueueHandle_t roomQueue;
RoomReading roomReading{NAN, NAN};
float advisoryTemp = NAN;
bool busReady = false, displayInitialized = false, ready = false, showIr = false;
BoardNetwork lastNetwork = BoardNetwork::Disabled;
IPAddress lastAddress;
uint8_t displayAddress = 0, displayError = 0, nextPage = kPageCount;
const char *roomState = "waiting";
uint32_t roomReadAt = 0;
uint32_t lastRefresh = 0, lastDisplayAttempt = 0, framesSent = 0;
uint32_t lastIrSequence = 0, lastIrAt = 0;
uint32_t displayStartedAt = 0, networkShownAt = 0;
struct Screen {
  uint8_t startup = 0;
  char address[22] = {};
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

uint32_t roomPulse(int level) {
  if (gpio_get_level(kRoomDataPin) != level) return 0;
  const int64_t started = esp_timer_get_time();
  while (gpio_get_level(kRoomDataPin) == level) {
    if (esp_timer_get_time() - started >= kDhtPulseLimitUs) return 0;
  }
  return static_cast<uint32_t>(esp_timer_get_time() - started);
}

bool readRoomFrame(uint8_t (&data)[5]) {
  // Abort at the first timed-out pulse, including during the 40 data bits.
  if (gpio_get_level(kRoomDataPin) && !roomPulse(1)) return false;
  if (!roomPulse(0) || !roomPulse(1)) return false;
  for (unsigned bit = 0; bit < 40; ++bit) {
    const auto low = roomPulse(0);
    const auto high = low ? roomPulse(1) : 0;
    if (!high) return false;
    data[bit / 8] = (data[bit / 8] << 1) | (high > low);
  }
  return data[4] == static_cast<uint8_t>(data[0] + data[1] + data[2] + data[3]);
}

RoomReading readRoomSensor() {
  gpio_set_level(kRoomDataPin, 0);
  gpio_set_direction(kRoomDataPin, GPIO_MODE_INPUT_OUTPUT);
  vTaskDelay(pdMS_TO_TICKS(20));
  uint8_t data[5]{};
  gpio_set_direction(kRoomDataPin, GPIO_MODE_INPUT);
  portENTER_CRITICAL(&roomPulseLock);
  delayMicroseconds(5);
  const bool valid = readRoomFrame(data);
  portEXIT_CRITICAL(&roomPulseLock);
  if (!valid) return {NAN, NAN};
  const float temperature = (data[3] & 0x80 ? -1.0f - data[2] : data[2]) + (data[3] & 0x0f) * 0.1f;
  return {temperature, data[0] + data[1] * 0.1f};
}

void roomSensorTask(void *) {
  pinMode(kRoomDataPin, INPUT_PULLUP);
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(kRoomIntervalMs));
    const RoomReading reading = readRoomSensor();
    xQueueOverwrite(roomQueue, &reading);
  }
}

bool roomReadingValid() {
  return isfinite(roomReading.temperature) && isfinite(roomReading.humidity);
}

void updateRoomReading() {
  RoomReading reading;
  if (xQueueReceive(roomQueue, &reading, 0) != pdPASS) return;
  if (!isfinite(reading.temperature) || !isfinite(reading.humidity)) {
    roomState = "read_failed";
    return;
  }
  const uint32_t now = millis();
  const bool recent = roomReadingValid() && now - roomReadAt <= kRoomFreshMs;
  advisoryTemp = recent ? 0.65f * advisoryTemp + 0.35f * reading.temperature : reading.temperature;
  roomReading = reading;
  roomReadAt = now;
  roomState = "ok";
}

struct CoolingAdvice {
  unsigned target;
  bool cool;
};

CoolingAdvice coolingAdvice(int count, const SmartIrApp &app) {
  const unsigned target = app.coolingTarget(count);
  return {target, roomCoolingTemperature() > target + kCoolingMarginC};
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
  displayStartedAt = now;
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
const char *roomSensorStatus() { return roomState; }

float roomCoolingTemperature() {
  return roomReadingValid() && millis() - roomReadAt <= kRoomFreshMs ? advisoryTemp : NAN;
}

String roomConditionsJson(const SmartIrApp &app) {
  const float roomC = roomCoolingTemperature();
  const bool measured = isfinite(roomC);
  const auto door = peopleOccupancy();
  const char *advice;
  int count = -1;
  unsigned target = 0;
  if (!door.ready || !door.countValid) advice = "waiting_count";
  else if (!door.clear) advice = "waiting_door";
  else if (!door.count) {
    const auto radar = door.handTest ? RadarReading{0, 0, 0} : radarSensorReading();
    if (radar.target > 0 || radar.presence > 0) advice = "count_conflict";
    else advice = radar.target == 0 && radar.presence == 0 ? "vacant" : "waiting_radar";
  }
  else {
    count = door.count;
    const auto recommendation = coolingAdvice(count, app);
    target = recommendation.target;
    advice = !measured || recommendation.cool ? "cool" : "comfortable";
  }

  char json[180];
  snprintf(json, sizeof(json), "{\"status\":\"%s\",\"advice\":\"%s\"",
           measured ? "ok" : !strcmp(roomState, "ok") ? "stale" : roomState, advice);
  String result(json);
  if (measured) {
    snprintf(json, sizeof(json), ",\"temperature_c\":%.1f,\"humidity_pct\":%.1f",
             roomC, roomReading.humidity);
    result += json;
  }
  if (target) {
    snprintf(json, sizeof(json), ",\"target_c\":%u,\"people\":%d,\"base_c\":%d",
             target, count, app.occupancyPolicy().baseTemperature(count));
    result += json;
  }
  result += '}';
  return result;
}

void printRoomI2cStatus() {
  if (!Serial) return;
  Serial.printf("{\"type\":\"room_i2c\",\"bus_ready\":%s,\"oled_address\":%u,\"oled_error\":%u,"
                "\"frames_sent\":%lu,\"room_sensor\":\"dht11\",\"room_gpio\":%u,\"room_status\":\"%s\"",
                busReady ? "true" : "false", displayAddress, displayError,
                static_cast<unsigned long>(framesSent), kRoomDataPin, roomState);
  if (isfinite(roomCoolingTemperature())) {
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
  const auto network = boardNetwork();
  const auto address = boardNetworkAddress();
  if (network != lastNetwork || address != lastAddress) {
    lastNetwork = network;
    lastAddress = address;
    networkShownAt = now;
  }
  const uint32_t networkElapsed = now - networkShownAt;
  const bool hasAddress = address != IPAddress();
  const bool demo = network == BoardNetwork::AccessPoint;
  const bool showAddress = hasAddress && (networkElapsed < kAddressMs ||
      (demo && networkElapsed % kAddressMs >= kAddressMs - kDemoReminderMs));
  const bool booting = now - displayStartedAt < 1500;
  if (showAddress || booting || network == BoardNetwork::Connecting ||
      (network == BoardNetwork::Unavailable && networkElapsed < 5000)) {
    screen.startup = showAddress ? (demo ? 4 : 3) : booting ? 1 :
                     network == BoardNetwork::Unavailable ? 5 : 2;
    if (showAddress) snprintf(screen.address, sizeof(screen.address), "%s:%u",
                              address.toString().c_str(), unsigned(kBoardPort));
    if (ready && memcmp(&screen, &previousScreen, sizeof(screen)) == 0) return;
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    drawCenteredText(0, kDisplayWidth, 2, "SMART ROOM", 2);
    display.drawFastHLine(0, 22, kDisplayWidth, SSD1306_WHITE);
    if (showAddress && demo) {
      char passwordLine[22];
      snprintf(passwordLine, sizeof(passwordLine), "MAT KHAU: %s", boardAccessPointPassword());
      drawCenteredText(0, kDisplayWidth, 26, kBoardAccessPoint);
      drawCenteredText(0, kDisplayWidth, 40, passwordLine);
      drawCenteredText(0, kDisplayWidth, 54, screen.address);
    } else if (showAddress) {
      drawCenteredText(0, kDisplayWidth, 31, "IP BO DIEU KHIEN");
      drawCenteredText(0, kDisplayWidth, 47, screen.address);
    } else if (screen.startup == 2) {
      drawCenteredText(0, kDisplayWidth, 31, "DANG KET NOI WIFI");
      drawCenteredText(0, kDisplayWidth, 47, "DIEM PHAT 2.4 GHz");
    } else {
      drawCenteredText(0, kDisplayWidth, 38,
                       screen.startup == 1 ? "DANG KHOI DONG" : "LOI WIFI - THU LAI");
    }
    nextPage = 0;
    previousScreen = screen;
    return;
  }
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
  if (door.handTest && !app.occupancyEnabled()) strcpy(screen.mode, "THU");
  const int radar = radarSensorPresence();
  const bool countValid = door.ready && door.countValid && door.count >= 0;
  if (countValid) snprintf(screen.people, sizeof(screen.people), "%d", door.count);
  formatCrossings(screen.entered, "VAO", door.entered);
  formatCrossings(screen.exited, "RA", door.exited);

  if (isfinite(roomCoolingTemperature())) {
    snprintf(screen.room, sizeof(screen.room), "PHONG %.1fC %.0f%%RH",
             roomReading.temperature, roomReading.humidity);
  }

  const char *notice;
  char suggestion[22];
  if (showIr) {
    notice = "DA PHAT IR";
  } else if (app.configuring()) {
    notice = "THAO TAC TREN WEB";
  } else if (door.handTest && (!countValid || door.count == 0)) {
    notice = "THU TAY A/B <10CM";
  } else if (!door.ready) {
    notice = "KIEM TRA A/B";
  } else if (!countValid) {
    notice = "MO TAB DEM NGUOI";
  } else if (door.count == 0 && radar > 0) {
    notice = "RADAR VAN CO NGUOI";
  } else if (!door.clear) {
    notice = "CUA CHUA TRONG";
  } else if (!door.handTest && door.count == 0 && radar < 0) {
    notice = "RADAR CHUA RO";
  } else if (door.count == 0 && radar == 0 && app.runtimeState().powerKnown && app.runtimeState().desired.power) {
    notice = "GOI Y TAT DIEU HOA";
  } else if (door.count > 0) {
    const auto recommendation = coolingAdvice(door.count, app);
    snprintf(suggestion, sizeof(suggestion), "GOI Y LAM MAT %uC", recommendation.target);
    notice = !isfinite(roomCoolingTemperature()) || recommendation.cool ? suggestion : "PHONG DA MAT";
  } else if (door.handTest) {
    notice = "THU TAY A/B <10CM";
  } else {
    notice = radar > 0 ? "RADAR CO NGUOI" : "RADAR BAO TRONG";
  }
  strcpy(screen.footer, notice);

  if (hasAddress) strcpy(screen.wifi, demo ? "DEMO AP" : "WiFi OK");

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
