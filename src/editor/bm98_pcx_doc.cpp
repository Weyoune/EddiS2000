// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_pcx_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

PcxImage decode_pcx(const em::Bytes& d) {
    if (d.size() < 128 + 769 || d[0] != 0x0A || d[2] != 1 || d[3] != 8 || d[65] != 1) throw em::FormatError("Kein 8-Bit-PCX mit einer Ebene");
    PcxImage img;
    int x0 = em::le16(d, 4), y0 = em::le16(d, 6), x1 = em::le16(d, 8), y1 = em::le16(d, 10);
    img.width = x1 - x0 + 1;
    img.height = y1 - y0 + 1;
    size_t bpl = em::le16(d, 66);
    if (img.width <= 0 || img.height <= 0 || img.width > 2048 || img.height > 2048 || bpl < size_t(img.width)) throw em::FormatError("PCX: Größe unplausibel");
    if (d[d.size() - 769] != 0x0C) throw em::FormatError("PCX: Palette fehlt");
    img.header.assign(d.begin(), d.begin() + 128);
    img.palette.assign(d.end() - 768, d.end());
    img.pixels.assign(size_t(img.width) * size_t(img.height), 0);
    size_t at = 128, end = d.size() - 769;
    for (int y = 0; y < img.height; ++y) {
        size_t x = 0;
        while (x < bpl) {
            if (at >= end) throw em::FormatError("PCX: Daten zu kurz");
            uint8_t c = d[at++];
            size_t run = 1;
            if ((c & 0xC0) == 0xC0) {
                run = c & 0x3F;
                if (at >= end) throw em::FormatError("PCX: Daten zu kurz");
                c = d[at++];
            }
            for (size_t k = 0; k < run && x < bpl; ++k, ++x)
                if (x < size_t(img.width)) img.pixels[size_t(y) * size_t(img.width) + x] = c;
        }
    }
    return img;
}

em::Bytes encode_pcx(const PcxImage& img) {
    em::Bytes out = img.header;
    const size_t bpl = em::le16(img.header, 66);
    for (int y = 0; y < img.height; ++y) {
        // one scan line, padded to bytes per line; runs never cross lines
        std::vector<uint8_t> line(bpl, 0);
        std::copy_n(img.pixels.begin() + long(size_t(y) * size_t(img.width)), img.width, line.begin());
        for (size_t x = 0; x < bpl;) {
            size_t run = 1;
            while (x + run < bpl && line[x + run] == line[x] && run < 63) ++run;
            if (run > 1 || line[x] >= 0xC0) out.push_back(uint8_t(0xC0 | run));
            out.push_back(line[x]);
            x += run;
        }
    }
    out.push_back(0x0C);
    out.insert(out.end(), img.palette.begin(), img.palette.end());
    return out;
}

bool Bm98PcxDoc::load() {
    names_.clear();
    imgs_.clear();
    orig_.clear();
    std::error_code ec;
    if (!fs::is_directory(dir_, ec)) {
        status_ = "Der Ordner MANAGER fehlt";
        return false;
    }
    std::vector<fs::path> paths;
    for (const auto& e : fs::directory_iterator(dir_, ec)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (e.is_regular_file(ec) && ext == ".pcx") paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        try {
            imgs_.push_back(decode_pcx(em::read_file(p)));
            orig_.push_back(imgs_.back());
            names_.push_back(p.filename().string());
        } catch (const std::exception&) {
        }
    }
    status_ = std::to_string(names_.size()) + " Bilder in MANAGER";
    return true;
}

bool Bm98PcxDoc::dirty() const {
    for (size_t i = 0; i < imgs_.size(); ++i)
        if (changed(i)) return true;
    return false;
}

bool Bm98PcxDoc::save() {
    size_t n = 0;
    try {
        for (size_t i = 0; i < imgs_.size(); ++i) {
            if (!changed(i)) continue;
            em::Bytes out = encode_pcx(imgs_[i]);
            PcxImage check = decode_pcx(out);  // must read back identically
            if (check.pixels != imgs_[i].pixels) throw WriteError("Kodierung stimmt nicht");
            safe_write(dir_ / names_[i], out);
            orig_[i] = imgs_[i];
            ++n;
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    status_ = std::to_string(n) + " Bilder gespeichert";
    return true;
}

std::vector<uint8_t> Bm98PcxDoc::export_bgra(size_t i) const {
    const PcxImage& m = imgs_.at(i);
    std::vector<uint8_t> out(m.pixels.size() * 4);
    for (size_t k = 0; k < m.pixels.size(); ++k) {
        const uint8_t* c = &m.palette[size_t(m.pixels[k]) * 3];
        out[k * 4] = c[2];
        out[k * 4 + 1] = c[1];
        out[k * 4 + 2] = c[0];
        out[k * 4 + 3] = 255;
    }
    return out;
}

bool Bm98PcxDoc::import_bgra(size_t i, const uint8_t* bgra, int w, int h) {
    if (i >= imgs_.size() || w <= 0 || h <= 0) {
        status_ = "Ungültiges Bild";
        return false;
    }
    PcxImage& m = imgs_[i];
    for (int y = 0; y < m.height; ++y)
        for (int x = 0; x < m.width; ++x) {
            const uint8_t* s = bgra + (size_t(y * h / m.height) * size_t(w) + size_t(x * w / m.width)) * 4;
            int best = 0, bd = 1 << 30;
            for (int c = 0; c < 256; ++c) {
                int dr = s[2] - m.palette[size_t(c) * 3], dg = s[1] - m.palette[size_t(c) * 3 + 1], db = s[0] - m.palette[size_t(c) * 3 + 2];
                int dd = dr * dr + dg * dg + db * db;
                if (dd < bd) bd = dd, best = c;
            }
            m.pixels[size_t(y) * size_t(m.width) + size_t(x)] = uint8_t(best);
        }
    status_ = "Bild ersetzt (auf die Größe und die Palette des Originals gebracht)";
    return true;
}

} // namespace eddi
