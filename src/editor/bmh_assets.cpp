// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmh_assets.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {
namespace {

std::string upper(std::string s) {
    for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

// ---- Palette (M3PC.COL) -----------------------------------------------------------------------------

bool BmhPaletteDoc::load() {
    try {
        original_ = em::read_file(file_);
        colors_ = bmh::decode_colors(original_);
    } catch (const std::exception& e) {
        status_ = std::string("M3PC.COL kann nicht gelesen werden: ") + e.what();
        return false;
    }
    dirty_ = false;
    revision_++;
    status_ = "M3PC.COL geladen";
    return true;
}

bool BmhPaletteDoc::save() {
    try {
        bmh::Bytes out = bmh::encode_colors(colors_, original_);
        safe_write(file_, out);
        original_ = std::move(out);
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    dirty_ = false;
    revision_++;
    status_ = "M3PC.COL gespeichert";
    return true;
}

bool BmhPaletteDoc::set(int i, int r, int g, int b) {
    if (i < 0 || i > 255 || r < 0 || r > 63 || g < 0 || g > 63 || b < 0 || b > 63) {
        status_ = "Farbwerte liegen zwischen 0 und 63";
        return false;
    }
    int v[3] = {r, g, b};
    bool changed = false;
    for (int c = 0; c < 3; ++c) {
        uint8_t& raw = colors_.raw[size_t(i) * 3 + size_t(c)];
        if ((raw & 63) != v[c]) {
            raw = uint8_t((raw & ~63) | v[c]);  // keep the unused high bits
            changed = true;
        }
    }
    if (changed) {
        dirty_ = true;
        revision_++;
    }
    return true;
}

// ---- Images -------------------------------------------------------------------------------------------

const std::vector<ImageEntry>& BmhImageDoc::entries() {
    if (scanned_) return entries_;
    scanned_ = true;
    struct Item { std::string rel; int num; };
    for (const char* dir : {"KB", "W"}) {
        std::error_code ec;
        std::vector<Item> items;
        for (auto& e : fs::directory_iterator(folder_ / dir, ec)) {
            if (!e.is_regular_file()) continue;
            std::string name = e.path().filename().string();
            if (upper(e.path().extension().string()) != ".VGA") continue;
            std::string stem = e.path().stem().string();
            if (stem.empty() || !std::all_of(stem.begin(), stem.end(), [](unsigned char c) { return std::isdigit(c); })) continue;  // skip names with notes
            items.push_back({std::string(dir) + "/" + stem + ".VGA", std::stoi(stem)});
        }
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.num < b.num; });
        for (const Item& it : items) {
            ImageEntry en;
            en.rel = it.rel;
            try {
                bmh::Bytes d = em::read_file(folder_ / it.rel);
                if (d.size() >= 8) {
                    en.width = em::le16(d, 0);
                    en.height = em::le16(d, 2);
                    en.has_palette = d.size() >= 8 + em::le32(d, 4) + 768;
                }
            } catch (const std::exception&) {
            }
            entries_.push_back(en);
        }
    }
    return entries_;
}

bool BmhImageDoc::open(const std::string& rel) {
    try {
        bmh::Bytes d = em::read_file(folder_ / rel);
        file_ = bmh::decode_bmh_vga(d);
    } catch (const std::exception& e) {
        status_ = std::string(rel) + ": " + e.what();
        return false;
    }
    cache_ok_ = false;
    rel_ = rel;
    image_ = file_.image;
    undo_.clear();
    redo_.clear();
    dirty_ = false;
    revision_++;
    status_ = rel + " geladen (" + std::to_string(image_.width) + " x " + std::to_string(image_.height) + ")";
    return true;
}

void BmhImageDoc::revert() {
    if (rel_.empty()) return;
    std::string r = rel_;
    open(r);
}

bool BmhImageDoc::save() {
    if (rel_.empty()) return true;
    try {
        bmh::Bytes out = bmh::encode_bmh_vga(image_, file_.has_palette ? &file_.palette : nullptr);
        bmh::VgaFile check = bmh::decode_bmh_vga(out);  // must read back identically
        if (check.image.pixels != image_.pixels || check.image.width != image_.width) {
            status_ = "Interner Fehler: das Bild liest sich nicht identisch zurück";
            return false;
        }
        safe_write(folder_ / rel_, out);
        file_.image = image_;
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    dirty_ = false;
    revision_++;
    status_ = rel_ + " gespeichert";
    return true;
}

bool BmhImageDoc::read_palette_of(const std::string& rel, std::array<uint8_t, 768>& out) const {
    try {
        bmh::VgaFile f = bmh::decode_bmh_vga(em::read_file(folder_ / rel));
        if (!f.has_palette) return false;
        out = f.palette;
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

bool BmhImageDoc::uses_embedded_palette() const {
    if (source_ == PaletteSource::Standard) return false;
    if (source_ != PaletteSource::Auto) return true;
    if (file_.has_palette) return true;
    int n = 0;
    if (rel_.rfind("KB/", 0) == 0) n = std::atoi(rel_.c_str() + 3);
    return rel_.rfind("KB/", 0) == 0 && ((n >= 40 && n <= 46) || n == 48 || n == 47);
}

const std::array<std::array<uint8_t, 3>, 256>& BmhImageDoc::palette8() const {
    if (cache_ok_ && cache_rev_ == standard_->revision() && cache_rel_ == rel_ && cache_src_ == source_) return cache_;
    for (int i = 0; i < 256; ++i) cache_[size_t(i)] = color8_uncached(i);
    cache_ok_ = true;
    cache_rev_ = standard_->revision();
    cache_rel_ = rel_;
    cache_src_ = source_;
    return cache_;
}

std::array<uint8_t, 3> BmhImageDoc::color8(int index) const { return palette8()[size_t(index) & 255]; }

std::array<uint8_t, 3> BmhImageDoc::color8_uncached(int index) const {
    std::array<uint8_t, 768> pal{};
    bool have = false;
    int n = rel_.rfind("KB/", 0) == 0 ? std::atoi(rel_.c_str() + 3) : -1;
    if (source_ == PaletteSource::Kb128) have = read_palette_of("KB/128.VGA", pal);
    else if (source_ == PaletteSource::Kb131) have = read_palette_of("KB/131.VGA", pal);
    else if (source_ == PaletteSource::Auto) {
        if (file_.has_palette) {
            pal = file_.palette;
            have = true;
        } else if ((n >= 40 && n <= 46) || n == 48) have = read_palette_of("KB/128.VGA", pal);
        else if (n == 47) have = read_palette_of("KB/131.VGA", pal);
    }
    if (have) {
        auto c = [&](int k) { return uint8_t(bmh::Colors::to8(pal[size_t(index) * 3 + size_t(k)])); };
        return {c(0), c(1), c(2)};
    }
    auto c = standard_->colors().rgb8(index);
    return {uint8_t(c[0]), uint8_t(c[1]), uint8_t(c[2])};
}

void BmhImageDoc::begin_stroke() {
    undo_.push_back(image_);
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}

void BmhImageDoc::put(int x, int y, uint8_t c) {
    if (x < 0 || y < 0 || x >= image_.width || y >= image_.height) return;
    uint8_t& p = image_.at(x, y);
    if (p == c) return;
    p = c;
    touch();
}

void BmhImageDoc::line(int x0, int y0, int x1, int y1, uint8_t c) {
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        put(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void BmhImageDoc::rect(int x0, int y0, int x1, int y1, uint8_t c, bool filled) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            if (filled || x == x0 || x == x1 || y == y0 || y == y1) put(x, y, c);
}

void BmhImageDoc::flood(int x, int y, uint8_t c) {
    if (x < 0 || y < 0 || x >= image_.width || y >= image_.height) return;
    uint8_t from = image_.at(x, y);
    if (from == c) return;
    std::vector<std::pair<int, int>> st{{x, y}};
    while (!st.empty()) {
        auto [px, py] = st.back();
        st.pop_back();
        if (px < 0 || py < 0 || px >= image_.width || py >= image_.height || image_.at(px, py) != from) continue;
        image_.at(px, py) = c;
        st.push_back({px + 1, py});
        st.push_back({px - 1, py});
        st.push_back({px, py + 1});
        st.push_back({px, py - 1});
    }
    touch();
}

bool BmhImageDoc::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(image_);
    image_ = undo_.back();
    undo_.pop_back();
    dirty_ = true;
    revision_++;
    return true;
}

bool BmhImageDoc::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(image_);
    image_ = redo_.back();
    redo_.pop_back();
    dirty_ = true;
    revision_++;
    return true;
}

bool BmhImageDoc::import_bgra(const uint8_t* bgra, int w, int h, bool resize) {
    if (rel_.empty()) {
        status_ = "Kein Bild geöffnet";
        return false;
    }
    if ((w != image_.width || h != image_.height) && !resize) {
        status_ = "Die Größe passt nicht (" + std::to_string(w) + " x " + std::to_string(h) + ")";
        return false;
    }
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        status_ = "Ungültige Bildgröße";
        return false;
    }
    std::array<std::array<uint8_t, 3>, 256> pal;
    for (int i = 0; i < 256; ++i) pal[size_t(i)] = color8(i);
    begin_stroke();
    bmh::Image next(w, h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = bgra + (size_t(y) * size_t(w) + size_t(x)) * 4;
            if (p[3] < 128) {
                next.at(x, y) = 0;
                continue;
            }
            int best = 0, bd = 1 << 30;
            for (int i = 0; i < 256; ++i) {
                int dr = pal[size_t(i)][0] - p[2], dg = pal[size_t(i)][1] - p[1], db = pal[size_t(i)][2] - p[0];
                int d = dr * dr + dg * dg + db * db;
                if (d < bd) { bd = d; best = i; }
            }
            next.at(x, y) = uint8_t(best);
        }
    image_ = std::move(next);
    touch();
    return true;
}

std::vector<uint8_t> BmhImageDoc::export_bgra() const {
    std::vector<uint8_t> out(image_.pixels.size() * 4);
    for (size_t i = 0; i < image_.pixels.size(); ++i) {
        auto c = color8(image_.pixels[i]);
        out[i * 4] = c[2], out[i * 4 + 1] = c[1], out[i * 4 + 2] = c[0], out[i * 4 + 3] = 255;
    }
    return out;
}

// ---- Sounds -------------------------------------------------------------------------------------------

bool BmhSoundDoc::load() {
    banks_.clear();
    for (const char* n : {"2000", "2001", "2002", "2003"}) {
        fs::path p = folder_ / "S" / n;
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) continue;
        try {
            Entry e;
            e.name = n;
            e.bank = bmh::decode_sound_bank(em::read_file(p));
            banks_.push_back(std::move(e));
        } catch (const std::exception& ex) {
            status_ = std::string("S\\") + n + ": " + ex.what();
            return false;
        }
    }
    revision_++;
    status_ = std::to_string(banks_.size()) + " Klangdateien geladen";
    return !banks_.empty();
}

bool BmhSoundDoc::dirty() const {
    return std::any_of(banks_.begin(), banks_.end(), [](const Entry& e) { return e.dirty; });
}

bool BmhSoundDoc::save() {
    for (Entry& e : banks_) {
        if (!e.dirty) continue;
        try {
            bmh::Bytes out = bmh::encode_sound_bank(e.bank);
            bmh::SoundBank check = bmh::decode_sound_bank(out);  // must read back
            if (check.samples.size() != e.bank.samples.size()) return fail("Interner Fehler beim Prüfen von S\\" + e.name);
            safe_write(folder_ / "S" / e.name, out);
            e.bank.bytes = std::move(out);
            e.dirty = false;
        } catch (const std::exception& ex) {
            return fail("S\\" + e.name + ": " + ex.what());
        }
    }
    revision_++;
    status_ = "Klangdateien gespeichert";
    return true;
}

std::vector<SoundEntry> BmhSoundDoc::entries() const {
    std::vector<SoundEntry> out;
    for (const Entry& e : banks_)
        for (size_t i = 0; i < e.bank.samples.size(); ++i) out.push_back({e.name, i, e.bank.samples[i].rate, e.bank.samples[i].pcm.size()});
    return out;
}

int BmhSoundDoc::find(const std::string& name) const {
    for (size_t i = 0; i < banks_.size(); ++i)
        if (banks_[i].name == name) return int(i);
    return -1;
}

bmh::Bytes BmhSoundDoc::wav(const std::string& bank, size_t index) const {
    int b = find(bank);
    if (b < 0 || index >= banks_[size_t(b)].bank.samples.size()) return {};
    return bmh::make_wav(banks_[size_t(b)].bank.samples[index]);
}

bool BmhSoundDoc::import_wav(const std::string& bank, size_t index, const bmh::Bytes& w) {
    int b = find(bank);
    if (b < 0 || index >= banks_[size_t(b)].bank.samples.size()) return fail("Sample nicht gefunden");
    Entry& e = banks_[size_t(b)];
    if (!e.bank.contiguous) return fail("Diese Klangdatei kann nicht neu zusammengesetzt werden");
    bmh::SoundBank next = e.bank;
    try {
        next.samples[index].pcm = bmh::pcm_from_wav(w, next.samples[index].rate);
        (void)bmh::encode_sound_bank(next);  // throws if the 16-bit offsets overflow
    } catch (const std::exception& ex) {
        return fail(ex.what());
    }
    e.bank = std::move(next);
    e.dirty = true;
    revision_++;
    status_ = "Sample importiert";
    return true;
}

} // namespace eddi
