#include "smartir_app.h"
#include "chat_lan.h"
#include "cloud_link.h"
#include "people_sensor.h"
#include "status_display.h"
SET_LOOP_TASK_STACK_SIZE(16384);
smartir::SmartIrApp app;
smartir::ChatLan chat(app);
void setup() {
#ifdef RGB_BUILTIN
  // Explicitly clear a latched colour on the onboard RGB LED after reset.
  rgbLedWrite(RGB_BUILTIN, 0, 0, 0);
#ifdef PIN_RGB_LED
  delayMicroseconds(300);
  // Return the RMT channel and hold the physical LED data pin low.
  pinMode(PIN_RGB_LED, OUTPUT);
  digitalWrite(PIN_RGB_LED, LOW);
#endif
#endif
  app.begin();
  chat.begin();
  smartir::peopleSensorBegin();
  smartir::statusDisplayBegin();
  smartir::cloudBegin();
}
void loop() {
  app.tick();
  chat.tick();
  smartir::cloudTick(app);
  smartir::peopleSensorTick(app.configuring());
  app.occupancyTick();
  smartir::statusDisplayTick(app);
}
