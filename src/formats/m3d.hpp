// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// M3D.MAN, the master database of Bundesliga Manager Hattrick (BMH.exe), readable AND writable.
// Ported from OpenBMH (src/formats/m3d.*, docs/formats/M3D.md); the file is a plain sequence of
// tables, so decode + encode round-trips byte-identically.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace bmh {

using em::Bytes;
using em::FormatError;

// Table sizes of the original game (initial values of the globals in BMH.exe V2.24).
struct DbCounts {
    uint32_t clubs = 419;
    uint32_t players = 2574;
    uint32_t n42 = 168;   // clubs with a short name / auxiliary word (German league clubs)
    uint32_t n66 = 3096;  // squad slots (the squad list has (n66 - 4) * 2 + 0x6C bytes)
    uint32_t league_teams = 138;  // clubs 0..137 have 24 squad rows each in the squad list
    uint32_t cup_teams = 30;
};

// A player as stored in three parallel u32 tables:
//   w35c bits  0-6 form, 7-13 technique, 14-20 condition (each 0-99), rest unknown
//   w368 bits  0-13 seven skills (2 bits each: teamplay, speed, shooting, passing, tackling,
//        free kick, corner), 14-26 unknown, 27-31 nationality (low 5 bits, bit 5 is in the bonus byte)
//   w364 bits  0-1 position (0 GK, 1 DEF, 2 MID, 3 FWD), 2-20 unknown, 21-25 age - 16
// Unknown bits are kept untouched when a player is edited.
struct Player {
    std::string name;  // ISO 646-DE as stored (umlauts are [ \ ] { | } ~)
    uint32_t w35c = 0, w368 = 0, w364 = 0;

    int form() const { return int(w35c & 0x7F); }
    int technique() const { return int(w35c >> 7 & 0x7F); }
    int condition() const { return int(w35c >> 14 & 0x7F); }
    int skill(int s) const { return int(w368 >> (2 * s) & 3); }
    int nationality_low() const { return int(w368 >> 27); }
    int position() const { return int(w364 & 3); }
    int age() const { return int(w364 >> 21 & 0x1F) + 16; }
};

struct Database {
    DbCounts counts{};
    std::vector<std::string> club_names;
    std::vector<std::string> referees;
    std::vector<std::string> stadiums;
    std::vector<Player> players;
    Bytes squad_list;  // u16 entries: low 12 bits player id (4095 = empty), top bits flags
    // The raw tables around the names. Pools: 0 clubs, 1 players, 2 referees, 3 stadiums.
    Bytes pools[4];
    Bytes club_name_offsets, player_name_offsets;  // u16 offsets into pools 0 / 1
    Bytes player_bonus;           // per player: bits 0-6 bonus, bit 7 = nationality bit 5; n66 + 0x32 bytes
    Bytes metadata, club_aux_words, club_badge_selectors, foreign_club_strength, league_aux_bytes,
        referee_properties, club_kit_selectors, club_short_name_offsets;
};

Database decode_database(const Bytes& file, const DbCounts& counts = {});
Bytes encode_database(const Database& db);  // validates by decoding the result again

Database load_database(const std::filesystem::path& path, const DbCounts& counts = {});

}  // namespace bmh
