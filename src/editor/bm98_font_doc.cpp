// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_font_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

bm98::Bytes Bm98FontDoc::effective_palette(const bm98::FontFile& f) {
    bm98::Bytes p = f.palette;
    if (std::all_of(p.begin(), p.end(), [](uint8_t b) { return b == 0; })) p[3] = p[4] = p[5] = 255;
    return p;
}

bool Bm98FontDoc::load() {
    files_.clear();
    std::error_code ec;
    if (!fs::is_directory(dir_, ec)) {
        status_ = "Der Ordner FONT fehlt";
        return false;
    }
    std::vector<fs::path> paths;
    for (const auto& e : fs::directory_iterator(dir_, ec)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (e.is_regular_file(ec) && ext == ".fnt") paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    size_t bad = 0;
    for (const auto& p : paths) {
        try {
            File f;
            f.path = p;
            f.name = p.filename().string();
            f.original_bytes = em::read_file(p);
            f.font = bm98::decode_font(f.original_bytes);
            if (bm98::encode_font(f.font) != f.original_bytes) throw em::FormatError("nicht umkehrbar");
            f.orig = f.font;
            files_.push_back(std::move(f));
        } catch (const std::exception&) {
            ++bad;
        }
    }
    status_ = std::to_string(files_.size()) + " Schriften in FONT" + (bad ? ", " + std::to_string(bad) + " nicht lesbar" : "");
    return true;
}

bool Bm98FontDoc::dirty() const {
    for (size_t i = 0; i < files_.size(); ++i)
        if (changed(i)) return true;
    return false;
}

bool Bm98FontDoc::save() {
    size_t n = 0;
    try {
        for (auto& f : files_) {
            if (f.font.pixels == f.orig.pixels) continue;
            bm98::Bytes out = bm98::encode_font(f.font);
            if (bm98::decode_font(out).pixels != f.font.pixels) throw WriteError("Kodierung stimmt nicht");
            safe_write(f.path, out);
            f.original_bytes = out;
            f.orig = f.font;
            ++n;
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    status_ = std::to_string(n) + " Schriften gespeichert";
    return true;
}

std::vector<int> Bm98FontDoc::used_colors(size_t f) const {
    std::vector<bool> seen(256, false);
    for (uint8_t v : files_.at(f).orig.pixels) seen[v] = true;
    std::vector<int> out;
    for (int i = 0; i < 256; ++i)
        if (seen[size_t(i)]) out.push_back(i);
    return out;
}

uint32_t Bm98FontDoc::color(size_t f, int i) const {
    const bm98::Bytes p = effective_palette(files_.at(f).font);
    return uint32_t(p.at(size_t(i) * 3)) << 16 | uint32_t(p.at(size_t(i) * 3 + 1)) << 8 | p.at(size_t(i) * 3 + 2);
}

bool Bm98FontDoc::set_glyph_pixel(size_t f, int ch, int x, int y, int index) {
    auto& font = files_.at(f).font;
    if (ch == 32) return false;  // the space shares its columns with the next glyph in some fonts
    if (ch < font.first || ch > font.last || x < 0 || y < 0 || y >= font.height || x >= glyph_w(f, ch)) return false;
    const auto used = used_colors(f);
    if (std::find(used.begin(), used.end(), index) == used.end()) return false;
    font.pixels[size_t(y) * size_t(font.strip_width) + size_t(glyph_x(f, ch) + x)] = uint8_t(index);
    return true;
}

std::vector<uint8_t> Bm98FontDoc::strip_bgra(size_t f) const {
    const auto& font = files_.at(f).font;
    std::vector<uint8_t> out(font.pixels.size() * 4);
    const bm98::Bytes pal = effective_palette(font);
    for (size_t k = 0; k < font.pixels.size(); ++k) {
        const uint8_t* c = &pal[size_t(font.pixels[k]) * 3];
        out[k * 4] = c[2];
        out[k * 4 + 1] = c[1];
        out[k * 4 + 2] = c[0];
        out[k * 4 + 3] = 255;
    }
    return out;
}

bool Bm98FontDoc::import_strip_bgra(size_t f, const uint8_t* bgra, int w, int h) {
    if (f >= files_.size() || w <= 0 || h <= 0) {
        status_ = "Ungültiges Bild";
        return false;
    }
    auto& font = files_[f].font;
    const auto used = used_colors(f);
    const bm98::Bytes pal = effective_palette(font);
    for (int y = 0; y < font.height; ++y)
        for (int x = 0; x < font.strip_width; ++x) {
            const uint8_t* s = bgra + (size_t(y * h / font.height) * size_t(w) + size_t(x * w / font.strip_width)) * 4;
            int best = used.front(), bd = 1 << 30;
            for (int c : used) {
                const uint8_t* p = &pal[size_t(c) * 3];
                int dr = s[2] - p[0], dg = s[1] - p[1], db = s[0] - p[2];
                int dd = dr * dr + dg * dg + db * db;
                if (dd < bd) bd = dd, best = c;
            }
            font.pixels[size_t(y) * size_t(font.strip_width) + size_t(x)] = uint8_t(best);
        }
    status_ = "Schrift ersetzt (auf die Palette der Schrift gebracht)";
    return true;
}

} // namespace eddi
