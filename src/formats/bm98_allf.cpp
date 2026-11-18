// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bm98_allf.hpp"

#include <algorithm>
#include <cstring>

namespace bm98 {
namespace {

void put32(Bytes& b, size_t at, uint32_t v) {
    for (int k = 0; k < 4; ++k) b.at(at + size_t(k)) = uint8_t(v >> (8 * k));
}

void push32(Bytes& b, uint32_t v) {
    for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k)));
}

} // namespace

Bytes unpack_backward(const Bytes& P, size_t out_size, size_t literal_tail) {
    Bytes D(out_size, 0);
    long s = long(P.size()) - 1, d = long(out_size) - 1;
    auto rd = [&]() -> int { return s >= 0 && s < long(P.size()) ? P[size_t(s--)] : (s--, 0); };
    auto copy = [&](long src, long len) {
        if (src >= long(out_size) || d - len + 1 < 0) throw em::FormatError("ALLF: Kopierbefehl außerhalb des Bildes");
        for (long k = 0; k < len; ++k) D[size_t(d--)] = D[size_t(src--)];
    };
    if (literal_tail > P.size() || literal_tail > out_size) throw em::FormatError("ALLF: ungültiger Kopf");
    for (size_t k = 0; k < literal_tail; ++k) D[size_t(d--)] = P[size_t(s--)];
    int al = rd();
    while (s >= 0) {
        for (;;) {
            if (al & 0x80) {
                if (al == 0xFF) {
                    int b1 = rd(), b2 = rd();
                    long off = (long(b2) << 2) | long(uint8_t(int8_t(b1) >> 5));  // sar cl,5 of the game
                    long len = (b1 & 0x1F) + 2;
                    len += rd();
                    len += long(rd()) << 8;
                    al = rd();
                    copy(d + off + len, len);
                    break;
                }
                long n = (al & 0x7F) + 1;
                if (d - n + 1 < 0 || s - n + 1 < 0) throw em::FormatError("ALLF: Literal außerhalb des Bildes");
                for (long k = 0; k < n; ++k) D[size_t(d--)] = P[size_t(s--)];
                if (s < 0) goto done;
                al = rd();
                continue;
            }
            long off = (long(rd()) << 2) | (al >> 5);
            long len = (al & 0x1F) + 2;
            al = rd();
            copy(d + off + len, len);
            break;
        }
    }
done:
    if (d != -1) throw em::FormatError("ALLF: entpackte Größe stimmt nicht");
    return D;
}

Bytes pack_backward(const Bytes& D) {
    // Tokens are produced in decoding order (the end of the picture first), then the byte order is reversed.
    Bytes rd;  // bytes in the order the decoder reads them
    const long m = long(D.size());
    long d = m - 1;
    Bytes lit;  // pending literals in decode order
    auto flush = [&]() {
        size_t at = 0;
        while (at < lit.size()) {
            size_t n = std::min<size_t>(127, lit.size() - at);  // 128 would give the control byte 0xFF, which means a long copy
            rd.push_back(uint8_t(0x80 | (n - 1)));
            rd.insert(rd.end(), lit.begin() + long(at), lit.begin() + long(at + n));
            at += n;
        }
        lit.clear();
    };
    while (d >= 0) {
        // best copy: D[x] = D[x + dist] for x in (d-len, d], dist = off + len, off 0..1023, len >= 2
        long best_len = 0, best_dist = 0;
        const long max_dist = std::min<long>(m - 1 - d, 1023 + 65535 + 33);
        for (long dist = 2; dist <= std::min<long>(max_dist, 1100); ++dist) {
            long len = 0;
            while (len < dist && d - len >= 0 && len < 65535 + 33 && D[size_t(d - len)] == D[size_t(d - len + dist)]) ++len;
            if (len < 2) continue;
            if (dist - len > 1023) continue;  // offset = dist - len must fit 10 bits
            if (len > best_len) best_len = len, best_dist = dist;
        }
        if (best_len >= 3) {
            flush();
            long len = best_len, off = best_dist - best_len;
            if (len <= 33) {
                rd.push_back(uint8_t(((off & 3) << 5) | (len - 2)));
                rd.push_back(uint8_t(off >> 2));
            } else {
                long rest = len - 2 - 31;  // length = (b1 & 31) + 2 + b3 + b4 * 256, take b1 & 31 = 31 first
                rd.push_back(0xFF);
                rd.push_back(uint8_t(((off & 3) << 5) | 31));
                rd.push_back(uint8_t(off >> 2));
                rd.push_back(uint8_t(rest & 0xFF));
                rd.push_back(uint8_t(rest >> 8));
            }
            d -= len;
        } else {
            lit.push_back(D[size_t(d)]);
            --d;
        }
    }
    flush();
    std::reverse(rd.begin(), rd.end());
    return rd;
}

uint16_t rgb565_to_555(uint16_t v) { return uint16_t(((v >> 1) & 0x7FE0) | (v & 0x1F)); }

AllfPicture decode_allf(const Bytes& f) {
    if (f.size() < 0x40 || std::memcmp(f.data(), "ALLF", 4) != 0) throw em::FormatError("keine ALLF-Datei");
    AllfPicture pic;
    pic.width = int(em::le32(f, 4));
    pic.height = int(em::le32(f, 8));
    if (pic.width <= 0 || pic.height <= 0 || pic.width > 8192 || pic.height > 8192) throw em::FormatError("ALLF: Größe unplausibel");
    pic.header.assign(f.begin(), f.begin() + 0x40);
    const size_t px = size_t(pic.width) * size_t(pic.height);
    auto read_image = [&](size_t word, size_t bytes_per_px, AllfImage& img) {
        uint32_t off = em::le32(f, 0x0C + word * 4);
        if (off == 0xFFFFFFFFu) return;
        if (size_t(off) + 8 > f.size()) throw em::FormatError("ALLF: Bildadresse außerhalb der Datei");
        uint32_t mode = em::le32(f, off), v34 = em::le32(f, off + 4);
        size_t body = size_t(off) + 8;
        if (body + v34 > f.size()) throw em::FormatError("ALLF: Bild reicht über das Dateiende");
        const size_t want = px * bytes_per_px;
        if (mode == 0) {
            if (v34 < want) throw em::FormatError("ALLF: rohes Bild zu kurz");
            img.pixels.assign(f.begin() + long(body), f.begin() + long(body + want));
        } else if (mode == 1) {
            if (v34 < 24) throw em::FormatError("ALLF: gepacktes Bild zu kurz");
            uint32_t h0 = em::le32(f, body), h1 = em::le32(f, body + 4), h2 = em::le32(f, body + 8), h3 = em::le32(f, body + 12);
            if (h1 != want || 24 + size_t(h2) > v34) throw em::FormatError("ALLF: Packkopf passt nicht");
            Bytes packed(f.begin() + long(body + 24), f.begin() + long(body + 24 + h2));
            if (24 + size_t(h2) < v34) {  // checksum behind the data
                uint32_t sum = h1 + h0 + v34 + h2 + h3;
                for (uint8_t b : packed) sum += b;
                if (body + 24 + h2 + 4 > f.size() || em::le32(f, body + 24 + h2) != sum) throw em::FormatError("ALLF: Prüfsumme stimmt nicht");
            }
            img.pixels = unpack_backward(packed, want, h0);
            img.packed = true;
        } else {
            throw em::FormatError("ALLF: unbekannte Bildart");
        }
        img.present = true;
        img.original_pixels = img.pixels;
        img.block.assign(f.begin() + long(off), f.begin() + long(body + v34));
    };
    read_image(1, 2, pic.rgb565);
    read_image(2, 2, pic.rgb555);
    read_image(3, 1, pic.indexed);
    uint32_t po = em::le32(f, 0x0C + 4 * 4);
    if (po != 0xFFFFFFFFu) {
        if (size_t(po) + 768 > f.size()) throw em::FormatError("ALLF: Palette außerhalb der Datei");
        pic.palette.assign(f.begin() + long(po), f.begin() + long(po + 768));
    }
    if (!pic.rgb565.present && !pic.rgb555.present && !pic.indexed.present) throw em::FormatError("ALLF: kein Bild");
    return pic;
}

Bytes encode_allf(const AllfPicture& pic) {
    Bytes out = pic.header;
    auto write_image = [&](size_t word, const AllfImage& img, size_t bytes_per_px) {
        if (!img.present) return;
        put32(out, 0x0C + word * 4, uint32_t(out.size()));
        if (!img.changed()) {
            out.insert(out.end(), img.block.begin(), img.block.end());
            return;
        }
        if (img.pixels.size() != size_t(pic.width) * size_t(pic.height) * bytes_per_px) throw em::FormatError("ALLF: Bildgröße stimmt nicht");
        if (!img.packed) {
            push32(out, 0);
            push32(out, uint32_t(img.pixels.size()));
            out.insert(out.end(), img.pixels.begin(), img.pixels.end());
            return;
        }
        Bytes packed = pack_backward(img.pixels);
        // keep the unknown header words h3..h5 of the original block
        uint32_t h3 = img.block.size() >= 8 + 16 ? em::le32(img.block, 8 + 12) : 0;
        const uint32_t h0 = 0, h1 = uint32_t(img.pixels.size()), h2 = uint32_t(packed.size()), v34 = 24 + h2 + 4;
        push32(out, 1);
        push32(out, v34);
        push32(out, h0);
        push32(out, h1);
        push32(out, h2);
        push32(out, h3);
        push32(out, 0);
        push32(out, 0);
        out.insert(out.end(), packed.begin(), packed.end());
        uint32_t sum = h1 + h0 + v34 + h2 + h3;
        for (uint8_t b : packed) sum += b;
        push32(out, sum);
    };
    // images in the order of the original offsets (16 bit, 15 bit, 8 bit), the palette last
    write_image(1, pic.rgb565, 2);
    write_image(2, pic.rgb555, 2);
    write_image(3, pic.indexed, 1);
    if (!pic.palette.empty()) {
        put32(out, 0x0C + 4 * 4, uint32_t(out.size()));
        out.insert(out.end(), pic.palette.begin(), pic.palette.end());
    }
    return out;
}

} // namespace bm98

namespace bm98 {

bool imag_size(int n, int& w, int& h) {
    struct E { int file, w, h; };
    static const E table[] = {
        {2, 80, 96}, {3, 80, 96}, {5, 80, 80}, {4, 64, 80}, {6, 56, 72}, {7, 56, 72}, {9, 56, 72}, {8, 56, 72}, {10, 96, 18}, {11, 320, 32},
        {12, 64, 32}, {13, 218, 286}, {14, 218, 286},  // files 15..22 are 34 x 34 in the game table but the data of 15..19 does not fit: left out, shown with a guessed shape
        
        {23, 64, 60}, {24, 64, 60}, {25, 64, 64}, {26, 64, 64}, {28, 200, 144}, {29, 640, 480}, {30, 64, 48},
        {31, 436, 311}, {32, 32, 64}, {33, 256, 100}, {34, 259, 119}, {35, 260, 100}, {36, 118, 248}, {37, 320, 32}, {38, 272, 34},
        {39, 336, 32}, {40, 218, 132}, {41, 640, 480}, {42, 640, 480}};
    for (const E& e : table)
        if (e.file == n) return w = e.w, h = e.h, true;
    return false;
}

ImagPicture decode_imag(const Bytes& f, int width, int height) {
    const bool signature = f.size() >= 4 && std::memcmp(f.data(), "IMAG", 4) == 0;
    if (!signature && width > 0 && height > 0 && f.size() == 5 * size_t(width) * size_t(height)) {
        ImagPicture raw;  // the game reads a file without the IMAG signature as raw data (ALPHA41.IMG)
        raw.headerless = true;
        raw.width = width;
        raw.height = height;
        raw.data = f;
        raw.original_data = f;
        return raw;
    }
    if (f.size() < 9 || !signature) throw em::FormatError("keine IMAG-Datei");
    if (size_t(em::le32(f, 4)) + 9 != f.size()) throw em::FormatError("IMAG: Längenfeld passt nicht zur Dateigröße");
    ImagPicture pic;
    Bytes data;
    if (f[8]) {
        if (f.size() < 9 + 24) throw em::FormatError("IMAG: Kopf abgeschnitten");
        uint32_t h0 = em::le32(f, 9), h1 = em::le32(f, 13), h2 = em::le32(f, 17);
        if (size_t(h2) + 9 + 24 > f.size() || h1 > (64u << 20)) throw em::FormatError("IMAG: Packkopf passt nicht");
        pic.skipped.assign(f.begin() + 21, f.begin() + 33);
        Bytes packed(f.begin() + 33, f.begin() + long(33 + size_t(h2)));
        data = unpack_backward(packed, h1, h0);
        pic.packed = true;
    } else {
        data.assign(f.begin() + 9, f.end());
    }
    if (width <= 0 || height <= 0) {  // unknown size: the data size gives w * h
        width = int(data.size() / 5);
        height = 1;
    }
    if (data.size() != 5 * size_t(width) * size_t(height)) throw em::FormatError("IMAG: Datengröße passt nicht zur Bildgröße");
    pic.width = width;
    pic.height = height;
    pic.data = data;
    pic.original_data = std::move(data);
    return pic;
}

Bytes encode_imag(const ImagPicture& pic, const Bytes& original) {
    if (!pic.changed()) return original;
    if (pic.headerless) return pic.data;
    Bytes out = {'I', 'M', 'A', 'G'};
    Bytes body;
    if (pic.packed) {
        Bytes packed = pack_backward(pic.data);
        push32(body, 0);
        push32(body, uint32_t(pic.data.size()));
        push32(body, uint32_t(packed.size()));
        Bytes skip = pic.skipped.size() == 12 ? pic.skipped : Bytes(12, 0);
        body.insert(body.end(), skip.begin(), skip.end());
        body.insert(body.end(), packed.begin(), packed.end());
    } else {
        body = pic.data;
    }
    push32(out, uint32_t(body.size()));  // the size field is the file size minus the 9 byte header
    out.push_back(pic.packed ? 1 : 0);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

} // namespace bm98
