#pragma once
#include "dozer.h"
#include <switch.h>
#include <string>
#include <vector>

// Cartridge save memory <-> drilldozer.sav. Files are written by a worker so
// the game never waits for the SD card.
class Save {
public:
    void init(Dozer* game, const std::string& path);
    void poll();    // once per frame
    void exit();    // writes whatever is pending

private:
    static void entry(void* self) { static_cast<Save*>(self)->run(); }
    void run();
    bool write(const std::vector<uint8_t>& data) const;
    void queue();
    Dozer* game_ = nullptr;
    std::string path_;
    uint64_t seen_ = 0, saved_ = 0;
    uint32_t quiet_ = 0;
    Thread thread_{};
    bool threaded_ = false, stop_ = false, pending_ = false;
    Mutex mutex_{};
    CondVar wake_{};
    std::vector<uint8_t> data_;
};
