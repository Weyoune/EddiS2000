// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_db_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"
#include "editor/player_fields.hpp"

namespace eddi {
namespace {

constexpr size_t kBigSquadClubs = 90, kLeagueClubs = 138;
constexpr uint16_t kEmpty = 4095;

size_t first_row(size_t club) { return club < kBigSquadClubs ? club * 24 : kBigSquadClubs * 24 + (club - kBigSquadClubs) * 16; }
size_t rows(size_t club) { return club < kBigSquadClubs ? 24 : 16; }

uint32_t rd32(const bm98::Bytes& b, size_t at) { return uint32_t(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | uint32_t(b[at + 3]) << 24); }

} // namespace

std::string Bm98DbDoc::to_utf8(const std::string& raw) {
    std::string out;
    for (unsigned char c : raw) {
        switch (c) {
        case 0x84: out += "\xC3\xA4"; break;
        case 0x94: out += "\xC3\xB6"; break;
        case 0x81: out += "\xC3\xBC"; break;
        case 0xE1: out += "\xC3\x9F"; break;
        case 0x8E: out += "\xC3\x84"; break;
        case 0x99: out += "\xC3\x96"; break;
        case 0x9A: out += "\xC3\x9C"; break;
        default:
            if (c >= 128) out.push_back('?');  // other codes: shown as ? (the raw byte stays in the file as long as the name is not edited)
            else out.push_back(char(c));
        }
    }
    return out;
}

bool Bm98DbDoc::from_utf8(const std::string& s, std::string& raw) {
    raw.clear();
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            if (c < 32 || c == 127) return false;
            raw.push_back(char(c));
            ++i;
            continue;
        }
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            int v = 0;
            switch (n) {
            case 0xA4: v = 0x84; break;
            case 0xB6: v = 0x94; break;
            case 0xBC: v = 0x81; break;
            case 0x9F: v = 0xE1; break;
            case 0x84: v = 0x8E; break;
            case 0x96: v = 0x99; break;
            case 0x9C: v = 0x9A; break;
            }
            if (v) {
                raw.push_back(char(v));
                i += 2;
                continue;
            }
        }
        return false;
    }
    return true;
}

bool Bm98DbDoc::load() {
    try {
        original_ = em::read_file(file_);
        db_ = bm98::decode(original_);
    } catch (const std::exception& e) {
        status_ = std::string("M3D.MAN kann nicht gelesen werden: ") + e.what();
        return false;
    }
    refresh_owners();
    dirty_ = false;
    revision_++;
    status_ = "M3D.MAN geladen: " + std::to_string(bm98::kClubs) + " Vereine, " + std::to_string(bm98::kPlayers) + " Spieler";
    return true;
}

bool Bm98DbDoc::save() {
    try {
        bm98::Bytes out = bm98::encode(db_);
        if (out == original_) {
            dirty_ = false;
            revision_++;
            status_ = "M3D.MAN unverändert";
            return true;
        }
        safe_write(file_, out);
        original_ = std::move(out);
    } catch (const std::exception& e) {
        return fail(std::string("Speichern fehlgeschlagen: ") + e.what());
    }
    dirty_ = false;
    revision_++;
    status_ = "M3D.MAN gespeichert";
    return true;
}

std::string Bm98DbDoc::name(size_t pool, size_t i) const { return to_utf8(db_.name(pool, i)); }

bool Bm98DbDoc::set_name(size_t pool, size_t i, const std::string& utf8) {
    if (pool >= bm98::kPoolCount || i >= bm98::Database::count_of(pool)) return fail("Eintrag außerhalb des Bereichs");
    std::string raw, why;
    if (!from_utf8(utf8, raw)) return fail("Das Spiel kennt nur ASCII und Ä Ö Ü ä ö ü ß");
    bm98::Bytes pl = db_.pools[pool];
    if (!rename_in_pool(pl, db_.offsets[pool].data(), i, raw, why, true)) return fail(why);
    // rename_in_pool already moved the offset; take over the pool when it changed
    if (pl == db_.pools[pool]) return true;
    db_.pools[pool] = std::move(pl);
    touch();
    return true;
}

int Bm98DbDoc::position(size_t player) const { return int(rd32(db_.player_words[2], player * 4) & 3); }

bool Bm98DbDoc::set_position(size_t player, int pos) {
    if (player >= bm98::kPlayers || pos < 0 || pos > 3) return fail("Position liegt zwischen 0 und 3");
    uint32_t w = rd32(db_.player_words[2], player * 4);
    uint32_t n = (w & ~3u) | uint32_t(pos);
    if (n == w) return true;
    for (int k = 0; k < 4; ++k) db_.player_words[2][player * 4 + size_t(k)] = uint8_t(n >> (8 * k));
    touch();
    return true;
}

void Bm98DbDoc::refresh_owners() {
    owners_.assign(bm98::kPlayers, -1);
    for (size_t t = 0; t < kLeagueClubs; ++t)
        for (size_t r = 0; r < rows(t); ++r) {
            size_t at = (first_row(t) + r) * 2;
            if (at + 1 >= db_.squad_words.size()) return;
            int id = (db_.squad_words[at] | db_.squad_words[at + 1] << 8) & 4095;
            if (id != kEmpty && size_t(id) < owners_.size() && owners_[size_t(id)] == -1) owners_[size_t(id)] = int(t);
        }
}

std::vector<size_t> Bm98DbDoc::players_of(int club) const {
    std::vector<size_t> out;
    for (size_t i = 0; i < owners_.size(); ++i)
        if (owners_[i] == club) out.push_back(i);
    return out;
}

} // namespace eddi

namespace eddi {
int Bm98DbDoc::crest_number(size_t club) const {
    if (!(club < 90 || (club >= 138 && club < 168)) || club * 2 + 1 >= db_.club_ids.size()) return -1;
    return int((db_.club_ids[2 * club] | (db_.club_ids[2 * club + 1] << 8)) & 0x1FF);
}

// Assigns crest number n to a club: only the low 9 bits of the crest word change, the upper bits (other flags of the word) stay as they are.
bool Bm98DbDoc::set_crest_number(size_t club, int n) {
    if (!(club < 90 || (club >= 138 && club < 168)) || club * 2 + 1 >= db_.club_ids.size()) return fail("Dieser Verein hat kein eigenes Wappen (er zeigt eine Landesflagge)");
    if (n < 0 || n > 0x1FF) return fail("Wappennummer liegt zwischen 0 und 511");
    const unsigned w = db_.club_ids[2 * club] | (db_.club_ids[2 * club + 1] << 8);
    const unsigned nw = (w & ~0x1FFu) | unsigned(n);
    if (nw == w) return true;
    db_.club_ids[2 * club] = uint8_t(nw);
    db_.club_ids[2 * club + 1] = uint8_t(nw >> 8);
    touch();
    return true;
}
} // namespace eddi
