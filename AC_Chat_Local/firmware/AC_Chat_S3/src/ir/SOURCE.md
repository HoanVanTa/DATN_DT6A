# IRremoteESP8266 RAW subset

Upstream: https://github.com/crankyoldgit/IRremoteESP8266/tree/v2.9.0/src

This directory contains the upstream headers/locales and four core translation
units: IRrecv.cpp, IRsend.cpp, IRtimer.cpp, IRutils.cpp, copied without edits from
IRremoteESP8266 2.9.0 installed on this computer. Upstream license and copyright
notices are preserved. See LICENSE.txt.

Only RAW transmit and hash decode (for capturing unknown RAW frames) are enabled
by the sketch build_opt.h / PlatformIO build_flags. Protocol-specific translation
units are intentionally omitted. No automatic protocol identification is used.

Arduino recursively compiles sketch src/, so no separate IRremoteESP8266 library
installation is needed for this standalone firmware. Keep the headers, locales,
four core files and compile flags together when moving the sketch.
