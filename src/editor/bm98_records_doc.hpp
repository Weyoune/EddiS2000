// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Club records of a BM97/98 savegame as a list of numeric fields (no user interface). Per club slot (0..167) the game keeps a block of 78
// bytes (OpenBM98 club-records.md): seven streaks in three columns (all / home / away games), eight records (a pair of nibbles each:
// goals for : goals against), the six totals of the all-time table and, per record, the day of the game. The opponent of a record is kept as
// a name word and is not editable here.
#include <string>
#include <vector>

#include "editor/bm98_save_doc.hpp"

namespace eddi {

class Bm98RecordsDoc {
public:
    explicit Bm98RecordsDoc(Bm98SaveDoc& save) : save_(save) {}
    struct Field {
        std::string group;   // "Serien", "Rekorde", "Ewige Tabelle", "Datum der Rekorde"
        std::string label;
        enum Kind { Byte, HighNibble, LowNibble, Word } kind;
        size_t offset;
        int max;
    };
    static const std::vector<Field>& fields();
    bool available() const { return save_.has_club_records(); }
    size_t slots() const { return Bm98SaveDoc::kRecordSlots; }
    std::string club_name(size_t slot) const { return save_.name(0, slot); }
    int get(size_t slot, size_t field) const;
    bool set(size_t slot, size_t field, int value);   // false if out of range
    int points(size_t slot) const { return save_.club_record_word(slot, 30); }

private:
    Bm98SaveDoc& save_;
};

} // namespace eddi
