// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bm98_font.hpp"

namespace bm98 {

FontFile decode_font(const Bytes& d) {
    if (d.size() < 0x30A + 3) throw em::FormatError("FNT: Datei zu kurz");
    FontFile f;
    f.magic.assign(d.begin(), d.begin() + 4);
    f.palette.assign(d.begin() + 4, d.begin() + 0x304);
    f.first = d[0x304];
    f.last = d[0x305];
    if (f.last < f.first) throw em::FormatError("FNT: Zeichenbereich ungültig");
    f.height = em::le16(d, 0x306);
    f.extra = em::le16(d, 0x308);
    const size_t n = f.count();
    size_t at = 0x30A;
    if (at + 3 * n + 2 > d.size()) throw em::FormatError("FNT: Tabellen abgeschnitten");
    for (size_t i = 0; i < n; ++i) f.x.push_back(em::le16(d, at + 2 * i));
    at += 2 * n;
    f.widths.assign(d.begin() + long(at), d.begin() + long(at + n));
    at += n;
    f.strip_width = em::le16(d, at);
    at += 2;
    const size_t px = size_t(f.strip_width) * size_t(f.height);
    if (f.height <= 0 || f.strip_width <= 0 || at + px + 1 != d.size()) throw em::FormatError("FNT: Dateigröße passt nicht zum Bild");
    f.pixels.assign(d.begin() + long(at), d.begin() + long(at + px));
    f.trailer = d[at + px];
    for (size_t i = 0; i < n; ++i)
        if (size_t(f.x[i]) + f.widths[i] > size_t(f.strip_width)) throw em::FormatError("FNT: Zeichen liegt außerhalb des Bildes");
    return f;
}

Bytes encode_font(const FontFile& f) {
    Bytes out = f.magic;
    out.insert(out.end(), f.palette.begin(), f.palette.end());
    out.push_back(uint8_t(f.first));
    out.push_back(uint8_t(f.last));
    for (int v : {f.height, f.extra}) {
        out.push_back(uint8_t(v));
        out.push_back(uint8_t(v >> 8));
    }
    for (uint16_t v : f.x) {
        out.push_back(uint8_t(v));
        out.push_back(uint8_t(v >> 8));
    }
    out.insert(out.end(), f.widths.begin(), f.widths.end());
    out.push_back(uint8_t(f.strip_width));
    out.push_back(uint8_t(f.strip_width >> 8));
    out.insert(out.end(), f.pixels.begin(), f.pixels.end());
    out.push_back(f.trailer);
    return out;
}

} // namespace bm98
