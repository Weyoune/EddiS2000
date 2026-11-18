// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bmp_man.hpp"

#include <cstring>

namespace bmp {

ManSave decode_man(const Bytes& f) {
    if (f.size() != kManSize) throw em::FormatError("MAN: Größe ist nicht 34381 Byte");
    if (std::memcmp(f.data(), "WeRnEr_krahe~&~JeNs_onnen", 24) != 0) throw em::FormatError("MAN: Kennung fehlt");
    if (f[0x19] != '>' || f[0x1a] != 'V') throw em::FormatError("MAN: Versionskennung fehlt");
    ManSave s;
    s.header.assign(f.begin(), f.begin() + long(kStreamStart));
    s.key0 = f[0x22];
    uint8_t key = s.key0, sum = s.key0;
    const size_t plain_size = kChecksum2 - kStreamStart - 1;
    s.plain.resize(plain_size);
    size_t p = 0;
    for (size_t off = kStreamStart; off < kChecksum2; ++off) {
        if (off == kChecksum1) {
            s.checksum1_ok = f[off] == sum;
            continue;
        }
        const uint8_t plain = uint8_t((f[off] - key) ^ key);
        key = uint8_t(key + 0xd7);
        sum = uint8_t(sum + plain);
        s.plain[p++] = plain;
    }
    s.checksum2_ok = f[kChecksum2] == sum;
    s.tail.assign(f.begin() + long(kChecksum2 + 1), f.end());
    return s;
}

Bytes encode_man(const ManSave& s) {
    Bytes out = s.header;
    uint8_t key = s.key0, sum = s.key0;
    size_t p = 0;
    for (size_t off = kStreamStart; off < kChecksum2; ++off) {
        if (off == kChecksum1) {
            out.push_back(sum);
            continue;
        }
        const uint8_t plain = s.plain.at(p++);
        sum = uint8_t(sum + plain);
        out.push_back(uint8_t(key + (key ^ plain)));
        key = uint8_t(key + 0xd7);
    }
    out.push_back(sum);
    out.insert(out.end(), s.tail.begin(), s.tail.end());
    return out;
}

} // namespace bmp
