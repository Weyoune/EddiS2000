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

#include "editor/player_fields.hpp"
#include "formats/m3d.hpp"

namespace eddi {

class BmhDbDoc {
public:
    static constexpr int kNoClub = -1;
    explicit BmhDbDoc(const std::filesystem::path& game_folder) : file_(find_file(game_folder)) {}
    // M3D.MAN (German) or M3E.MAN (English Football Limited, same format)
    static std::filesystem::path find_file(const std::filesystem::path& folder) {
        std::error_code ec;
        return std::filesystem::is_regular_file(folder / "M3D.MAN", ec) ? folder / "M3D.MAN" : (std::filesystem::is_regular_file(folder / "M3E.MAN", ec) ? folder / "M3E.MAN" : folder / "M3D.MAN");
    }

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
    // Crest of a club: number 0..511 (low 9 bits of the badge selector; the file is W<n>.VGA with n = number >> 3)
    int club_badge(size_t i) const { return em::le16(db_.club_badge_selectors, i * 2) & 511; }
    bool set_club_badge(size_t i, int cell);
    std::vector<int> badge_cells() const;  // the crest number of every club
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
    static int pool_of(NameKind k) { return k == NameKind::Referee ? 2 : 3; }
    int strength(size_t id) const;  // "STÄ" 0..99 as shown by the game

    // Referees (pool 2) and stadiums (pool 3): names only, read in order by the game
    size_t name_count(NameKind k) const { return split_names(db_.pools[pool_of(k)]).size(); }
    std::string name(NameKind k, size_t i) const;
    bool set_name(NameKind k, size_t i, const std::string& utf8);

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
