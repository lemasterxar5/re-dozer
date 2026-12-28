#include "save.hpp"
#include "app.hpp"
#include "files.hpp"
#include <cstdio>
#include <unistd.h>

namespace {
bool load(const std::string& path, std::vector<uint8_t>& out, size_t size) {
    if (!files::read(path, out, size + 1)) return false;
    // Other emulators may pad the 32 KB chip to a larger file.
    if (out.size() < size) return false;
    out.resize(size);
    return true;
}
}  // namespace

void Save::init(Dozer* game, const std::string& path) {
    game_ = game;
    path_ = path;
    std::vector<uint8_t> data;
    // The .new file only survives when a write was cut between its two renames.
    if (load(path, data, dozer_save_len(game)) || load(path + ".new", data, dozer_save_len(game))) {
        dozer_load_save(game, data.data(), data.size());
        app::log("save loaded, %zu bytes", data.size());
    } else if (!data.empty()) {
        app::log("save ignored: %zu bytes instead of %zu; kept as .bad", data.size(), dozer_save_len(game));
        unlink((path + ".bad").c_str());
        std::rename(path.c_str(), (path + ".bad").c_str());
    }
    seen_ = saved_ = dozer_save_writes(game);
    mutexInit(&mutex_);
    condvarInit(&wake_);
    threaded_ = R_SUCCEEDED(threadCreate(&thread_, entry, this, nullptr, 0x8000, 0x3B, -2)) && R_SUCCEEDED(threadStart(&thread_));
}

bool Save::write(const std::vector<uint8_t>& data) const { return files::write(path_, data.data(), data.size()); }

void Save::queue() {
    const uint8_t* p = dozer_save_ptr(game_);
    saved_ = seen_;
    if (!threaded_) {
        if (!write({p, p + dozer_save_len(game_)})) app::log("save failed");
        return;
    }
    mutexLock(&mutex_);
    data_.assign(p, p + dozer_save_len(game_));
    pending_ = true;
    condvarWakeOne(&wake_);
    mutexUnlock(&mutex_);
}

void Save::poll() {
    const uint64_t writes = dozer_save_writes(game_);
    quiet_ = writes == seen_ ? quiet_ + 1 : 0;
    seen_ = writes;
    if (seen_ != saved_ && quiet_ >= 20) queue();   // the game finished writing
}

void Save::run() {
    mutexLock(&mutex_);
    for (;;) {
        while (!pending_ && !stop_) condvarWait(&wake_, &mutex_);
        if (!pending_) break;
        pending_ = false;
        const std::vector<uint8_t> data = data_;
        mutexUnlock(&mutex_);
        if (!write(data)) app::log("save failed");
        mutexLock(&mutex_);
    }
    mutexUnlock(&mutex_);
}

void Save::exit() {
    if (!game_) return;
    seen_ = dozer_save_writes(game_);
    if (seen_ != saved_) queue();
    if (threaded_) {
        mutexLock(&mutex_);
        stop_ = true;
        condvarWakeOne(&wake_);
        mutexUnlock(&mutex_);
        threadWaitForExit(&thread_);
        threadClose(&thread_);
    }
    game_ = nullptr;
}
