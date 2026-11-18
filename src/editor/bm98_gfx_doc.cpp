// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_gfx_doc.hpp"

#include <algorithm>
#include <fstream>

namespace fs = std::filesystem;

namespace eddi {

bool Bm98GfxDoc::load() {
    try {
        data_ = em::read_file(file_);
        if (data_.size() < 8) throw em::FormatError("Datei zu kurz");
        uint32_t table = em::le32(data_, 0);
        if (table % 4 != 0 || table < 8 || table > data_.size()) throw em::FormatError("Tabellengröße ungültig");
        size_t slots = table / 4, n = 0;
        // the table has room for 4000 entries but only the first ones are used (the rest is zero); the first unused entry is the end of the file
        while (n < slots && em::le32(data_, n * 4) != 0 && em::le32(data_, n * 4) < data_.size()) ++n;
        if (n == 0) throw em::FormatError("keine Bilder");
        offsets_.clear();
        w_.clear();
        h_.clear();
        for (size_t i = 0; i < n; ++i) {
            uint32_t off = em::le32(data_, i * 4);
            uint32_t end = i + 1 < n ? em::le32(data_, (i + 1) * 4) : uint32_t(data_.size());
            if (off < table || off + 8 > data_.size() || end < off + 8 || end > data_.size()) throw em::FormatError("Bildverweis ungültig");
            uint32_t w = em::le32(data_, off), h = em::le32(data_, off + 4);
            if (w == 0 || h == 0 || w > 16384 || h > 16384 || uint64_t(w) * h * 2 + 8 != uint64_t(end - off)) throw em::FormatError("Bildgröße passt nicht zum Block " + std::to_string(i));
            offsets_.push_back(off);
            w_.push_back(w);
            h_.push_back(h);
        }
    } catch (const std::exception& e) {
        status_ = std::string("GFX.BIN: ") + e.what();
        return false;
    }
    dirty_flag_.assign(offsets_.size(), 0);
    dirty_blocks_.clear();
    undo_.clear();
    redo_.clear();
    revision_++;
    status_ = "GFX.BIN geladen: " + std::to_string(offsets_.size()) + " Bilder";
    return true;
}

bool Bm98GfxDoc::changed(size_t i) const { return i < dirty_flag_.size() && dirty_flag_[i]; }

void Bm98GfxDoc::mark(size_t i) {
    if (!dirty_flag_[i]) {
        dirty_flag_[i] = 1;
        dirty_blocks_.push_back(i);
    }
    revision_++;
}

uint32_t Bm98GfxDoc::pixel(size_t i, int x, int y) const {
    if (i >= count() || x < 0 || y < 0 || x >= width(i) || y >= height(i)) return 0;
    const uint8_t* p = px(i) + (size_t(y) * w_[i] + size_t(x)) * 2;
    return from565(uint16_t(p[0] | p[1] << 8));
}

Bm98GfxDoc::Snap Bm98GfxDoc::snapshot(size_t i) const { return {i, em::Bytes(px(i), px(i) + bytes_of(i))}; }

void Bm98GfxDoc::begin_stroke(size_t i) {
    if (i >= count()) return;
    undo_.push_back(snapshot(i));
    if (undo_.size() > 40) undo_.erase(undo_.begin());  // pictures are up to 600 KB each
    redo_.clear();
}

void Bm98GfxDoc::put(size_t i, int x, int y, uint32_t rgb) {
    if (i >= count() || x < 0 || y < 0 || x >= width(i) || y >= height(i)) return;
    uint8_t* p = px(i) + (size_t(y) * w_[i] + size_t(x)) * 2;
    uint16_t v = to565(rgb);
    if (p[0] == (v & 255) && p[1] == (v >> 8)) return;
    p[0] = uint8_t(v);
    p[1] = uint8_t(v >> 8);
    mark(i);
}

void Bm98GfxDoc::flood(size_t i, int x, int y, uint32_t rgb) {
    if (i >= count() || x < 0 || y < 0 || x >= width(i) || y >= height(i)) return;
    auto at = [&](int xx, int yy) { return uint16_t(px(i)[(size_t(yy) * w_[i] + size_t(xx)) * 2] | px(i)[(size_t(yy) * w_[i] + size_t(xx)) * 2 + 1] << 8); };
    uint16_t from = at(x, y), to = to565(rgb);
    if (from == to) return;
    std::vector<std::pair<int, int>> st{{x, y}};
    while (!st.empty()) {
        auto [cx, cy] = st.back();
        st.pop_back();
        if (cx < 0 || cy < 0 || cx >= width(i) || cy >= height(i) || at(cx, cy) != from) continue;
        uint8_t* p = px(i) + (size_t(cy) * w_[i] + size_t(cx)) * 2;
        p[0] = uint8_t(to);
        p[1] = uint8_t(to >> 8);
        st.push_back({cx + 1, cy});
        st.push_back({cx - 1, cy});
        st.push_back({cx, cy + 1});
        st.push_back({cx, cy - 1});
    }
    mark(i);
}

bool Bm98GfxDoc::undo() {
    if (undo_.empty()) return false;
    Snap s = std::move(undo_.back());
    undo_.pop_back();
    redo_.push_back(snapshot(s.block));
    std::copy(s.px.begin(), s.px.end(), px(s.block));
    mark(s.block);
    return true;
}

bool Bm98GfxDoc::redo() {
    if (redo_.empty()) return false;
    Snap s = std::move(redo_.back());
    redo_.pop_back();
    undo_.push_back(snapshot(s.block));
    std::copy(s.px.begin(), s.px.end(), px(s.block));
    mark(s.block);
    return true;
}

bool Bm98GfxDoc::import_bgra(size_t i, const uint8_t* bgra, int w, int h) {
    if (i >= count() || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        status_ = "Ungültiges Bild";
        return false;
    }
    begin_stroke(i);
    for (int y = 0; y < height(i); ++y)
        for (int x = 0; x < width(i); ++x) {
            const uint8_t* p = bgra + (size_t(y * h / height(i)) * size_t(w) + size_t(x * w / width(i))) * 4;
            if (p[3] < 128) continue;
            put(i, x, y, uint32_t(p[2]) << 16 | uint32_t(p[1]) << 8 | p[0]);
        }
    mark(i);
    return true;
}

std::vector<uint8_t> Bm98GfxDoc::export_bgra(size_t i) const {
    std::vector<uint8_t> out;
    if (i >= count()) return out;
    out.resize(size_t(width(i)) * size_t(height(i)) * 4);
    for (int y = 0; y < height(i); ++y)
        for (int x = 0; x < width(i); ++x) {
            uint32_t c = pixel(i, x, y);
            size_t o = (size_t(y) * size_t(width(i)) + size_t(x)) * 4;
            out[o] = uint8_t(c), out[o + 1] = uint8_t(c >> 8), out[o + 2] = uint8_t(c >> 16), out[o + 3] = 255;
        }
    return out;
}

bool Bm98GfxDoc::reset(size_t i) {
    if (i >= count() || !changed(i)) return false;
    try {
        std::ifstream f(file_, std::ios::binary);
        f.seekg(offsets_[i] + 8);
        em::Bytes b(bytes_of(i));
        f.read(reinterpret_cast<char*>(b.data()), std::streamsize(b.size()));
        if (!f) throw std::runtime_error("lesen");
        begin_stroke(i);
        std::copy(b.begin(), b.end(), px(i));
    } catch (const std::exception&) {
        status_ = "Das Bild konnte nicht aus der Datei gelesen werden";
        return false;
    }
    mark(i);
    return true;
}

bool Bm98GfxDoc::save() {
    if (dirty_blocks_.empty()) return true;
    std::error_code ec;
    fs::path bak = file_;
    bak += ".bak";
    if (!fs::exists(bak, ec)) {
        fs::copy_file(file_, bak, ec);
        if (ec) {
            status_ = "Die Sicherungskopie GFX.BIN.bak konnte nicht angelegt werden (Platz?)";
            return false;
        }
    }
    std::fstream f(file_, std::ios::binary | std::ios::in | std::ios::out);
    if (!f) {
        status_ = "GFX.BIN kann nicht zum Schreiben geöffnet werden";
        return false;
    }
    for (size_t i : dirty_blocks_) {
        f.seekp(offsets_[i] + 8);
        f.write(reinterpret_cast<const char*>(px(i)), std::streamsize(bytes_of(i)));
    }
    f.flush();
    if (!f) {
        status_ = "Schreiben in GFX.BIN fehlgeschlagen";
        return false;
    }
    size_t n = dirty_blocks_.size();
    std::fill(dirty_flag_.begin(), dirty_flag_.end(), 0);
    dirty_blocks_.clear();
    revision_++;
    status_ = "GFX.BIN gespeichert (" + std::to_string(n) + " Bilder)";
    return true;
}

} // namespace eddi
