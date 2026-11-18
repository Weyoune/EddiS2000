// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmh_db_doc.hpp"

#include <algorithm>
#include <map>

#include "core/safe_write.hpp"

namespace eddi {
namespace {

constexpr size_t kBigSquadClubs = 90;  // clubs 0..89 have 24 squad rows, the other league clubs 16
constexpr uint16_t kEmpty = 4095;

void put16(bmh::Bytes& b, size_t at, uint16_t v) {
    b.at(at) = uint8_t(v);
    b.at(at + 1) = uint8_t(v >> 8);
}

} // namespace

size_t BmhDbDoc::first_row(int club) const {
    size_t c = size_t(club);
    return c < kBigSquadClubs ? c * 24 : kBigSquadClubs * 24 + (c - kBigSquadClubs) * 16;
}
size_t BmhDbDoc::rows(int club) const { return size_t(club) < kBigSquadClubs ? 24 : 16; }

void BmhDbDoc::refresh_owners() {
    owners_.assign(db_.players.size(), kNoClub);
    for (uint32_t t = 0; t < db_.counts.league_teams; ++t)
        for (size_t r = 0; r < rows(int(t)); ++r) {
            size_t at = (first_row(int(t)) + r) * 2;
            if (at + 1 >= db_.squad_list.size()) return;
            int id = em::le16(db_.squad_list, at) & 4095;
            if (id != kEmpty && size_t(id) < owners_.size() && owners_[size_t(id)] == kNoClub) owners_[size_t(id)] = int(t);
        }
}

bool BmhDbDoc::load() {
    try {
        original_ = em::read_file(file_);
        db_ = bmh::decode_database(original_);
    } catch (const std::exception& e) {
        status_ = std::string("M3D.MAN kann nicht gelesen werden: ") + e.what();
        return false;
    }
    refresh_owners();
    dirty_ = false;
    revision_++;
    status_ = "M3D.MAN geladen: " + std::to_string(db_.club_names.size()) + " Vereine, " + std::to_string(db_.players.size()) + " Spieler";
    return true;
}

void BmhDbDoc::revert() { load(); }

bool BmhDbDoc::save() {
    try {
        bmh::Bytes out = bmh::encode_database(db_);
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

std::string BmhDbDoc::club_name(size_t i) const { return em::iso646de_to_utf8(db_.club_names.at(i).c_str()); }

std::pair<int, int> BmhDbDoc::club_short_range(size_t i) const {
    if (!has_short_name(i)) return {0, 0};
    uint8_t v = db_.club_short_name_offsets.at(i);
    return {v >> 4, (v & 15) + 1};
}

std::string BmhDbDoc::club_short_name(size_t i) const {
    auto [s, l] = club_short_range(i);
    const std::string& n = db_.club_names.at(i);
    if (l == 0 || size_t(s) >= n.size()) return {};
    return em::iso646de_to_utf8(n.substr(size_t(s), size_t(l)).c_str());
}

// A name is appended to its pool and the offset moved; the old text stays as unused bytes
// (the game only follows offsets). Names must be printable ISO 646-DE.
static bool rename_in_pool(bmh::Bytes& pool, bmh::Bytes& offsets, size_t index, const std::string& iso, std::string& why) {
    if (iso.empty() || iso.size() > 255 || std::any_of(iso.begin(), iso.end(), [](unsigned char c) { return c < 32 || c >= 127; })) {
        why = "Name muss 1 bis 255 darstellbare Zeichen enthalten";
        return false;
    }
    size_t at = em::le16(offsets, index * 2);
    std::string old(reinterpret_cast<const char*>(pool.data() + at));
    if (old == iso) return true;
    if (pool.size() + iso.size() + 1 > 65535) {
        why = "Namenspool ist voll";
        return false;
    }
    put16(offsets, index * 2, uint16_t(pool.size()));
    pool.insert(pool.end(), iso.begin(), iso.end());
    pool.push_back(0);
    return true;
}

bool BmhDbDoc::set_club(size_t i, const std::string& name_utf8, int kit, int ss, int sl) {
    if (i >= club_count()) return fail("Verein außerhalb des Bereichs");
    std::string iso;
    try {
        iso = em::utf8_to_iso646de(name_utf8);
    } catch (const std::exception&) {
        return fail("Zeichen im Namen sind im Original nicht darstellbar");
    }
    if (kit < 0 || kit > 255) return fail("Trikotwahl liegt zwischen 0 und 255");
    bool short_ok = has_short_name(i);
    if (short_ok && (ss < 0 || ss > 15 || sl < 1 || sl > 16 || size_t(ss + sl) > iso.size())) return fail("Ungültige Kurznamens-Auswahl");
    bmh::Database next = db_;
    std::string why;
    if (!rename_in_pool(next.pools[0], next.club_name_offsets, i, iso, why)) return fail(why);
    next.club_names[i] = iso;
    next.club_kit_selectors[i] = uint8_t(kit);
    if (short_ok) next.club_short_name_offsets[i] = uint8_t((ss << 4) | (sl - 1));
    if (bmh::encode_database(next) != bmh::encode_database(db_)) {
        db_ = std::move(next);
        touch();
    }
    return true;
}

PlayerValues BmhDbDoc::player(size_t id) const {
    const bmh::Player& p = db_.players.at(id);
    uint8_t bonus = db_.player_bonus.at(id);
    PlayerValues v;
    v.name = em::iso646de_to_utf8(p.name.c_str());
    v.position = p.position();
    v.nation = p.nationality_low() + ((bonus & 128) ? 32 : 0);
    v.age = p.age();
    v.form = p.form();
    v.technique = p.technique();
    v.condition = p.condition();
    v.bonus = bonus & 127;
    for (int s = 0; s < 7; ++s) v.skills[size_t(s)] = p.skill(s);
    return v;
}

bool BmhDbDoc::set_player(size_t id, const PlayerValues& v) {
    if (id >= player_count()) return fail("Spieler außerhalb des Bereichs");
    if (v.position < 0 || v.position > 3 || v.nation < 0 || v.nation >= 62 || v.age < 16 || v.age > 47 || v.form < 0 || v.form > 99 ||
        v.technique < 0 || v.technique > 99 || v.condition < 0 || v.condition > 99 || v.bonus < 0 || v.bonus > 127)
        return fail("Wert außerhalb des Original-Bereichs");
    for (int s : v.skills)
        if (s < 0 || s > 3) return fail("Fähigkeiten liegen zwischen 0 und 3");
    std::string iso;
    try {
        iso = em::utf8_to_iso646de(v.name);
    } catch (const std::exception&) {
        return fail("Zeichen im Namen sind im Original nicht darstellbar");
    }
    bmh::Database next = db_;
    std::string why;
    if (!rename_in_pool(next.pools[1], next.player_name_offsets, id, iso, why)) return fail(why);
    bmh::Player& p = next.players[id];
    p.name = iso;
    // Only the known bit fields are replaced; everything else is kept as it was.
    p.w35c = (p.w35c & ~0x1FFFFFu) | uint32_t(v.form) | uint32_t(v.technique) << 7 | uint32_t(v.condition) << 14;
    p.w364 = (p.w364 & ~(3u | (31u << 21))) | uint32_t(v.position) | uint32_t(v.age - 16) << 21;
    uint32_t skills = 0;
    for (int s = 0; s < 7; ++s) skills |= uint32_t(v.skills[size_t(s)]) << (2 * s);
    p.w368 = (p.w368 & 0x07FFC000u) | skills | uint32_t(v.nation & 31) << 27;
    next.player_bonus[id] = uint8_t(v.bonus | ((v.nation >> 5) << 7));
    if (bmh::encode_database(next) != bmh::encode_database(db_)) {
        db_ = std::move(next);
        touch();
    }
    return true;
}

std::vector<size_t> BmhDbDoc::players_of(int club) const {
    std::vector<size_t> out;
    for (size_t id = 0; id < owners_.size(); ++id)
        if (owners_[id] == club) out.push_back(id);
    return out;
}

bool BmhDbDoc::move_player(size_t id, int to, int swap) {
    int from = club_of(id);
    if (from == kNoClub || to < 0 || to >= int(db_.counts.league_teams) || from == to) return fail("Wechsel nur zwischen zwei Ligavereinen möglich");
    auto find = [&](int team, int pid) -> long {
        for (size_t r = 0; r < rows(team); ++r)
            if ((em::le16(db_.squad_list, (first_row(team) + r) * 2) & 4095) == pid) return long(first_row(team) + r);
        return -1;
    };
    long a = find(from, int(id)), b = find(to, swap < 0 ? kEmpty : swap);
    if (a < 0) return fail("Spieler nicht im Kader gefunden");
    if (b < 0) return fail("Zielkader ist voll; Tauschpartner wählen");
    if (swap >= 0 && club_of(size_t(swap)) != to) return fail("Ungültiger Tauschpartner");
    if (swap < 0 && players_of(from).size() <= size_t(kMinSquad)) return fail("Der Quellverein braucht mindestens elf Spieler");
    bmh::Bytes slots = db_.squad_list;
    uint16_t va = em::le16(slots, size_t(a) * 2), vb = em::le16(slots, size_t(b) * 2);
    if (swap >= 0) {  // exchange the ids, keep each row's flag bits
        put16(slots, size_t(a) * 2, uint16_t((va & 0xF000) | (vb & 4095)));
        put16(slots, size_t(b) * 2, uint16_t((vb & 0xF000) | (va & 4095)));
    } else {
        // Free row of the target takes the entry, the source row is emptied; then both squads are
        // packed (empty rows at the end) and the first eleven rows get the "plays" flag 0x8000,
        // the same layout OpenBMH Extended's obdeddi writes.
        put16(slots, size_t(b) * 2, va);
        put16(slots, size_t(a) * 2, kEmpty);
        for (int team : {from, to}) {
            std::vector<uint16_t> list;
            for (size_t r = 0; r < rows(team); ++r) {
                uint16_t v = em::le16(slots, (first_row(team) + r) * 2);
                if ((v & 4095) != kEmpty) list.push_back(v);
            }
            for (size_t r = 0; r < rows(team); ++r)
                put16(slots, (first_row(team) + r) * 2, r < list.size() ? uint16_t((list[r] & 0x7FFF) | (r < 11 ? 0x8000 : 0)) : kEmpty);
        }
    }
    db_.squad_list = std::move(slots);
    refresh_owners();
    touch();
    return true;
}

int BmhDbDoc::strength(size_t id) const {
    const bmh::Player& p = db_.players.at(id);
    int raw = ((p.form() >> 3) + 0x5E) * (p.technique() + p.condition()) / 100;
    return std::min(raw / 2, 99);
}

std::vector<std::string> BmhDbDoc::duplicate_player_names() const {
    std::map<std::string, int> n;
    for (const auto& p : db_.players) ++n[p.name];
    std::vector<std::string> out;
    for (const auto& [k, c] : n)
        if (c > 1) out.push_back(em::iso646de_to_utf8(k.c_str()));
    return out;
}

} // namespace eddi
