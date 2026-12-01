// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic for a savegame of Bundesliga Manager 97/98 (SAVE\SPIELn\game.97, container "KRON_FBM", version "V2.80").
// Container (same cipher as the BMH .FBM): plain list header, "KRON_FBM", ids, "V2.80", key, then the encrypted stream
// (state, u32 length + extra raw bytes, four name pools with u16 lengths) and a checksum byte. Layout of the state follows
// the OpenBM98 notes; everything that is not interpreted is kept byte for byte. No user interface.
#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

class Bm98SaveDoc {
public:
    explicit Bm98SaveDoc(const std::filesystem::path& file) : file_(file) {}
    bool load();
    bool save();   // safe_write with one-time .bak; the result is decoded again before it replaces the file
    void revert() { load(); }
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }
    const std::filesystem::path& file() const { return file_; }

    // Readable strings of the plain list header (date, manager, club ...), in file order.
    const std::vector<std::string>& header_strings() const { return header_; }
    bool checksum_ok() const { return checksum_ok_; }

    // Game state
    static constexpr size_t kManagers = 5;  // four human slots + one auxiliary context
    int human_managers() const;             // number of human managers (0..4)
    int current_manager() const;
    uint32_t day_counter() const;           // 0 = 04.07.1998
    bool set_day_counter(uint32_t d);
    std::string date_text() const;          // "dd.mm.yyyy" from the day counter (calendar of the game: plain Gregorian from 04.07.1998)

    int team_reference(size_t m) const;     // byte offset into the club name pool (identifies the club)
    int32_t cash(size_t m) const;
    bool set_cash(size_t m, int32_t v);
    int32_t credit_limit(size_t m) const;
    bool set_credit_limit(size_t m, int32_t v);
    std::string club_of_manager(size_t m) const;  // name of the club the team reference points to ("" if unknown)

    // Names of the save (pool 0 clubs 419, 1 players 2574, 2 referees 50, 3 stadiums 168), UTF-8
    static size_t name_count(size_t pool);
    std::string name(size_t pool, size_t i) const;
    bool set_name(size_t pool, size_t i, const std::string& utf8);

    // Club records (the optional last table of the state: 168 blocks of 78 bytes behind the marker at 181189, see OpenBM98 club-records.md)
    static constexpr size_t kRecordSlots = 168, kRecordSize = 78;
    bool has_club_records() const;
    uint8_t club_record_byte(size_t slot, size_t off) const;
    bool set_club_record_byte(size_t slot, size_t off, uint8_t v);
    uint16_t club_record_word(size_t slot, size_t off) const;
    bool set_club_record_word(size_t slot, size_t off, uint16_t v);

    // Raw access to the decoded state (for the hex view / tests)
    size_t state_size() const { return state_.size(); }
    uint8_t state_byte(size_t at) const { return at < state_.size() ? state_[at] : 0; }
    bool set_state_byte(size_t at, uint8_t v);

private:
    std::filesystem::path file_;
    em::Bytes original_, prefix_, state_, extra_, tail_;
    std::array<em::Bytes, 4> pools_;
    uint8_t key_ = 0;
    bool checksum_ok_ = false;
    std::vector<std::string> header_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
    void touch() { dirty_ = true; revision_++; }
    bool fail(const std::string& why) { status_ = why; return false; }
    em::Bytes build() const;
    uint32_t rd32(size_t at) const;
    void wr32(size_t at, uint32_t v);
};

} // namespace eddi
