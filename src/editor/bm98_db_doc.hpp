// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BM97/BM98 database editor (DATEN\M3D.MAN, "BMTY"): the names of clubs, players, referees, stadiums and
// the auxiliary names (probably cities), and the position of the players. Everything else in the file is kept as it is
// (see formats/bm98_m3d.hpp). The squad assignment (which player belongs to which club) is read with the layout of Bundesliga
// Manager Hattrick (24 rows for the first 90 clubs, 16 for the others), which the file layout shares; it is shown for orientation.
// No user interface.
#include <filesystem>
#include <string>
#include <vector>

#include "formats/bm98_m3d.hpp"

namespace eddi {

class Bm98DbDoc {
public:
    explicit Bm98DbDoc(const std::filesystem::path& game_folder) : file_(game_folder / "DATEN" / "M3D.MAN") {}
    bool load();
    bool save();   // safe_write with one-time .bak
    void revert() { load(); }
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

    // Names: pool 0 clubs (419), 1 players (2574), 2 referees (50), 3 stadiums (168), 4 auxiliary (168)
    static size_t name_count(size_t pool) { return bm98::Database::count_of(pool); }
    std::string name(size_t pool, size_t i) const;                 // UTF-8
    bool set_name(size_t pool, size_t i, const std::string& utf8);

    // Crest of a club: the number n of WAPPEN\nnnT.ALL / Wnn.ALL (crest word & 0x1FF), or -1 for clubs that show a national flag (all except 0..89 and 138..167)
    int crest_number(size_t club) const;
    bool set_crest_number(size_t club, int n);   // assign another crest to the club (written with M3D.MAN on save)

    // Players
    int position(size_t player) const;                              // 0 GK, 1 DEF, 2 MID, 3 FWD
    bool set_position(size_t player, int position);
    int club_of(size_t player) const { return owners_.at(player); }  // -1 if in no league squad
    std::vector<size_t> players_of(int club) const;

    // Names are stored in the code page of the Windows game (CP437 style: ä = 0x84, ö = 0x94, ü = 0x81, ß = 0xE1, Ä = 0x8E, Ö = 0x99, Ü = 0x9A)
    static std::string to_utf8(const std::string& raw);
    static bool from_utf8(const std::string& utf8, std::string& raw);

private:
    std::filesystem::path file_;
    bm98::Database db_;
    bm98::Bytes original_;
    std::vector<int> owners_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
    void refresh_owners();
    void touch() { dirty_ = true; revision_++; }
    bool fail(const std::string& why) { status_ = why; return false; }
};

} // namespace eddi
