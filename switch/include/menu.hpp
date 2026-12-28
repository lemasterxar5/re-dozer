// The mod menu: what it shows, how it is navigated and the settings it changes.
// No console calls here, so the PC bench can show and test it.
#pragma once
#include "language.hpp"
#include "ui.hpp"
#include <cstdint>
#include <string>

struct Settings {
    bool fluid = true;      // in-between positions: movement at the display's rate
    bool voxel = false;     // the level as a box with depth
    bool wide = true;       // 16:9 with more of the level; false: the original 3:2
    bool integer = false;   // whole-number scaling
    bool smooth = true;     // rotated graphics at display resolution
    bool panel = false;     // colours of the original screen
    bool grid = false;      // its pixel grid
    uint32_t menuLanguage = 0;   // 0 automatic, else 1 + language::Id
    uint32_t gameLanguage = 0;
    uint32_t cheats = 0;    // bits of cheats::Id

    // One "name=value" per line; unknown names are ignored.
    std::string write() const;
    void read(const std::string& text);
    bool operator==(const Settings&) const = default;
};

struct SlotInfo {
    bool used = false;
    std::string when;
};

class Menu {
public:
    static constexpr uint32_t Slots = 6;
    enum class Action { None, Close, Save, Load, Undo, Quit };
    struct Input {
        bool up, down, left, right, accept, back, save, previous, next, toggle;
    };

    void speak(language::Id l) { language_ = l; }
    void open();
    void open(uint32_t tab, uint32_t row) { open(), tab_ = tab, row_ = row; }   // at one place
    void close() { open_ = false; }
    bool isOpen() const { return open_; }
    // One step of navigation; settings change at once.
    Action input(const Input& in, Settings& settings, const SlotInfo* slots, bool canUndo);
    uint32_t slot() const { return row_; }   // for Save and Load
    void draw(ui::Canvas& canvas, const Settings& settings, const SlotInfo* slots, bool canUndo, uint32_t refresh) const;

    // A short message over the game or the menu.
    void notify(std::string text, bool error = false);
    // Once per 1/60 s.
    void tick() { ++time_; if (noticeTime_) --noticeTime_; }
    bool hasNotice() const { return noticeTime_ != 0; }
    void drawNotice(ui::Canvas& canvas) const;
    // The text in the menu's language.
    const char* say(const char* es, const char* en) const { return language::translate(language_, es, en); }

private:
    enum Tab : uint32_t { States, Picture, Cheats, Tabs };
    uint32_t rows() const;
    language::Id language_ = language::English;
    bool open_ = false, confirm_ = false;
    uint32_t tab_ = States, row_ = 0, rowOf_[Tabs] = {};
    std::string notice_;
    bool noticeError_ = false;
    uint32_t noticeTime_ = 0, time_ = 0;
};
