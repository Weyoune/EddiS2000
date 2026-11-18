// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BMH database editor for M3D.MAN: clubs (name, kit, short name) and
// players (name, position, nationality, age, form/technique/condition, seven skills, bonus,
// club). No user interface; the front end redraws when revision() changes.
// Format: src/formats/m3d.hpp. Unknown bits of every record are preserved.
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/m3d.hpp"

namespace eddi {

struct PlayerValues {
    std::string name;       // UTF-8; stored as ISO 646-DE
    int position = 0;       // 0 GK, 1 DEF, 2 MID, 3 FWD
    int nation = 0;         // 0..61 (0 = Germany)
    int age = 16;           // 16..47
    int form = 0, technique = 0, condition = 0;  // 0..99
    int bonus = 0;          // 0..127
    std::array<int, 7> skills{};  // teamplay, speed, shooting, passing, tackling, free kick, corner (0..3)
};

class BmhDbDoc {
public:
    static constexpr int kNoClub = -1;
    explicit BmhDbDoc(const std::filesystem::path& game_folder) : file_(game_folder / "M3D.MAN") {}

    bool load();    // false and status() set on failure
    bool save();    // M3D.MAN via safe_write (first time with .bak); verifies by decoding
    void revert();
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

    // Clubs: indices 0..clubs-1 as in the database (league clubs first)
    size_t club_count() const { return db_.club_names.size(); }
    std::string club_name(size_t i) const;
    int club_kit(size_t i) const { return db_.club_kit_selectors.at(i); }
    bool has_short_name(size_t i) const { return i < db_.counts.n42; }
    // Short name = `length` characters of the club name starting at `start` (0..15 / 1..16)
    std::pair<int, int> club_short_range(size_t i) const;
    std::string club_short_name(size_t i) const;
    bool set_club(size_t i, const std::string& name_utf8, int kit, int short_start, int short_length);

    // Players: ids 0..players-1
    size_t player_count() const { return db_.players.size(); }
    PlayerValues player(size_t id) const;
    bool set_player(size_t id, const PlayerValues& v);
    int club_of(size_t id) const { return owners_.at(id); }          // kNoClub if in no league squad
    std::vector<size_t> players_of(int club) const;
    // Move a player to another league club into a free squad row, or swap with `swap_with` (-1: none)
    bool move_player(size_t id, int to_club, int swap_with = -1);

    static constexpr int kMinSquad = 11;
    int strength(size_t id) const;  // "STÄ" 0..99 as shown by the game

    const bmh::Database& database() const { return db_; }
    std::vector<std::string> duplicate_player_names() const;

private:
    std::filesystem::path file_;
    bmh::Database db_;
    bmh::Bytes original_;
    std::vector<int> owners_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;

    // First squad row of a league club: 24 rows for the first 90 clubs, 16 for the rest.
    size_t first_row(int club) const;
    size_t rows(int club) const;
    void refresh_owners();
    void touch() { dirty_ = true; revision_++; }
    bool fail(const std::string& why) { status_ = why; return false; }
};

} // namespace eddi
