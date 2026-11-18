// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bmp_cmf.hpp"

#include <algorithm>
#include <cstring>

namespace bmp {

uint64_t Cmf::total_ticks() const {
    uint64_t t = 0;
    for (const CmfEvent& e : events) t += e.delta;
    return t;
}

Bytes encode_varlen(uint32_t v) {
    Bytes out;
    out.push_back(uint8_t(v & 0x7F));
    while (v >>= 7) out.insert(out.begin(), uint8_t(0x80 | (v & 0x7F)));
    return out;
}

namespace {

// reads a variable length number at `at`, returns the number of bytes used
size_t read_varlen(const Bytes& d, size_t at, uint32_t& value) {
    value = 0;
    size_t n = 0;
    for (;;) {
        if (at + n >= d.size() || n >= 4) throw em::FormatError("CMF: ungültige Längenangabe");
        const uint8_t b = d[at + n++];
        value = value << 7 | (b & 0x7F);
        if (!(b & 0x80)) return n;
    }
}

} // namespace

Cmf parse_cmf(const Bytes& f) {
    if (f.size() < 0x28 || std::memcmp(f.data(), "CTMF", 4) != 0) throw em::FormatError("CMF: Kennung CTMF fehlt");
    const size_t instr = em::le16(f, 6), music = em::le16(f, 8), count = em::le16(f, 0x24);
    if (instr < 0x28 || instr + count * 16 > music || music >= f.size()) throw em::FormatError("CMF: Blöcke passen nicht zusammen");
    Cmf c;
    c.header.assign(f.begin(), f.begin() + long(instr));
    for (size_t i = 0; i < count; ++i) {
        std::array<uint8_t, 16> a{};
        std::copy_n(f.begin() + long(instr + i * 16), 16, a.begin());
        c.instruments.push_back(a);
    }
    c.between.assign(f.begin() + long(instr + count * 16), f.begin() + long(music));
    size_t at = music;
    uint8_t prev = 0;
    for (;;) {
        CmfEvent e;
        const size_t n = read_varlen(f, at, e.delta);
        e.delta_raw.assign(f.begin() + long(at), f.begin() + long(at + n));
        at += n;
        if (at >= f.size()) throw em::FormatError("CMF: Musikblock ohne Ende-Ereignis");
        if (f[at] & 0x80) {
            e.status = f[at++];
            e.explicit_status = true;
        } else {
            if (!prev) throw em::FormatError("CMF: Running Status ohne vorherigen Status");
            e.status = prev;
            e.explicit_status = false;
        }
        prev = e.status;
        size_t len = 0;
        if (e.status < 0xF0) {
            len = (e.type() == 0xC || e.type() == 0xD) ? 1 : 2;
            if (at + len > f.size()) throw em::FormatError("CMF: Ereignis abgeschnitten");
            e.data.assign(f.begin() + long(at), f.begin() + long(at + len));
            at += len;
        } else if (e.status == 0xFF) {
            if (at >= f.size()) throw em::FormatError("CMF: Meta-Ereignis abgeschnitten");
            uint32_t plen = 0;
            const size_t ln = read_varlen(f, at + 1, plen);
            const size_t total = 1 + ln + plen;
            if (at + total > f.size()) throw em::FormatError("CMF: Meta-Ereignis abgeschnitten");
            e.data.assign(f.begin() + long(at), f.begin() + long(at + total));
            at += total;
        } else if (e.status == 0xF0 || e.status == 0xF7) {
            uint32_t plen = 0;
            const size_t ln = read_varlen(f, at, plen);
            const size_t total = ln + plen;
            if (at + total > f.size()) throw em::FormatError("CMF: SysEx abgeschnitten");
            e.data.assign(f.begin() + long(at), f.begin() + long(at + total));
            at += total;
        } else {
            len = e.status == 0xF2 ? 2 : e.status == 0xF3 ? 1 : 0;
            if (at + len > f.size()) throw em::FormatError("CMF: Ereignis abgeschnitten");
            e.data.assign(f.begin() + long(at), f.begin() + long(at + len));
            at += len;
        }
        const bool end = e.is_end();
        c.events.push_back(std::move(e));
        if (end) break;
    }
    c.tail.assign(f.begin() + long(at), f.end());
    return c;
}

Bytes serialize_cmf(const Cmf& c) {
    Bytes out = c.header;
    for (const auto& a : c.instruments) out.insert(out.end(), a.begin(), a.end());
    out.insert(out.end(), c.between.begin(), c.between.end());
    uint8_t prev = 0;
    for (const CmfEvent& e : c.events) {
        const Bytes d = e.delta_raw.empty() ? encode_varlen(e.delta) : e.delta_raw;
        out.insert(out.end(), d.begin(), d.end());
        if (e.explicit_status || e.status != prev) out.push_back(e.status);
        prev = e.status;
        out.insert(out.end(), e.data.begin(), e.data.end());
    }
    out.insert(out.end(), c.tail.begin(), c.tail.end());
    return out;
}

} // namespace bmp
