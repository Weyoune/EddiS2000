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
