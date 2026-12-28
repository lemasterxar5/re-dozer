#include "files.hpp"
#include <cstdio>
#include <unistd.h>

namespace files {
bool read(const std::string& path, std::vector<uint8_t>& out, size_t most) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.resize(most);
    out.resize(std::fread(out.data(), 1, most, f));
    std::fclose(f);
    return true;
}

bool write(const std::string& path, const void* data, size_t size) {
    const std::string fresh = path + ".new";
    FILE* f = std::fopen(fresh.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(data, 1, size, f) == size;
    ok &= std::fclose(f) == 0;
    if (!ok) return false;
    unlink(path.c_str());   // the SD file system does not rename over a file
    return std::rename(fresh.c_str(), path.c_str()) == 0;
}
}  // namespace files
