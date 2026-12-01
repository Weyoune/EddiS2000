// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_save_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"
#include "editor/bm98_db_doc.hpp"
#include "editor/player_fields.hpp"

namespace eddi {
namespace {

constexpr size_t kStateBase = 181193;       // state size without the optional table
constexpr size_t kPresence = 181189;        // u32: non-zero = optional table of 13104 bytes follows
constexpr size_t kOptional = 13104;
constexpr size_t kManagerBase = 7, kManagerStride = 3460;
constexpr size_t kHumanCount = 57481, kCurrent = 51051, kDayCounter = 63336;
constexpr size_t kPoolTable[4] = {93698, 95374, 105670, 105770};
constexpr size_t kPoolCount[4] = {419, 2574, 50, 168};
constexpr size_t kHeaderLen = 26;           // KRON_FBM(10) + id(4) + version(6) + id(4) + random(1) + key(1)

void fbm_crypt(uint8_t* d, size_t n, uint8_t key, bool decrypt) {
    for (size_t i = 0; i < n; i++) {
        d[i] = decrypt ? uint8_t((d[i] - key) ^ key) : uint8_t((d[i] ^ key) + key);
        key = uint8_t(key - 0x29);
    }
}

// days since 1970-01-01 of a civil date (Howard Hinnant)
long days_from_civil(long y, unsigned m, unsigned d) {
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = unsigned(y - era * 400);
    unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + long(doe) - 719468;
}

void civil_from_days(long z, long& y, unsigned& m, unsigned& d) {
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    unsigned doe = unsigned(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = long(yoe) + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
}

} // namespace

uint32_t Bm98SaveDoc::rd32(size_t at) const {
    if (at + 4 > state_.size()) return 0;
    return uint32_t(state_[at] | state_[at + 1] << 8 | state_[at + 2] << 16 | uint32_t(state_[at + 3]) << 24);
}

void Bm98SaveDoc::wr32(size_t at, uint32_t v) {
    for (int k = 0; k < 4; ++k) state_[at + size_t(k)] = uint8_t(v >> (8 * k));
}

bool Bm98SaveDoc::load() {
    try {
        original_ = em::read_file(file_);
        static const char magic[] = "KRON_FBM";
        auto it = std::search(original_.begin(), original_.end(), magic, magic + 8);
        if (it == original_.end()) return fail("Kein BM97/98-Spielstand: Kennung KRON_FBM fehlt");
        size_t m = size_t(it - original_.begin());
        if (m + kHeaderLen + 1 > original_.size()) return fail("Spielstand ist abgeschnitten");
        // the version field must read "V2.80": the layout is only known for this version
        if (std::string(original_.begin() + long(m) + 14, original_.begin() + long(m) + 19) != "V2.80")
            return fail("Nur Spielstände der Version V2.80 sind bekannt");
        size_t at = m + kHeaderLen;
        prefix_.assign(original_.begin(), original_.begin() + long(at));
        key_ = original_[at - 1];
        uint8_t checksum = original_.back();
        em::Bytes stream(original_.begin() + long(at), original_.end() - 1);
        fbm_crypt(stream.data(), stream.size(), key_, true);
        uint8_t sum = key_;
        for (uint8_t b : stream) sum = uint8_t(sum + b);
        checksum_ok_ = sum == checksum;

        if (stream.size() < kStateBase) return fail("Spielstand ist zu kurz");
        size_t presence = em::le32(stream, kPresence);
        size_t state_size = kStateBase + (presence ? kOptional : 0);
        if (stream.size() < state_size + 4) return fail("Spielstand ist zu kurz");
        state_.assign(stream.begin(), stream.begin() + long(state_size));
        size_t pos = state_size;
        size_t extra_len = em::le32(stream, pos);
        if (pos + 4 + extra_len > stream.size()) return fail("Zusatzblock überschreitet den Spielstand");
        extra_.assign(stream.begin() + long(pos), stream.begin() + long(pos + 4 + extra_len));
        pos += 4 + extra_len;
        for (auto& p : pools_) {
            if (pos + 2 > stream.size()) return fail("Namenspools fehlen");
            size_t len = em::le16(stream, pos);
            if (pos + 2 + len > stream.size()) return fail("Namenspool ist abgeschnitten");
            p.assign(stream.begin() + long(pos + 2), stream.begin() + long(pos + 2 + len));
            pos += 2 + len;
        }
        tail_.assign(stream.begin() + long(pos), stream.end());

        header_.clear();
        std::string cur;
        for (size_t i = 0; i < m; ++i) {
            uint8_t c = original_[i];
            if (c >= 32 && c < 127) cur.push_back(char(c));
            else {
                if (cur.size() >= 2) header_.push_back(cur);
                cur.clear();
            }
        }
        if (cur.size() >= 2) header_.push_back(cur);
    } catch (const std::exception& e) {
        return fail(std::string("Spielstand kann nicht gelesen werden: ") + e.what());
    }
    dirty_ = false;
    revision_++;
    status_ = std::string("Spielstand geladen") + (checksum_ok_ ? "" : " (Prüfsumme stimmt nicht!)");
    return true;
}

em::Bytes Bm98SaveDoc::build() const {
    em::Bytes stream = state_;
    stream.insert(stream.end(), extra_.begin(), extra_.end());
    for (const em::Bytes& p : pools_) {
        stream.push_back(uint8_t(p.size()));
        stream.push_back(uint8_t(p.size() >> 8));
        stream.insert(stream.end(), p.begin(), p.end());
    }
    stream.insert(stream.end(), tail_.begin(), tail_.end());
    uint8_t sum = key_;
    for (uint8_t b : stream) sum = uint8_t(sum + b);
    fbm_crypt(stream.data(), stream.size(), key_, false);
    em::Bytes out = prefix_;
    out.insert(out.end(), stream.begin(), stream.end());
    out.push_back(sum);
    return out;
}

bool Bm98SaveDoc::save() {
    try {
        for (const em::Bytes& p : pools_)
            if (p.size() > 65535) return fail("Namenspool ist voll (16-Bit-Länge)");
        em::Bytes out = build();
        if (out == original_) {
            dirty_ = false;
            revision_++;
            status_ = "Spielstand unverändert";
            return true;
        }
        safe_write(file_, out);
        original_ = std::move(out);
        // read the written file back: it must parse again and carry a valid checksum
        Bm98SaveDoc check(file_);
        if (!check.load() || !check.checksum_ok()) return fail("Spielstand wurde geschrieben, lässt sich aber nicht erneut lesen: " + check.status());
    } catch (const std::exception& e) {
        return fail(std::string("Speichern fehlgeschlagen: ") + e.what());
    }
    dirty_ = false;
    revision_++;
    status_ = "Spielstand gespeichert";
    return true;
}

int Bm98SaveDoc::human_managers() const { return state_byte(kHumanCount); }
int Bm98SaveDoc::current_manager() const { return state_byte(kCurrent); }
uint32_t Bm98SaveDoc::day_counter() const { return rd32(kDayCounter); }

bool Bm98SaveDoc::set_day_counter(uint32_t d) {
    if (d > 20000) return fail("Tageszähler außerhalb des sinnvollen Bereichs (0 bis 20000)");
    if (d == day_counter()) return true;
    wr32(kDayCounter, d);
    touch();
    return true;
}

std::string Bm98SaveDoc::date_text() const {
    long y;
    unsigned m, d;
    civil_from_days(days_from_civil(1998, 7, 4) + long(day_counter()), y, m, d);
    char buf[32];
    snprintf(buf, sizeof buf, "%02u.%02u.%ld", d, m, y);
    return buf;
}

int Bm98SaveDoc::team_reference(size_t m) const {
    if (m >= kManagers) return -1;
    size_t at = kManagerBase + m * kManagerStride + 0x2a8;
    return at + 2 <= state_.size() ? state_[at] | state_[at + 1] << 8 : -1;
}

int32_t Bm98SaveDoc::cash(size_t m) const { return m < kManagers ? int32_t(rd32(kManagerBase + m * kManagerStride + 0x328)) : 0; }
int32_t Bm98SaveDoc::credit_limit(size_t m) const { return m < kManagers ? int32_t(rd32(kManagerBase + m * kManagerStride + 0x330)) : 0; }

bool Bm98SaveDoc::set_cash(size_t m, int32_t v) {
    if (m >= kManagers) return fail("Manager außerhalb des Bereichs");
    if (v == cash(m)) return true;
    wr32(kManagerBase + m * kManagerStride + 0x328, uint32_t(v));
    touch();
    return true;
}

bool Bm98SaveDoc::set_credit_limit(size_t m, int32_t v) {
    if (m >= kManagers) return fail("Manager außerhalb des Bereichs");
    if (v == credit_limit(m)) return true;
    wr32(kManagerBase + m * kManagerStride + 0x330, uint32_t(v));
    touch();
    return true;
}

std::string Bm98SaveDoc::club_of_manager(size_t m) const {
    int ref = team_reference(m);
    if (ref < 0 || size_t(ref) >= pools_[0].size()) return "";
    const char* s = reinterpret_cast<const char*>(pools_[0].data() + ref);
    return Bm98DbDoc::to_utf8(std::string(s, strnlen(s, pools_[0].size() - size_t(ref))));
}

size_t Bm98SaveDoc::name_count(size_t pool) { return pool < 4 ? kPoolCount[pool] : 0; }

std::string Bm98SaveDoc::name(size_t pool, size_t i) const {
    if (pool >= 4 || i >= kPoolCount[pool]) return "";
    size_t t = kPoolTable[pool] + i * 2;
    if (t + 2 > state_.size()) return "";
    size_t at = state_[t] | state_[t + 1] << 8;
    if (at >= pools_[pool].size()) return "";
    const char* s = reinterpret_cast<const char*>(pools_[pool].data() + at);
    return Bm98DbDoc::to_utf8(std::string(s, strnlen(s, pools_[pool].size() - at)));
}

bool Bm98SaveDoc::set_name(size_t pool, size_t i, const std::string& utf8) {
    if (pool >= 4 || i >= kPoolCount[pool]) return fail("Eintrag außerhalb des Bereichs");
    std::string raw, why;
    if (!Bm98DbDoc::from_utf8(utf8, raw)) return fail("Das Spiel kennt nur ASCII und Ä Ö Ü ä ö ü ß");
    em::Bytes pl = pools_[pool];
    if (!rename_in_pool(pl, state_.data() + kPoolTable[pool], i, raw, why, true)) return fail(why);
    if (pl == pools_[pool]) return true;
    pools_[pool] = std::move(pl);
    touch();
    return true;
}

bool Bm98SaveDoc::set_state_byte(size_t at, uint8_t v) {
    if (at >= state_.size()) return fail("Adresse außerhalb des Zustands");
    if (state_[at] == v) return true;
    state_[at] = v;
    touch();
    return true;
}

} // namespace eddi

namespace eddi {

bool Bm98SaveDoc::has_club_records() const { return state_.size() >= kStateBase + kOptional && rd32(kPresence) != 0; }

uint8_t Bm98SaveDoc::club_record_byte(size_t slot, size_t off) const {
    if (!has_club_records() || slot >= kRecordSlots || off >= kRecordSize) return 0;
    return state_[kStateBase + slot * kRecordSize + off];
}

bool Bm98SaveDoc::set_club_record_byte(size_t slot, size_t off, uint8_t v) {
    if (!has_club_records() || slot >= kRecordSlots || off >= kRecordSize) return fail("Rekordblock außerhalb des Bereichs");
    uint8_t& b = state_[kStateBase + slot * kRecordSize + off];
    if (b == v) return true;
    b = v;
    touch();
    return true;
}

uint16_t Bm98SaveDoc::club_record_word(size_t slot, size_t off) const {
    return uint16_t(club_record_byte(slot, off) | club_record_byte(slot, off + 1) << 8);
}

bool Bm98SaveDoc::set_club_record_word(size_t slot, size_t off, uint16_t v) {
    return set_club_record_byte(slot, off, uint8_t(v)) && set_club_record_byte(slot, off + 1, uint8_t(v >> 8));
}

} // namespace eddi
