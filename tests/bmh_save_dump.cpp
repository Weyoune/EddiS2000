// SPDX-License-Identifier: GPL-3.0-only
// Prints managers and the league table figures of a BMH savegame: bmh_save_dump <file.FBM> [league 1..9]
#include <cstdio>
#include <cstdlib>

#include "editor/bmh_save_doc.hpp"

int main(int argc, char** argv) {
    if (argc < 2) return 1;
    eddi::BmhSaveDoc d(argv[1]);
    if (!d.load()) {
        std::printf("%s\n", d.status().c_str());
        return 1;
    }
    for (int m = 0; m < d.manager_count(); ++m)
        std::printf("manager %d: %s, club %d, balance %d, fixed %d, stocks %d\n", m, d.manager_name(m).c_str(), d.manager_club(m), d.balance(m),
                    d.fixed_deposit(m), d.stocks(m));
    int league = argc > 2 ? std::atoi(argv[2]) - 1 : 0;
    if (!d.has_records()) {
        std::printf("no club records\n");
        return 0;
    }
    for (size_t t = 0; t < d.record_count(); ++t) {
        if (eddi::BmhSaveDoc::league_of(t) != league) continue;
        auto r = d.record(t);
        std::printf("%3zu %-28s G%2d W%2d U%2d N%2d  %3d:%-3d  %3d P\n", t, d.club_name(t).c_str(), r.games(), r.wins, r.draws, r.defeats, r.goals_for,
                    r.goals_against, r.points);
    }
}
