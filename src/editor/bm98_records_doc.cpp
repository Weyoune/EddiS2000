// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_records_doc.hpp"

namespace eddi {

const std::vector<Bm98RecordsDoc::Field>& Bm98RecordsDoc::fields() {
    static const std::vector<Field> f = [] {
        std::vector<Field> v;
        static const char* series[7] = {"Siege", "Niederlagen", "Unentschieden", "ohne Sieg", "ohne Niederlage", "ohne Gegentor", "ohne Torerfolg"};
        static const char* col[3] = {"gesamt", "Heim", "Auswärts"};
        for (size_t r = 0; r < 7; ++r)
            for (size_t c = 0; c < 3; ++c)
                v.push_back({"Serien", std::string("Serie ") + series[r] + " (" + col[c] + ")", Field::Byte, 3 * r + c, 255});
        // records: the first club of a pair is the home club (nibbles: goals for : goals against), the second the guest (nibbles swapped)
        v.push_back({"Rekorde", "Höchster Sieg als Heimverein: eigene Tore", Field::HighNibble, 21, 15});
        v.push_back({"Rekorde", "Höchster Sieg als Heimverein: gegnerische Tore", Field::LowNibble, 21, 15});
        v.push_back({"Rekorde", "Höchste Niederlage als Heimverein: eigene Tore", Field::HighNibble, 22, 15});
        v.push_back({"Rekorde", "Höchste Niederlage als Heimverein: gegnerische Tore", Field::LowNibble, 22, 15});
        v.push_back({"Rekorde", "Meiste erzielte Tore als Heimverein", Field::HighNibble, 23, 15});
        v.push_back({"Rekorde", "Meiste kassierte Tore als Heimverein", Field::LowNibble, 24, 15});
        v.push_back({"Rekorde", "Höchster Sieg als Gastverein: gegnerische Tore", Field::HighNibble, 25, 15});
        v.push_back({"Rekorde", "Höchster Sieg als Gastverein: eigene Tore", Field::LowNibble, 25, 15});
        v.push_back({"Rekorde", "Höchste Niederlage als Gastverein: gegnerische Tore", Field::HighNibble, 26, 15});
        v.push_back({"Rekorde", "Höchste Niederlage als Gastverein: eigene Tore", Field::LowNibble, 26, 15});
        v.push_back({"Rekorde", "Meiste erzielte Tore als Gastverein", Field::LowNibble, 27, 15});
        v.push_back({"Rekorde", "Meiste kassierte Tore als Gastverein", Field::HighNibble, 28, 15});
        static const char* tot[6] = {"Punkte", "Tore", "Gegentore", "Siege", "Unentschieden", "Niederlagen"};
        for (size_t i = 0; i < 6; ++i) v.push_back({"Ewige Tabelle", tot[i], Field::Word, 30 + 2 * i, 65535});
        static const char* rec[8] = {"Höchster Sieg (Heim)", "Höchste Niederlage (Heim)", "Meiste Tore (Heim)", "Meiste Gegentore (Heim)",
                                     "Höchster Sieg (Gast)", "Höchste Niederlage (Gast)", "Meiste Tore (Gast)", "Meiste Gegentore (Gast)"};
        for (size_t i = 0; i < 8; ++i) v.push_back({"Datum der Rekorde", std::string("Tag des Spiels: ") + rec[i], Field::Word, 58 + 2 * i, 65535});
        return v;
    }();
    return f;
}

int Bm98RecordsDoc::get(size_t slot, size_t field) const {
    if (field >= fields().size()) return 0;
    const Field& f = fields()[field];
    switch (f.kind) {
    case Field::Byte: return save_.club_record_byte(slot, f.offset);
    case Field::HighNibble: return save_.club_record_byte(slot, f.offset) >> 4;
    case Field::LowNibble: return save_.club_record_byte(slot, f.offset) & 15;
    default: return save_.club_record_word(slot, f.offset);
    }
}

bool Bm98RecordsDoc::set(size_t slot, size_t field, int value) {
    if (field >= fields().size() || !available() || slot >= slots()) return false;
    const Field& f = fields()[field];
    if (value < 0 || value > f.max) return false;
    const uint8_t b = save_.club_record_byte(slot, f.offset);
    switch (f.kind) {
    case Field::Byte: return save_.set_club_record_byte(slot, f.offset, uint8_t(value));
    case Field::HighNibble: return save_.set_club_record_byte(slot, f.offset, uint8_t((b & 0x0F) | value << 4));
    case Field::LowNibble: return save_.set_club_record_byte(slot, f.offset, uint8_t((b & 0xF0) | value));
    default: return save_.set_club_record_word(slot, f.offset, uint16_t(value));
    }
}

} // namespace eddi
