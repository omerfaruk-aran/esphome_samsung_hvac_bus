#pragma once

// Native conversion tests use the installed ESPHome enum declarations, without
// pulling in the firmware-only Climate component and JSON dependencies.
#include <string>
#include <optional>
#include <strings.h>
namespace esphome {
struct LogString;
using std::nullopt;
inline bool str_equals_case_insensitive(const std::string &a, const char *b) {
    return strcasecmp(a.c_str(), b) == 0;
}
}
#include "esphome/components/climate/climate_mode.h"
