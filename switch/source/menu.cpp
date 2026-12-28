#include "menu.hpp"
#include "cheats.hpp"
#include <algorithm>
#include <cstdio>

namespace {
struct Text { const char *es, *en; };
constexpr Text On{"Sí", "On"}, Off{"No", "Off"}, Original{"3:2 original", "3:2 original"};
struct Option {
    bool Settings::*field;
    const char* key;
    Text name, on, off, note;
};
constexpr Option Options[] = {
    {&Settings::fluid, "fluid", {"Modo 60 fps", "60 fps mode"}, On, Off,
     {"Dibuja las posiciones intermedias. El juego sigue a su velocidad normal", "Draws the positions in between. The game keeps its normal speed"}},
    {&Settings::voxel, "voxel", {"Modo vóxel 3D", "3D voxel mode"}, On, Off,
     {"Los niveles tienen fondo y volumen. El stick derecho mueve la cámara", "Levels get depth and volume. The right stick moves the camera"}},
    {&Settings::wide, "wide", {"Relación de aspecto", "Aspect ratio"}, {"16:9 expandida", "16:9 expanded"}, Original,
     {"La expandida enseña más nivel a los lados, sin estirar nada", "Expanded shows more of the level at the sides, nothing is stretched"}},
    {&Settings::integer, "integer", {"Escala entera", "Integer scaling"}, On, Off,
     {"Todos los píxeles del mismo tamaño, con bordes alrededor", "Every pixel the same size, with borders around"}},
    {&Settings::smooth, "smooth", {"Giros y zoom en alta resolución", "High resolution rotation"}, On, Off,
     {"Los gráficos que giran o crecen usan la resolución de la pantalla", "Graphics that turn or grow use the display's resolution"}},
    {&Settings::panel, "panel", {"Colores de Game Boy Advance", "Game Boy Advance colours"}, On, Off,
     {"Colores apagados, como en la pantalla original", "Muted colours, as on the original screen"}},
    {&Settings::grid, "grid", {"Rejilla de píxeles", "Pixel grid"}, On, Off,
     {"La trama de la pantalla original", "The mesh of the original screen"}},
};
constexpr uint32_t Choices = 1 + language::Count;
constexpr const char* LanguageKeys[Choices] = {"auto", "en", "de", "fr", "es", "it"};
constexpr uint32_t OptionCount = sizeof Options / sizeof *Options;

constexpr uint32_t Ink = ui::rgba(0x624A29), InkShadow = ui::rgba(0xDEBD8B), White = ui::rgba(0xFFFFFF), Dark = ui::rgba(0x3A1014), Red = ui::rgba(0xC8202C),
                   Green = ui::rgba(0x1F8A4C), Faint = ui::rgba(0xB49A72), Outline = ui::rgba(0x200810);
constexpr int Rows = 8, Step = 12, Left = 38, Right = 284, Top = 37;   // the list, in big pixels

// Splits after a word so that the first line fits.
size_t firstLine(const ui::Canvas& c, const std::string& s, int room) {
    if (c.width(s) <= room) return s.size();
    size_t best = 0;
    for (size_t at = s.find(' '); at != std::string::npos; at = s.find(' ', at + 1))
        if (c.width(std::string_view(s).substr(0, at)) <= room) best = at;
    return best ? best : s.size();
}
}  // namespace

std::string Settings::write() const {
    std::string out;
    for (const Option& o : Options) out += std::string(o.key) + (this->*o.field ? "=1\n" : "=0\n");
    out += std::string("menu.language=") + LanguageKeys[menuLanguage] + "\ngame.language=" + LanguageKeys[gameLanguage] + '\n';
    for (uint32_t i = 0; i < cheats::Count; ++i) out += std::string("cheat.") + cheats::List[i].key + (cheats >> i & 1 ? "=1\n" : "=0\n");
    return out;
}

void Settings::read(const std::string& text) {
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size()), eq = text.find('=', at);
        if (eq < end && eq + 1 < end) {
            const std::string key = text.substr(at, eq - at);
            const bool on = text[eq + 1] == '1';
            for (const Option& o : Options)
                if (key == o.key) this->*o.field = on;
            if (key == "menu.language" || key == "game.language")
                for (uint32_t i = 0; i < Choices; ++i)
                    if (text.compare(eq + 1, end - eq - 1, LanguageKeys[i]) == 0) (key[0] == 'm' ? menuLanguage : gameLanguage) = i;
            for (uint32_t i = 0; i < cheats::Count; ++i)
                if (key == std::string("cheat.") + cheats::List[i].key) cheats = on ? cheats | 1u << i : cheats & ~(1u << i);
        }
        at = end + 1;
    }
}

uint32_t Menu::rows() const { return tab_ == States ? Slots + 2 : tab_ == Picture ? OptionCount + 2 : uint32_t(cheats::Count); }

void Menu::open() {
    open_ = true;
    confirm_ = false;
}

void Menu::notify(std::string text, bool error) {
    notice_ = std::move(text);
    noticeError_ = error;
    noticeTime_ = 150;
}

Menu::Action Menu::input(const Input& in, Settings& settings, const SlotInfo* slots, bool canUndo) {
    if (in.toggle) return close(), Action::Close;
    if (in.back) {
        if (!confirm_) return close(), Action::Close;
        confirm_ = false;
        return Action::None;
    }
    if (in.previous != in.next) {
        rowOf_[tab_] = row_;
        tab_ = (tab_ + (in.next ? 1 : Tabs - 1)) % Tabs;
        row_ = rowOf_[tab_];
        confirm_ = false;
    }
    if (in.up != in.down) {
        row_ = (row_ + (in.down ? 1 : rows() - 1)) % rows();
        confirm_ = false;
    }
    if (tab_ == States) {
        if (row_ < Slots) {
            if (in.save) {
                // Ask before writing over a state.
                if (slots[row_].used && !confirm_) return confirm_ = true, Action::None;
                confirm_ = false;
                return Action::Save;
            }
            if (in.accept) {
                if (confirm_) return confirm_ = false, Action::Save;
                if (slots[row_].used) return Action::Load;
                notify(say("Ese hueco está vacío: pulsa X para guardar", "That slot is empty: press X to save"));
            }
        } else if (in.accept) {
            if (row_ == Slots + 1) return Action::Quit;
            if (canUndo) return Action::Undo;
        }
    } else if (in.accept || in.left != in.right) {
        if (tab_ == Picture && row_ >= OptionCount) {
            uint32_t& choice = row_ == OptionCount ? settings.menuLanguage : settings.gameLanguage;
            choice = (choice + (in.left ? Choices - 1 : 1)) % Choices;
        } else if (tab_ == Picture) settings.*Options[row_].field ^= true;
        else settings.cheats ^= 1u << row_;
    }
    return Action::None;
}

void Menu::draw(ui::Canvas& c, const Settings& settings, const SlotInfo* slots, bool canUndo, uint32_t refresh) const {
    c.box(0, 0, ui::Width, ui::Height, ui::rgba(0x120A1C, 0.6f));
    const uint32_t beat = time_ / 5;

    // Jill and the machine walk on the top edge of the window.
    c.picture(ui::Walk + beat % 6, 252, -2);
    c.picture(ui::Jill + (time_ / 20 % 8 == 7), 278, -4);

    // Tabs, behind the window.
    const char* names[Tabs] = {say("Partida", "Game"), say("Pantalla", "Display"), say("Trucos", "Cheats")};
    int x = 32;
    for (uint32_t i = 0; i < Tabs; ++i) {
        const int w = c.width(names[i]) + 14, up = i == tab_ ? 2 : 0;
        c.box(x, 9 - up, w, 24 + up, Outline);
        c.box(x + 1, 10 - up, w - 2, 22 + up, i == tab_ ? Red : ui::rgba(0x243A78));
        c.box(x + 1, 10 - up, w - 2, 1, i == tab_ ? ui::rgba(0xFF9488) : ui::rgba(0x6F8FD8));
        c.text(x + 7, 13 - up, i == tab_ ? White : ui::rgba(0xB8C8F0), Outline, names[i]);
        x += w + 3;
    }
    const auto key = [&](int at, int y, const char* name) {   // a shoulder or X button, drawn as in the game's lessons
        const int w = c.width(name) + 5;
        c.box(at + 1, y, w - 2, 11, ui::rgba(0xDE3808));
        c.box(at, y + 1, w, 9, ui::rgba(0xDE3808));
        c.text(at + 3, y, White, ui::rgba(0x8A1E00), name);
        return w;
    };
    key(18, 10, "L");
    key(x + 1, 10, "R");

    c.window(16, 24, 36, 19);

    const uint32_t n = rows(), first = n <= Rows ? 0 : std::min(row_ > 4 ? row_ - 4 : 0, n - Rows);
    // The bar goes below every text: letters reach a little into the next row.
    const int bar = Top + int(row_ - first) * Step + 1;
    c.box(Left - 5, bar - 1, Right - Left + 10, Step + 1, Outline);
    c.box(Left - 4, bar, Right - Left + 8, Step - 1, Red);
    c.box(Left - 4, bar, Right - Left + 8, 1, ui::rgba(0xFF7060));
    for (uint32_t i = first; i < std::min(n, first + Rows); ++i) {
        const int y = Top + int(i - first) * Step;
        const bool here = i == row_;
        const uint32_t ink = here ? White : Ink, shadow = here ? Dark : InkShadow;
        const auto put = [&](int at, const std::string& s, int align = 0, uint32_t colour = 0) { c.text(at, y, here || !colour ? ink : colour, shadow, s, align); };
        const auto gear = [&](bool on) {   // turns while the option is on
            if (on) c.picture(ui::Gear + time_ / 8 % 2, Right - 15, y - 2);
            else c.picture(ui::Gear, Right - 15, y - 2, ui::rgba(0x808080, 0.55f));
        };
        if (tab_ == States) {
            if (i < Slots) {
                put(Left, say("Estado", "State") + std::string(" ") + char('1' + i));
                put(Right, here && confirm_ ? say("¿Sobrescribir?", "Overwrite?") : slots[i].used ? slots[i].when.c_str() : say("vacío", "empty"), 2, Faint);
            } else if (i == Slots) {
                put(Left, say("Deshacer la última carga", "Undo the last load"), 0, canUndo ? 0 : Faint);
            } else {
                put(Left, say("Salir del juego", "Quit the game"));
            }
        } else if (tab_ == Picture && i >= OptionCount) {
            const char* languages[Choices] = {say("Automático", "Automatic"), "English", "Deutsch", "Français", "Español", "Italiano"};
            const bool own = i == OptionCount;
            put(Left, own ? say("Idioma del menú", "Menu language") : say("Idioma del juego", "Game language"));
            put(Right, languages[own ? settings.menuLanguage : settings.gameLanguage], 2, Green);
        } else if (tab_ == Picture) {
            const Option& o = Options[i];
            const bool on = settings.*o.field;
            put(Left, say(o.name.es, o.name.en));
            put(Right - 19, on ? say(o.on.es, o.on.en) : say(o.off.es, o.off.en), 2, on ? Green : Faint);
            gear(on);
        } else {
            put(Left, say(cheats::List[i].es, cheats::List[i].en));
            gear(settings.cheats >> i & 1);
        }
        if (here) c.picture(ui::Drill + time_ / 3 % 4, Left - 33, y - 10);
    }
    // More rows above or below.
    for (int k = 0; k < 4; ++k) {
        if (first) c.box(158 - k, Top - 6 + k, 2 * k + 2, 1, Red);
        if (first + Rows < n) c.box(158 - k, Top + Rows * Step + 3 - k, 2 * k + 2, 1, Red);
    }

    std::string note;
    if (tab_ == Picture && row_ == OptionCount + 1) note = say("Cambia a partir del siguiente texto que aparezca", "Changes from the next text that appears");
    else if (tab_ == Picture && row_ == OptionCount) note = say("Automático usa el idioma de la consola", "Automatic uses the console's language");
    else if (tab_ == Picture) note = say(Options[row_].note.es, Options[row_].note.en);
    else if (tab_ == Cheats) note = say(cheats::List[row_].esNote, cheats::List[row_].enNote);
    else if (row_ < Slots && confirm_) note = say("Ese hueco ya tiene un estado", "That slot already has a state");
    else if (row_ < Slots) note = say("Tu partida guardada normal no se toca", "Your normal saved game is left alone");
    else if (row_ == Slots) note = canUndo ? say("Vuelve a donde estabas antes de cargar", "Back to where you were before loading") : say("Aún no has cargado ningún estado", "No state has been loaded yet");
    else note = say("Lo que no hayas guardado se pierde", "Anything you have not saved is lost");
    c.box(Left - 4, 136, Right - Left + 8, 1, ui::rgba(0xDEBD8B));
    constexpr uint32_t Quiet = ui::rgba(0x8A6A3E);
    const size_t cut = firstLine(c, note, 222);
    c.text(Left + 2, 138, Quiet, InkShadow, std::string_view(note).substr(0, cut));
    if (cut < note.size()) c.text(Left + 2, 149, Quiet, InkShadow, std::string_view(note).substr(cut + 1));

    // Buttons, below the window.
    x = 20;
    const auto help = [&](uint32_t button, const char* word) {
        if (button) c.picture(button, x, 164), x += 18;
        else x += key(x + 1, 166, "X") + 4;
        x += c.text(x, 166, White, Outline, word) + 10;
    };
    const bool slot = tab_ == States && row_ < Slots;
    help(ui::ButtonA, confirm_ ? say("sí", "yes") : slot ? say("cargar", "load") : tab_ == States ? say("aceptar", "select") : say("cambiar", "change"));
    if (slot && !confirm_) help(0, say("guardar", "save"));
    help(ui::ButtonB, confirm_ ? say("no", "no") : say("volver", "back"));
    if (tab_ == Picture && refresh) c.text(x + 4, 166, ui::rgba(0xFFCD00), Outline, std::to_string(refresh) + " Hz");
}

void Menu::drawNotice(ui::Canvas& c) const {
    if (!noticeTime_) return;
    const int w = c.width(notice_) + 34, x = (ui::Width - w) / 2, out = noticeTime_ < 8 ? 24 - int(noticeTime_) * 3 : 0;
    const int y = open_ ? 161 + out : 4 - out;   // over the buttons while the menu is open, else at the top
    c.box(x + 1, y, w - 2, 18, Outline);
    c.box(x, y + 1, w, 16, Outline);
    c.box(x + 1, y + 1, w - 2, 16, noticeError_ ? Red : ui::rgba(0xFFE6C5));
    c.box(x + 1, y + 1, w - 2, 1, noticeError_ ? ui::rgba(0xFF7060) : White);
    c.picture(ui::BigGear, x + 5, y + 1);
    c.text(x + 25, y + 3, noticeError_ ? White : Ink, noticeError_ ? Dark : InkShadow, notice_);
}
