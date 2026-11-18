// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BMH savegame editor (.FBM): managers (name, balance), clubs (names, read
// only) and players (the same fields as the database editor). Players, club names and squads live
// in the savegame exactly like in M3D.MAN, so the player helpers are shared (player_fields.hpp).
// No user interface; the front end redraws when revision() changes.
//
// Not changed: the plain header in front of the magic (it only feeds the load list of the game
// with date and names; the game reads everything else from the encrypted stream).
#include <filesystem>
#include <string>
#include <vector>

#include "editor/player_fields.hpp"
#include "formats/fbm.hpp"

namespace eddi {

class BmhSaveDoc {
public:
    static constexpr int kNoClub = -1;
    explicit BmhSaveDoc(std::filesystem::path file) : file_(std::move(file)) {}

    bool load();
    bool save();  // safe_write (first time with .bak); checksum is recomputed
    void revert();
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }
    const std::filesystem::path& file() const { return file_; }
    bool checksum_was_ok() const { return file_.empty() ? true : save_.checksum_ok; }

    // Managers (slots 0..manager_count()-1; the game has up to 5)
    int manager_count() const;
    std::string manager_name(int slot) const;
    int manager_club(int slot) const;  // club/team index, kNoClub for "no club" (0x165)
    int balance(int slot) const;       // in EU
    bool set_manager_name(int slot, const std::string& utf8);
    bool set_balance(int slot, int value);

    // More money of a manager (record +0x318 fixed deposit, +0x324 stock portfolio; both i32, EU)
    int fixed_deposit(int slot) const;
    int stocks(int slot) const;
    bool set_fixed_deposit(int slot, int value);
    bool set_stocks(int slot, int value);

    // League table figures per club (block bb1ec, 168 records of 0x4a bytes: +0x1e points, +0x20 goals for,
    // +0x22 goals against, +0x24 wins, +0x26 draws, +0x28 defeats; u16 each). Only present in saves that
    // carry the record block.
    struct ClubRecord {
        int points = 0, goals_for = 0, goals_against = 0, wins = 0, draws = 0, defeats = 0;
        int games() const { return wins + draws + defeats; }
    };
    bool has_records() const;
    size_t record_count() const { return 168; }
    ClubRecord record(size_t team) const;
    bool set_record(size_t team, const ClubRecord& r);
    // Leagues are consecutive id ranges: 5 x 18 clubs, then 4 x 12; ids 138.. are cup-only clubs (-1)
    static int league_of(size_t team);

    // For the desktop preview: crest selector of a club (block ba378) and a byte of the manager record
    int club_badge(int club) const;                     // crest number 0..511 of a club (low 9 bits of the selector)
    bool set_club_badge(int club, int cell);
    std::vector<int> badge_cells() const;
    int manager_byte(int slot, size_t offset) const;

    // Desktop layouts: five slots of 864 bytes (block accd8), see bmh_desktop_doc.hpp
    std::vector<uint8_t> desktop_slot(int slot) const;
    bool set_desktop_slot(int slot, const std::vector<uint8_t>& bytes);

    // Raw access to every block of the savegame (for experts): offsets are inside the block
    struct BlockInfo {
        uint32_t address;
        size_t size;
        bool heap;
        std::string label;
    };
    std::vector<BlockInfo> block_list() const;
    std::vector<uint8_t> block_bytes(size_t index) const;
    bool write_raw(size_t index, size_t offset, int width, uint32_t value);  // width 1, 2 or 4, little endian

    // Clubs (team ids as in this savegame: leagues are shuffled at career start)
    size_t club_count() const;
    std::string club_name(size_t id) const;

    // Players
    size_t player_count() const { return count_players_; }
    PlayerValues player(size_t id) const;
    bool set_player(size_t id, const PlayerValues& v);
    int club_of(size_t id) const { return owners_.at(id); }
    std::vector<size_t> players_of(int club) const;
    // Exchange two players between two league clubs (squad rows keep their flag bits). Clubs of human
    // managers are refused: their line-ups and tactics refer to the players.
    bool swap_players(size_t a, size_t b);
    bool club_is_human(int club) const;
    // Front-end entry: a swap partner is required in a savegame (a plain move would change squad sizes)
    bool exchange(size_t id, long swap) {
        if (swap < 0) return fail("Im Savegame nur Tausch zweier Spieler: Nummer des Tauschpartners eintragen");
        return swap_players(id, size_t(swap));
    }
    size_t name_count(NameKind k) const { return split_names(save_.pools[k == NameKind::Referee ? 2 : 3]).size(); }
    std::string name(NameKind k, size_t i) const;
    bool set_name(NameKind k, size_t i, const std::string& utf8);
    int strength(size_t id) const { return player_strength(player(id)); }

private:
    std::filesystem::path file_;
    bmh::SaveFile save_;
    bmh::Bytes original_;
    bmh::DbCounts counts_;
    size_t count_players_ = 0;
    std::vector<int> owners_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;

    size_t first_row(int club) const;
    size_t rows(int club) const;
    void refresh_owners();
    void touch() { dirty_ = true; revision_++; }
    bool fail(const std::string& why) { status_ = why; return false; }
    uint8_t* mgr(int slot) { return save_.data(0xb6c18) + size_t(slot) * 0xB0C; }
    const uint8_t* mgr(int slot) const { return save_.data(0xb6c18) + size_t(slot) * 0xB0C; }
};

} // namespace eddi
