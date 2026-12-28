#pragma once
#include "dozer.h"
#include "menu.hpp"
#include <string>
#include <vector>

// Save states next to the NRO, and the way back from the last load.
class States {
public:
    void init(const std::string& folder);
    const SlotInfo* slots() const { return slots_; }
    bool canUndo() const { return !undo_.empty(); }
    bool save(Dozer* game, uint32_t slot);
    bool load(Dozer* game, uint32_t slot);
    bool undo(Dozer* game);

private:
    struct Header {
        uint32_t magic, version;
        int64_t time;
    };
    static constexpr uint32_t Magic = 0x4C535A44, Version = 2;   // "DZSL"
    static constexpr size_t Most = 1 << 20;
    std::string path(uint32_t slot) const;
    bool open(uint32_t slot, std::vector<uint8_t>& out) const;
    void describe(uint32_t slot, int64_t time);
    static std::vector<uint8_t> take(Dozer* game, size_t before = 0);
    std::string folder_;
    SlotInfo slots_[Menu::Slots];
    std::vector<uint8_t> undo_;
};
