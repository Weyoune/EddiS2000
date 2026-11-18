// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_all_doc.hpp"

#include <algorithm>
#include <cstring>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {
namespace {

constexpr size_t kHeader = 72, kTrailer = 8;

uint8_t expand(unsigned v, int bits) { return uint8_t((v << (8 - bits)) | (v >> (2 * bits - 8))); }

} // namespace

bool Bm98AllDoc::load() {
    files_.clear();
    std::error_code ec;
    if (!fs::is_directory(dir_, ec)) {
        status_ = "Der Ordner FASTGFX fehlt";
        return false;
    }
    std::vector<fs::path> paths;
    for (const auto& e : fs::directory_iterator(dir_, ec)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (e.is_regular_file(ec) && ext == ".all") paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    size_t skipped = 0;
    for (const auto& p : paths) {
        try {
            em::Bytes d = em::read_file(p);
            if (d.size() < kHeader + kTrailer || std::memcmp(d.data(), "ALLF", 4) != 0) throw em::FormatError("keine ALLF-Datei");
            size_t w = em::le32(d, 4), h = em::le32(d, 8), frame = em::le32(d, 0x44);
            if (w == 0 || h == 0 || w > 4096 || h > 4096 || frame != w * h * 2) throw em::FormatError("kein unkomprimiertes Blatt");
            size_t body = d.size() - kHeader - kTrailer;
            if (body == 0 || body % frame != 0) throw em::FormatError("Dateigröße passt nicht zu ganzen Bildern");
            File f;
            f.name = p.filename().string();
            f.w = int(w);
            f.h = int(h);
            f.frames = body / frame;
            f.orig = d;
            f.data = std::move(d);
            files_.push_back(std::move(f));
        } catch (const std::exception&) {
            ++skipped;
        }
    }
    status_ = std::to_string(files_.size()) + " Blätter in FASTGFX" + (skipped ? ", " + std::to_string(skipped) + " übersprungen" : "");
    return true;
}

bool Bm98AllDoc::dirty() const {
    for (size_t i = 0; i < files_.size(); ++i)
        if (changed(i)) return true;
    return false;
}

bool Bm98AllDoc::save() {
    size_t n = 0;
    try {
        for (auto& f : files_) {
            if (f.data == f.orig) continue;
            safe_write(dir_ / f.name, f.data);
            f.orig = f.data;
            ++n;
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    status_ = std::to_string(n) + " Blätter gespeichert";
    return true;
}

std::vector<uint8_t> Bm98AllDoc::export_bgra(size_t fi, size_t frame) const {
    const File& f = files_.at(fi);
    std::vector<uint8_t> out(size_t(f.w) * size_t(f.h) * 4);
    const size_t at = kHeader + frame * size_t(f.w) * size_t(f.h) * 2;
    for (size_t k = 0; k < size_t(f.w) * size_t(f.h); ++k) {
        unsigned v = f.data.at(at + k * 2) | f.data.at(at + k * 2 + 1) << 8;
        out[k * 4] = expand(v & 31, 5);
        out[k * 4 + 1] = expand((v >> 5) & 63, 6);
        out[k * 4 + 2] = expand((v >> 11) & 31, 5);
        out[k * 4 + 3] = v == kKey ? 0 : 255;
    }
    return out;
}

bool Bm98AllDoc::import_bgra(size_t fi, size_t frame, const uint8_t* bgra, int w, int h) {
    if (fi >= files_.size() || frame >= files_[fi].frames || w <= 0 || h <= 0) {
        status_ = "Ungültiges Bild";
        return false;
    }
    File& f = files_[fi];
    const size_t at = kHeader + frame * size_t(f.w) * size_t(f.h) * 2;
    for (int y = 0; y < f.h; ++y)
        for (int x = 0; x < f.w; ++x) {
            const uint8_t* s = bgra + (size_t(y * h / f.h) * size_t(w) + size_t(x * w / f.w)) * 4;
            unsigned v = s[3] < 128 ? kKey : ((s[2] >> 3) << 11 | (s[1] >> 2) << 5 | (s[0] >> 3));
            if (s[3] >= 128 && v == kKey) v = 0x07E1;  // an opaque pixel must not become the key colour
            size_t o = at + (size_t(y) * size_t(f.w) + size_t(x)) * 2;
            f.data[o] = uint8_t(v);
            f.data[o + 1] = uint8_t(v >> 8);
        }
    status_ = "Bild ersetzt (auf die Größe des Originals gebracht, durchsichtige Stellen = Schlüsselfarbe)";
    return true;
}

} // namespace eddi
