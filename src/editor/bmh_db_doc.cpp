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
        status_ = file_.filename().string() + " kann nicht gelesen werden: " + e.what();
        return false;
    }
    refresh_owners();
    dirty_ = false;
    revision_++;
    status_ = file_.filename().string() + " geladen: " + std::to_string(db_.club_names.size()) + " Vereine, " + std::to_string(db_.players.size()) + " Spieler";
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
    status_ = file_.filename().string() + " gespeichert";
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
    if (!rename_in_pool(next.pools[0], next.club_name_offsets.data(), i, iso, why)) return fail(why);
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
    PlayerValues v = decode_player({p.w35c, p.w368, p.w364, db_.player_bonus.at(id)});
    v.name = em::iso646de_to_utf8(p.name.c_str());
    return v;
}

bool BmhDbDoc::set_player(size_t id, const PlayerValues& v) {
    if (id >= player_count()) return fail("Spieler außerhalb des Bereichs");
    if (std::string why = check_player(v); !why.empty()) return fail(why);
    std::string iso;
    try {
        iso = em::utf8_to_iso646de(v.name);
    } catch (const std::exception&) {
        return fail("Zeichen im Namen sind im Original nicht darstellbar");
    }
    bmh::Database next = db_;
    std::string why;
    if (!rename_in_pool(next.pools[1], next.player_name_offsets.data(), id, iso, why)) return fail(why);
    bmh::Player& p = next.players[id];
    p.name = iso;
    PlayerWords w{p.w35c, p.w368, p.w364, next.player_bonus[id]};
    encode_player(w, v);
    p.w35c = w.w35c;
    p.w368 = w.w368;
    p.w364 = w.w364;
    next.player_bonus[id] = w.bonus;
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

int BmhDbDoc::strength(size_t id) const { return player_strength(player(id)); }

std::vector<std::string> BmhDbDoc::duplicate_player_names() const {
    std::map<std::string, int> n;
    for (const auto& p : db_.players) ++n[p.name];
    std::vector<std::string> out;
    for (const auto& [k, c] : n)
        if (c > 1) out.push_back(em::iso646de_to_utf8(k.c_str()));
    return out;
}

} // namespace eddi

namespace eddi {

std::string BmhDbDoc::name(NameKind k, size_t i) const {
    auto v = split_names(db_.pools[pool_of(k)]);
    return i < v.size() ? em::iso646de_to_utf8(v[i].c_str()) : std::string();
}

bool BmhDbDoc::set_name(NameKind k, size_t i, const std::string& utf8) {
    std::string iso, why;
    try {
        iso = em::utf8_to_iso646de(utf8);
    } catch (const std::exception&) {
        return fail("Zeichen im Namen sind im Original nicht darstellbar");
    }
    bmh::Bytes pool = db_.pools[pool_of(k)];
    if (!set_sequential_name(pool, i, iso, why)) return fail(why);
    if (pool == db_.pools[pool_of(k)]) return true;
    db_.pools[pool_of(k)] = std::move(pool);
    (k == NameKind::Referee ? db_.referees : db_.stadiums) = split_names(db_.pools[pool_of(k)]);
    touch();
    return true;
}

} // namespace eddi

namespace eddi {

bool BmhDbDoc::set_club_badge(size_t i, int cell) {
    if (i >= club_count()) return fail("Verein außerhalb des Bereichs");
    if (cell < 0 || cell > 511) return fail("Wappennummer liegt zwischen 0 und 511");
    uint16_t old = uint16_t(em::le16(db_.club_badge_selectors, i * 2));
    uint16_t now = uint16_t((old & ~511) | cell);  // the upper bits stay as they are
    if (now == old) return true;
    db_.club_badge_selectors[i * 2] = uint8_t(now);
    db_.club_badge_selectors[i * 2 + 1] = uint8_t(now >> 8);
    touch();
    return true;
}

std::vector<int> BmhDbDoc::badge_cells() const {
    std::vector<int> out;
    for (size_t i = 0; i < club_count(); ++i) out.push_back(club_badge(i));
    return out;
}

} // namespace eddi
