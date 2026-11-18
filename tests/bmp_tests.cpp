// SPDX-License-Identifier: GPL-3.0-only
// BMP: MANA.DAT and *.MAN against the real game folder (argument: folder with MANA.DAT and the .MAN saves).
#include <cstdio>
#include <filesystem>

#include "editor/bmp_docs.hpp"
#include "formats/bmp_pic.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "MANA.DAT")) {
        std::printf("bmp_tests skipped\n");
        return 0;
    }
    fs::path tmp = fs::temp_directory_path() / "eddi_bmp_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    fs::copy_file(fs::path(argv[1]) / "MANA.DAT", tmp / "MANA.DAT");
    for (auto& e : fs::directory_iterator(argv[1]))
        if (e.path().extension() == ".MAN") fs::copy_file(e.path(), tmp / e.path().filename());
    auto orig = em::read_file(tmp / "MANA.DAT");

    eddi::BmpManaDoc m(tmp);
    CHECK(m.load());
    CHECK(!m.club_name(0).empty() && !m.club_name(199).empty() && !m.player_name(0, 0).empty());
    std::printf("   club 0 '%s' crest %d strength %d/%d/%d, player 0 '%s', club 64 '%s', club 199 '%s'\n", m.club_name(0).c_str(), m.crest(0), m.strength(0, 0), m.strength(0, 1), m.strength(0, 2),
        m.player_name(0, 0).c_str(), m.club_name(64).c_str(), m.club_name(199).c_str());
    CHECK(m.save() && em::read_file(tmp / "MANA.DAT") == orig && !fs::exists(tmp / "MANA.DAT.bak"));
    CHECK(m.set_club_name(0, "Eddi Dortmund \xC3\x9C") && m.set_player_name(0, 3, "Test Spieler") && m.set_strength(0, 1, 77) && m.set_crest(0, 90));
    CHECK(!m.set_club_name(0, "0123456789012345678901234") && !m.set_crest(70, 1) && !m.set_player_name(70, 0, "x"));
    CHECK(m.dirty() && m.save() && !m.dirty() && fs::exists(tmp / "MANA.DAT.bak") && em::read_file(tmp / "MANA.DAT.bak") == orig);
    eddi::BmpManaDoc m2(tmp);
    CHECK(m2.load() && m2.club_name(0) == "Eddi Dortmund \xC3\x9C" && m2.player_name(0, 3) == "Test Spieler" && m2.strength(0, 1) == 77 && m2.crest(0) == 90);
    auto after = em::read_file(tmp / "MANA.DAT");
    size_t diff = 0;
    for (size_t i = 0; i < orig.size(); ++i) diff += orig[i] != after[i];
    CHECK(after.size() == orig.size() && diff > 0 && diff < 80);

    // pictures: every VGA and CP file decodes and the game's packer reproduces it byte for byte
    {
        const fs::path pic = fs::path(argv[1]) / "PIC";
        size_t files = 0, identical = 0, bad = 0;
        if (fs::is_directory(pic))
            for (auto& e : fs::directory_iterator(pic)) {
                std::string ext = e.path().extension().string();
                if (ext != ".VGA" && ext != ".CP") continue;
                ++files;
                try {
                    auto raw = em::read_file(e.path());
                    auto p = bmp::decode_picture(raw);
                    auto out = bmp::encode_picture(p);
                    // the packed bytes of files that were re-saved by other tools (a few sprites and the .CP screens) may split runs differently:
                    // the picture itself must always survive, and most files are reproduced byte for byte
                    CHECK(bmp::decode_picture(out).pixels == p.pixels);
                    if (out == raw) ++identical;
                } catch (const std::exception& ex) {
                    ++bad;
                    std::printf("   %s: %s\n", e.path().filename().string().c_str(), ex.what());
                }
            }
        std::printf("   pictures: %zu files, %zu re-encode byte-identically, %zu unreadable\n", files, identical, bad);
        CHECK(files == 0 || (bad == 0 && identical * 100 >= files * 90));  // about 95 % are reproduced byte for byte
        if (fs::exists(pic / "1.PAL")) {
            auto pal = bmp::decode_pal(em::read_file(pic / "1.PAL"));
            CHECK(pal.color[0][0] == 0 && pal.color[0][1] != 0);
        }
    }
    // saves
    size_t saves = 0;
    for (auto& e : fs::directory_iterator(tmp)) {
        if (e.path().extension() != ".MAN") continue;
        ++saves;
        auto raw = em::read_file(e.path());
        auto s = bmp::decode_man(raw);
        CHECK(s.checksum1_ok && s.checksum2_ok);
        CHECK(bmp::encode_man(s) == raw);  // byte-identical round trip
        eddi::BmpSaveDoc d(e.path());
        CHECK(d.load() && d.checksums_ok());
        std::printf("   %s: manager 0 '%s' club %d '%s', level %d, club 0 '%s', player 1 '%s'\n", e.path().filename().string().c_str(), d.manager_name(0).c_str(), d.manager_club(0),
            d.manager_club(0) < 200 ? d.club_name(size_t(d.manager_club(0))).c_str() : "-", d.difficulty_level(), d.club_name(0).c_str(), d.player_name(1).c_str());
        CHECK(d.set_manager_name(0, "Eddi") && d.set_club_name(5, "Test Club") && d.set_player_name(2, "Neuer Spieler") && d.save());
        CHECK(fs::exists(e.path().string() + ".bak"));
        eddi::BmpSaveDoc d2(e.path());
        CHECK(d2.load() && d2.checksums_ok() && d2.manager_name(0) == "Eddi" && d2.club_name(5) == "Test Club" && d2.player_name(2) == "Neuer Spieler");
        CHECK(em::read_file(e.path()).size() == raw.size());
        break;  // one save is enough for the edit part
    }
    CHECK(saves >= 1);
    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bmp tests ok\n", failures);
    return failures ? 1 : 0;
}
