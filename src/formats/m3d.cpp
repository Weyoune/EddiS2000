// SPDX-License-Identifier: GPL-3.0-only
#include "formats/m3d.hpp"

#include <cstring>

namespace bmh {
namespace {

using em::le16;
using em::le32;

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

std::vector<std::string> split_pool(const Bytes& pool) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i < pool.size(); i++)
        if (pool[i] == 0) {
            out.emplace_back(reinterpret_cast<const char*>(pool.data() + start), i - start);
            start = i + 1;
        }
    return out;
}

std::string pool_string(const Bytes& pool, size_t offset) {
    if (offset >= pool.size()) throw FormatError("M3D.MAN: Namensverweis außerhalb des Pools");
    const char* s = reinterpret_cast<const char*>(pool.data() + offset);
    return std::string(s, strnlen(s, pool.size() - offset));
}

} // namespace

Database decode_database(const Bytes& d, const DbCounts& c) {
    Reader r{d};
    Bytes lens = r.take(8);
    size_t len_clubs = le16(lens, 0), len_players = le16(lens, 2), len_refs = le16(lens, 4), len_stadiums = le16(lens, 6);

    Database db;
    db.counts = c;
    db.player_bonus = r.take(c.n66 + 0x32);
    db.pools[0] = r.take(len_clubs);
    db.pools[1] = r.take(len_players);
    db.pools[2] = r.take(len_refs);
    db.pools[3] = r.take(len_stadiums);
    db.referees = split_pool(db.pools[2]);
    db.stadiums = split_pool(db.pools[3]);
    db.club_name_offsets = r.take(c.clubs * 2);
    db.player_name_offsets = r.take(c.players * 2);
    db.metadata = r.take(100);
    db.club_aux_words = r.take(c.n42 * 2);
    db.club_badge_selectors = r.take(c.clubs * 2);
    db.foreign_club_strength = r.take(0xFB);
    db.league_aux_bytes = r.take(0xBD);
    db.referee_properties = r.take(0x32);
    db.club_kit_selectors = r.take(c.clubs);
    db.club_short_name_offsets = r.take(c.n42);
    db.squad_list = r.take((c.n66 - 4) * 2 + 0x6C);
    Bytes w35c = r.take(c.players * 4), w368 = r.take(c.players * 4), w364 = r.take(c.players * 4);
    if (r.pos != d.size()) throw FormatError("M3D.MAN: Tabellengrößen passen nicht zur Datei");

    for (uint32_t i = 0; i < c.clubs; i++) db.club_names.push_back(pool_string(db.pools[0], le16(db.club_name_offsets, i * 2)));
    for (uint32_t i = 0; i < c.players; i++)
        db.players.push_back({pool_string(db.pools[1], le16(db.player_name_offsets, i * 2)), le32(w35c, i * 4), le32(w368, i * 4),
                              le32(w364, i * 4)});
    return db;
}

Bytes encode_database(const Database& db) {
    Bytes out;
    const auto put = [&](uint32_t value, int width) {
        for (int i = 0; i < width; ++i) out.push_back(uint8_t(value >> (8 * i)));
    };
    const auto append = [&](const Bytes& bytes) { out.insert(out.end(), bytes.begin(), bytes.end()); };
    for (const auto& pool : db.pools) {
        if (pool.size() > 65535) throw FormatError("M3D.MAN: Namenspool ist voll (16-Bit-Verweise)");
        put(uint32_t(pool.size()), 2);
    }
    append(db.player_bonus);
    for (const auto& pool : db.pools) append(pool);
    for (const Bytes* b : {&db.club_name_offsets, &db.player_name_offsets, &db.metadata, &db.club_aux_words, &db.club_badge_selectors,
                           &db.foreign_club_strength, &db.league_aux_bytes, &db.referee_properties, &db.club_kit_selectors,
                           &db.club_short_name_offsets, &db.squad_list})
        append(*b);
    for (int word = 0; word < 3; ++word)
        for (const auto& p : db.players) put(word == 0 ? p.w35c : word == 1 ? p.w368 : p.w364, 4);
    (void)decode_database(out, db.counts);  // throws if the tables do not fit together
    return out;
}

Database load_database(const std::filesystem::path& path, const DbCounts& counts) {
    return decode_database(em::read_file(path), counts);
}

} // namespace bmh
