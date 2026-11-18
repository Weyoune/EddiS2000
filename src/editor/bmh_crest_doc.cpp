// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmh_crest_doc.hpp"

#include <algorithm>
#include <cctype>
#include <set>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

void BmhCrestDoc::load_colors() {
    try {
        bmh::Colors c = bmh::decode_colors(em::read_file(folder_ / "M3PC.COL"));
        for (int i = 0; i < 256; ++i) {
            auto v = c.rgb8(i);
            pal_[size_t(i)] = {uint8_t(v[0]), uint8_t(v[1]), uint8_t(v[2])};
        }
    } catch (const std::exception&) {
    }
}

BmhCrestDoc::Atlas* BmhCrestDoc::atlas(int file, bool create) {
    if (file < 0 || file >= kCrestMax / kCrestsPerFile) return nullptr;
    auto it = atlases_.find(file);
    if (it != atlases_.end()) return &it->second;
    Atlas a;
    fs::path p = folder_ / "W" / (std::to_string(file) + ".VGA");
    std::error_code ec;
    if (fs::is_regular_file(p, ec)) {
        try {
            a.image = bmh::decode_bmh_vga(em::read_file(p)).image;
        } catch (const std::exception& e) {
            status_ = p.filename().string() + ": " + e.what();
            return nullptr;
        }
        if (a.image.width != kCrestSize * kCrestsPerFile || a.image.height != kCrestSize) {
            status_ = p.filename().string() + " hat nicht die Größe 304 x 38";
            return nullptr;
        }
    } else if (create) {
        a.image = bmh::Image(kCrestSize * kCrestsPerFile, kCrestSize, 92);
        a.created = true;
    } else {
        return nullptr;
    }
    return &atlases_.emplace(file, std::move(a)).first->second;
}

bool BmhCrestDoc::exists(int cell) const {
    int file = cell >> 3;
    if (atlases_.count(file)) return true;
    std::error_code ec;
    return fs::is_regular_file(folder_ / "W" / (std::to_string(file) + ".VGA"), ec);
}

bmh::Image BmhCrestDoc::crest(int cell) {
    bmh::Image out(kCrestSize, kCrestSize, 92);
    Atlas* a = atlas(cell >> 3, false);
    if (!a) return out;
    int sx = (cell & 7) * kCrestSize;
    for (int y = 0; y < kCrestSize; ++y)
        for (int x = 0; x < kCrestSize; ++x) out.at(x, y) = a->image.at(sx + x, y);
    return out;
}

BmhCrestDoc::Snap BmhCrestDoc::snapshot(int cell) {
    Snap s{cell, {}};
    bmh::Image c = crest(cell);
    s.px = c.pixels;
    return s;
}

void BmhCrestDoc::restore(const Snap& s) {
    Atlas* a = atlas(s.cell >> 3, true);
    if (!a) return;
    int sx = (s.cell & 7) * kCrestSize;
    for (int y = 0; y < kCrestSize; ++y)
        for (int x = 0; x < kCrestSize; ++x) a->image.at(sx + x, y) = s.px[size_t(y) * kCrestSize + size_t(x)];
    a->dirty = true;
}

void BmhCrestDoc::begin_stroke(int cell) {
    undo_.push_back(snapshot(cell));
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}

void BmhCrestDoc::put(int cell, int x, int y, uint8_t c) {
    if (x < 0 || y < 0 || x >= kCrestSize || y >= kCrestSize) return;
    Atlas* a = atlas(cell >> 3, true);
    if (!a) return;
    uint8_t& p = a->image.at((cell & 7) * kCrestSize + x, y);
    if (p == c) return;
    p = c;
    a->dirty = true;
    revision_++;
}

void BmhCrestDoc::flood(int cell, int x, int y, uint8_t c) {
    bmh::Image im = crest(cell);
    if (x < 0 || y < 0 || x >= kCrestSize || y >= kCrestSize) return;
    uint8_t from = im.at(x, y);
    if (from == c) return;
    std::vector<std::pair<int, int>> st{{x, y}};
    while (!st.empty()) {
        auto [px, py] = st.back();
        st.pop_back();
        if (px < 0 || py < 0 || px >= kCrestSize || py >= kCrestSize || im.at(px, py) != from) continue;
        im.at(px, py) = c;
        put(cell, px, py, c);
        st.push_back({px + 1, py});
        st.push_back({px - 1, py});
        st.push_back({px, py + 1});
        st.push_back({px, py - 1});
    }
}

bool BmhCrestDoc::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshot(undo_.back().cell));
    restore(undo_.back());
    undo_.pop_back();
    revision_++;
    return true;
}

bool BmhCrestDoc::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshot(redo_.back().cell));
    restore(redo_.back());
    redo_.pop_back();
    revision_++;
    return true;
}

void BmhCrestDoc::compute_background(const std::vector<int>& cells) {
    std::vector<std::array<int, 4>> votes(size_t(kCrestSize * kCrestSize), std::array<int, 4>{});
    for (int cell : cells) {
        if (!exists(cell)) continue;
        bmh::Image c = crest(cell);
        for (size_t i = 0; i < c.pixels.size(); ++i)
            if (c.pixels[i] >= 92 && c.pixels[i] <= 95) ++votes[i][size_t(c.pixels[i] - 92)];
    }
    for (size_t i = 0; i < votes.size(); ++i) bg_[i] = uint8_t(92 + (std::max_element(votes[i].begin(), votes[i].end()) - votes[i].begin()));
    have_bg_ = true;
}

bool BmhCrestDoc::import_bgra(int cell, const uint8_t* bgra, int w, int h) {
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || cell < 0 || cell >= kCrestMax) {
        status_ = "Ungültige Bildgröße";
        return false;
    }
    if (!atlas(cell >> 3, true)) return false;
    begin_stroke(cell);
    for (int y = 0; y < kCrestSize; ++y)
        for (int x = 0; x < kCrestSize; ++x) {
            const uint8_t* p = bgra + (size_t(y * h / kCrestSize) * size_t(w) + size_t(x * w / kCrestSize)) * 4;
            int alpha = p[3];
            uint8_t bgi = have_bg_ ? bg_[size_t(y * kCrestSize + x)] : uint8_t(92);
            auto bgc = pal_[bgi];
            int r = (p[2] * alpha + bgc[0] * (255 - alpha) + 127) / 255;
            int g = (p[1] * alpha + bgc[1] * (255 - alpha) + 127) / 255;
            int b = (p[0] * alpha + bgc[2] * (255 - alpha) + 127) / 255;
            int best = 0, bd = 1 << 30;
            for (int i = 0; i < 256; ++i) {
                int dr = pal_[size_t(i)][0] - r, dg = pal_[size_t(i)][1] - g, db = pal_[size_t(i)][2] - b;
                int d = dr * dr + dg * dg + db * db;
                if (d < bd) {
                    bd = d;
                    best = i;
                }
            }
            put(cell, x, y, uint8_t(best));
        }
    revision_++;
    return true;
}

std::vector<uint8_t> BmhCrestDoc::export_bgra(int cell) {
    bmh::Image c = crest(cell);
    std::vector<uint8_t> out(c.pixels.size() * 4);
    for (size_t i = 0; i < c.pixels.size(); ++i) {
        auto v = pal_[c.pixels[i]];
        out[i * 4] = v[2], out[i * 4 + 1] = v[1], out[i * 4 + 2] = v[0], out[i * 4 + 3] = 255;
    }
    return out;
}

bool BmhCrestDoc::copy(int from, int to) {
    if (!atlas(to >> 3, true)) return false;
    bmh::Image src = crest(from);
    begin_stroke(to);
    for (int y = 0; y < kCrestSize; ++y)
        for (int x = 0; x < kCrestSize; ++x) put(to, x, y, src.at(x, y));
    revision_++;
    return true;
}

int BmhCrestDoc::find_free_cell(const std::vector<int>& used) {
    std::set<int> u(used.begin(), used.end());
    std::vector<int> files;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(folder_ / "W", ec)) {
        std::string ext = e.path().extension().string();
        for (char& c : ext) c = char(std::toupper(static_cast<unsigned char>(c)));
        std::string stem = e.path().stem().string();
        if (ext == ".VGA" && !stem.empty() && std::all_of(stem.begin(), stem.end(), [](unsigned char c) { return std::isdigit(c); })) files.push_back(std::stoi(stem));
    }
    for (auto& [f, a] : atlases_) files.push_back(f);
    std::sort(files.begin(), files.end());
    files.erase(std::unique(files.begin(), files.end()), files.end());
    for (int f : files)
        for (int k = 0; k < kCrestsPerFile; ++k)
            if (f * kCrestsPerFile + k < kCrestMax && !u.count(f * kCrestsPerFile + k)) return f * kCrestsPerFile + k;
    int next = files.empty() ? 0 : files.back() + 1;
    if (next >= kCrestMax / kCrestsPerFile) return -1;
    if (!atlas(next, true)) return -1;
    return next * kCrestsPerFile;
}

bool BmhCrestDoc::dirty() const {
    return std::any_of(atlases_.begin(), atlases_.end(), [](const auto& kv) { return kv.second.dirty; });
}

bool BmhCrestDoc::save() {
    for (auto& [file, a] : atlases_) {
        if (!a.dirty) continue;
        try {
            fs::create_directories(folder_ / "W");
            bmh::Bytes out = bmh::encode_bmh_vga(a.image);
            if (bmh::decode_bmh_vga(out).image.pixels != a.image.pixels) throw em::FormatError("Wappen liest sich nicht identisch zurück");
            safe_write(folder_ / "W" / (std::to_string(file) + ".VGA"), out);
            a.dirty = false;
            a.created = false;
        } catch (const std::exception& e) {
            status_ = "W\\" + std::to_string(file) + ".VGA: " + e.what();
            return false;
        }
    }
    status_ = "Wappen gespeichert";
    revision_++;
    return true;
}

void BmhCrestDoc::revert() {
    atlases_.clear();
    undo_.clear();
    redo_.clear();
    revision_++;
}

} // namespace eddi
