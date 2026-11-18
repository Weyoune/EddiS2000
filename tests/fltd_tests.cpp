// SPDX-License-Identifier: GPL-3.0-only
// League structure and the English Football Limited (argument: folder with FLTD.EXE and M3E.MAN).
#include <cstdio>
#include <filesystem>

#include "core/game_module.hpp"
#include "core/leagues.hpp"
#include "editor/bmh_db_doc.hpp"
#include "editor/bmh_text_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    // league ranges: contiguous, 138 clubs in total for both structures
    for (bool en : {false, true}) {
        size_t sum = 0;
        for (const auto& l : eddi::leagues(en)) {
            CHECK(l.first == sum);
            sum += l.count;
        }
        CHECK(sum == eddi::kLeagueClubs);
        CHECK(eddi::league_of(0, en) == 0 && eddi::league_of(137, en) == 8 && eddi::league_of(138, en) == -1);
    }
    CHECK(eddi::league_of(17, false) == 0 && eddi::league_of(18, false) == 1 && eddi::league_of(90, false) == 5);
    CHECK(eddi::league_of(19, true) == 0 && eddi::league_of(20, true) == 1 && eddi::league_of(80, true) == 4 && eddi::league_of(90, true) == 5);

    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "M3E.MAN")) {
        std::printf("fltd part skipped\n");
        return failures ? 1 : 0;
    }
    fs::path dir = argv[1];
    eddi::GameInfo g = eddi::detect_game(dir);
    CHECK(g.id == eddi::GameId::BundesligaManagerHattrick && g.english);
    for (const auto& p : g.pages) CHECK(p.id != "savegame" && p.id != "table" && p.id != "raw");
    eddi::BmhDbDoc d(dir);
    CHECK(d.load());
    CHECK(d.club_count() >= 138 && !d.club_name(0).empty());
    std::printf("   %s, club 0 '%s', club 20 '%s', club 137 '%s'\n", d.status().c_str(), d.club_name(0).c_str(), d.club_name(20).c_str(), d.club_name(137).c_str());
    eddi::BmhTextDoc t(dir);
    CHECK(t.load());
    std::printf("   %s\n", t.status().c_str());
    std::printf(failures ? "%d failures\n" : "fltd tests ok\n", failures);
    return failures ? 1 : 0;
}
