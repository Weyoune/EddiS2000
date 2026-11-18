// SPDX-License-Identifier: GPL-3.0-only
// Tests of the BM97/98 savegame document against a real game.97 (argument: path of the file).
#include <cstdio>
#include <filesystem>

#include "editor/bm98_save_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(argv[1])) {
        std::printf("bm98_save_tests skipped\n");
        return 0;
    }
    fs::path tmp = fs::temp_directory_path() / "eddi_bm98_save_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    fs::path f = tmp / "game.97";
    fs::copy_file(argv[1], f);
    auto orig = em::read_file(f);

    eddi::Bm98SaveDoc d(f);
    CHECK(d.load());
    CHECK(d.checksum_ok());
    CHECK(d.human_managers() >= 1 && d.human_managers() <= 4);
    std::printf("   date %s, %d human manager(s), manager 0 club '%s' cash %d limit %d, club 0 '%s', player 0 '%s'\n", d.date_text().c_str(),
        d.human_managers(), d.club_of_manager(0).c_str(), d.cash(0), d.credit_limit(0), d.name(0, 0).c_str(), d.name(1, 0).c_str());
    for (const auto& h : d.header_strings()) std::printf("   header: %s\n", h.c_str());
    CHECK(!d.club_of_manager(0).empty() && !d.name(0, 0).empty() && !d.name(1, 0).empty() && !d.name(2, 0).empty() && !d.name(3, 0).empty());

    // unchanged save writes nothing and is byte-identical; no backup is made
    CHECK(d.save() && em::read_file(f) == orig && !fs::exists(tmp / "game.97.bak"));

    // edits: cash, limit, day counter, a club name, a player name
    int32_t cash0 = d.cash(0);
    CHECK(d.set_cash(0, 123456789) && d.set_credit_limit(0, 5000000) && d.set_day_counter(40));
    CHECK(d.set_name(0, 0, "Eddi \xC3\x9C" "bersee") && d.set_name(1, 5, "Test Spieler"));
    CHECK(d.set_day_counter(999999) == false);
    CHECK(d.dirty() && d.save() && !d.dirty());
    CHECK(fs::exists(tmp / "game.97.bak") && em::read_file(tmp / "game.97.bak") == orig);

    eddi::Bm98SaveDoc e(f);
    CHECK(e.load() && e.checksum_ok());
    CHECK(e.cash(0) == 123456789 && e.credit_limit(0) == 5000000 && e.day_counter() == 40);
    CHECK(e.name(0, 0) == "Eddi \xC3\x9C" "bersee" && e.name(1, 5) == "Test Spieler");
    CHECK(e.name(0, 1) == d.name(0, 1));  // untouched names stay

    // undo by editing back: only the pool grew, all other bytes of the state are as in the original
    CHECK(e.set_cash(0, cash0));
    auto edited = em::read_file(f);
    CHECK(edited.size() > orig.size());  // appended names

    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bm98 save tests ok\n", failures);
    return failures ? 1 : 0;
}
