// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// The editable values of a BMH player and how they map onto the three packed words, shared by the
// database editor (M3D.MAN) and the savegame editor (.FBM): both store players identically.
// Bits that are not understood yet stay untouched.
#include <array>
#include <cstring>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

enum class NameKind { Referee, Stadium };

struct PlayerValues {
    std::string name;       // UTF-8; stored as ISO 646-DE
    int position = 0;       // 0 GK, 1 DEF, 2 MID, 3 FWD
    int nation = 0;         // 0..61 (0 = Germany)
    int age = 16;           // 16..47
    int form = 0, technique = 0, condition = 0;  // 0..99
    int bonus = 0;          // 0..127
    std::array<int, 7> skills{};  // teamplay, speed, shooting, passing, tackling, free kick, corner (0..3)
};

// The three words + the bonus byte (bit 7 of it holds bit 5 of the nationality).
struct PlayerWords {
    uint32_t w35c = 0, w368 = 0, w364 = 0;
    uint8_t bonus = 0;
};

inline PlayerValues decode_player(const PlayerWords& w) {
    PlayerValues v;
    v.position = int(w.w364 & 3);
    v.age = int(w.w364 >> 21 & 0x1F) + 16;
    v.nation = int(w.w368 >> 27) + ((w.bonus & 128) ? 32 : 0);
    v.form = int(w.w35c & 0x7F);
    v.technique = int(w.w35c >> 7 & 0x7F);
    v.condition = int(w.w35c >> 14 & 0x7F);
    v.bonus = w.bonus & 127;
    for (int s = 0; s < 7; ++s) v.skills[size_t(s)] = int(w.w368 >> (2 * s) & 3);
    return v;
}

// Empty string if the values are storable, else the reason (German, for the status line).
inline std::string check_player(const PlayerValues& v) {
    if (v.position < 0 || v.position > 3 || v.nation < 0 || v.nation >= 62 || v.age < 16 || v.age > 47 || v.form < 0 || v.form > 99 ||
        v.technique < 0 || v.technique > 99 || v.condition < 0 || v.condition > 99 || v.bonus < 0 || v.bonus > 127)
        return "Wert außerhalb des Original-Bereichs";
    for (int s : v.skills)
        if (s < 0 || s > 3) return "Fähigkeiten liegen zwischen 0 und 3";
    return {};
}

// Writes the values into the words, keeping all unknown bits. `v` must pass check_player.
inline void encode_player(PlayerWords& w, const PlayerValues& v) {
    w.w35c = (w.w35c & ~0x1FFFFFu) | uint32_t(v.form) | uint32_t(v.technique) << 7 | uint32_t(v.condition) << 14;
    w.w364 = (w.w364 & ~(3u | (31u << 21))) | uint32_t(v.position) | uint32_t(v.age - 16) << 21;
    uint32_t skills = 0;
    for (int s = 0; s < 7; ++s) skills |= uint32_t(v.skills[size_t(s)]) << (2 * s);
    w.w368 = (w.w368 & 0x07FFC000u) | skills | uint32_t(v.nation & 31) << 27;
    w.bonus = uint8_t(v.bonus | ((v.nation >> 5) << 7));
}

// "STÄ" 0..99 as the game shows it.
inline int player_strength(const PlayerValues& v) {
    int raw = (((v.form) >> 3) + 0x5E) * (v.technique + v.condition) / 100;
    return raw / 2 > 99 ? 99 : raw / 2;
}

// Append `iso` to a name pool and point the u16 offset of entry `index` at it (the game follows
// offsets only; the old text stays as unused bytes). Returns false and sets `why` if not possible.
bool rename_in_pool(em::Bytes& pool, uint8_t* offsets, size_t index, const std::string& iso, std::string& why, bool allow_high = false);

// Referee and stadium names have no offset table: they are read in order, each ended by a zero byte.
// These helpers read and replace entry `index` by rebuilding the pool.
std::vector<std::string> split_names(const em::Bytes& pool);
bool set_sequential_name(em::Bytes& pool, size_t index, const std::string& iso, std::string& why);

} // namespace eddi
