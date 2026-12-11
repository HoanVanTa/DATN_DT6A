#pragma once
#include "smartir_app.h"
#include "board_network.h"
#include <WebServer.h>

namespace smartir {
class ChatLan {
 public:
  explicit ChatLan(SmartIrApp &app) : app_(app) {}
  void begin();
  void tick();

 private:
  SmartIrApp &app_;
  WebServer server_{kBoardPort};
  String bootId_, lastId_, lastPayload_, lastReply_;
  bool enabled_ = false, listening_ = false;
  uint32_t networkChangedAt_ = 0;
  void updateNetwork();
  void startAccessPoint();
  bool localClient();
  bool authorize();
  void status();
  void profiles();
  void command();
  void reply(int status, const String &json);
};
}
