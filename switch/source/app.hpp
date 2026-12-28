#pragma once
#include <switch.h>
#include <cstdint>
#include <string>

namespace app {
// All files live next to the NRO.
extern std::string folder;
void log(const char* format, ...) __attribute__((format(printf, 1, 2)));
[[noreturn]] void fatal(const char* format, ...) __attribute__((format(printf, 1, 2)));
}  // namespace app
