// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic for Bundesliga Manager Professional (no user interface): the club and player-name database MANA.DAT and the save games *.MAN.
// Formats: see the specification in the "bundesliga-manager-rs" port (docs/re/mana.md, savegame.md); texts are CP437 style (umlauts 0x84 0x94 0x81 0xE1 0x8E 0x99 0x9A).
#include <filesystem>
#include <string>
#include <vector>

#include "formats/bmp_man.hpp"

namespace eddi {

// League structure of BMP: clubs 0..17 Bundesliga, 18..37 2. Bundesliga, 38..63 amateurs (Oberliga), 64..199 foreign clubs (European cups)
const std::vector<std::string>& bmp_league_names();   // 4 names
int bmp_league_of(size_t club);                        // 0..3

class BmpManaDoc {
public:
    static constexpr size_t kClubs = 200, kGerman = 64, kSlots = 20;
    explicit BmpManaDoc(const std::filesystem::path& game_folder) : file_(game_folder / "MANA.DAT") {}
    bool load();
    bool save();   // safe_write with one-time .bak
    void revert() { load(); }
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

    std::string club_name(size_t i) const;                        // UTF-8
    bool set_club_name(size_t i, const std::string& utf8);        // 1..22 characters
    int crest(size_t i) const;                                    // picture number PIC\<n>.VGA (80..143), German clubs only
    bool set_crest(size_t i, int v);
    int strength(size_t i, size_t k) const;                       // k = 0..2 (defence, midfield, attack)
    bool set_strength(size_t i, size_t k, int v);
    int points(size_t i, size_t k) const;                         // previous season, German clubs: k = 0 plus, 1 minus
    int goals(size_t i, size_t k) const;                          // k = 0 scored, 1 conceded
    int rank(size_t i) const;
    bool set_points(size_t i, size_t k, int v);
    bool set_goals(size_t i, size_t k, int v);
    bool set_rank(size_t i, int v);
    std::string player_name(size_t club, size_t slot) const;     // German clubs only
    bool set_player_name(size_t club, size_t slot, const std::string& utf8);   // 1..25 characters

private:
    std::filesystem::path file_;
    em::Bytes d_, original_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
    void touch() { dirty_ = true; revision_++; }
    bool fail(const std::string& why) { status_ = why; return false; }
    static size_t record(size_t club);
    bool set_text(size_t at, size_t max_len, const std::string& utf8);
};

class BmpSaveDoc {
public:
    static constexpr size_t kManagers = 4, kClubs = 200, kPlayers = 151;
    explicit BmpSaveDoc(const std::filesystem::path& file) : file_(file) {}
    bool load();
    bool save();
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }
    const std::filesystem::path& file() const { return file_; }
    bool checksums_ok() const { return s_.checksum1_ok && s_.checksum2_ok; }

    std::string manager_name(size_t m) const;
    bool set_manager_name(size_t m, const std::string& utf8);       // 1..28 characters
    int manager_club(size_t m) const;                                // club index, 100 = none
    std::string club_name(size_t i) const;                           // club table of the save (19 characters)
    bool set_club_name(size_t i, const std::string& utf8);
    std::string player_name(size_t i) const;                         // player table of the save (record 0 is empty)
    bool set_player_name(size_t i, const std::string& utf8);         // 1..25 characters
    int difficulty_level() const;                                    // 5 - user level (block 42)
    uint32_t save_id() const;

private:
    std::filesystem::path file_;
    bmp::ManSave s_;
    em::Bytes original_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
    void touch() { dirty_ = true; revision_++; }
    bool fail(const std::string& why) { status_ = why; return false; }
    bool set_text(size_t file_offset, size_t max_len, const std::string& utf8);
    std::string text(size_t file_offset, size_t max_len) const;
};

} // namespace eddi
