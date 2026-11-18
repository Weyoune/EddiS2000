// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_all_doc.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {
namespace {

uint8_t expand(unsigned v, int bits) { return uint8_t((v << (8 - bits)) | (v >> (2 * bits - 8))); }

} // namespace

const std::vector<std::string>& Bm98AllDoc::folders() {
    static const std::vector<std::string> f = {"WAPPEN", "FASTGFX", "GRAFIK"};
    return f;
}

bool Bm98AllDoc::load(size_t folder) {
    // keep edited pictures of other folders out of this simple model: the caller saves or discards before switching
    files_.clear();
    if (folder >= folders().size()) return false;
    fs::path dir = root_ / folders()[folder];
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        status_ = folders()[folder] + " gibt es in diesem Spiel nicht";
        return false;
    }
    std::vector<fs::path> paths;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (e.is_regular_file(ec) && ext == ".all") paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        std::ifstream in(p, std::ios::binary);
        unsigned char head[12] = {};
        in.read(reinterpret_cast<char*>(head), 12);
        if (in.gcount() < 12 || std::memcmp(head, "ALLF", 4) != 0) continue;
        File f;
        f.path = p;
        f.name = p.filename().string();
        f.w = int(head[4] | head[5] << 8 | head[6] << 16);
        f.h = int(head[8] | head[9] << 8 | head[10] << 16);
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
        f.pic = std::make_unique<bm98::AllfPicture>(bm98::decode_allf(f.original));
        f.ok = true;
    } catch (const std::exception& e) {
        status_ = f.name + ": " + e.what();
        f.ok = false;
    }
    return f.ok;
}

bool Bm98AllDoc::readable(size_t i) { return ensure(i); }
bool Bm98AllDoc::editable(size_t i) { return ensure(i) && files_[i].pic->rgb565.present; }

bool Bm98AllDoc::changed(size_t i) const {
    const File& f = files_.at(i);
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
    if (!f.ok || !f.pic) return;
    f.pic->rgb565.pixels = f.pic->rgb565.original_pixels;
    f.pic->rgb555.pixels = f.pic->rgb555.original_pixels;
}

} // namespace eddi
