#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace files {
bool read(const std::string& path, std::vector<uint8_t>& out, size_t most);
// Through a temporary file: a cut leaves the old file or the finished new one
// (path + ".new"), never half of it.
bool write(const std::string& path, const void* data, size_t size);
}  // namespace files
