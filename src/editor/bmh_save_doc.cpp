// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmh_save_doc.hpp"

#include <cstring>

#include "core/safe_write.hpp"

namespace eddi {
namespace {

constexpr size_t kMgrName = 0xA8, kMgrClub = 0x290, kMgrBalance = 0x314, kMgrNameMax = 24;
constexpr size_t kBigSquadClubs = 90;
constexpr uint16_t kEmpty = 4095;
constexpr int kLeagueTeams = 138;

uint32_t rd32(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24); }
void wr32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = uint8_t(v >> (8 * i));
}

} // namespace

size_t BmhSaveDoc::first_row(int c) const { return size_t(c) < kBigSquadClubs ? size_t(c) * 24 : kBigSquadClubs * 24 + (size_t(c) - kBigSquadClubs) * 16; }
size_t BmhSaveDoc::rows(int c) const { return size_t(c) < kBigSquadClubs ? 24 : 16; }

bool BmhSaveDoc::load() {
    try {
        original_ = em::read_file(file_);
        save_ = bmh::decode_savegame(original_, counts_);
        count_players_ = counts_.players;
    } catch (const std::exception& e) {
        status_ = std::string("Savegame kann nicht gelesen werden: ") + e.what();
        return false;
    }
    refresh_owners();
    dirty_ = false;
    revision_++;
    status_ = file_.filename().string() + " geladen" + (save_.checksum_ok ? "" : " (Prüfsumme der Datei war fehlerhaft, wird beim Speichern korrigiert)");
    return true;
}

void BmhSaveDoc::revert() { load(); }

bool BmhSaveDoc::save() {
    try {
        bmh::Bytes out = bmh::encode_savegame(save_);
        // Verify before touching the file: the result must decode again with a correct checksum.
        bmh::SaveFile check = bmh::decode_savegame(out, counts_);
        if (!check.checksum_ok) return fail("Interner Fehler: Prüfsumme stimmt nicht");
        safe_write(file_, out);
        original_ = std::move(out);
        save_.checksum_ok = true;
    } catch (const std::exception& e) {
        return fail(std::string("Speichern fehlgeschlagen: ") + e.what());
    }
    dirty_ = false;
    revision_++;
    status_ = file_.filename().string() + " gespeichert";
    return true;
}

void BmhSaveDoc::refresh_owners() {
    owners_.assign(count_players_, kNoClub);
    const uint8_t* sq = save_.data(0xbb128);
    size_t sq_size = save_.block(0xbb128).size;
    for (int t = 0; t < kLeagueTeams; ++t)
        for (size_t r = 0; r < rows(t); ++r) {
            size_t at = (first_row(t) + r) * 2;
            if (at + 1 >= sq_size) return;
            int id = (sq[at] | sq[at + 1] << 8) & 4095;
            if (id != kEmpty && size_t(id) < owners_.size() && owners_[size_t(id)] == kNoClub) owners_[size_t(id)] = t;
        }
}

int BmhSaveDoc::manager_count() const { return std::min<int>(*save_.data(0xa24f6), 5); }

std::string BmhSaveDoc::manager_name(int slot) const {
    const char* s = reinterpret_cast<const char*>(mgr(slot) + kMgrName);
    return em::iso646de_to_utf8(std::string(s, strnlen(s, 40)).c_str());
}

int BmhSaveDoc::manager_club(int slot) const {
    int v = int(int16_t(mgr(slot)[kMgrClub] | mgr(slot)[kMgrClub + 1] << 8));
    return v == 0x165 || v < 0 ? kNoClub : v;
}

int BmhSaveDoc::balance(int slot) const { return int(rd32(mgr(slot) + kMgrBalance)); }

bool BmhSaveDoc::set_manager_name(int slot, const std::string& utf8) {
    if (slot < 0 || slot >= manager_count()) return fail("Manager außerhalb des Bereichs");
    std::string iso;
    try {
        iso = em::utf8_to_iso646de(utf8);
    } catch (const std::exception&) {
        return fail("Zeichen im Namen sind im Original nicht darstellbar");
    }
    if (iso.empty() || iso.size() > kMgrNameMax) return fail("Managername: 1 bis 24 Zeichen");
    uint8_t* p = mgr(slot) + kMgrName;
    if (std::strncmp(reinterpret_cast<char*>(p), iso.c_str(), 40) == 0) return true;
    std::memset(p, 0, kMgrNameMax + 1);
    std::memcpy(p, iso.data(), iso.size());
    touch();
    return true;
}

bool BmhSaveDoc::set_balance(int slot, int value) {
    if (slot < 0 || slot >= manager_count()) return fail("Manager außerhalb des Bereichs");
    if (balance(slot) == value) return true;
    wr32(mgr(slot) + kMgrBalance, uint32_t(value));
    touch();
    return true;
}

size_t BmhSaveDoc::club_count() const { return counts_.clubs; }

std::string BmhSaveDoc::club_name(size_t id) const {
    const uint8_t* offs = save_.data(0xba388);
    size_t at = size_t(offs[id * 2] | offs[id * 2 + 1] << 8);
    const bmh::Bytes& pool = save_.pools[0];
    if (at >= pool.size()) return "?";
    const char* s = reinterpret_cast<const char*>(pool.data() + at);
    return em::iso646de_to_utf8(std::string(s, strnlen(s, pool.size() - at)).c_str());
}

PlayerValues BmhSaveDoc::player(size_t id) const {
    PlayerWords w{rd32(save_.data(0xba35c) + id * 4), rd32(save_.data(0xba368) + id * 4), rd32(save_.data(0xba364) + id * 4), save_.data(0xba38c)[id]};
    PlayerValues v = decode_player(w);
    const uint8_t* offs = save_.data(0xbb120);
    size_t at = size_t(offs[id * 2] | offs[id * 2 + 1] << 8);
    const bmh::Bytes& pool = save_.pools[1];
    if (at < pool.size()) {
        const char* s = reinterpret_cast<const char*>(pool.data() + at);
        v.name = em::iso646de_to_utf8(std::string(s, strnlen(s, pool.size() - at)).c_str());
    }
    return v;
}

bool BmhSaveDoc::set_player(size_t id, const PlayerValues& v) {
    if (id >= count_players_) return fail("Spieler außerhalb des Bereichs");
    if (std::string why = check_player(v); !why.empty()) return fail(why);
    std::string iso;
    try {
        iso = em::utf8_to_iso646de(v.name);
    } catch (const std::exception&) {
        return fail("Zeichen im Namen sind im Original nicht darstellbar");
    }
    bmh::Bytes pool = save_.pools[1];  // work on a copy: a failure must not leave a half edit
    bmh::Bytes offs(save_.data(0xbb120) + id * 2, save_.data(0xbb120) + id * 2 + 2);
    // rename_in_pool expects the offset table; give it a 2-entry window and index 0
    std::string why;
    if (!rename_in_pool(pool, offs.data(), 0, iso, why)) return fail(why);
    PlayerWords w{rd32(save_.data(0xba35c) + id * 4), rd32(save_.data(0xba368) + id * 4), rd32(save_.data(0xba364) + id * 4), save_.data(0xba38c)[id]};
    PlayerWords before = w;
    encode_player(w, v);
    bool changed = pool != save_.pools[1] || w.w35c != before.w35c || w.w368 != before.w368 || w.w364 != before.w364 || w.bonus != before.bonus;
    if (!changed) return true;
    save_.pools[1] = std::move(pool);
    std::memcpy(save_.data(0xbb120) + id * 2, offs.data(), 2);
    wr32(save_.data(0xba35c) + id * 4, w.w35c);
    wr32(save_.data(0xba368) + id * 4, w.w368);
    wr32(save_.data(0xba364) + id * 4, w.w364);
    save_.data(0xba38c)[id] = w.bonus;
    touch();
    return true;
}

std::vector<size_t> BmhSaveDoc::players_of(int club) const {
    std::vector<size_t> out;
    for (size_t id = 0; id < owners_.size(); ++id)
        if (owners_[id] == club) out.push_back(id);
    return out;
}

} // namespace eddi

namespace eddi {

bool BmhSaveDoc::club_is_human(int club) const {
    for (int m = 0; m < manager_count(); ++m)
        if (manager_club(m) == club) return true;
    return false;
}

bool BmhSaveDoc::swap_players(size_t a, size_t b) {
    if (a >= count_players_ || b >= count_players_ || a == b) return fail("Ungültige Spielerwahl");
    int ca = club_of(a), cb = club_of(b);
    if (ca == kNoClub || cb == kNoClub || ca == cb) return fail("Tausch nur zwischen zwei verschiedenen Ligavereinen möglich");
    if (club_is_human(ca) || club_is_human(cb)) return fail("Vereine von menschlichen Managern werden nicht getauscht (Aufstellungen verweisen auf die Spieler)");
    uint8_t* sq = save_.data(0xbb128);
    auto find = [&](int team, size_t pid) -> long {
        for (size_t r = 0; r < rows(team); ++r) {
            size_t at = (first_row(team) + r) * 2;
            if (size_t((sq[at] | sq[at + 1] << 8) & 4095) == pid) return long(at);
        }
        return -1;
    };
    long pa = find(ca, a), pb = find(cb, b);
    if (pa < 0 || pb < 0) return fail("Spieler nicht im Kader gefunden");
    uint16_t va = uint16_t(sq[pa] | sq[pa + 1] << 8), vb = uint16_t(sq[pb] | sq[pb + 1] << 8);
    uint16_t na = uint16_t((va & 0xF000) | (vb & 4095)), nb = uint16_t((vb & 0xF000) | (va & 4095));
    sq[pa] = uint8_t(na), sq[pa + 1] = uint8_t(na >> 8);
    sq[pb] = uint8_t(nb), sq[pb + 1] = uint8_t(nb >> 8);
    refresh_owners();
    touch();
    return true;
}

} // namespace eddi

namespace eddi {

std::string BmhSaveDoc::name(NameKind k, size_t i) const {
    auto v = split_names(save_.pools[k == NameKind::Referee ? 2 : 3]);
    return i < v.size() ? em::iso646de_to_utf8(v[i].c_str()) : std::string();
}

bool BmhSaveDoc::set_name(NameKind k, size_t i, const std::string& utf8) {
    std::string iso, why;
    try {
        iso = em::utf8_to_iso646de(utf8);
    } catch (const std::exception&) {
        return fail("Zeichen im Namen sind im Original nicht darstellbar");
    }
    bmh::Bytes& pool = save_.pools[k == NameKind::Referee ? 2 : 3];
    bmh::Bytes next = pool;
    if (!set_sequential_name(next, i, iso, why)) return fail(why);
    if (next == pool) return true;
    pool = std::move(next);
    touch();
    return true;
}

} // namespace eddi
