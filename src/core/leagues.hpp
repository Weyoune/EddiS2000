// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// League structure of the Software 2000 football managers. The first 138 clubs of the database (and of every savegame) are
// the league clubs; a league is a contiguous range of club ids. German versions (BMH, BM97, BM98): five leagues of 18 and
// four international leagues of 12. The English Football Limited (FLTD): 20 20 20 20 10 and the same four of 12.
// (Source: OpenBMH LeagueSizes; BM97/BM98 are assumed to share the layout of BMH because their squad tables do.)
#include <string>
#include <vector>

namespace eddi {

struct LeagueInfo {
    std::string name;  // German caption
    size_t first = 0;  // first club id
    size_t count = 0;  // clubs in the league
};

const std::vector<LeagueInfo>& leagues(bool english);
constexpr size_t kLeagueClubs = 138;
// Index of the league of a club id, or -1 for clubs outside league play (cups, national teams ...).
int league_of(size_t club, bool english);
// "1. Bundesliga" etc. for a club id, "" if none.
std::string league_name_of(size_t club, bool english);

} // namespace eddi
