// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bm98_m3d.hpp"

#include <cstring>

namespace bm98 {

using em::FormatError;
using em::le16;

namespace {

struct Reader {
    const Bytes& d;
    size_t pos = 0;
    Bytes take(size_t n) {
        if (pos + n > d.size()) throw FormatError("M3D.MAN: unerwartetes Dateiende");
        Bytes b(d.begin() + long(pos), d.begin() + long(pos + n));
        pos += n;
        return b;
    }
};

constexpr size_t kFlagTable = 3146;

} // namespace

size_t Database::count_of(size_t pool) {
    static const size_t c[kPoolCount] = {kClubs, kPlayers, kReferees, kStadiums, kAuxNames};
    return pool < kPoolCount ? c[pool] : 0;
}

std::string Database::name(size_t pool, size_t index) const {
    if (pool >= kPoolCount || index >= count_of(pool)) return {};
    size_t at = le16(offsets[pool], index * 2);
    const Bytes& p = pools[pool];
    if (at >= p.size()) return {};
    const char* s = reinterpret_cast<const char*>(p.data() + at);
    return std::string(s, strnlen(s, p.size() - at));
}

Database decode(const Bytes& d) {
    if (d.size() < 14 || std::memcmp(d.data(), "BMTY", 4) != 0) throw FormatError("M3D.MAN: Kennung BMTY fehlt");
    Database db;
    Reader r{d};
    r.take(4);
    Bytes lens = r.take(10);
    db.flag_table = r.take(kFlagTable);
    for (size_t i = 0; i < kPoolCount; ++i) db.pools[i] = r.take(le16(lens, i * 2));
    for (size_t i = 0; i < kPoolCount; ++i) db.offsets[i] = r.take(Database::count_of(i) * 2);
    db.club_words = r.take(838);
    db.block251 = r.take(251);
    db.block189 = r.take(189);
    db.block50 = r.take(50);
    db.block419 = r.take(419);
    db.squad_words = r.take(6292);
    for (auto& t : db.player_words) t = r.take(kPlayers * 4);
    db.club_ids = r.take(838);
    db.player_ids = r.take(5148);
    db.team_a = r.take(672);
    db.team_b = r.take(336);
    db.team_c = r.take(336);
    db.team_d = r.take(168);
    db.player_bytes = r.take(kPlayers);
    if (r.pos != d.size()) throw FormatError("M3D.MAN: Tabellen passen nicht zur Dateigröße");
    // every name reference must lie inside its pool
    for (size_t pool = 0; pool < kPoolCount; ++pool)
        for (size_t i = 0; i < Database::count_of(pool); ++i)
            if (le16(db.offsets[pool], i * 2) >= db.pools[pool].size()) throw FormatError("M3D.MAN: Namensverweis außerhalb des Pools");
    return db;
}

Bytes encode(const Database& db) {
    Bytes out{'B', 'M', 'T', 'Y'};
    for (const auto& p : db.pools) {
        if (p.size() > 65535) throw FormatError("M3D.MAN: Namenspool ist voll (16-Bit-Länge)");
        out.push_back(uint8_t(p.size()));
        out.push_back(uint8_t(p.size() >> 8));
    }
    auto add = [&](const Bytes& b) { out.insert(out.end(), b.begin(), b.end()); };
    add(db.flag_table);
    for (const auto& p : db.pools) add(p);
    for (const auto& o : db.offsets) add(o);
    for (const Bytes* b : {&db.club_words, &db.block251, &db.block189, &db.block50, &db.block419, &db.squad_words}) add(*b);
    for (const auto& t : db.player_words) add(t);
    for (const Bytes* b : {&db.club_ids, &db.player_ids, &db.team_a, &db.team_b, &db.team_c, &db.team_d, &db.player_bytes}) add(*b);
    (void)decode(out);
    return out;
}

Database load(const std::filesystem::path& path) { return decode(em::read_file(path)); }

} // namespace bm98
