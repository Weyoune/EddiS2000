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
    static const std::vector<std::string> f = {"WAPPEN", "FASTGFX", "GRAFIK", "GRAFIK (ALPHA-Überlagerungen)"};
    return f;
}

bool Bm98AllDoc::load(size_t folder) {
    // keep edited pictures of other folders out of this simple model: the caller saves or discards before switching
    files_.clear();
    if (folder >= folders().size()) return false;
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
        if (e.is_regular_file(ec) && (overlays ? alpha : (ext == ".all" || (ext == ".img" && !alpha)))) paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        std::ifstream in(p, std::ios::binary);
        unsigned char head[12] = {};
        in.read(reinterpret_cast<char*>(head), 12);
        if (in.gcount() < 12 || std::memcmp(head, overlays ? "IMAG" : "ALLF", 4) != 0) continue;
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
bool Bm98AllDoc::editable(size_t i) { return ensure(i) && (files_[i].imag_kind ? files_[i].size_known : files_[i].pic->rgb565.present); }

bool Bm98AllDoc::changed(size_t i) const {
    const File& f = files_.at(i);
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

void Bm98AllDoc::reset(size_t i) {
    File& f = files_.at(i);
    if (f.imag) {
        f.imag->data = f.imag->original_data;
        return;
    }
    if (!f.ok || !f.pic) return;
    f.pic->rgb565.pixels = f.pic->rgb565.original_pixels;
    f.pic->rgb555.pixels = f.pic->rgb555.original_pixels;
}

} // namespace eddi
