// SPDX-License-Identifier: GPL-3.0-only
#include "editor/player_fields.hpp"

#include <algorithm>

namespace eddi {

bool rename_in_pool(em::Bytes& pool, uint8_t* offsets, size_t index, const std::string& iso, std::string& why, bool allow_high) {
    if (iso.empty() || iso.size() > 255 || std::any_of(iso.begin(), iso.end(), [allow_high](unsigned char c) { return c < 32 || (c >= 127 && !(allow_high && c >= 128)); })) {
        why = "Name muss 1 bis 255 darstellbare Zeichen enthalten";
        return false;
    }
    size_t at = size_t(offsets[index * 2] | offsets[index * 2 + 1] << 8);
    if (at < pool.size()) {
        const char* s = reinterpret_cast<const char*>(pool.data() + at);
        if (std::string(s, strnlen(s, pool.size() - at)) == iso) return true;
    }
    if (pool.size() + iso.size() + 1 > 65535) {
        why = "Namenspool ist voll";
        return false;
    }
    offsets[index * 2] = uint8_t(pool.size());
    offsets[index * 2 + 1] = uint8_t(pool.size() >> 8);
    pool.insert(pool.end(), iso.begin(), iso.end());
    pool.push_back(0);
    return true;
}

} // namespace eddi

namespace eddi {

std::vector<std::string> split_names(const em::Bytes& pool) {
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i < pool.size(); ++i)
        if (pool[i] == 0) {
            out.emplace_back(reinterpret_cast<const char*>(pool.data() + start), i - start);
            start = i + 1;
        }
    return out;
}

bool set_sequential_name(em::Bytes& pool, size_t index, const std::string& iso, std::string& why) {
    if (iso.empty() || iso.size() > 255 || std::any_of(iso.begin(), iso.end(), [](unsigned char c) { return c < 32 || c >= 127; })) {
        why = "Name muss 1 bis 255 darstellbare Zeichen enthalten";
        return false;
    }
    std::vector<std::string> names = split_names(pool);
    if (index >= names.size()) {
        why = "Eintrag außerhalb des Bereichs";
        return false;
    }
    names[index] = iso;
    em::Bytes out;
    for (const std::string& n : names) {
        out.insert(out.end(), n.begin(), n.end());
        out.push_back(0);
    }
    if (out.size() > 65535) {
        why = "Namenspool ist voll";
        return false;
    }
    pool = std::move(out);
    return true;
}

} // namespace eddi
