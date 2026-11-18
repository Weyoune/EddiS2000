// SPDX-License-Identifier: GPL-3.0-only
#include "core/leagues.hpp"

namespace eddi {
namespace {

std::vector<LeagueInfo> build(const std::vector<std::pair<const char*, size_t>>& v) {
    std::vector<LeagueInfo> out;
    size_t first = 0;
    for (auto& [n, c] : v) {
        out.push_back({n, first, c});
        first += c;
    }
    return out;
}

} // namespace

const std::vector<LeagueInfo>& leagues(bool english) {
    static const std::vector<LeagueInfo> de = build({{"1. Bundesliga", 18}, {"2. Bundesliga", 18}, {"Regionalliga A", 18}, {"Regionalliga B", 18}, {"Oberliga", 18},
                                                     {"Ausland 1", 12}, {"Ausland 2", 12}, {"Ausland 3", 12}, {"Ausland 4", 12}});
    static const std::vector<LeagueInfo> en = build({{"Liga 1", 20}, {"Liga 2", 20}, {"Liga 3", 20}, {"Liga 4", 20}, {"Liga 5", 10},
                                                     {"International 1", 12}, {"International 2", 12}, {"International 3", 12}, {"International 4", 12}});
    return english ? en : de;
}

int league_of(size_t club, bool english) {
    const auto& l = leagues(english);
    for (size_t i = 0; i < l.size(); ++i)
        if (club >= l[i].first && club < l[i].first + l[i].count) return int(i);
    return -1;
}

std::string league_name_of(size_t club, bool english) {
    int i = league_of(club, english);
    return i < 0 ? std::string() : leagues(english)[size_t(i)].name;
}

} // namespace eddi
