#include "states.hpp"
#include "files.hpp"
#include <cstring>
#include <ctime>

std::string States::path(uint32_t slot) const { return folder_ + "drilldozer.state" + std::to_string(slot + 1); }

bool States::open(uint32_t slot, std::vector<uint8_t>& out) const {
    // The .new file only counts when a write was cut between its two renames.
    for (const char* end : {"", ".new"}) {
        Header h;
        if (!files::read(path(slot) + end, out, Most) || out.size() <= sizeof h) continue;
        std::memcpy(&h, out.data(), sizeof h);
        if (h.magic == Magic && h.version == Version) return true;
    }
    return false;
}

void States::describe(uint32_t slot, int64_t time) {
    char text[32] = "";
    const std::time_t t = std::time_t(time);
    if (const std::tm* local = std::localtime(&t)) std::strftime(text, sizeof text, "%d/%m/%Y  %H:%M", local);
    slots_[slot] = {true, text};
}

void States::init(const std::string& folder) {
    folder_ = folder;
    std::vector<uint8_t> data;
    for (uint32_t i = 0; i < Menu::Slots; ++i) {
        if (!open(i, data)) continue;
        Header h;
        std::memcpy(&h, data.data(), sizeof h);
        describe(i, h.time);
    }
}

std::vector<uint8_t> States::take(Dozer* game, size_t before) {
    std::vector<uint8_t> data(before + dozer_save_state(game, nullptr, 0));
    dozer_save_state(game, data.data() + before, data.size() - before);
    return data;
}

bool States::save(Dozer* game, uint32_t slot) {
    std::vector<uint8_t> data = take(game, sizeof(Header));
    const Header h{Magic, Version, int64_t(std::time(nullptr))};
    std::memcpy(data.data(), &h, sizeof h);
    if (!files::write(path(slot), data.data(), data.size())) return false;
    describe(slot, h.time);
    return true;
}

bool States::load(Dozer* game, uint32_t slot) {
    std::vector<uint8_t> data;
    if (!open(slot, data)) return false;
    std::vector<uint8_t> now = take(game);
    // The core checks the length and the checksum before it changes anything.
    if (!dozer_load_state(game, data.data() + sizeof(Header), data.size() - sizeof(Header))) return false;
    undo_ = std::move(now);
    return true;
}

bool States::undo(Dozer* game) {
    if (undo_.empty()) return false;
    std::vector<uint8_t> now = take(game);
    if (!dozer_load_state(game, undo_.data(), undo_.size())) return false;
    undo_ = std::move(now);   // undoing twice comes back
    return true;
}
