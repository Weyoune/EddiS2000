// SPDX-License-Identifier: GPL-3.0-only
// BMH savegame (.FBM): container, cipher and block layout, readable AND writable.
// Ported from OpenBMH (src/formats/fbm.cpp, savestate.cpp; docs/formats/FBM.md, STATE.md).
// The stream is a fixed sequence of 125 global-variable dumps without tags; the block order and
// sizes below (kBlocks) are the single source of truth. Four name pools follow as a trailer.
#include "formats/fbm.hpp"

#include <algorithm>
#include <cstring>

namespace bmh {
namespace {

// Size of a block, either fixed or derived from a database table size.
enum class Count { None, Clubs, Players, N42, N66, Teams, TeamsPlusCups };

struct BlockDef {
    uint32_t address;
    bool heap;
    uint32_t fixed;        // fixed part of the size
    Count count;           // table size multiplied by factor, added to fixed
    uint32_t factor;
    bool only_if_pointer;  // block exists only if the preceding pointer value is non-zero
};

// The exact order of FUN_00058f6c. Addresses are the globals in BMH.exe V2.24.
// Sizes marked with a Count depend on the master database:
//   Clubs   = DAT_000a2c3e (419)     Players = DAT_000a2c52 (2574)
//   N42     = DAT_000a2c42 (168)     N66     = DAT_000a2c66 (3096)
//   Teams   = DAT_000a2c30 (138, teams in league play)
//   TeamsPlusCups = DAT_000a2c30 + DAT_000a2c34 (138 + 30)
constexpr BlockDef kBlocks[] = {
    {0xafb5a, false, 1, Count::None, 0, false},       {0xbdb08, false, 6, Count::None, 0, false},
    {0xb6c18, false, 0x373c, Count::None, 0, false},  // 5 manager records of 0xB0C bytes
    {0xbd70c, false, 0x1e0, Count::None, 0, false},
    {0xafd04, false, 0x20d0, Count::None, 0, false},  // form history: 5 managers x 168 teams x 10
    {0xb636c, false, 0x4e0, Count::None, 0, false},   {0xa243a, false, 0x14, Count::None, 0, false},
    {0xaccd8, false, 0x10e0, Count::None, 0, false},  // desktop layouts (.MEN), 5 x 0x360
    {0xbdb95, false, 1, Count::None, 0, false},       {0xafb5f, false, 1, Count::None, 0, false},
    {0xafae6, false, 2, Count::None, 0, false},       {0xafb59, false, 1, Count::None, 0, false},  // active manager
    {0xafb60, false, 1, Count::None, 0, false},
    {0xa24f7, false, 0xb4, Count::None, 0, false},    // button settings (.EIN)
    {0xab688, false, 0x78, Count::None, 0, false},    {0xaf3c0, false, 0x3c, Count::None, 0, false},
    {0xab638, false, 0x50, Count::None, 0, false},    {0xbd424, false, 0x50, Count::None, 0, false},
    {0xbd38c, false, 0x50, Count::None, 0, false},    {0xa25b0, false, 8, Count::None, 0, false},
    {0xbd4bc, false, 0x90, Count::None, 0, false},    {0xbda70, false, 0x2c, Count::None, 0, false},
    {0xbd6cc, false, 8, Count::None, 0, false},       {0xbdb1a, false, 10, Count::None, 0, false},
    {0xbdb77, false, 1, Count::None, 0, false},       {0xbd90c, false, 0x114, Count::None, 0, false},
    {0xa509d, false, 2, Count::None, 0, false},       {0xbdb0e, false, 6, Count::None, 0, false},
    {0xbd8f4, false, 4, Count::None, 0, false},       // seed of the game RNG (FUN_000211bf)
    {0xbbce2, false, 1, Count::None, 0, false},       {0xa3770, false, 1, Count::None, 0, false},
    {0xa376f, false, 1, Count::None, 0, false},       {0xbbcd8, false, 4, Count::None, 0, false},  // saved RNG seed
    {0xbdb76, false, 1, Count::None, 0, false},       {0xbdb79, false, 1, Count::None, 0, false},
    {0xaf440, false, 4, Count::None, 0, false},       {0xa24f6, false, 1, Count::None, 0, false},  // number of managers
    {0xaf43c, false, 4, Count::None, 0, false},       {0xa2426, false, 1, Count::None, 0, false},
    {0xac888, false, 0x450, Count::None, 0, false},   {0xac7b0, false, 0xa8, Count::None, 0, false},
    {0xaf834, false, 100, Count::None, 0, false},     {0xafb3a, false, 3, Count::None, 0, false},
    {0xa3889, false, 1, Count::None, 0, false},       {0xa2218, false, 1, Count::None, 0, false},
    {0xbb844, false, 0x10, Count::None, 0, false},    {0xbb590, false, 0xfb, Count::None, 0, false},
    {0xbb4d3, false, 0xbd, Count::None, 0, false},    {0xb5d24, false, 0xa8, Count::None, 0, false},
    {0xbb68b, false, 0x1a3, Count::None, 0, false},   {0xbb854, false, 0x18, Count::None, 0, false},
    {0xbb884, false, 0x420, Count::None, 0, false},   {0xbb86c, false, 0x18, Count::None, 0, false},
    {0xbbcb0, false, 0xc, Count::None, 0, false},     {0xbbcc8, false, 4, Count::None, 0, false},
    {0xab908, false, 800, Count::None, 0, false},     {0xabce8, false, 200, Count::None, 0, false},
    {0xac6c0, false, 0xf0, Count::None, 0, false},    {0xbb468, false, 2, Count::None, 0, false},  // day since 1 July
    {0xbb3dc, false, 0x7e, Count::None, 0, false},    {0xb6adc, false, 0x100, Count::None, 0, false},
    {0xbb254, false, 4, Count::None, 0, false},       {0xbb46a, false, 2, Count::None, 0, false},
    {0xbb466, false, 2, Count::None, 0, false},       {0xa25e6, false, 0x2dc, Count::None, 0, false},  // calendar, u16/day
    {0xb627c, false, 0xf0, Count::None, 0, false},    {0xb602c, false, 8, Count::None, 0, false},
    {0xb5f7c, false, 8, Count::None, 0, false},       {0xb5f84, false, 8, Count::None, 0, false},
    {0xbb13c, false, 4, Count::None, 0, false},       {0xb5eb4, false, 8, Count::None, 0, false},
    {0xbb140, false, 4, Count::None, 0, false},       {0xaf978, true, 0x1900, Count::None, 0, false},
    {0xbb138, false, 4, Count::None, 0, false},       {0xb6234, false, 8, Count::None, 0, false},
    {0xbb12c, false, 0xc, Count::None, 0, false},     {0xb2cfc, false, 0x580, Count::None, 0, false},  // M3.DAT
    {0xbdaf8, false, 4, Count::None, 0, false},       {0xba38c, true, 0x36, Count::N66, 1, false},
    {0xb1ddc, false, 0xf20, Count::None, 0, false},   {0xb60c4, false, 0x70, Count::None, 0, false},
    {0xb6034, false, 0x68, Count::None, 0, false},    {0xb6134, false, 0x100, Count::None, 0, false},
    {0xb5efc, false, 0x80, Count::None, 0, false},    {0xb5f8c, false, 0x80, Count::None, 0, false},
    {0xb5e34, false, 0x80, Count::None, 0, false},    {0xb623c, false, 0x40, Count::None, 0, false},
    {0xb5ebc, false, 0x40, Count::None, 0, false},    {0xbb180, false, 0x6c, Count::None, 0, false},
    {0xbb310, false, 0x9a, Count::None, 0, false},    {0xbb29c, false, 0x62, Count::None, 0, false},
    {0xbb144, false, 4, Count::None, 0, false},       {0xbb464, false, 2, Count::None, 0, false},
    {0xb5e14, false, 0x20, Count::None, 0, false},    {0xb600c, false, 0x20, Count::None, 0, false},
    {0xbb833, false, 1, Count::None, 0, false},       {0xa2ba1, false, 1, Count::None, 0, false},
    {0xba3c4, false, 0xd5c, Count::None, 0, false},   // match results, see game/schedule.hpp
    {0xbb4c1, false, 9, Count::None, 0, false},
    {0xba37c, true, 0, Count::Clubs, 1, false},       {0xba378, true, 0, Count::Clubs, 2, false},
    {0xba3c0, true, 0, Count::Clubs, 2, false},       {0xba388, true, 0, Count::Clubs, 2, false},  // club name offsets
    {0xbb120, true, 0, Count::Players, 2, false},     // player name offsets
    {0xba384, true, 100, Count::None, 0, false},      {0xba3bc, true, 0, Count::N42, 2, false},
    {0xba380, true, 0, Count::Teams, 0x1a, false},    // table position history, 26 bytes per team
    {0xaf450, false, 0x384, Count::None, 0, false},   {0xbdb0e, false, 6, Count::None, 0, false},
    {0xba3b8, true, 0, Count::TeamsPlusCups, 1, false},
    {0xa2c6a, false, 0x5a0, Count::None, 0, false},   {0xbb128, true, 0x6c, Count::N66, 2, false},  // squad lists
    {0xba35c, true, 0, Count::Players, 4, false},     // player word 1: form, technique, condition
    {0xba3b4, true, 0, Count::Players, 2, false},
    {0xba368, true, 0, Count::Players, 4, false},     // player word 2: skills, nationality
    {0xba364, true, 0, Count::Players, 4, false},     // player word 3: position, age
    {0xb327c, false, 0x2940, Count::None, 0, false},  {0xae738, true, 0x24, Count::None, 0, false},
    {0xbb839, false, 1, Count::None, 0, false},       {0xbb83a, false, 1, Count::None, 0, false},
    {0xbb83e, false, 1, Count::None, 0, false},       {0xb609c, false, 0x28, Count::None, 0, false},
    {0xbb16c, false, 0x14, Count::None, 0, false},    {0xbb1ec, false, 4, Count::None, 0, false},
    {0xbb1ec, true, 0x3090, Count::None, 0, true},    // club records (168 x 74), only if pointer != 0
};

size_t block_size(const BlockDef& d, const DbCounts& c) {
    constexpr uint32_t kTeams = 138, kCupTeams = 30;  // DAT_000a2c30 / DAT_000a2c34 of V2.24
    uint32_t n = 0;
    switch (d.count) {
    case Count::None: n = 0; break;
    case Count::Clubs: n = c.clubs; break;
    case Count::Players: n = c.players; break;
    case Count::N42: n = c.n42; break;
    case Count::N66: n = c.n66; break;
    case Count::Teams: n = kTeams; break;
    case Count::TeamsPlusCups: n = kTeams + kCupTeams; break;
    }
    return d.fixed + size_t(n) * d.factor;
}

} // namespace

void fbm_decrypt(uint8_t* data, size_t n, uint8_t key) {
    for (size_t i = 0; i < n; i++) {
        data[i] = uint8_t((data[i] - key) ^ key);
        key = uint8_t(key - 0x29);
    }
}

void fbm_encrypt(uint8_t* data, size_t n, uint8_t key) {
    for (size_t i = 0; i < n; i++) {
        data[i] = uint8_t((data[i] ^ key) + key);
        key = uint8_t(key - 0x29);
    }
}

const SaveBlock& SaveFile::block(uint32_t address) const {
    for (const SaveBlock& b : blocks)
        if (b.address == address) return b;  // first block of that global
    throw FormatError("Savegame: unbekannter Block");
}

SaveFile decode_savegame(const Bytes& d, const DbCounts& c) {
    static const char magic[] = "KRON_FBM";
    auto it = std::search(d.begin(), d.end(), magic, magic + 8);
    if (it == d.end()) throw FormatError("Savegame: Kennung KRON_FBM fehlt");
    size_t m = size_t(it - d.begin());
    // magic(10) + id1(4) + version(6) + id2(4) + random(1) + key(1) = 26 bytes, then stream, then 1 checksum byte
    if (m + 27 > d.size()) throw FormatError("Savegame: Kopf abgeschnitten");
    SaveFile s;
    size_t stream_at = m + 26;
    s.prefix.assign(d.begin(), d.begin() + long(stream_at));
    s.key = d[stream_at - 1];
    s.checksum = d.back();
    Bytes stream(d.begin() + long(stream_at), d.end() - 1);
    fbm_decrypt(stream.data(), stream.size(), s.key);
    uint8_t sum = s.key;
    for (uint8_t b : stream) sum = uint8_t(sum + b);
    s.checksum_ok = sum == s.checksum;

    size_t pos = 0;
    uint32_t last_pointer = 0;
    for (const BlockDef& def : kBlocks) {
        if (def.only_if_pointer && last_pointer == 0) continue;
        size_t size = block_size(def, c);
        if (pos + size > stream.size()) throw FormatError("Savegame: Blöcke überschreiten den Datenstrom");
        if (def.address == 0xbb1ec && !def.heap) last_pointer = em::le32(stream, pos);
        s.blocks.push_back({def.address, def.heap, pos, size});
        pos += size;
    }
    s.state.assign(stream.begin(), stream.begin() + long(pos));
    for (int i = 0; i < 4; i++) {
        if (pos + 2 > stream.size()) throw FormatError("Savegame: Namenspools fehlen");
        size_t len = em::le16(stream, pos);
        if (pos + 2 + len > stream.size()) throw FormatError("Savegame: Namenspool abgeschnitten");
        s.pools[i].assign(stream.begin() + long(pos + 2), stream.begin() + long(pos + 2 + len));
        pos += 2 + len;
    }
    s.tail.assign(stream.begin() + long(pos), stream.end());  // OpenBMH extension, kept opaque
    return s;
}

Bytes encode_savegame(const SaveFile& s) {
    Bytes stream = s.state;
    for (const Bytes& p : s.pools) {
        if (p.size() > 65535) throw FormatError("Savegame: Namenspool ist voll (16-Bit-Länge)");
        stream.push_back(uint8_t(p.size()));
        stream.push_back(uint8_t(p.size() >> 8));
        stream.insert(stream.end(), p.begin(), p.end());
    }
    stream.insert(stream.end(), s.tail.begin(), s.tail.end());
    uint8_t sum = s.key;
    for (uint8_t b : stream) sum = uint8_t(sum + b);
    fbm_encrypt(stream.data(), stream.size(), s.key);
    Bytes out = s.prefix;
    out.insert(out.end(), stream.begin(), stream.end());
    out.push_back(sum);
    return out;
}

} // namespace bmh
