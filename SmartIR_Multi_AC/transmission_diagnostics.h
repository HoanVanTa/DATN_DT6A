#pragma once
#include <stdint.h>
namespace smartir {
struct TransmissionDiagnostics {
  uint32_t sequence=0;
  const char *route="none";
  int16_t protocol=-1;
  uint16_t rawCount=0,carrierHz=0;
  uint8_t duty=0,packets=0;
  uint32_t value=0;
  bool power=false,success=false;
};
}
