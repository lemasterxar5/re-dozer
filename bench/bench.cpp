// Test bench.
//   bench cpu <rom> <script> <frames>                  recompiled code vs interpreter, block by block
//   bench gpu <rom> <script> <frames> <every> [dir]    shaders at 1x vs software PPU, pixel by pixel
//   bench fuzz <rom> <keys> <frames> <seed> [dir]     the same on random video state
//   bench shot <rom> <script> <scale> <dir> <frame>..  internal-resolution pictures
//   bench scale <rom> <keys> <frames> <every>          1x and HD agree on screen unless something is rotated
//   bench speed <rom> <script> <frames>                core speed and code no recompiled block covers
#include "pace.hpp"
#include "bench.hpp"
#include "cheats.hpp"
#include "language.hpp"
#include "menu.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>

extern "C" {
struct DozerDiff {
    uint32_t kind, key, index, region;
    uint64_t native, reference, native_blocks, fallback_steps;
};
void dozer_lockstep_frame(Dozer*, Dozer*, uint16_t keys, DozerDiff*);
void dozer_soft_enable(Dozer*, uint32_t);
void dozer_fuzz_frame(Dozer*, uint64_t seed);
}

namespace {
std::vector<uint8_t> file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", path.c_str());
        std::exit(2);
    }
    return {std::istreambuf_iterator<char>(f), {}};
}
// "keys" files written by dozer-recomp keys: one u16 per frame.
struct Keys {
    std::vector<uint8_t> raw;
    uint16_t at(size_t f) const { return f * 2 + 1 < raw.size() ? uint16_t(raw[f * 2] | raw[f * 2 + 1] << 8) : 0; }
};
uint32_t expand(uint16_t c) {
    auto e = [](uint32_t v) { return v << 3 | v >> 2; };
    return e(c & 31) | e(c >> 5 & 31) << 8 | e(c >> 10 & 31) << 16 | 0xFF000000u;
}
std::string at(const std::string& dir, const char* kind, uint32_t frame) {
    char b[64];
    std::snprintf(b, sizeof b, "/%s_%06u.png", kind, frame);
    return dir + b;
}
}  // namespace

bool writePng(const std::string& path, uint32_t w, uint32_t h, const uint32_t* rgba) {
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
            table[i] = c;
        }
    std::vector<uint8_t> raw, z{0x78, 1}, out{0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    for (uint32_t y = 0; y < h; ++y) {
        raw.push_back(0);
        for (uint32_t x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) raw.push_back(uint8_t(rgba[y * w + x] >> (8 * c)));
    }
    for (size_t i = 0; i < raw.size(); i += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - i);
        for (uint32_t v : {uint32_t(i + n == raw.size()), uint32_t(n & 255), uint32_t(n >> 8), uint32_t(~n & 255), uint32_t(~n >> 8 & 255)}) z.push_back(uint8_t(v));
        z.insert(z.end(), raw.begin() + i, raw.begin() + i + n);
    }
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) a = (a + v) % 65521, b = (b + a) % 65521;
    auto be = [](std::vector<uint8_t>& d, uint32_t v) { for (int s = 24; s >= 0; s -= 8) d.push_back(uint8_t(v >> s)); };
    be(z, b << 16 | a);
    auto chunk = [&](const char* tag, const std::vector<uint8_t>& d) {
        be(out, uint32_t(d.size()));
        const size_t from = out.size();
        out.insert(out.end(), tag, tag + 4);
        out.insert(out.end(), d.begin(), d.end());
        uint32_t c = ~0u;
        for (size_t i = from; i < out.size(); ++i) c = table[(c ^ out[i]) & 255] ^ c >> 8;
        be(out, ~c);
    };
    std::vector<uint8_t> head;
    be(head, w);
    be(head, h);
    for (uint8_t v : {8, 2, 0, 0, 0}) head.push_back(v);
    chunk("IHDR", head);
    chunk("IDAT", z);
    chunk("IEND", {});
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
    return bool(f);
}

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: bench cpu|gpu|shot|speed <rom> <keys> ...\n");
        return 2;
    }
    const std::string mode = argv[1];
    const auto rom = file(argv[2]);
    const Keys keys{file(argv[3])};
    const bool other = mode == "oracle";   // not the game: nothing recompiled
    Dozer* d = dozer_create(rom.data(), rom.size(), other ? nullptr : dozer_blocks, other ? 0 : dozer_blocks_count);
    static int16_t audio[8192 * 2];

    if (mode == "cpu") {
        Dozer* r = dozer_create(rom.data(), rom.size(), nullptr, 0);
        dozer_soft_enable(d, 0);
        dozer_soft_enable(r, 0);
        const uint32_t frames = uint32_t(std::atoi(argv[4]));
        uint64_t blocks = 0, steps = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            DozerDiff diff;
            dozer_lockstep_frame(d, r, keys.at(f), &diff);
            blocks += diff.native_blocks;
            steps += diff.fallback_steps;
            dozer_audio(d, audio, 8192);
            dozer_audio(r, audio, 8192);
            if (diff.kind) {
                std::printf("DIVERGED frame %u kind %u key %08x index %u region %u native %llx reference %llx\n", f, diff.kind, diff.key,
                            diff.index, diff.region, (unsigned long long)diff.native, (unsigned long long)diff.reference);
                return 1;
            }
        }
        std::printf("cpu ok: %u frames, %llu native blocks, %llu fallback instructions\n", frames, (unsigned long long)blocks, (unsigned long long)steps);
        return 0;
    }
    if (mode == "state") {
        // Save half-way, play on, go back, play the same again.
        const uint32_t half = uint32_t(std::atoi(argv[4])), more = 600;
        dozer_soft_enable(d, 0);
        DozerStats s;
        const auto play = [&](uint32_t from, uint32_t to) {
            for (uint32_t f = from; f < to; ++f) dozer_run_frame(d, keys.at(f), &s), dozer_audio(d, audio, 8192);
            return dozer_state_hash(d);
        };
        play(0, half);
        std::vector<uint8_t> state(dozer_save_state(d, nullptr, 0));
        dozer_save_state(d, state.data(), state.size());
        const uint64_t want = play(half, half + more);
        const bool loaded = dozer_load_state(d, state.data(), state.size());
        const uint64_t again = play(half, half + more);
        Dozer* fresh = dozer_create(rom.data(), rom.size(), dozer_blocks, dozer_blocks_count);
        std::swap(d, fresh);
        const bool cold = dozer_load_state(d, state.data(), state.size());
        dozer_load_save(d, dozer_save_ptr(fresh), dozer_save_len(fresh));
        const uint64_t other = play(half, half + more);
        state[state.size() / 2] ^= 1;
        const bool refused = !dozer_load_state(d, state.data(), state.size()) && dozer_state_hash(d) == other;
        const bool ok = loaded && cold && refused && again == want && other == want;
        std::printf("state %s: %zu bytes; same session %d, new session %d, damaged file refused %d\n", ok ? "ok" : "FAILED", state.size(),
                    again == want, other == want, refused);
        return !ok;
    }
    if (mode == "play") {
        // bench play <rom> <keys> <frames> <out> [state] [every] [aaaaaaaa=vv ..]: explore; pokes are applied every frame
        const uint32_t frames = uint32_t(std::atoi(argv[4])), every = argc > 7 ? uint32_t(std::atoi(argv[7])) : 0;
        const std::string out = argv[5], from = argc > 6 ? argv[6] : "-";
        if (from != "-") {
            const auto state = file(from);
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
        }
        std::vector<std::pair<uint32_t, uint8_t>> pokes;
        for (int i = 8; i < argc; ++i) pokes.push_back({uint32_t(std::strtoul(argv[i], nullptr, 16)), uint8_t(std::strtoul(std::strchr(argv[i], '=') + 1, nullptr, 16))});
        uint32_t sprites[64] = {}, gone = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            DozerStats s;
            if (f) {   // where sprites sit horizontally, by left edge and by right edge
                DozerVideo v;
                dozer_video(d, &v);
                for (int i = 0; i < 128 && (v.lines[80].regs[0] & 0x1000); ++i) {
                    const uint8_t* o = v.oam + i * 8;
                    const uint32_t a0 = o[0] | o[1] << 8, a1 = o[2] | o[3] << 8;
                    if ((a0 >> 8 & 3) == 2 || a0 >> 14 == 3 || ((a0 & 255) >= 160 && (a0 & 255) < 192)) continue;
                    static const int widths[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
                    int x = a1 & 511;
                    if (x >= 384) x -= 512;
                    ++sprites[(x + 128) / 8];
                    if (x + widths[a0 >> 14][a1 >> 14] <= 0) ++gone;
                }
            }
            const uint8_t *ew = dozer_ewram(d), *iw = dozer_iwram(d);
            static int health = -1;
            static const char* trace = std::getenv("BENCH_TRACE");
            if (const int h = ew[0x346BC] | ew[0x346BD] << 8; trace && h != health)
                std::printf("%u energy %d, status %d, tanks %d, gears %d %d %d, chips %d\n", f, health = h, ew[0x346D1], ew[0x3463C], ew[0x346B6], ew[0x346B7], ew[0x346B8], ew[0x34670] | ew[0x34671] << 8);
            if (const char* c = std::getenv("BENCH_CHEATS")) cheats::apply(uint32_t(std::strtoul(c, nullptr, 16)), dozer_ewram(d), dozer_iwram(d), keys.at(f));
            if (const char* a = std::getenv("BENCH_SHOW")) {   // hex address: 16 bytes of IWRAM each frame
                const uint32_t o = uint32_t(std::strtoul(a, nullptr, 16)) & 0x7FF0;
                std::printf("%3u %03x:", f, keys.at(f));
                for (int i = 0; i < 16; ++i) std::printf(" %02x", iw[o + i]);
                std::printf("\n");
            }
            const bool show = every && f % every == every - 1;
            dozer_soft_enable(d, show);
            for (auto [a, v] : pokes) (a >> 24 == 2 ? dozer_ewram(d) + (a & 0x3FFFF) : dozer_iwram(d) + (a & 0x7FFF))[0] = v;
            dozer_run_frame(d, keys.at(f), &s);
            dozer_audio(d, audio, 8192);
            if (!show) continue;
            std::vector<uint32_t> px(240 * 160);
            for (size_t i = 0; i < px.size(); ++i) px[i] = expand(dozer_soft_frame(d)[i]);
            writePng(at(out, "p", f + 1), 240, 160, px.data());
            DozerVideo v;
            dozer_video(d, &v);
            const uint16_t* r = v.lines[80].regs;
            std::printf("%u disp %04x cnt %04x %04x %04x %04x ofs %d,%d %d,%d %d,%d %d,%d\n", f + 1, r[0], r[4], r[5], r[6], r[7], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
        }
        std::printf("sprite left edges:");
        for (int i = 0; i < 64; ++i) if (sprites[i]) std::printf(" %d:%u", i * 8 - 128, sprites[i]);
        std::printf(" | wholly left of the screen %u\n", gone);
        std::vector<uint8_t> state(dozer_save_state(d, nullptr, 0));
        dozer_save_state(d, state.data(), state.size());
        std::ofstream(out + "/end.state", std::ios::binary).write(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()));
        return 0;
    }
    if (mode == "speed") {
        const uint32_t frames = uint32_t(std::atoi(argv[4]));
        dozer_soft_enable(d, 0);
        const auto t = std::chrono::steady_clock::now();
        DozerStats s{};
        uint64_t steps = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            dozer_run_frame(d, keys.at(f), &s);
            steps += s.fallback_steps;
            dozer_audio(d, audio, 8192);
        }
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        std::printf("%u frames in %.2fs = %.0f fps, %llu fallback instructions, hash %016llx\n", frames, sec, frames / sec, (unsigned long long)steps,
                    (unsigned long long)dozer_state_hash(d));
        uint32_t missing[512];
        const size_t n = dozer_missing(d, missing, 512);
        for (size_t i = 0; i < n; ++i) std::printf("missing %08x\n", missing[i]);
        return 0;
    }
    if (mode == "wide") {
        // bench wide <rom> <keys> <frames> <dir> <state|-> <every> [scale] [subdivisions]: the wide view, with movement statistics
        const uint32_t frames = uint32_t(std::atoi(argv[4])), every = uint32_t(std::atoi(argv[7]));
        const uint32_t scale = argc > 8 ? uint32_t(std::atoi(argv[8])) : 1, parts = argc > 9 ? uint32_t(std::atoi(argv[9])) : 0;
        if (std::string(argv[6]) != "-") {
            const auto state = file(argv[6]);
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
        }
        dozer_soft_enable(d, 0);
        GlPpu gl(scale, !std::getenv("BENCH_ROUGH"), ppu::WideSide), plain(1, false);
        static Scene scene;
        uint32_t bad = 0, shown = 0, withLevel = 0, filled = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s);
            dozer_audio(d, audio, 8192);
            DozerVideo v;
            dozer_video(d, &v);
            scene.observe(d, v);
            static uint32_t rejected = 0, first = 0;
            if ((scene.rejected != rejected) != (first != 0)) {
                if (first) std::printf("layers rejected in frames %u..%u\n", first, f - 1);
                first = first ? 0 : f;
            }
            rejected = scene.rejected;
            withLevel += scene.level(0).on || scene.level(1).on || scene.level(2).on || scene.level(3).on;
            if (f % every != every - 1) continue;
            ++shown;
            if (std::getenv("BENCH_LAYERS")) {
                const auto& l = v.lines[80];
                std::printf("%u: dispcnt %04x", f + 1, l.regs[0]);
                for (uint32_t bg = 0; bg < 4; ++bg) std::printf(" | bg%u %04x h%d%s%s", bg, l.regs[4 + bg], l.regs[8 + bg * 2] & 511, scene.level(bg).on ? " level" : "", scene.scrolls(bg) ? " scrolls" : "");
                std::printf(" | win %04x %04x\n", l.regs[0x20], l.regs[0x24]);
            }
            // At rest the centre is the original picture.
            plain.use();
            const auto want = plain.draw(v);
            gl.use();
            const auto got = gl.draw(v, &scene, 0);
            filled += gl.last().filled;
            uint32_t wrong = 0, firstX = 0, firstY = 0;
            const uint32_t w = (240 + 2 * ppu::WideSide) * scale;
            if (scale == 1)
                for (uint32_t y = 0; y < 160; ++y)
                    for (uint32_t x = 0; x < 240; ++x) if (got[y * w + x + ppu::WideSide] != want[y * 240 + x] && !wrong++) firstX = x, firstY = y;
            if (wrong && !bad++) std::printf("frame %u: centre differs in %u pixels, first %u,%u %08x not %08x; mode %x\n", f, wrong, firstX, firstY, got[firstY * w + firstX + ppu::WideSide], want[firstY * 240 + firstX], v.lines[firstY].regs[0]);
            if (std::string(argv[5]) != "-") writePng(at(argv[5], "w", f + 1), 1280, 720, gl.present(1280, 720, false, false, 0).data());
            for (uint32_t k = 1; k <= parts; ++k) {
                gl.draw(v, &scene, float(k) / float(parts));
                writePng(at(argv[5], "m", (f + 1) * 10 + k), 1280, 720, gl.present(1280, 720, false, false, 0).data());
            }
        }
        std::printf("wide %s: %u frames shown, %u with a wrong centre, %u with side content | %u with a level, %u rejected | %u updates, %u cuts, periods 1:%u 2:%u 3:%u 4:%u more:%u | sprites matched %u, not %u\n",
                    bad ? "FAILED" : "ok", shown, bad, filled, withLevel, scene.rejected, scene.updates, scene.cuts, scene.periods[0], scene.periods[1], scene.periods[2],
                    scene.periods[3], scene.periods[4], scene.matched, scene.unmatched);
        return bad != 0;
    }
    if (mode == "motion") {
        // bench motion <rom> <keys> <frames> <dir|-> <state|-> [first key frame]: each new picture drawn with its whole
        // movement still to come must look like the picture before it
        const uint32_t frames = uint32_t(std::atoi(argv[4])), skip = argc > 7 ? uint32_t(std::atoi(argv[7])) : 0;
        if (std::string(argv[6]) != "-") {
            const auto state = file(argv[6]);
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
        }
        dozer_soft_enable(d, 0);
        GlPpu gl(1, true, ppu::WideSide);
        static Scene scene;
        const uint32_t w = 240 + 2 * ppu::WideSide;
        std::vector<uint32_t> before(w * 160);
        uint64_t still = 0, moved = 0, sides = 0;
        uint32_t steps = 0, poor = 0, updates = 0, cuts = 0, dumped = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f + skip), &s);
            dozer_audio(d, audio, 8192);
            DozerVideo v;
            dozer_video(d, &v);
            scene.observe(d, v);
            if (f > 4 && scene.updates != updates && scene.moving() && scene.cuts == cuts) {
                const auto back = gl.draw(v, &scene, 1);
                const auto& now = gl.draw(v, &scene, 0);
                uint32_t a = 0, b = 0, c = 0;
                for (uint32_t i = 0; i < before.size(); ++i) {
                    a += now[i] != before[i];
                    b += back[i] != before[i];
                    c += back[i] != before[i] && (i % w < ppu::WideSide || i % w >= w - ppu::WideSide);
                }
                ++steps;
                still += a;
                moved += b;
                sides += c;
                if (b > a) {
                    ++poor;
                    if (std::string(argv[5]) != "-" && dumped++ < 4) {
                        std::printf("frame %u: %u changed, %u after moving back\n", f, a, b);
                        writePng(at(argv[5], "a", f), w, 160, before.data());
                        writePng(at(argv[5], "b", f), w, 160, back.data());
                        writePng(at(argv[5], "c", f), w, 160, now.data());
                    }
                }
            }
            updates = scene.updates;
            cuts = scene.cuts;
            before = gl.draw(v, &scene, 0);
        }
        const double n = steps ? steps * double(before.size()) / 100 : 1;
        std::printf("motion: %u steps, %.2f%% of the picture changes per step, %.2f%% left after moving back (%.2f%% in the side strips), %u steps got worse, %u cuts\n", steps, double(still) / n,
                    double(moved) / n, double(sides) / n, poor, scene.cuts);
        return 0;
    }
    if (mode == "menu") {
        // bench menu <rom> <keys> <frames> <dir>: drive the menu over that moment of the game and take pictures of it
        DozerVideo v;
        static Scene scene;
        for (uint32_t f = 0, n = uint32_t(std::atoi(argv[4])); f <= n; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s);
            dozer_audio(d, audio, 8192);
            dozer_video(d, &v);
            scene.observe(d, v);
        }
        static ui::Canvas canvas;
        canvas.load(dozer_rom(d), dozer_rom_len(d));
        GlPpu gl(1, true, ppu::WideSide);
        gl.draw(v, &scene, 0);
        Menu menu;
        Settings set;
        SlotInfo slots[Menu::Slots];
        slots[0] = {true, "27/12/2026  16:40"};
        uint32_t shot = 0, failures = 0;
        const auto picture = [&](uint32_t w, uint32_t h) {
            for (int i = 0; i < 7; ++i) menu.tick();
            canvas.begin();
            if (menu.isOpen()) menu.draw(canvas, set, slots, false, 60);
            menu.drawNotice(canvas);
            writePng(at(argv[5], "u", ++shot), w, h, gl.present(w, h, false, false, 0, &canvas).data());
        };
        const auto press = [&](char k) {
            const Menu::Input in{k == 'u', k == 'd', k == 'l', k == 'r', k == 'a', k == 'b', k == 'x', k == 'L', k == 'R', k == 't'};
            return menu.input(in, set, slots, false);
        };
        const auto expect = [&](bool ok, const char* what) {
            if (!ok) ++failures, std::printf("menu: %s\n", what);
        };
        using A = Menu::Action;
        menu.open();
        picture(1280, 720);
        expect(press('a') == A::Load && menu.slot() == 0, "A loads a used slot");
        expect(press('x') == A::None, "saving over a state asks first");
        picture(1280, 720);
        expect(press('b') == A::None && menu.isOpen(), "B cancels the question only");
        expect(press('x') == A::None && press('a') == A::Save, "A confirms");
        press('d');
        expect(press('x') == A::Save && menu.slot() == 1, "an empty slot is saved at once");
        expect(press('a') == A::None && menu.hasNotice(), "loading an empty slot explains itself");
        press('u'), press('u');
        expect(press('a') == A::Quit, "the last row quits");
        press('R');
        press('a');
        expect(!set.fluid, "60 fps mode can be turned off");
        press('d'), press('a');
        expect(set.voxel, "the voxel mode can be turned on");
        press('d'), press('r');
        expect(!set.wide, "aspect ratio changes");
        picture(1280, 720);
        for (int i = 0; i < 5; ++i) press('d');
        for (uint32_t i = 1; i <= language::Count; ++i) {
            press('r');
            expect(set.menuLanguage == i && !set.gameLanguage, "the menu's language changes alone");
            Settings kept;
            kept.read(set.write());
            expect(kept == set, "the language survives the file");
            menu.speak(language::Id(i - 1));
            // Everything the menu can say, in this language.
            for (int tab = 0; tab < 3; ++tab, press('R'))
                for (uint32_t row = 0; row < 11; ++row, press('d')) {
                    if (row == (tab ? 3 : 0)) picture(1280, 720);
                    canvas.begin();
                    menu.draw(canvas, set, slots, row & 1, 60);
                    for (const ui::Quad& q : canvas.quads()) expect(q.x + q.w <= 320 || q.kind != 1, "text stays on the screen");
                }
            menu.close(), menu.open(1, 7);
        }
        expect(!language::untranslated, "every text has its translations");
        menu.speak(language::Spanish);
        press('r');
        expect(set.menuLanguage == 0, "and goes round");
        press('d'), press('l');
        expect(set.gameLanguage == language::Count, "the game's language goes backwards");
        press('R');
        for (uint32_t i = 0; i < cheats::Count; ++i) {
            press('a');
            expect(set.cheats == (2u << i) - 1, "each cheat has its row");
            if (i == 5) picture(1920, 1080);
            press('d');
        }
        Settings again;
        again.read(set.write());
        expect(again == set, "settings survive the file");
        again.read("nonsense\n=\nwide=\ncheat.nope=1\n");
        expect(again == set, "a damaged file changes nothing");
        expect(press('b') == A::Close && !menu.isOpen(), "B closes");
        menu.notify("Estado 1 guardado");
        picture(1280, 720);
        std::printf("menu %s: %u failures, %zu quads in the last picture\n", failures ? "FAILED" : "ok", failures, canvas.quads().size());
        return failures != 0;
    }
    if (mode == "pace") {
        // bench pace <rom> <keys>: game speed and evenness at several display rates, with trembling and late pictures
        uint32_t failures = 0;
        for (const double hz : {40.0, 50.0, 59.94, 60.0, 70.0, 75.0, 90.0, 100.0, 119.88, 120.0}) {
            Pace p;
            double game = 0, worst = 0, before = 0;
            uint32_t seed = 1, from = 200, counted = 0;
            for (uint32_t i = 0; i < 12000; ++i) {
                const uint32_t n = p.steps();
                game += n;
                const double shown = game - 1 + p.sub(), late = i % 997 == 996 ? 3 : 1;
                if (i > from) worst = std::max(worst, std::fabs(shown - before - 60 / hz)), counted += n;
                before = shown;
                seed = seed * 1103515245 + 12345;
                p.presented(uint64_t(1e9 / hz * late + (double(seed >> 16 & 1023) - 512) * 300));
            }
            const double speed = counted / ((12000 - from - 1) * 60 / hz);
            const bool ok = std::fabs(speed - 1) < 0.01 && worst < 0.05;
            failures += !ok;
            std::printf("%6.2f Hz: shown as %u, game speed %.4f, worst uneven step %.3f of a frame %s\n", hz, p.hertz(), speed, worst, ok ? "" : "FAILED");
        }
        // The voxel mode halves the pictures at 120 Hz, and gives them back.
        Pace p;
        for (int i = 0; i < 100; ++i) p.steps(), p.presented(8333333);
        for (const float hz : {60.0f, 120.0f, 60.0f, 30.0f, 60.0f}) {
            p.expect(hz);
            uint32_t ran = 0;
            for (int i = 0; i < 40; ++i) ran += p.steps(), p.presented(uint64_t(1e9 / hz));
            const bool ok = std::fabs(ran - 40 * 60 / hz) <= 1 && p.hertz() == uint32_t(hz);
            failures += !ok;
            std::printf("changed to %.0f Hz: %u game frames in 40 pictures %s\n", hz, ran, ok ? "" : "FAILED");
        }
        return failures != 0;
    }
    if (mode == "oracle") {
        // bench oracle <test rom> <keys> <pictures> <out>: the scene ROM in the interpreter, drawn by the GPU code
        GlPpu gl(1, false);
        dozer_soft_enable(d, 1);
        const uint32_t want = uint32_t(std::atoi(argv[4]));
        std::ofstream o(argv[5], std::ios::binary);
        uint32_t last = 0, wrong = 0;
        for (uint32_t f = 0; f < want * 40 + 600 && last < want; ++f) {
            DozerStats s;
            dozer_run_frame(d, 0, &s), dozer_audio(d, audio, 8192);
            uint32_t now;
            std::memcpy(&now, dozer_ewram(d), 4);
            if (now == last || now > want) continue;
            last = now;
            dozer_run_frame(d, 0, &s), dozer_audio(d, audio, 8192);   // the scene stays for two more
            DozerVideo v;
            dozer_video(d, &v);
            const auto& got = gl.draw(v);
            const uint16_t* soft = dozer_soft_frame(d);
            uint32_t bad = 0;
            for (uint32_t i = 0; i < 38400; ++i) bad += got[i] != expand(soft[i]);
            wrong += bad != 0;
            o.write(reinterpret_cast<const char*>(got.data()), 38400 * 4);
        }
        std::printf("oracle: %u pictures, %u where GPU and software differ\n", last, wrong);
        return last != want;
    }
    if (mode == "scenes") {
        // bench scenes <rom> <keys> <state|-> <frames> <every> <out>: graphics memory every so often, for the scene ROM
        if (std::string(argv[4]) != "-") {
            const auto state = file(argv[4]);
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
        }
        std::ofstream o(argv[7], std::ios::binary);
        const uint32_t every = uint32_t(std::atoi(argv[6]));
        for (uint32_t f = 1, n = uint32_t(std::atoi(argv[5])); f <= n; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f - 1), &s), dozer_audio(d, audio, 8192);
            if (f % every) continue;
            DozerVideo v;
            dozer_video(d, &v);
            const DozerLine& l = v.lines[80];
            static uint8_t block[0x18C00];
            for (uint32_t p = 0; p < 48; ++p) std::memcpy(block + p * 2048, v.vram + v.vram_map[l.vram * 48u + p] * 2048u, 2048);
            std::memcpy(block + 0x18000, v.pal + l.pal * 1024u, 1024);
            std::memcpy(block + 0x18400, v.oam + l.oam * 1024u, 1024);
            std::memcpy(block + 0x18800, l.regs, std::min<size_t>(sizeof l.regs, 0x100));
            o.write(reinterpret_cast<const char*>(block), sizeof block);
        }
        return 0;
    }
    if (mode == "film") {
        // bench film <rom> <keys> <frames> <out> [every]: a checksum of every picture, and now and then the picture (RGB555)
        std::ofstream o(argv[5], std::ios::binary), p(std::string(argv[5]) + ".pic", std::ios::binary);
        const uint32_t every = argc > 6 ? uint32_t(std::atoi(argv[6])) : 100;
        dozer_soft_enable(d, 1);
        for (uint32_t f = 0, n = uint32_t(std::atoi(argv[4])); f < n; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s), dozer_audio(d, audio, 8192);
            const uint16_t* soft = dozer_soft_frame(d);
            uint32_t c = 0x811C9DC5u;
            for (uint32_t i = 0; i < 38400; ++i) c = (c ^ (soft[i] & 0x7FFF)) * 0x01000193u;
            o.write(reinterpret_cast<const char*>(&c), 4);
            if (f % every == 0) p.write(reinterpret_cast<const char*>(soft), 76800);
        }
        return 0;
    }
    if (mode == "voxel") {
        // bench voxel <rom> <keys> <dir with rNNN.state> <out dir> <eye x> <eye y> <first> <step> <end>: the voxel view of the toured rooms
        dozer_soft_enable(d, 0);
        GlPpu gl(4, true, ppu::WideSide);
        gl.voxel = !std::getenv("BENCH_FLAT"), gl.eyeX = float(std::atof(argv[6])), gl.eyeY = float(std::atof(argv[7]));
        uint32_t flat = 0, shown = 0;
        for (int i = std::atoi(argv[8]); i < std::atoi(argv[10]); i += std::atoi(argv[9])) {
            char name[32];
            std::snprintf(name, sizeof name, "/r%03d", i);
            const auto state = file(std::string(argv[4]) + name + ".state");
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
            auto scene = std::make_unique<Scene>();
            DozerVideo v;
            for (uint32_t f = 0; f < 6; ++f) {
                DozerStats s;
                dozer_run_frame(d, 0, &s), dozer_audio(d, audio, 8192);
                dozer_video(d, &v);
                scene->observe(d, v);
            }
            if (std::string(argv[5]) == "-") {
                // Cost instead of pictures: 1080p, 720p, flat 1080p.
                static GlPpu big(6, true, ppu::WideSide), small(4, true, ppu::WideSide), flat(6, true, ppu::WideSide);
                big.voxel = small.voxel = true, big.eyeX = small.eyeX = gl.eyeX, big.eyeY = small.eyeY = gl.eyeY;
                std::printf("room %d", i);
                for (GlPpu* g : {&big, &small, &flat}) {
                    g->use();
                    const double ms = g->time(v, scene.get(), 0.5f);
                    double once = 0;
                    for (const auto& [name, part] : g->passes) once += !std::strcmp(name, "layers") || !std::strcmp(name, "grain") ? part : 0;
                    std::printf(" %.3f %.3f", ms, once);
                    if (std::getenv("BENCH_PASSES") && g == &big) for (const auto& [name, part] : g->passes) std::printf("\n   %-16s %.3f", name, part);
                }
                std::printf("\n");
                if (std::getenv("BENCH_PASSES")) big.use(), std::printf("\n%s", big.kinds().c_str());
                gl.use();
                continue;
            }
            gl.draw(v, scene.get(), 0);
            ++shown;
            if (!gl.last().voxel) ++flat, std::printf("room %d: flat\n", i);
            writePng(std::string(argv[5]) + name + ".png", 1280, 720, gl.present(1280, 720, false, false, 0).data());
        }
        std::printf("voxel: %u rooms, %u flat\n", shown, flat);
        return 0;
    }
    if (mode == "depth") {
        // bench depth <rom> <keys> <state|-> <frames> <every> <dir|->: play in the voxel view; how often it falls back to flat, and its cost
        if (std::string(argv[4]) != "-") {
            const auto state = file(argv[4]);
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
        }
        dozer_soft_enable(d, 0);
        const uint32_t frames = uint32_t(std::atoi(argv[5])), every = uint32_t(std::atoi(argv[6]));
        GlPpu gl(4, true, ppu::WideSide), big(6, true, ppu::WideSide), flat(6, true, ppu::WideSide);
        gl.voxel = big.voxel = true;
        static Scene scene;
        uint32_t deep = 0, run = 0, brief = 0, seen = 0;
        bool before = false;
        double cost[2] = {}, building = 0;
        std::map<std::string, double> parts;
        for (uint32_t f = 0; f < frames; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s), dozer_audio(d, audio, 8192);
            DozerVideo v;
            dozer_video(d, &v);
            scene.observe(d, v);
            static ppu::Uniforms u;
            static std::vector<uint8_t> room(ppu::StorageBytes);
            const auto from = std::chrono::steady_clock::now();
            const bool now = ppu::build(v, &scene, {4, true, ppu::WideSide, 0, true}, u, room.data()).voxel;
            building += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - from).count();
            deep += now;
            if (now != before && f) {
                if (run < 20) ++brief, std::printf("  %s for %u frames before %u\n", before ? "deep" : "flat", run, f);
                run = 0;
            }
            before = now, ++run;
            if (argc > 9 ? f < uint32_t(std::atoi(argv[8])) || f >= uint32_t(std::atoi(argv[9])) : f % every != every - 1) continue;
            const std::string dir = argv[7];
            gl.use();
            gl.draw(v, &scene, 0.5f);
            if (dir != "-") writePng(at(dir, "d", f + 1), 1280, 720, gl.present(1280, 720, false, false, 0).data());
            if (!now) continue;
            ++seen;
            for (GlPpu* g : {&flat, &big}) {
                g->use();
                cost[g == &big] += g->time(v, &scene, 0.5f);
                for (const auto& [name, ms] : g->passes) parts[std::string(g == &big ? "voxel/" : "flat/") + name] += ms;
            }
        }
        for (const auto& [name, ms] : parts) std::printf("  %-22s %.3f ms\n", name.c_str(), ms / std::max(1u, seen));
        std::printf("  CPU: %.1f us to prepare a picture\n", building / frames);
        std::printf("depth: %u of %u frames deep, %u brief changes | GPU at 1080p: flat %.3f ms, voxel %.3f ms (%u pictures)\n", deep, frames, brief, cost[0] / std::max(1u, seen), cost[1] / std::max(1u, seen), seen);
        return 0;
    }
    if (mode == "tour") {
        // bench tour <rom> <keys> <state> <list: room camx camy x y name> <dir>: go to each room as a door would, save a state and a picture
        const auto start = file(argv[4]);
        std::ifstream list(argv[5]);
        std::string name;
        int v[5];
        dozer_soft_enable(d, 1);
        while (list >> v[0] >> v[1] >> v[2] >> v[3] >> v[4] >> name) {
            if (!dozer_load_state(d, start.data(), start.size())) return std::printf("bad state\n"), 1;
            uint8_t* e = dozer_ewram(d);
            for (int i = 0; i < 4; ++i) e[0x34748 + i * 2] = uint8_t(v[1 + i]), e[0x34749 + i * 2] = uint8_t(v[1 + i] >> 8);
            e[0x34750] = uint8_t(v[0]), e[0x34751] = 0xFF, e[0x34752] = e[0x34753] = 0;
            e[0x345CC] = 2, e[0x345CD] = 1, e[0x345CE] = e[0x345CF] = 0;
            DozerStats s;
            uint32_t f = 0, playing = 0;
            for (; f < 700 && playing < 90; ++f) {
                cheats::apply(1u << cheats::Invulnerable | 1u << cheats::Energy, e, dozer_iwram(d), 0);
                dozer_run_frame(d, 0, &s), dozer_audio(d, audio, 8192);
                playing = e[0x345CC] == 1 ? playing + 1 : 0;
            }
            const std::string base = std::string(argv[6]) + "/" + name;
            std::vector<uint8_t> state(dozer_save_state(d, nullptr, 0));
            dozer_save_state(d, state.data(), state.size());
            std::ofstream(base + ".state", std::ios::binary).write(reinterpret_cast<const char*>(state.data()), std::streamsize(state.size()));
            std::ofstream(base + ".rgb5", std::ios::binary).write(reinterpret_cast<const char*>(dozer_soft_frame(d)), 76800);
            std::printf("%s room %d now %d state %d frames %u complete %u\n", name.c_str(), v[0], e[0x345DA], e[0x345CC], f, s.complete);
            std::fflush(stdout);
        }
        return 0;
    }
    if (mode == "rooms") {
        // bench rooms <rom> <keys> <state|-> <frames>: the level object (EWRAM 0x345C8) whenever something but its camera changes
        if (std::string(argv[4]) != "-") {
            const auto state = file(argv[4]);
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
        }
        uint8_t was[80] = {};
        for (uint32_t f = 0, n = uint32_t(std::atoi(argv[5])); f < n; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s), dozer_audio(d, audio, 8192);
            uint8_t now[80];
            std::memcpy(now, dozer_ewram(d) + 0x345C8, 80);
            std::memset(now + 20, 0, 12);
            if (!std::memcmp(now, was, 80)) continue;
            std::memcpy(was, now, 80);
            std::printf("%6u ", f);
            if (argc > 6) { const uint32_t at = uint32_t(std::strtoul(argv[6], nullptr, 16)); for (uint32_t i = 0; i < 48; ++i) std::printf(i % 4 == 3 ? "%02x " : "%02x", dozer_ewram(d)[at + i]); std::printf("| "); }
            for (uint32_t i = 0; i < 52; ++i) std::printf(i % 4 == 3 ? "%02x " : "%02x", dozer_ewram(d)[0x345C8 + i]);
            std::printf("\n");
        }
        return 0;
    }
    if (mode == "dump") {
        // bench dump <rom> <keys> <state|-> <frames> <out>: play on, then write VRAM, palettes, OAM, registers, EWRAM and IWRAM
        if (std::string(argv[4]) != "-") {
            const auto state = file(argv[4]);
            if (!dozer_load_state(d, state.data(), state.size())) return std::printf("bad state\n"), 1;
        }
        DozerStats s;
        for (uint32_t f = 0, n = uint32_t(std::atoi(argv[5])); f < n; ++f) dozer_run_frame(d, keys.at(f), &s), dozer_audio(d, audio, 8192);
        DozerVideo v;
        dozer_video(d, &v);
        std::ofstream o(argv[6], std::ios::binary);
        const DozerLine& l = v.lines[80];
        for (uint32_t p = 0; p < 48; ++p) o.write(reinterpret_cast<const char*>(v.vram) + v.vram_map[l.vram * 48u + p] * 2048u, 2048);
        o.write(reinterpret_cast<const char*>(v.pal) + l.pal * 1024u, 1024);
        o.write(reinterpret_cast<const char*>(v.oam) + l.oam * 1024u, 1024);
        o.write(reinterpret_cast<const char*>(l.regs), sizeof l.regs);
        o.seekp(0x18800 + 256);
        o.write(reinterpret_cast<const char*>(dozer_ewram(d)), 0x40000).write(reinterpret_cast<const char*>(dozer_iwram(d)), 0x8000);
        return 0;
    }
    if (mode == "langtrace") {
        // bench langtrace <rom> <keys> <language|-1>: when the game writes its two language variables
        const int want = std::atoi(argv[4]);
        uint32_t last = ~0u;
        for (uint32_t f = 1; f <= 1400; ++f) {
            if (want >= 0) dozer_iwram(d)[0x1591] = uint8_t(want);
            DozerStats s;
            dozer_run_frame(d, f > 60 && f % 16 < 4 ? 1 : 0, &s), dozer_audio(d, audio, 8192);
            const uint32_t now = dozer_ewram(d)[0x34C54] | dozer_iwram(d)[0x1591] << 8;
            if (now != last) std::printf("frame %u: current %u kept %u\n", f, now & 255, now >> 8), last = now;
            if (f % 100 == 0) {
                DozerVideo v;
                dozer_video(d, &v);
                static GlPpu gl(1, true, ppu::WideSide);
                Scene scene;
                gl.draw(v, &scene, 0);
                writePng(at(argv[5], "win", f), 1280, 720, gl.present(1280, 720, false, false, 0).data());
            }
        }
        return 0;
    }
    if (mode == "boot") {
        // bench boot <rom> <keys> <dir> <save|-> <language|-1> <mash 0/1>: what the game does by itself after power on
        GlPpu gl(1, true, ppu::WideSide);
        Dozer* g = dozer_create(rom.data(), rom.size(), dozer_blocks, dozer_blocks_count);
        std::vector<uint8_t> kept(dozer_save_len(g));
        if (std::string(argv[5]) != "-") {
            std::FILE* f = std::fopen(argv[5], "rb");
            if (!f || std::fread(kept.data(), 1, kept.size(), f) != kept.size()) return std::puts("cannot read the save"), 1;
            std::fclose(f);
            dozer_load_save(g, kept.data(), kept.size());
        }
        const int want = std::atoi(argv[6]), mash = std::atoi(argv[7]);
        const uint64_t writes = dozer_save_writes(g);
        uint32_t before = ~0u;
        for (uint32_t n = 1; n <= 1200; ++n) {
            if (want >= 0 && (argc > 8 ? n == uint32_t(std::atoi(argv[8])) : true)) {language::set(g, uint32_t(want)); if (argc <= 8) dozer_ewram(g)[0x34C57] = 0x80;}
            DozerStats s;
            dozer_run_frame(g, mash && n > 60 && n % 16 < 4 ? 1 : 0, &s), dozer_audio(g, audio, 8192);
            uint32_t now;
            std::memcpy(&now, dozer_ewram(g) + 0x34C54, 4);
            const uint32_t both = now ^ uint32_t(dozer_iwram(g)[0x1591]) << 16;
            if (both != before) std::printf("frame %u: language word %08x, kept %02x\n", n, now, dozer_iwram(g)[0x1591]);
            before = both;
            if (n > 400 && n % 50 == 0) {
                DozerVideo v;
                dozer_video(g, &v);
                Scene scene;
                gl.draw(v, &scene, 0);
                writePng(at(argv[4], "b", n), 1280, 720, gl.present(1280, 720, false, false, 0).data());
            }
        }
        std::printf("%llu writes to the save, %s\n", (unsigned long long)(dozer_save_writes(g) - writes), std::memcmp(kept.data(), dozer_save_ptr(g), kept.size()) ? "CHANGED" : "same");
        return 0;
    }
    if (mode == "language") {
        // bench language <rom> <keys> <dir>: past the language screen in every language, then changing it while playing
        uint32_t failures = 0;
        GlPpu gl(1, true, ppu::WideSide);
        const std::string dir = argv[4];
        const auto picture = [&](Dozer* g, uint32_t n) {
            DozerVideo v;
            dozer_video(g, &v);
            Scene scene;
            gl.draw(v, &scene, 0);
            writePng(at(dir, "win", n), 1280, 720, gl.present(1280, 720, false, false, 0).data());
        };
        for (uint32_t l = 0; l < language::Count; ++l) {
            Dozer* g = dozer_create(rom.data(), rom.size(), dozer_blocks, dozer_blocks_count);
            // Also with a game already saved on the cartridge: bench language <rom> <keys> <dir> <save>
            if (argc > 5) {
                std::vector<uint8_t> kept(dozer_save_len(g));
                std::FILE* f = std::fopen(argv[5], "rb");
                if (!f || std::fread(kept.data(), 1, kept.size(), f) != kept.size()) return std::puts("cannot read the save"), 1;
                std::fclose(f);
                dozer_load_save(g, kept.data(), kept.size());
            }
            const uint32_t took = language::boot(g, l);
            DozerStats s;
            const bool saved = argc > 5;
            const uint64_t writes = dozer_save_writes(g);
            // On to the list of saved games; with one, into it.
            if (saved) for (uint32_t f = 0; f < 440; ++f) dozer_run_frame(g, f % 16 < 4 ? 1 : 0, &s), dozer_audio(g, audio, 8192);
            else
            for (uint32_t f = 0; f < 345; ++f) dozer_run_frame(g, f % 16 < 4 ? 1 : 0, &s), dozer_audio(g, audio, 8192);
            const bool ok = (saved ? took == 60 && dozer_save_writes(g) == writes : took > 60 && took < 400) && dozer_ewram(g)[0x34C54] == l && dozer_iwram(g)[0x1591] == l;
            std::printf("language %u: %u frames skipped, %s\n", l, took, ok ? "kept by the game" : "LOST");
            failures += !ok;
            picture(g, l + 1);
            dozer_destroy(g);
        }
        // The recorded session, in another language every 300 pictures.
        for (uint32_t f = 0; f < 6000; ++f) {
            if (f > 2000 && f % 300 == 0) language::set(d, f / 300 % language::Count);
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s), dozer_audio(d, audio, 8192);
            if (f >= 3000 && f % 150 == 149) picture(d, f);
        }
        uint32_t missing[512];
        const size_t lost = dozer_missing(d, missing, 512);
        std::printf("%zu entries without recompiled code\n", lost);
        return failures || lost;
    }
    if (mode == "shot") {
        const uint32_t scale = uint32_t(std::atoi(argv[4]));
        GlPpu gl(scale, true);
        std::vector<uint32_t> want;
        for (int i = 6; i < argc; ++i) want.push_back(uint32_t(std::atoi(argv[i])));
        std::sort(want.begin(), want.end());
        for (uint32_t f = 0, k = 0; k < want.size(); ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s);
            dozer_audio(d, audio, 8192);
            if (f != want[k]) continue;
            ++k;
            DozerVideo v;
            dozer_video(d, &v);
            gl.draw(v);
            writePng(at(argv[5], "hd", f), 1280, 720, gl.present(1280, 720, false, false, 0).data());
            std::printf("frame %u: affine %d\n", f, ppu::hasAffine(v));
        }
        return 0;
    }
    if (mode == "scale") {
        const uint32_t frames = uint32_t(std::atoi(argv[4])), every = argc > 5 ? uint32_t(std::atoi(argv[5])) : 30;
        dozer_soft_enable(d, 0);
        GlPpu one(1, true), four(4, true);
        uint32_t plain = 0, bad = 0, rotated = 0, worst = 0;
        for (uint32_t f = 0; f < frames; ++f) {
            DozerStats s;
            dozer_run_frame(d, keys.at(f), &s);
            dozer_audio(d, audio, 8192);
            if (f % every) continue;
            DozerVideo v;
            dozer_video(d, &v);
            if (ppu::hasAffine(v)) {
                ++rotated;
                continue;
            }
            ++plain;
            one.use();
            one.draw(v);
            const auto a = one.present(1280, 720, false, false, 0);
            four.use();
            four.draw(v);
            const auto& b = four.present(1280, 720, false, false, 0);
            uint32_t most = 0;
            for (size_t i = 0; i < a.size(); ++i)
                for (int c = 0; c < 24; c += 8) most = std::max(most, uint32_t(std::abs(int(a[i] >> c & 255) - int(b[i] >> c & 255))));
            worst = std::max(worst, most);
            bad += most > 2;
        }
        std::printf("scale %s: %u plain frames, %u differ by more than rounding (worst %u/255), %u with rotation\n", bad ? "FAILED" : "ok", plain, bad, worst, rotated);
        return bad != 0;
    }
    if (mode == "gpu" || mode == "fuzz") {
        const bool fuzz = mode == "fuzz";
        const uint32_t frames = uint32_t(std::atoi(argv[4])), every = argc > 5 ? uint32_t(std::atoi(argv[5])) : 1;
        const std::string dir = argc > 6 ? argv[6] : "";
        GlPpu gl(1, false);
        std::printf("renderer: %s\n", gl.renderer.c_str());
        uint32_t compared = 0, bad = 0, dumped = 0, maxPages = 0, maxSprites = 0, maxPal = 0, maxOam = 0, mosaic = 0, clipped = 0, shown = 0;
        std::map<uint32_t, uint32_t> modes, features;
        std::vector<uint32_t> want(240 * 160);
        for (uint32_t f = 0; f < frames; ++f) {
            if (fuzz) {
                dozer_fuzz_frame(d, uint64_t(f) + 1 + 1000003ull * every);
            } else {
                DozerStats s;
                dozer_soft_enable(d, f % every == 0);
                dozer_run_frame(d, keys.at(f), &s);
                dozer_audio(d, audio, 8192);
                if (f % every) continue;
            }
            DozerVideo v;
            dozer_video(d, &v);
            const auto& got = gl.draw(v);
            const uint16_t* soft = dozer_soft_frame(d);
            for (size_t i = 0; i < want.size(); ++i) want[i] = expand(soft[i]);
            ++compared;
            maxPages = std::max(maxPages, v.vram_pages);
            maxPal = std::max(maxPal, v.pal_versions);
            maxOam = std::max(maxOam, v.oam_versions);
            maxSprites = std::max(maxSprites, gl.last().sprites + gl.last().windowSprites);
            clipped += gl.last().clipped;
            shown += gl.last().windowSprites != 0;
            const DozerLine& l = v.lines[80];
            ++modes[l.regs[0] & 7];
            ++features[(l.regs[0] >> 13 & 7) << 4 | (l.regs[0x50 / 2] >> 6 & 3)];
            for (uint32_t y = 0; y < 160; ++y)
                for (uint32_t bg = 0; bg < 4; ++bg) mosaic += v.lines[y].regs[0x4C / 2] != 0 && (v.lines[y].regs[4 + bg] & 0x40) && (v.lines[y].regs[0] >> (8 + bg) & 1);
            uint32_t wrong = 0, first = 0;
            for (uint32_t i = 0; i < want.size(); ++i)
                if (want[i] != got[i] && !wrong++) first = i;
            if (wrong) {
                ++bad;
                if (dumped < 12) {
                    std::printf("frame %u: %u wrong pixels, first (%u,%u) got %08x want %08x\n", f, wrong, first % 240, first / 240, got[first], want[first]);
                    if (!dir.empty()) {
                        writePng(at(dir, "gpu", f), 240, 160, got.data());
                        writePng(at(dir, "soft", f), 240, 160, want.data());
                    }
                    ++dumped;
                }
            }
        }
        std::printf("gpu %s: %u frames compared, %u differ | max: %u vram pages, %u palettes, %u oam versions, %u sprites | mosaic lines %u, window-sprite frames %u, clipped %u\n",
                    bad ? "FAILED" : "ok", compared, bad, maxPages, maxPal, maxOam, maxSprites, mosaic, shown, clipped);
        for (auto& [m, n] : modes) std::printf("  mode %u: %u frames\n", m, n);
        for (auto& [m, n] : features) std::printf("  windows %u effect %u: %u frames\n", m >> 4, m & 15, n);
        return bad != 0;
    }
    return 2;
}
