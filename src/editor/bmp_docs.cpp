// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmp_docs.hpp"

#include <algorithm>

#include "core/safe_write.hpp"
#include "editor/bm98_db_doc.hpp"   // CP437 style conversion helpers

namespace eddi {
namespace {

constexpr size_t kManaSize = 38864, kCrest = 0x000, kStrength = 0x040, kPoints = 0x298, kGoals = 0x318, kRank = 0x398, kRecords = 0x3d8;
constexpr size_t kGermanRecord = 23 + 20 * 26;  // 543

std::string raw_text(const uint8_t* p, size_t max_len) {
    size_t n = 0;
    while (n < max_len && p[n]) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

} // namespace

const std::vector<std::string>& bmp_league_names() {
    static const std::vector<std::string> n = {"1. Bundesliga", "2. Bundesliga", "Amateure (Oberliga)", "Ausland (Europapokal)"};
    return n;
}

int bmp_league_of(size_t club) { return club < 18 ? 0 : club < 38 ? 1 : club < 64 ? 2 : club < 200 ? 3 : -1; }

// ---- MANA.DAT ---------------------------------------------------------------------------------------------------

size_t BmpManaDoc::record(size_t club) { return kRecords + (club < kGerman ? club * kGermanRecord : kGerman * kGermanRecord + (club - kGerman) * 23); }

bool BmpManaDoc::load() {
    try {
        original_ = em::read_file(file_);
    } catch (const std::exception& e) {
        return fail(std::string("MANA.DAT kann nicht gelesen werden: ") + e.what());
    }
    if (original_.size() != kManaSize) return fail("MANA.DAT hat nicht die Größe 38864 Byte");
    d_ = original_;
    dirty_ = false;
    revision_++;
    status_ = "MANA.DAT geladen: 200 Vereine, 64 deutsche mit je 20 Spielernamen";
    return true;
}

bool BmpManaDoc::save() {
    try {
        if (d_ == original_) {
            dirty_ = false;
            revision_++;
            status_ = "MANA.DAT unverändert";
            return true;
        }
        safe_write(file_, d_);
        original_ = d_;
    } catch (const std::exception& e) {
        return fail(std::string("Speichern fehlgeschlagen: ") + e.what());
    }
    dirty_ = false;
    revision_++;
    status_ = "MANA.DAT gespeichert";
    return true;
}

bool BmpManaDoc::set_text(size_t at, size_t max_len, const std::string& utf8) {
    std::string raw;
    if (utf8.empty() || !Bm98DbDoc::from_utf8(utf8, raw)) return fail("Nur ASCII und Ä Ö Ü ä ö ü ß, mindestens ein Zeichen");
    if (raw.size() > max_len) return fail("Der Name ist zu lang (höchstens " + std::to_string(max_len) + " Zeichen)");
    std::vector<uint8_t> field(max_len + 1, 0);  // the game's field is max_len + 1 bytes, NUL terminated
    std::copy(raw.begin(), raw.end(), field.begin());
    if (std::equal(field.begin(), field.end(), d_.begin() + long(at))) return true;
    std::copy(field.begin(), field.end(), d_.begin() + long(at));
    touch();
    return true;
}

std::string BmpManaDoc::club_name(size_t i) const { return i < kClubs ? Bm98DbDoc::to_utf8(raw_text(d_.data() + record(i), 22)) : std::string(); }
bool BmpManaDoc::set_club_name(size_t i, const std::string& n) { return i < kClubs ? set_text(record(i), 22, n) : fail("Verein außerhalb des Bereichs"); }

int BmpManaDoc::crest(size_t i) const { return i < kGerman ? d_[kCrest + i] : -1; }
bool BmpManaDoc::set_crest(size_t i, int v) {
    if (i >= kGerman || v < 0 || v > 255) return fail("Wappennummer 0 bis 255, nur für deutsche Vereine");
    if (d_[kCrest + i] != v) d_[kCrest + i] = uint8_t(v), touch();
    return true;
}

int BmpManaDoc::strength(size_t i, size_t k) const { return i < kClubs && k < 3 ? d_[kStrength + i * 3 + k] : -1; }
bool BmpManaDoc::set_strength(size_t i, size_t k, int v) {
    if (i >= kClubs || k >= 3 || v < 0 || v > 255) return fail("Stärke 0 bis 255");
    if (d_[kStrength + i * 3 + k] != v) d_[kStrength + i * 3 + k] = uint8_t(v), touch();
    return true;
}

int BmpManaDoc::points(size_t i, size_t k) const { return i < kGerman && k < 2 ? d_[kPoints + i * 2 + k] : -1; }
int BmpManaDoc::goals(size_t i, size_t k) const { return i < kGerman && k < 2 ? d_[kGoals + i * 2 + k] : -1; }
int BmpManaDoc::rank(size_t i) const { return i < kGerman ? d_[kRank + i] : -1; }

namespace {
bool put_byte(std::vector<uint8_t>& d, size_t at, int v, bool in_range) {
    if (!in_range || v < 0 || v > 255) return false;
    d[at] = uint8_t(v);
    return true;
}
} // namespace

bool BmpManaDoc::set_points(size_t i, size_t k, int v) {
    if (!put_byte(d_, kPoints + i * 2 + k, v, i < kGerman && k < 2)) return fail("Wert 0 bis 255");
    touch();
    return true;
}
bool BmpManaDoc::set_goals(size_t i, size_t k, int v) {
    if (!put_byte(d_, kGoals + i * 2 + k, v, i < kGerman && k < 2)) return fail("Wert 0 bis 255");
    touch();
    return true;
}
bool BmpManaDoc::set_rank(size_t i, int v) {
    if (!put_byte(d_, kRank + i, v, i < kGerman)) return fail("Wert 0 bis 255");
    touch();
    return true;
}

std::string BmpManaDoc::player_name(size_t club, size_t slot) const {
    return club < kGerman && slot < kSlots ? Bm98DbDoc::to_utf8(raw_text(d_.data() + record(club) + 23 + slot * 26, 25)) : std::string();
}
bool BmpManaDoc::set_player_name(size_t club, size_t slot, const std::string& n) {
    return club < kGerman && slot < kSlots ? set_text(record(club) + 23 + slot * 26, 25, n) : fail("Spieler außerhalb des Bereichs");
}

// ---- *.MAN ------------------------------------------------------------------------------------------------------

namespace {
constexpr size_t kManagerTable = 0x929, kManagerStride = 0x30a, kClubTable = 0x15b5, kClubStride = 34, kPlayerTable = 0x3dc5, kPlayerStride = 37, kLevel = 0x850e;
}

bool BmpSaveDoc::load() {
    try {
        original_ = em::read_file(file_);
        s_ = bmp::decode_man(original_);
    } catch (const std::exception& e) {
        return fail(std::string("Spielstand kann nicht gelesen werden: ") + e.what());
    }
    dirty_ = false;
    revision_++;
    status_ = std::string("Spielstand geladen") + (checksums_ok() ? "" : " (Prüfsumme stimmt nicht!)");
    return true;
}

bool BmpSaveDoc::save() {
    try {
        em::Bytes out = bmp::encode_man(s_);
        if (out == original_) {
            dirty_ = false;
            revision_++;
            status_ = "Spielstand unverändert";
            return true;
        }
        safe_write(file_, out);
        original_ = out;
        BmpSaveDoc check(file_);
        if (!check.load() || !check.checksums_ok()) return fail("Spielstand wurde geschrieben, lässt sich aber nicht erneut lesen");
    } catch (const std::exception& e) {
        return fail(std::string("Speichern fehlgeschlagen: ") + e.what());
    }
    dirty_ = false;
    revision_++;
    status_ = "Spielstand gespeichert";
    return true;
}

std::string BmpSaveDoc::text(size_t off, size_t max_len) const { return Bm98DbDoc::to_utf8(raw_text(s_.at(off), max_len)); }

bool BmpSaveDoc::set_text(size_t off, size_t max_len, const std::string& utf8) {
    std::string raw;
    if (utf8.empty() || !Bm98DbDoc::from_utf8(utf8, raw)) return fail("Nur ASCII und Ä Ö Ü ä ö ü ß, mindestens ein Zeichen");
    if (raw.size() > max_len) return fail("Der Name ist zu lang (höchstens " + std::to_string(max_len) + " Zeichen)");
    uint8_t* p = s_.at(off);
    std::vector<uint8_t> field(max_len + 1, 0);
    std::copy(raw.begin(), raw.end(), field.begin());
    if (std::equal(field.begin(), field.end(), p)) return true;
    std::copy(field.begin(), field.end(), p);
    touch();
    return true;
}

namespace {
constexpr size_t kSquadTable = 0x5398, kSquadStride = 52;

size_t record_offset(BmpSaveDoc::Table t, size_t row, size_t sub) {
    switch (t) {
    case BmpSaveDoc::Table::Manager: return kManagerTable + row * kManagerStride;
    case BmpSaveDoc::Table::Club: return kClubTable + row * kClubStride;
    case BmpSaveDoc::Table::Player: return kPlayerTable + row * kPlayerStride;
    default: return kSquadTable + (sub * 25 + row) * kSquadStride;
    }
}
} // namespace

const std::vector<BmpSaveDoc::FieldDef>& BmpSaveDoc::fields(Table t) {
    // clang-format off
    static const std::vector<FieldDef> manager = {
        {"Verein-Nr. (100 = keiner)", 0x1e, 1, false, 0, 255}, {"Kontostand (DM)", 0x1f0, 4, true, -2000000000LL, 2000000000LL}, {"Fans", 0x1dc, 2, false, 0, 65535},
        {"Beliebtheit", 0x10a, 1, false, 0, 255}, {"Meistertitel", 0x39, 1, false, 0, 255}, {"DFB-Pokal-Siege", 0x3a, 1, false, 0, 255}, {"Europapokal 1", 0x3b, 1, false, 0, 255},
        {"Europapokal 2", 0x3c, 1, false, 0, 255}, {"Europapokal 3", 0x3d, 1, false, 0, 255}, {"Liga (0 = Bundesliga, 1 = 2. BL, 2 = Amateure)", 0x138, 1, false, 0, 255},
        {"Trainingsstärke (0 bis 34)", 0x13f, 1, false, 0, 255}, {"Aufstellungsregler (0 bis 34)", 0x131, 1, false, 0, 255},
        {"Stadion 1 (aktuell)", 0x15e, 4, true, -2000000000LL, 2000000000LL}, {"Stadion 2 (aktuell)", 0x166, 4, true, -2000000000LL, 2000000000LL}, {"Stadion 3 (aktuell)", 0x16e, 4, true, -2000000000LL, 2000000000LL},
        {"Stadion 4: Flutlicht", 0x176, 4, true, -2000000000LL, 2000000000LL}, {"Stadion 5: Anzeigetafel", 0x17e, 4, true, -2000000000LL, 2000000000LL},
        {"Stadion 6: Zustand", 0x186, 4, true, -2000000000LL, 2000000000LL}, {"Stadion 7: Komfort", 0x18e, 4, true, -2000000000LL, 2000000000LL},
        {"Bankkredit 1: Restschuld", 0x1fc + 12 * 18, 4, true, -2000000000LL, 2000000000LL}, {"Bankkredit 1: Zins je Zahltag", 0x1fc + 12 * 18 + 4, 4, true, -2000000000LL, 2000000000LL},
        {"Bankkredit 2: Restschuld", 0x1fc + 13 * 18, 4, true, -2000000000LL, 2000000000LL}, {"Bankkredit 3: Restschuld", 0x1fc + 14 * 18, 4, true, -2000000000LL, 2000000000LL},
    };
    static const std::vector<FieldDef> club = {
        {"Form (Moral)", 0x17, 1, false, 0, 255}, {"Stärke Abwehr (aktuell)", 0x18, 1, false, 0, 255}, {"Stärke Mittelfeld (aktuell)", 0x19, 1, false, 0, 255}, {"Stärke Angriff (aktuell)", 0x1a, 1, false, 0, 255},
        {"Basisstärke Abwehr", 0x1b, 1, false, 0, 255}, {"Basisstärke Mittelfeld", 0x1c, 1, false, 0, 255}, {"Basisstärke Angriff", 0x1d, 1, false, 0, 255},
    };
    static const std::vector<FieldDef> player = {
        {"Alter", 0x1a, 1, false, 0, 255}, {"Fähigkeit 1", 0x1c, 1, false, 0, 255}, {"Fähigkeit 2", 0x1d, 1, false, 0, 255}, {"Fähigkeit 3", 0x1e, 1, false, 0, 255},
        {"Positionswert (0-24 Tor, 25-49 Abwehr, 50-74 Mittelfeld, 75-99 Sturm)", 0x1f, 1, false, 0, 255}, {"Besitzer (Manager 0-3, 5 = keiner)", 0x21, 1, false, 0, 255},
        {"Saisontore", 0x22, 1, false, 0, 255}, {"Saisonspiele", 0x23, 1, false, 0, 255}, {"Verein-Nr. (255 = keiner)", 0x24, 1, false, 0, 255},
    };
    static const std::vector<FieldDef> squad = {
        {"Spieler-Nr. (0 = leer)", 0x0f, 1, false, 0, 150}, {"Rote Karten", 0x00, 1, false, 0, 255}, {"Gelbe Karten", 0x01, 1, false, 0, 255}, {"Tore Liga", 0x03, 1, false, 0, 255},
        {"Tore Pokal", 0x04, 1, false, 0, 255}, {"Tore Europa", 0x05, 1, false, 0, 255}, {"Spiele Liga", 0x06, 1, false, 0, 255}, {"Spiele Pokal", 0x07, 1, false, 0, 255}, {"Spiele Europa", 0x08, 1, false, 0, 255},
        {"Status (0 frei, 1 gesperrt, 2 verletzt, 3 nicht verfügbar; Bits 6-7 Transfer)", 0x09, 1, false, 0, 255}, {"Aufstellungsplatz (0 = nicht dabei, 1-11 Start, 12+ Bank)", 0x0a, 1, false, 0, 255},
        {"Vertrag (Jahre)", 0x0b, 1, false, 0, 255}, {"Leihe (99 = Leihpreis)", 0x0c, 1, false, 0, 255}, {"Restsperre (Spiele)", 0x0d, 1, false, 0, 255}, {"Tendenz (35 bis 65)", 0x0e, 1, false, 0, 255},
        {"Fähigkeit 1", 0x10, 1, false, 0, 255}, {"Fähigkeit 2", 0x11, 1, false, 0, 255}, {"Fähigkeit 3", 0x12, 1, false, 0, 255}, {"Erschöpfung", 0x13, 1, false, 0, 255},
    };
    // clang-format on
    switch (t) {
    case Table::Manager: return manager;
    case Table::Club: return club;
    case Table::Player: return player;
    default: return squad;
    }
}

long long BmpSaveDoc::field(Table t, size_t row, size_t k, size_t sub) const {
    const auto& fd = fields(t);
    if (row >= rows(t) || k >= fd.size() || (t == Table::Squad && sub > 4)) return 0;
    const uint8_t* p = s_.at(record_offset(t, row, sub) + fd[k].offset);
    unsigned long long v = 0;
    for (int b = 0; b < fd[k].size; ++b) v |= (unsigned long long)p[b] << (8 * b);
    if (fd[k].is_signed) {
        const int bits = fd[k].size * 8;
        if (v & (1ULL << (bits - 1))) return (long long)v - (1LL << bits);
    }
    return (long long)v;
}

bool BmpSaveDoc::set_field(Table t, size_t row, size_t k, long long v, size_t sub) {
    const auto& fd = fields(t);
    if (row >= rows(t) || k >= fd.size() || (t == Table::Squad && sub > 4)) return fail("Feld außerhalb des Bereichs");
    if (v < fd[k].lo || v > fd[k].hi) return fail(std::string(fd[k].name) + ": Wert zwischen " + std::to_string(fd[k].lo) + " und " + std::to_string(fd[k].hi));
    uint8_t* p = s_.at(record_offset(t, row, sub) + fd[k].offset);
    const unsigned long long u = (unsigned long long)v;
    bool diff = false;
    for (int b = 0; b < fd[k].size; ++b) {
        const uint8_t nb = uint8_t(u >> (8 * b));
        if (p[b] != nb) diff = true;
        p[b] = nb;
    }
    // the game keeps the mean of the three skills of a player in a field of its own: (s0 + s1 + s2) / 3
    if (t == Table::Player && k >= 1 && k <= 3) {
        uint8_t* base = s_.at(record_offset(t, row, sub));
        base[0x1b] = uint8_t((base[0x1c] + base[0x1d] + base[0x1e]) / 3);
    }
    if (diff) touch();
    return true;
}

std::string BmpSaveDoc::row_label(Table t, size_t row, size_t sub) const {
    switch (t) {
    case Table::Manager: return manager_name(row);
    case Table::Club: return club_name(row);
    case Table::Player: return player_name(row);
    default: {
        const int id = int(field(Table::Squad, row, 0, sub));
        return id > 0 && id < int(kPlayers) ? player_name(size_t(id)) : std::string();
    }
    }
}

std::string BmpSaveDoc::manager_name(size_t m) const { return m < kManagers ? text(kManagerTable + m * kManagerStride, 28) : std::string(); }
bool BmpSaveDoc::set_manager_name(size_t m, const std::string& n) { return m < kManagers ? set_text(kManagerTable + m * kManagerStride, 28, n) : fail("Manager außerhalb des Bereichs"); }
int BmpSaveDoc::manager_club(size_t m) const { return m < kManagers ? *s_.at(kManagerTable + m * kManagerStride + 0x1e) : -1; }
std::string BmpSaveDoc::club_name(size_t i) const { return i < kClubs ? text(kClubTable + i * kClubStride, 19) : std::string(); }
bool BmpSaveDoc::set_club_name(size_t i, const std::string& n) { return i < kClubs ? set_text(kClubTable + i * kClubStride, 19, n) : fail("Verein außerhalb des Bereichs"); }
std::string BmpSaveDoc::player_name(size_t i) const { return i < kPlayers ? text(kPlayerTable + i * kPlayerStride, 25) : std::string(); }
bool BmpSaveDoc::set_player_name(size_t i, const std::string& n) { return i < kPlayers ? set_text(kPlayerTable + i * kPlayerStride, 25, n) : fail("Spieler außerhalb des Bereichs"); }
int BmpSaveDoc::difficulty_level() const { return *s_.at(kLevel); }
uint32_t BmpSaveDoc::save_id() const {
    const uint8_t* h = s_.header.data() + 0x1d;
    return uint32_t(h[0] | h[1] << 8 | h[2] << 16 | uint32_t(h[3]) << 24);
}

} // namespace eddi
