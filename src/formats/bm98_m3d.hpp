// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// DATEN\M3D.MAN of Bundesliga Manager 97 / 98 ("BMTY" master database), readable and writable. Layout as verified in the
// OpenBM98 notes (docs/formats.md of the private analysis repository): the database of Bundesliga Manager Hattrick, extended.
//
//   "BMTY"  4 bytes
//   5 x u16 lengths of the name pools (clubs, players, referees, stadiums, auxiliary = probably cities)
//   flag table, 3146 bytes
//   the five name pools
//   offset tables (u16 byte offsets into the pools): clubs 419, players 2574, referees 50, stadiums 168, auxiliary 168
//   club words 838, four byte blocks 251 / 189 / 50 / 419, squad words 6292
//   three tables of 2574 u32 player words (file order B, C, A; A low 2 bits = position 0 GK, 1 DEF, 2 MID, 3 FWD)
//   club id words 838, player id words 5148, team words 672 / 336 / 336 / 168, player bytes 2574
// Every table is kept as raw bytes, so decode + encode round-trips byte-identically and unknown fields stay untouched.
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace bm98 {

using em::Bytes;

constexpr size_t kClubs = 419, kPlayers = 2574, kReferees = 50, kStadiums = 168, kAuxNames = 168;
constexpr size_t kPoolCount = 5;

struct Database {
    std::array<Bytes, kPoolCount> pools;  // 0 clubs, 1 players, 2 referees, 3 stadiums, 4 auxiliary
    Bytes flag_table;                     // 3146 bytes
    std::array<Bytes, kPoolCount> offsets;  // u16 offsets per pool
    Bytes club_words, block251, block189, block50, block419, squad_words;
    std::array<Bytes, 3> player_words;    // u32 per player, file order B, C, A
    Bytes club_ids, player_ids, team_a, team_b, team_c, team_d, player_bytes;

    static size_t count_of(size_t pool);
    std::string name(size_t pool, size_t index) const;  // raw bytes (CP437 style), empty if out of range
};

Database decode(const Bytes& file);
Bytes encode(const Database& db);  // re-reads its own result to check the layout
Database load(const std::filesystem::path& path);

} // namespace bm98
