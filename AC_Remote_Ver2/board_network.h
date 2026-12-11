#pragma once

#include <stdint.h>
#include <IPAddress.h>

namespace smartir {
inline constexpr char kBoardHostname[] = "smartroom";
inline constexpr uint16_t kBoardPort = 8080;
inline constexpr char kBoardAccessPoint[] = "SmartRoom-Demo";

enum class BoardNetwork { Disabled, Connecting, Station, AccessPoint, Unavailable };

BoardNetwork boardNetwork();
IPAddress boardNetworkAddress();
const char *boardAccessPointPassword();
}
