// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_all_doc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {
namespace {

uint8_t expand(unsigned v, int bits) { return uint8_t((v << (8 - bits)) | (v >> (2 * bits - 8))); }

} // namespace

const std::vector<std::string>& Bm98AllDoc::folders() {
    static const std::vector<std::string> f = {"WAPPEN", "FASTGFX", "GRAFIK", "GRAFIK (ALPHA-Überlagerungen)", "GRAFIK (Rohbilder)", "SPBILDER (Spielerbilder)", "GRAFIK (Kacheln ALPHA0, 50, 51)"};
    return f;
}

bool Bm98AllDoc::load(size_t folder) {
    // keep edited pictures of other folders out of this simple model: the caller saves or discards before switching
    files_.clear();
    containers_.clear();
    if (folder >= folders().size()) return false;
    if (folder >= 4) return load_raw(folder);  // 4 raw pictures, 5 SPPIC.BIN, 6 ALPHA tiles
    const bool overlays = folder == 3;
    fs::path dir = root_ / (overlays ? "GRAFIK" : folders()[folder]);
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        status_ = folders()[folder] + " gibt es in diesem Spiel nicht";
        return false;
    }
    std::vector<fs::path> paths;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        std::string stem = e.path().stem().string();
        std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        const bool alpha = stem.rfind("alpha", 0) == 0 && ext == ".img";
        const bool tiles = stem == "alpha0" || stem == "alpha50" || stem == "alpha51";  // these are tile files (folder 6), not overlays
        if (e.is_regular_file(ec) && (overlays ? (alpha && !tiles) : (ext == ".all" || (ext == ".img" && !alpha)))) paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        std::ifstream in(p, std::ios::binary);
        unsigned char head[12] = {};
        in.read(reinterpret_cast<char*>(head), 12);
        bool magic_ok = in.gcount() >= 12 && std::memcmp(head, overlays ? "IMAG" : "ALLF", 4) == 0;
        if (!magic_ok && overlays) {  // ALPHA41.IMG has no header: the game reads it raw (5 planes of 640 x 480)
            int rw = 0, rh = 0;
            std::error_code sec;
            magic_ok = bm98::imag_size(std::atoi(p.filename().string().c_str() + 5), rw, rh) && fs::file_size(p, sec) == 5u * size_t(rw) * size_t(rh);
        }
        if (!magic_ok) continue;
        File f;
        f.imag_kind = overlays;
        f.path = p;
        f.name = p.filename().string();
        if (overlays) {
            f.size_known = bm98::imag_size(std::atoi(f.name.c_str() + 5), f.w, f.h);
        } else {
            f.w = int(head[4] | head[5] << 8 | head[6] << 16);
            f.h = int(head[8] | head[9] << 8 | head[10] << 16);
        }
        files_.push_back(std::move(f));
    }
    status_ = std::to_string(files_.size()) + " Bilddateien in " + folders()[folder];
    return true;
}

bool Bm98AllDoc::ensure(size_t i) {
    File& f = files_.at(i);
    if (f.raw_item) return true;
    if (f.tried) return f.ok;
    f.tried = true;
    try {
        f.original = em::read_file(f.path);
        if (f.imag_kind) {
            f.imag = std::make_unique<bm98::ImagPicture>(bm98::decode_imag(f.original, f.size_known ? f.w : 0, f.size_known ? f.h : 0));
            if (!f.size_known) {
                // size not in the game's table: show it with a plausible 4:3 shape (display only, such files are not edited)
                const long wh = long(f.imag->width);
                long best = 1;
                for (long w = 1; w <= wh; ++w)
                    if (wh % w == 0 && std::labs(w * 3 - long(std::sqrt(double(wh) * 4.0 / 3.0) * 3)) < std::labs(best * 3 - long(std::sqrt(double(wh) * 4.0 / 3.0) * 3))) best = w;
                f.imag->width = int(best);
                f.imag->height = int(wh / best);
            }
            f.w = f.imag->width;
            f.h = f.imag->height;
        } else {
            f.pic = std::make_unique<bm98::AllfPicture>(bm98::decode_allf(f.original));
        }
        f.ok = true;
    } catch (const std::exception& e) {
        status_ = f.name + ": " + e.what();
        f.ok = false;
    }
    return f.ok;
}

bool Bm98AllDoc::readable(size_t i) { return ensure(i); }
bool Bm98AllDoc::editable(size_t i) {
    if (!ensure(i)) return false;
    if (files_[i].raw_item) return true;
    return files_[i].imag_kind ? files_[i].size_known : files_[i].pic->rgb565.present;
}

bool Bm98AllDoc::changed(size_t i) const {
    const File& f = files_.at(i);
    if (f.raw_item) {
        const Container& k = containers_[size_t(f.container)];
        const long n = long(f.w) * f.h * (f.eight ? 1 : 2);
        if (!std::equal(k.data.begin() + long(f.off16), k.data.begin() + long(f.off16) + n, k.orig.begin() + long(f.off16))) return true;
        return f.off15 >= 0 && !std::equal(k.data.begin() + f.off15, k.data.begin() + f.off15 + n, k.orig.begin() + f.off15);
    }
    if (f.imag) return f.imag->changed();
    return f.ok && f.pic && (f.pic->rgb565.changed() || f.pic->rgb555.changed());
}

bool Bm98AllDoc::dirty() const {
    for (size_t i = 0; i < files_.size(); ++i)
        if (changed(i)) return true;
    return false;
}

bool Bm98AllDoc::save() {
    size_t n = 0;
    try {
        for (Container& k : containers_) {  // raw pictures live in container files: write each changed container once
            if (k.data == k.orig) continue;
            if (k.imag) {  // packed IMAG container: encode again, read it back, then write
                bm98::ImagPicture p = k.tmpl;
                p.data = k.data;
                p.original_data = k.orig;
                bm98::Bytes out = bm98::encode_imag(p, k.file_bytes);
                bm98::ImagPicture check = bm98::decode_imag(out, 0, 0);
                if (check.data != k.data) throw WriteError("Kodierung stimmt nicht");
                safe_write(k.path, out);
                k.file_bytes = out;
                k.tmpl = std::move(check);
            } else {
                safe_write(k.path, k.data);
            }
            k.orig = k.data;
            ++n;
        }
        for (size_t i = 0; i < files_.size(); ++i) {
            if (!changed(i)) continue;
            File& f = files_[i];
            if (f.imag) {
                bm98::Bytes out = bm98::encode_imag(*f.imag, f.original);
                bm98::ImagPicture check = bm98::decode_imag(out, f.imag->width, f.imag->height);  // must read back with the same data
                if (check.data != f.imag->data) throw WriteError("Kodierung stimmt nicht");
                safe_write(f.path, out);
                f.original = out;
                f.imag = std::make_unique<bm98::ImagPicture>(std::move(check));
                ++n;
                continue;
            }
            bm98::Bytes out = bm98::encode_allf(*f.pic);
            bm98::AllfPicture check = bm98::decode_allf(out);  // must read back with the same pixels
            if (check.rgb565.pixels != f.pic->rgb565.pixels || check.rgb555.pixels != f.pic->rgb555.pixels) throw WriteError("Kodierung stimmt nicht");
            safe_write(f.path, out);
            f.original = out;
            f.pic = std::make_unique<bm98::AllfPicture>(std::move(check));
            ++n;
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    status_ = std::to_string(n) + " Bilddateien gespeichert";
    return true;
}

std::vector<uint8_t> Bm98AllDoc::export_bgra(size_t i) {
    if (!ensure(i)) return {};
    if (files_[i].raw_item) {
        const File& f = files_[i];
        const bm98::Bytes& d = containers_[size_t(f.container)].data;
        std::vector<uint8_t> out(size_t(f.w) * size_t(f.h) * 4);
        if (f.eight) {  // levels 0..15 are shown stretched to 0..255, larger values as they are
            uint8_t mx = 0;
            for (size_t k = 0; k < size_t(f.w) * size_t(f.h); ++k) mx = std::max(mx, d[f.off16 + k]);
            for (size_t k = 0; k < size_t(f.w) * size_t(f.h); ++k) {
                const unsigned v = d[f.off16 + k];
                const uint8_t g = mx <= 15 ? uint8_t(v * 17) : uint8_t(v);
                out[k * 4] = out[k * 4 + 1] = out[k * 4 + 2] = g;
                out[k * 4 + 3] = 255;
            }
            return out;
        }
        for (size_t k = 0; k < size_t(f.w) * size_t(f.h); ++k) {
            unsigned v = d[f.off16 + k * 2] | d[f.off16 + k * 2 + 1] << 8;
            out[k * 4] = expand(v & 31, 5);
            out[k * 4 + 1] = expand((v >> 5) & 63, 6);
            out[k * 4 + 2] = expand((v >> 11) & 31, 5);
            out[k * 4 + 3] = 255;
        }
        return out;
    }
    if (files_[i].imag) {  // colour from the RGB565 plane, opaque (the alpha plane is a blend level, not shown)
        bm98::ImagPicture& m = *files_[i].imag;
        const size_t n = size_t(m.width) * size_t(m.height);
        const uint8_t* px = m.rgb565();
        std::vector<uint8_t> out(n * 4);
        for (size_t k = 0; k < n; ++k) {
            unsigned v = px[k * 2] | px[k * 2 + 1] << 8;
            out[k * 4] = expand(v & 31, 5);
            out[k * 4 + 1] = expand((v >> 5) & 63, 6);
            out[k * 4 + 2] = expand((v >> 11) & 31, 5);
            out[k * 4 + 3] = 255;
        }
        return out;
    }
    const bm98::AllfPicture& p = *files_[i].pic;
    const size_t n = size_t(p.width) * size_t(p.height);
    std::vector<uint8_t> out(n * 4);
    if (p.rgb565.present || p.rgb555.present) {
        const bool is565 = p.rgb565.present;
        const bm98::Bytes& px = is565 ? p.rgb565.pixels : p.rgb555.pixels;
        for (size_t k = 0; k < n; ++k) {
            unsigned v = px[k * 2] | px[k * 2 + 1] << 8;
            if (is565) {
                out[k * 4] = expand(v & 31, 5);
                out[k * 4 + 1] = expand((v >> 5) & 63, 6);
                out[k * 4 + 2] = expand((v >> 11) & 31, 5);
                out[k * 4 + 3] = v == kKey ? 0 : 255;
            } else {
                out[k * 4] = expand(v & 31, 5);
                out[k * 4 + 1] = expand((v >> 5) & 31, 5);
                out[k * 4 + 2] = expand((v >> 10) & 31, 5);
                out[k * 4 + 3] = v == 0x03E0 ? 0 : 255;
            }
        }
    } else {
        for (size_t k = 0; k < n; ++k) {
            const uint8_t* c = p.palette.size() >= 768 ? &p.palette[size_t(p.indexed.pixels[k]) * 3] : nullptr;
            // palette entries are VGA style 6 bit values when none exceeds 63
            out[k * 4] = c ? c[2] : p.indexed.pixels[k];
            out[k * 4 + 1] = c ? c[1] : p.indexed.pixels[k];
            out[k * 4 + 2] = c ? c[0] : p.indexed.pixels[k];
            out[k * 4 + 3] = 255;
        }
    }
    return out;
}

bool Bm98AllDoc::import_bgra(size_t i, const uint8_t* bgra, int w, int h) {
    if (i >= files_.size() || !editable(i) || w <= 0 || h <= 0) {
        status_ = "Dieses Bild lässt sich nicht bearbeiten (kein 16-Bit-Bild)";
        return false;
    }
    if (files_[i].raw_item) {
        File& f = files_[i];
        bm98::Bytes& d = containers_[size_t(f.container)].data;
        if (f.eight) {  // grey value -> level: 0..15 when the original uses only those, else 0..255
            uint8_t mx = 0;
            for (size_t k = 0; k < size_t(f.w) * size_t(f.h); ++k) mx = std::max(mx, containers_[size_t(f.container)].orig[f.off16 + k]);
            for (int y = 0; y < f.h; ++y)
                for (int x = 0; x < f.w; ++x) {
                    const uint8_t* s = bgra + (size_t(y * h / f.h) * size_t(w) + size_t(x * w / f.w)) * 4;
                    const int lum = (s[2] * 30 + s[1] * 59 + s[0] * 11) / 100;
                    d[f.off16 + size_t(y) * size_t(f.w) + size_t(x)] = uint8_t(mx <= 15 ? (lum + 8) / 17 : lum);
                }
            status_ = "Bild ersetzt (Graustufen als Stufen)";
            return true;
        }
        for (int y = 0; y < f.h; ++y)
            for (int x = 0; x < f.w; ++x) {
                const uint8_t* s = bgra + (size_t(y * h / f.h) * size_t(w) + size_t(x * w / f.w)) * 4;
                unsigned v = (s[2] >> 3) << 11 | (s[1] >> 2) << 5 | (s[0] >> 3);
                if (f.key0) v = s[3] < 128 ? 0 : (v ? v : 0x0001);  // transparent pixels are 0, an opaque one must not become 0
                const size_t o = size_t(y) * size_t(f.w) + size_t(x);
                d[f.off16 + o * 2] = uint8_t(v);
                d[f.off16 + o * 2 + 1] = uint8_t(v >> 8);
                if (f.off15 >= 0) {
                    unsigned c = bm98::rgb565_to_555(uint16_t(v));
                    d[size_t(f.off15) + o * 2] = uint8_t(c);
                    d[size_t(f.off15) + o * 2 + 1] = uint8_t(c >> 8);
                }
            }
        status_ = "Bild ersetzt (auf die Größe des Originals gebracht)";
        return true;
    }
    if (files_[i].imag) {
        bm98::ImagPicture& m = *files_[i].imag;
        uint8_t* c565 = m.rgb565();
        uint8_t* c555 = m.rgb555();
        for (int y = 0; y < m.height; ++y)
            for (int x = 0; x < m.width; ++x) {
                const uint8_t* s = bgra + (size_t(y * h / m.height) * size_t(w) + size_t(x * w / m.width)) * 4;
                unsigned v = (s[2] >> 3) << 11 | (s[1] >> 2) << 5 | (s[0] >> 3);
                const size_t o = (size_t(y) * size_t(m.width) + size_t(x)) * 2;
                c565[o] = uint8_t(v);
                c565[o + 1] = uint8_t(v >> 8);
                unsigned c = bm98::rgb565_to_555(uint16_t(v));
                c555[o] = uint8_t(c);
                c555[o + 1] = uint8_t(c >> 8);
            }
        status_ = "Bild ersetzt (Farbebenen; die Alpha-Ebene bleibt)";
        return true;
    }
    bm98::AllfPicture& p = *files_[i].pic;
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x) {
            const uint8_t* s = bgra + (size_t(y * h / p.height) * size_t(w) + size_t(x * w / p.width)) * 4;
            unsigned v = s[3] < 128 ? kKey : ((s[2] >> 3) << 11 | (s[1] >> 2) << 5 | (s[0] >> 3));
            if (s[3] >= 128 && v == kKey) v = 0x07E1;  // an opaque pixel must not become the key colour
            const size_t o = (size_t(y) * size_t(p.width) + size_t(x)) * 2;
            p.rgb565.pixels[o] = uint8_t(v);
            p.rgb565.pixels[o + 1] = uint8_t(v >> 8);
            if (p.rgb555.present) {
                unsigned c = bm98::rgb565_to_555(uint16_t(v));
                p.rgb555.pixels[o] = uint8_t(c);
                p.rgb555.pixels[o + 1] = uint8_t(c >> 8);
            }
        }
    status_ = "Bild ersetzt (auf die Größe des Originals gebracht, durchsichtige Stellen = Schlüsselfarbe)";
    return true;
}

// Raw pictures of the files that are not ALLF/IMAG: layouts as read by the game (BM98.EXE):
//   HAND.IMG    5 pictures 60 x 54, RGB565 only (sub_498BB9: offset 6480 * n)
//   KARTEN.IMG  114 x 23, RGB565 at 0 and the RGB555 copy at 5244 (the two sub_40DC84 calls of the card drawing)
//   SPKO0.IMG   160 x 90, RGB565 then RGB555 (a goalkeeper photo; no code using this file name was found)
//   STADION.IMG table of u32 offsets (ends where the offset equals the file size, then junk), each entry u32 w, u32 h, RGB565, RGB555 (sub_4C5A37)
//   WAPPEN\WAPPEN.IMG  131 small crests 56 x 56 (lists, name bars, statistics page), stored as pairs: RGB555 then RGB565 (12544 bytes per crest), 0 = transparent
//   SPBILDER\SPPIC.BIN  2600 portraits 40 x 46 RGB565, 3680 bytes each (seek 3680 * (player % 2599))
bool Bm98AllDoc::load_raw(size_t folder) {
    auto add_container = [&](const fs::path& p) -> int {
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) return -1;
        Container k;
        k.path = p;
        k.data = em::read_file(p);
        k.orig = k.data;
        containers_.push_back(std::move(k));
        return int(containers_.size()) - 1;
    };
    auto add_item = [&](int c, const std::string& name, int w, int h, size_t off16, long off15, bool eight = false) {
        const bm98::Bytes& d = containers_[size_t(c)].data;
        const size_t n = size_t(w) * size_t(h) * (eight ? 1 : 2);
        if (off16 + n > d.size() || (off15 >= 0 && size_t(off15) + n > d.size())) return;
        File f;
        f.raw_item = true;
        f.tried = f.ok = true;
        f.container = c;
        f.path = containers_[size_t(c)].path;
        f.name = name;
        f.w = w;
        f.h = h;
        f.off16 = off16;
        f.off15 = off15;
        files_.push_back(std::move(f));
    };
    // IMAG files that hold tiles: unpacked data and items inside it
    auto add_imag_container = [&](const fs::path& p) -> int {
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) return -1;
        Container k;
        k.path = p;
        k.file_bytes = em::read_file(p);
        k.tmpl = bm98::decode_imag(k.file_bytes, 0, 0);  // unknown picture size: only the unpacked data is used
        k.data = k.tmpl.data;
        k.orig = k.data;
        k.imag = true;
        containers_.push_back(std::move(k));
        return int(containers_.size()) - 1;
    };
    auto add_eight = [&](int c, const std::string& name, int w, int h, size_t off) {
        const size_t before = files_.size();
        add_item(c, name, w, h, off, -1, true);
        if (files_.size() > before) files_.back().eight = true;
    };
    try {
        if (folder == 6) {
            // ALPHA0.IMG (64 x 64 tiles): two 8 bit masks, then two button pictures as RGB565 + RGB555 pairs; ALPHA50.IMG: two 8 bit 98 x 320 strips;
            // ALPHA51.IMG: one 8 bit 20 x 20 picture (offsets as in the game's loaders sub_4A030E, sub_4A18BF, sub_48E9DB)
            if (int c = add_imag_container(root_ / "GRAFIK" / "ALPHA0.IMG"); c >= 0) {
                add_eight(c, "ALPHA0 Maske 0", 64, 64, 0);
                add_eight(c, "ALPHA0 Maske 1", 64, 64, 4096);
                add_item(c, "ALPHA0 Knopf A", 64, 64, 0x2000, 0x4000);
                add_item(c, "ALPHA0 Knopf B", 64, 64, 0x6000, 0x8000);
            }
            if (int c = add_imag_container(root_ / "GRAFIK" / "ALPHA50.IMG"); c >= 0) {
                add_eight(c, "ALPHA50 Streifen 0", 98, 320, 0);
                add_eight(c, "ALPHA50 Streifen 1", 98, 320, 31360);
            }
            if (int c = add_imag_container(root_ / "GRAFIK" / "ALPHA51.IMG"); c >= 0) add_eight(c, "ALPHA51", 20, 20, 0);
            status_ = std::to_string(files_.size()) + " Kacheln (ALPHA0, ALPHA50, ALPHA51)";
            return !files_.empty();
        }
        if (folder == 5) {
            int c = add_container(root_ / "SPBILDER" / "SPPIC.BIN");
            if (c < 0) {
                status_ = "SPBILDER\\SPPIC.BIN gibt es in diesem Spiel nicht";
                return false;
            }
            const size_t n = containers_[size_t(c)].data.size() / 3680;
            for (size_t i = 0; i < n; ++i) add_item(c, "Spieler " + std::to_string(i), 40, 46, i * 3680, -1);
            status_ = std::to_string(files_.size()) + " Spielerbilder (40 x 46)";
            return true;
        }
        const fs::path dir = root_ / "GRAFIK";
        if (int c = add_container(dir / "HAND.IMG"); c >= 0)
            for (size_t i = 0; i < containers_[size_t(c)].data.size() / 6480; ++i) add_item(c, "HAND " + std::to_string(i), 60, 54, i * 6480, -1);
        if (int c = add_container(dir / "KARTEN.IMG"); c >= 0) add_item(c, "KARTEN", 114, 23, 0, 5244);
        if (int c = add_container(dir / "SPKO0.IMG"); c >= 0) add_item(c, "SPKO0", 160, 90, 0, 160 * 90 * 2);
        if (int c = add_container(dir / "STADION.IMG"); c >= 0) {
            const bm98::Bytes& d = containers_[size_t(c)].data;
            for (size_t i = 0; i * 4 + 4 <= d.size(); ++i) {
                const size_t off = em::le32(d, i * 4);
                if (off >= d.size() || off < 8 || off + 8 > d.size()) break;  // the table ends with the file size (then junk)
                const size_t w = em::le32(d, off), h = em::le32(d, off + 4);
                if (w == 0 || h == 0 || w > 4096 || h > 4096 || off + 8 + 4 * w * h > d.size()) break;
                add_item(c, "STADION " + std::to_string(i), int(w), int(h), off + 8, long(off + 8 + 2 * w * h));
            }
        }
        if (int c = add_container(root_ / "WAPPEN" / "WAPPEN.IMG"); c >= 0) {
            const size_t n = containers_[size_t(c)].data.size() / 12544;
            for (size_t i = 0; i < n; ++i) {
                add_item(c, "Wappen klein " + std::to_string(i), 56, 56, i * 12544 + 6272, long(i * 12544));
                if (!files_.empty() && files_.back().container == c) files_.back().key0 = true;
            }
        }
        status_ = std::to_string(files_.size()) + " Rohbilder (HAND, KARTEN, SPKO0, STADION, WAPPEN.IMG)";
        return !files_.empty();
    } catch (const std::exception& e) {
        status_ = std::string("Rohbilder nicht lesbar: ") + e.what();
        return false;
    }
}

void Bm98AllDoc::reset(size_t i) {
    File& f = files_.at(i);
    if (f.raw_item) {
        Container& k = containers_[size_t(f.container)];
        const long n = long(f.w) * f.h * (f.eight ? 1 : 2);
        std::copy_n(k.orig.begin() + long(f.off16), n, k.data.begin() + long(f.off16));
        if (f.off15 >= 0) std::copy_n(k.orig.begin() + f.off15, n, k.data.begin() + f.off15);
        return;
    }
    if (f.imag) {
        f.imag->data = f.imag->original_data;
        return;
    }
    if (!f.ok || !f.pic) return;
    f.pic->rgb565.pixels = f.pic->rgb565.original_pixels;
    f.pic->rgb555.pixels = f.pic->rgb555.original_pixels;
}

} // namespace eddi
