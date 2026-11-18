// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bmp_pic.hpp"

namespace bmp {
namespace {

Bytes rle_decode(const Bytes& d, size_t at, size_t end, size_t out_size) {
    Bytes out;
    out.reserve(out_size);
    while (true) {
        if (at >= end) throw em::FormatError("Bild: Datenstrom ohne Endemarke");
        const uint8_t c = d[at++];
        if (c == 0x80) break;
        if (c < 0x80) {
            const size_t n = size_t(c) + 1;
            if (at + n > end) throw em::FormatError("Bild: Datenstrom abgeschnitten");
            out.insert(out.end(), d.begin() + long(at), d.begin() + long(at + n));
            at += n;
        } else {
            if (at >= end) throw em::FormatError("Bild: Datenstrom abgeschnitten");
            out.insert(out.end(), size_t(c & 0x7F) + 1, d[at++]);
        }
        if (out.size() > out_size) throw em::FormatError("Bild: mehr Pixel als Breite mal Höhe");
    }
    if (out.size() != out_size) throw em::FormatError("Bild: Pixelzahl passt nicht zu Breite mal Höhe");
    return out;
}

} // namespace

Picture decode_picture(const Bytes& f) {
    if (f.size() < 7) throw em::FormatError("Bild: Datei zu kurz");
    Picture p;
    p.width = em::le16(f, 0);
    p.height = em::le16(f, 2);
    const size_t packed = em::le16(f, 4);
    if (p.width <= 0 || p.height <= 0 || 6 + packed > f.size()) throw em::FormatError("Bild: Kopf passt nicht zur Dateigröße");
    p.pixels = rle_decode(f, 6, 6 + packed, size_t(p.width) * size_t(p.height));
    p.tail.assign(f.begin() + long(6 + packed), f.end());
    return p;
}

Bytes encode_picture(const Picture& p) {
    const Bytes& s = p.pixels;
    const size_t n = s.size();
    auto at = [&](size_t i) -> int { return i < n ? s[i] : -1; };  // the game's packer may look one byte past the end: it never equals a pixel here
    Bytes rle;
    size_t i = 0, count = n;
    if (n == 0) throw em::FormatError("Bild: leer");
    for (;;) {
        const size_t hdr = rle.size();
        rle.push_back(0);
        int run = 0;
        bool literal = true;
        if (at(i) == at(i + 1)) {
            count -= 1;
            if (count == 0) {
                count = 1;  // last byte: emitted as a literal
            } else {
                literal = false;
                const uint8_t v = s[i];
                rle.push_back(v);
                for (;;) {
                    ++i;
                    ++run;
                    --count;
                    if (count == 0) {
                        rle.push_back(0x80);
                        rle[hdr] = uint8_t(run | 0x80);
                        goto done;
                    }
                    if (run == 0x7f || at(i + 1) != v) break;
                }
                rle[hdr] = uint8_t(run | 0x80);
                ++i;
                continue;
            }
        }
        if (literal) {
            int cnt = 0;
            for (;;) {
                rle.push_back(s[i++]);
                ++cnt;
                --count;
                if (count == 0) {
                    rle.push_back(0x80);
                    rle[hdr] = uint8_t(cnt - 1);
                    goto done;
                }
                if (cnt == 0x80 || at(i) == at(i + 1)) break;
            }
            rle[hdr] = uint8_t(cnt - 1);
        }
    }
done:
    Bytes out;
    auto put16 = [&](size_t v) {
        out.push_back(uint8_t(v));
        out.push_back(uint8_t(v >> 8));
    };
    put16(size_t(p.width));
    put16(size_t(p.height));
    put16(rle.size());
    out.insert(out.end(), rle.begin(), rle.end());
    out.insert(out.end(), p.tail.begin(), p.tail.end());
    return out;
}

Palettes decode_pal(const Bytes& f) {
    if (f.size() < 2304) throw em::FormatError("PAL: Datei zu kurz");
    Palettes pal{};
    for (int p = 0; p < 3; ++p)
        for (int e = 0; e < 256; ++e) {
            const uint8_t* c = &f[size_t(p) * 768 + size_t(e) * 3];
            auto scale = [](int v) { return uint32_t((v & 63) * 255 / 63); };
            pal.color[p][e] = scale(c[0]) << 16 | scale(c[1]) << 8 | scale(c[2]);
        }
    return pal;
}

uint32_t photo_color(int i) {
    static const unsigned grey[16] = {0x0, 0x8, 0x4, 0xC, 0x2, 0xA, 0x6, 0xE, 0x1, 0x9, 0x5, 0xD, 0x3, 0xB, 0x7, 0xF};
    const uint32_t g = (grey[i & 15] * 4) * 255 / 63;  // 4 bit word -> 6 bit DAC value -> 8 bit
    return g << 16 | g << 8 | g;
}

} // namespace bmp
