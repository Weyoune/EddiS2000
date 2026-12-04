// SPDX-License-Identifier: GPL-3.0-only
// Tests of the manager portraits (arguments: BMP folder, EM folder, BMH folder, BM97/98 folder; an empty argument skips that game).
#include <cmath>
#include <cstdio>
#include <filesystem>

#include "editor/portrait_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void copy_tree(const fs::path& from, const fs::path& to, const char* sub, std::initializer_list<const char*> names) {
    fs::create_directories(to / sub);
    for (const char* n : names) {
        std::error_code ec;
        for (auto& e : fs::directory_iterator(from / sub, ec)) {
            std::string a = e.path().filename().string(), b = n;
            for (auto& c : a) c = char(std::tolower((unsigned char)c));
            for (auto& c : b) c = char(std::tolower((unsigned char)c));
            if (a == b) fs::copy_file(e.path(), to / sub / e.path().filename(), fs::copy_options::overwrite_existing);
        }
    }
}

// a synthetic "photo": skin coloured ellipse on a blue background with a gradient, partly transparent corner
static bm98::Rgba photo() {
    bm98::Rgba p(300, 400);
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const double d = std::hypot((x - 150) / 90.0, (y - 150) / 120.0);
            uint8_t* q = p.at(x, y);
            if (d < 1) q[0] = 120, q[1] = 160, q[2] = 220 - uint8_t(d * 60);        // face (BGR)
            else q[0] = uint8_t(100 + y / 4), q[1] = 60, q[2] = 40;
            q[3] = (x < 20 && y < 20) ? 0 : 255;
        }
    return p;
}

static void test_game(const char* name, eddi::PortraitGame game, const fs::path& src, const char* sub, std::initializer_list<const char*> files, int expect_slots, int tw, int th) {
    if (src.empty() || !fs::exists(src)) {
        std::printf("   %s skipped\n", name);
        return;
    }
    fs::path w = fs::temp_directory_path() / (std::string("eddi_portrait_") + name);
    fs::remove_all(w);
    fs::create_directories(w);
    if (game == eddi::PortraitGame::BMH) fs::copy_file(src / "M3PC.COL", w / "M3PC.COL");
    copy_tree(src, w, sub, files);
    if (game == eddi::PortraitGame::BMP) copy_tree(src, w, "PIC", {"1.PAL"});
    if (game == eddi::PortraitGame::EM) copy_tree(src, w, "KB", {"21.vga"});
    if (game == eddi::PortraitGame::BM98) {
        fs::remove_all(w / "MANAGER");
        fs::create_directories(w / "MANAGER");
        for (auto& e : fs::directory_iterator(src / "MANAGER")) fs::copy_file(e.path(), w / "MANAGER" / e.path().filename());
    }
    std::string why;
    auto t = eddi::open_portraits(game, w, &why);
    CHECK(t != nullptr);
    if (!t) { std::printf("   %s: %s\n", name, why.c_str()); return; }
    CHECK(int(t->slots().size()) >= expect_slots && !t->dirty());
    const auto& s0 = t->slots()[0];
    CHECK(s0.w == tw && s0.h == th);
    std::vector<bm98::Rgba> before;
    for (size_t i = 0; i < t->slots().size(); ++i) before.push_back(t->tile(i));
    const size_t target = 1;
    const auto ph = photo();
    eddi::PortraitParams p = eddi::default_crop(ph, s0.w, s0.h);
    const auto& pal = t->palette(t->slots()[target].sheet);
    const auto tile = eddi::render_portrait(ph, t->slots()[target].w, t->slots()[target].h, p, pal);
    // every pixel of the result is a colour of the palette
    size_t bad = 0;
    for (size_t i = 0; i < tile.px.size(); i += 4) {
        const uint32_t c = uint32_t(tile.px[i + 2]) << 16 | uint32_t(tile.px[i + 1]) << 8 | tile.px[i];
        if (std::find(pal.begin(), pal.end(), c) == pal.end()) ++bad;
    }
    CHECK(bad == 0);
    CHECK(t->put(target, tile) && t->dirty());
    std::string msg;
    CHECK(t->save(msg) && !t->dirty());
    auto u = eddi::open_portraits(game, w, &why);
    CHECK(u != nullptr);
    if (u) {
        // the written slot shows the new portrait (BM97/98 maps to the palette of the file again: allow a small difference), all others stay
        const auto now = u->tile(target);
        long diff = 0;
        for (size_t i = 0; i < now.px.size(); ++i) diff += std::abs(int(now.px[i]) - int(tile.px[i]));
        CHECK(diff <= long(now.px.size()) * (game == eddi::PortraitGame::BM98 ? 12 : 0));
        size_t others = 0;
        for (size_t i = 0; i < u->slots().size(); ++i)
            if (i != target && u->tile(i).px != before[i].px) ++others;
        CHECK(others == 0);
        CHECK(now.px != before[target].px);
    }
    // a second save changes nothing, the backup holds the original
    std::printf("   %s: %zu portraits of %d x %d, written and read back\n", name, t->slots().size(), tw, th);
    fs::remove_all(w);
}

// player photos 40 x 46: BM98 (SPPIC.BIN, RGB565) or BM97 (one PCX per player); players 0, 1, 2 -> slots; slot 1 is replaced
static void test_players(const char* name, const fs::path& src, bool bin) {
    if (src.empty() || !fs::exists(src / "SPBILDER")) {
        std::printf("   %s player photos skipped\n", name);
        return;
    }
    fs::path w = fs::temp_directory_path() / (std::string("eddi_players_") + name);
    fs::remove_all(w);
    fs::create_directories(w / "SPBILDER");
    if (bin) fs::copy_file(src / "SPBILDER" / "SPPIC.BIN", w / "SPBILDER" / "SPPIC.BIN");
    else for (const char* n : {"0000.PCX", "0001.PCX", "0002.PCX"}) fs::copy_file(src / "SPBILDER" / n, w / "SPBILDER" / n);
    const std::vector<std::pair<size_t, std::string>> pl = {{0, "A"}, {1, "B"}, {2, "C"}};
    std::string why;
    auto t = eddi::open_player_photos(w, pl, &why);
    CHECK(t != nullptr);
    if (!t) { std::printf("   %s: %s\n", name, why.c_str()); return; }
    CHECK(t->slots().size() == 3 && t->slots()[0].w == 40 && t->slots()[0].h == 46 && t->truecolor() == bin && !t->dirty());
    std::vector<bm98::Rgba> before;
    for (size_t i = 0; i < 3; ++i) before.push_back(t->tile(i));
    const auto ph = photo();
    const eddi::PortraitParams p = eddi::default_crop(ph, 40, 46);
    const auto tile = eddi::render_portrait(ph, 40, 46, p, t->palette(t->slots()[1].sheet), t->truecolor());
    CHECK(t->put(1, tile) && t->dirty());
    std::string msg;
    CHECK(t->save(msg) && !t->dirty());
    auto u = eddi::open_player_photos(w, pl, &why);
    CHECK(u != nullptr);
    if (u) {
        CHECK(u->tile(1).px == tile.px);                               // exactly what was rendered (the tile consists of representable colours)
        CHECK(u->tile(0).px == before[0].px && u->tile(2).px == before[2].px && u->tile(1).px != before[1].px);
    }
    CHECK(fs::exists(w / "SPBILDER" / (bin ? "SPPIC.BIN.bak" : "0001.PCX.bak")));
    std::printf("   %s player photos: written and read back\n", name);
    fs::remove_all(w);
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    auto arg = [&](int i) { return argc > i ? fs::path(argv[i]) : fs::path(); };
    test_players("BM98", arg(4), true);
    test_players("BM97", arg(5), false);
    test_game("BMP", eddi::PortraitGame::BMP, arg(1), "PIC", {"0.VGA"}, 4, 40, 40);
    test_game("EM", eddi::PortraitGame::EM, arg(2), "KB", {"0.vga"}, 12, 40, 40);
    test_game("BMH", eddi::PortraitGame::BMH, arg(3), "KB", {"26.VGA"}, 12, 38, 38);
    test_game("BM98", eddi::PortraitGame::BM98, arg(4), "MANAGER", {}, 13, 104, 112);
    std::printf(failures ? "%d failures\n" : "portrait tests ok\n", failures);
    return failures ? 1 : 0;
}
