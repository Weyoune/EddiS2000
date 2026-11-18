// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmp_pic_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

bool BmpPicDoc::load() {
    files_.clear();
    std::error_code ec;
    if (!fs::is_directory(dir_, ec)) {
        status_ = "Der Ordner PIC fehlt";
        return false;
    }
    try {
        has_pal_ = fs::is_regular_file(dir_ / "1.PAL", ec);
        if (has_pal_) pal_ = bmp::decode_pal(em::read_file(dir_ / "1.PAL"));
    } catch (const std::exception&) {
        has_pal_ = false;
    }
    for (const auto& e : fs::directory_iterator(dir_, ec)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        if (!e.is_regular_file(ec) || (ext != ".VGA" && ext != ".CP")) continue;
        const std::string stem = e.path().stem().string();
        if (stem.empty() || !std::all_of(stem.begin(), stem.end(), [](unsigned char c) { return std::isdigit(c); })) continue;
        File f;
        f.path = e.path();
        f.id = std::atoi(stem.c_str());
        f.cp = ext == ".CP";
        files_.push_back(std::move(f));
    }
    std::sort(files_.begin(), files_.end(), [](const File& a, const File& b) { return a.cp != b.cp ? a.cp < b.cp : a.id < b.id; });
    status_ = std::to_string(files_.size()) + " Bilder in PIC" + (has_pal_ ? "" : " (PIC\\1.PAL fehlt: Graustufen)");
    return true;
}

bool BmpPicDoc::ensure(size_t i) {
    File& f = files_.at(i);
    if (f.tried) return f.ok;
    f.tried = true;
    try {
        f.original_bytes = em::read_file(f.path);
        f.pic = bmp::decode_picture(f.original_bytes);
        f.orig = f.pic;
        f.ok = true;
    } catch (const std::exception& e) {
        status_ = f.path.filename().string() + ": " + e.what();
    }
    return f.ok;
}

bool BmpPicDoc::readable(size_t i) { return ensure(i); }
int BmpPicDoc::width(size_t i) { return ensure(i) ? files_[i].pic.width : 0; }
int BmpPicDoc::height(size_t i) { return ensure(i) ? files_[i].pic.height : 0; }

bool BmpPicDoc::changed(size_t i) const {
    const File& f = files_.at(i);
    return f.ok && f.pic.pixels != f.orig.pixels;
}

bool BmpPicDoc::dirty() const {
    for (size_t i = 0; i < files_.size(); ++i)
        if (changed(i)) return true;
    return false;
}

int BmpPicDoc::index_of_id(int id, bool cp) const {
    for (size_t i = 0; i < files_.size(); ++i)
        if (files_[i].id == id && files_[i].cp == cp) return int(i);
    return -1;
}

uint32_t BmpPicDoc::color(size_t i, int index) const {
    const File& f = files_.at(i);
    if (!f.cp && f.id >= 200 && f.id <= 229) return bmp::photo_color(index);
    if (has_pal_) return pal_.color[palette_][index & 255];
    const uint32_t g = uint32_t(index & 255);
    return g << 16 | g << 8 | g;
}

int BmpPicDoc::max_index(size_t i) const {
    const File& f = files_.at(i);
    return f.cp ? 254 : (f.id >= 200 ? 15 : 31);
}

int BmpPicDoc::pixel(size_t i, int x, int y) {
    if (!ensure(i)) return 0;
    const bmp::Picture& p = files_[i].pic;
    return x >= 0 && y >= 0 && x < p.width && y < p.height ? p.pixels[size_t(y) * size_t(p.width) + size_t(x)] : 0;
}

bool BmpPicDoc::set_pixel(size_t i, int x, int y, int index) {
    if (!ensure(i)) return false;
    bmp::Picture& p = files_[i].pic;
    if (x < 0 || y < 0 || x >= p.width || y >= p.height || index < 0 || index > max_index(i)) return false;
    p.pixels[size_t(y) * size_t(p.width) + size_t(x)] = uint8_t(index);
    return true;
}

std::vector<uint8_t> BmpPicDoc::export_bgra(size_t i) {
    if (!ensure(i)) return {};
    const bmp::Picture& p = files_[i].pic;
    std::vector<uint8_t> out(p.pixels.size() * 4);
    for (size_t k = 0; k < p.pixels.size(); ++k) {
        const uint32_t c = color(i, p.pixels[k]);
        out[k * 4] = uint8_t(c);
        out[k * 4 + 1] = uint8_t(c >> 8);
        out[k * 4 + 2] = uint8_t(c >> 16);
        out[k * 4 + 3] = 255;
    }
    return out;
}

bool BmpPicDoc::import_bgra(size_t i, const uint8_t* bgra, int w, int h) {
    if (!ensure(i) || w <= 0 || h <= 0) {
        status_ = "Ungültiges Bild";
        return false;
    }
    bmp::Picture& p = files_[i].pic;
    const int top = max_index(i);
    std::vector<uint32_t> pal(size_t(top) + 1);
    for (int c = 0; c <= top; ++c) pal[size_t(c)] = color(i, c);
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x) {
            const uint8_t* s = bgra + (size_t(y * h / p.height) * size_t(w) + size_t(x * w / p.width)) * 4;
            int best = 0, bd = 1 << 30;
            for (int c = 0; c <= top; ++c) {
                const int dr = s[2] - int((pal[size_t(c)] >> 16) & 255), dg = s[1] - int((pal[size_t(c)] >> 8) & 255), db = s[0] - int(pal[size_t(c)] & 255);
                const int dd = dr * dr + dg * dg + db * db;
                if (dd < bd) bd = dd, best = c;
            }
            p.pixels[size_t(y) * size_t(p.width) + size_t(x)] = uint8_t(best);
        }
    status_ = "Bild ersetzt (auf Größe und Palettenfarben 0 bis " + std::to_string(top) + " gebracht)";
    return true;
}

void BmpPicDoc::reset(size_t i) {
    File& f = files_.at(i);
    if (f.ok) f.pic = f.orig;
}

bool BmpPicDoc::save() {
    size_t n = 0;
    try {
        for (size_t i = 0; i < files_.size(); ++i) {
            if (!changed(i)) continue;
            File& f = files_[i];
            bmp::Bytes out = bmp::encode_picture(f.pic);
            if (out.size() > 6 + 65535 || bmp::decode_picture(out).pixels != f.pic.pixels) throw WriteError("Kodierung stimmt nicht");
            safe_write(f.path, out);
            f.original_bytes = out;
            f.orig = f.pic;
            ++n;
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    status_ = std::to_string(n) + " Bilder gespeichert";
    return true;
}

} // namespace eddi
