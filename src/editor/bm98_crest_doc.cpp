// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_crest_doc.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <queue>

#include "core/safe_write.hpp"
#include "editor/bm98_db_doc.hpp"
#include "formats/bm98_m3d.hpp"
#include "formats/bm98_allf.hpp"
#include "formats/binary.hpp"

namespace fs = std::filesystem;

namespace eddi {

namespace {

int color_distance(const uint8_t* a, const uint8_t* b) {  // 0..100 (percent of the largest difference)
    const int d = std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]);
    return d * 100 / (3 * 255);
}

} // namespace

bool Bm98CrestDoc::set_source(bm98::Rgba img) {
    if (img.w <= 0 || img.h <= 0) return false;
    src_ = std::move(img);
    mask_.assign(size_t(src_.w) * size_t(src_.h), 0);
    size_t transparent = 0;
    for (size_t i = 0; i < mask_.size(); ++i) {
        mask_[i] = src_.px[i * 4 + 3];
        transparent += mask_[i] < 250;
    }
    had_alpha_ = transparent > mask_.size() / 200;   // more than half a percent of the pixels are (partly) transparent
    undo_.clear();
    if (!had_alpha_) auto_cutout(auto_tolerance);
    source_mask_ = mask_;
    return true;
}

void Bm98CrestDoc::push_undo() {
    undo_.push_back(mask_);
    if (undo_.size() > 30) undo_.erase(undo_.begin());
}

void Bm98CrestDoc::undo() {
    if (undo_.empty()) return;
    mask_ = std::move(undo_.back());
    undo_.pop_back();
}

void Bm98CrestDoc::begin_stroke() { push_undo(); }

bm98::Rgba Bm98CrestDoc::cutout() const {
    bm98::Rgba out = src_;
    for (size_t i = 0; i < mask_.size(); ++i) out.px[i * 4 + 3] = uint8_t(std::min<int>(mask_[i], src_.px[i * 4 + 3] ? 255 : mask_[i]));
    return out;
}

void Bm98CrestDoc::auto_cutout(int tolerance) {
    if (src_.w <= 0) return;
    push_undo();
    const int w = src_.w, h = src_.h;
    // background colour = the most common colour of the border (quantised to 4 bits per channel)
    std::map<int, int> hist;
    auto key = [&](int x, int y) { const uint8_t* p = src_.at(x, y); return (p[0] >> 4) << 8 | (p[1] >> 4) << 4 | (p[2] >> 4); };
    for (int x = 0; x < w; ++x) ++hist[key(x, 0)], ++hist[key(x, h - 1)];
    for (int y = 0; y < h; ++y) ++hist[key(0, y)], ++hist[key(w - 1, y)];
    int best = 0, bestn = -1;
    for (auto& kv : hist)
        if (kv.second > bestn) best = kv.first, bestn = kv.second;
    const uint8_t bg[3] = {uint8_t((best >> 8 & 15) * 17), uint8_t((best >> 4 & 15) * 17), uint8_t((best & 15) * 17)};
    mask_.assign(size_t(w) * size_t(h), 255);
    std::vector<uint8_t> seen(mask_.size(), 0);
    std::queue<int> q;
    auto push = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h || seen[size_t(y) * size_t(w) + size_t(x)]) return;
        const uint8_t* p = src_.at(x, y);
        if (p[3] < 128 || color_distance(p, bg) <= tolerance) {
            seen[size_t(y) * size_t(w) + size_t(x)] = 1;
            q.push(y * w + x);
        }
    };
    for (int x = 0; x < w; ++x) push(x, 0), push(x, h - 1);
    for (int y = 0; y < h; ++y) push(0, y), push(w - 1, y);
    while (!q.empty()) {
        const int i = q.front();
        q.pop();
        mask_[size_t(i)] = 0;
        const int x = i % w, y = i / w;
        push(x + 1, y), push(x - 1, y), push(x, y + 1), push(x, y - 1);
    }
    // soft edge: a remaining pixel that touches the removed area is half transparent when its colour is still close to the background
    std::vector<uint8_t> out = mask_;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (mask_[size_t(y) * size_t(w) + size_t(x)] == 0) continue;
            bool touch = false;
            for (int dy = -1; dy <= 1 && !touch; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int xx = x + dx, yy = y + dy;
                    if (xx >= 0 && yy >= 0 && xx < w && yy < h && mask_[size_t(yy) * size_t(w) + size_t(xx)] == 0) { touch = true; break; }
                }
            if (touch) {
                const int d = color_distance(src_.at(x, y), bg);
                if (d < tolerance * 2) out[size_t(y) * size_t(w) + size_t(x)] = uint8_t(std::clamp(255 * (d - tolerance) / std::max(1, tolerance), 0, 255));
            }
        }
    mask_ = std::move(out);
}

void Bm98CrestDoc::wand(int x, int y, int tolerance) {
    if (src_.w <= 0 || x < 0 || y < 0 || x >= src_.w || y >= src_.h) return;
    push_undo();
    const int w = src_.w, h = src_.h;
    uint8_t ref[3];
    std::copy_n(src_.at(x, y), 3, ref);
    std::vector<uint8_t> seen(mask_.size(), 0);
    std::queue<int> q;
    q.push(y * w + x);
    seen[size_t(y) * size_t(w) + size_t(x)] = 1;
    while (!q.empty()) {
        const int i = q.front();
        q.pop();
        mask_[size_t(i)] = 0;
        const int cx = i % w, cy = i / w;
        const int nx[4] = {cx + 1, cx - 1, cx, cx}, ny[4] = {cy, cy, cy + 1, cy - 1};
        for (int k = 0; k < 4; ++k) {
            if (nx[k] < 0 || ny[k] < 0 || nx[k] >= w || ny[k] >= h) continue;
            const size_t j = size_t(ny[k]) * size_t(w) + size_t(nx[k]);
            if (seen[j]) continue;
            if (color_distance(src_.at(nx[k], ny[k]), ref) <= tolerance) seen[j] = 1, q.push(int(j));
        }
    }
}

void Bm98CrestDoc::brush(int x, int y, int radius, bool erase) {
    if (src_.w <= 0) return;
    for (int yy = std::max(0, y - radius); yy <= std::min(src_.h - 1, y + radius); ++yy)
        for (int xx = std::max(0, x - radius); xx <= std::min(src_.w - 1, x + radius); ++xx)
            if ((xx - x) * (xx - x) + (yy - y) * (yy - y) <= radius * radius) {
                const size_t i = size_t(yy) * size_t(src_.w) + size_t(xx);
                mask_[i] = erase ? uint8_t(0) : (had_alpha_ ? src_.px[i * 4 + 3] : uint8_t(255));
            }
}

void Bm98CrestDoc::reset_cutout() {
    if (src_.w <= 0) return;
    push_undo();
    if (had_alpha_) {
        for (size_t i = 0; i < mask_.size(); ++i) mask_[i] = src_.px[i * 4 + 3];
    } else {
        auto keep = undo_;
        auto_cutout(auto_tolerance);
        undo_ = std::move(keep);
        undo_.push_back(undo_.back());
    }
}

bm98::SpinParams Bm98CrestDoc::spin_params() const {
    bm98::SpinParams p;
    p.box = s.size;
    p.half_thickness = s.thickness / 2;
    p.distance = s.perspective;
    p.edge_r = double((s.edge_rgb >> 16) & 255);
    p.edge_g = double((s.edge_rgb >> 8) & 255);
    p.edge_b = double(s.edge_rgb & 255);
    p.gloss = s.gloss;
    p.mirror_back = s.mirror_back;
    return p;
}

std::vector<bm98::Rgba> Bm98CrestDoc::frames(int samples) const {
    bm98::SpinParams p = spin_params();
    p.samples = samples;
    return bm98::spin_frames(cutout(), p);
}

std::vector<bm98::Rgba> Bm98CrestDoc::spin_custom(int frames, int size, int samples) const {
    bm98::SpinParams p = spin_params();
    const double k = double(size) / 56.0;   // the settings are given for a 56 x 56 picture
    p.frames = frames;
    p.size = size;
    p.samples = samples;
    p.box = std::max(4.0, size - 2.0);
    p.half_thickness *= k;
    p.distance *= k;
    return bm98::spin_frames(cutout(), p);
}

std::map<int, std::string> Bm98CrestDoc::club_names(const fs::path& game) {
    std::map<int, std::string> out;
    try {
        const bm98::Database db = bm98::load(game / "DATEN" / "M3D.MAN");
        // the crest word of a club (BM98.EXE 0x498270): clubs 0..89 and 138..167 have their own crest, file number = word & 0x1FF (checked on the pictures: Dresden = W15); the others show a flag
        for (size_t i = 0; i < bm98::kClubs && i * 2 + 1 < db.club_ids.size(); ++i) {
            if (!(i < 90 || (i >= 138 && i < 168))) continue;
            const int n = int((db.club_ids[2 * i] | (db.club_ids[2 * i + 1] << 8)) & 0x1FF);   // measured: Dresden has word 15 and its crest is W15.ALL
            std::string nm = Bm98DbDoc::to_utf8(db.name(0, i));
            std::string& slot = out[n];
            slot += slot.empty() ? nm : ", " + nm;
        }
    } catch (const std::exception&) {
    }
    return out;
}

bm98::Rgba Bm98CrestDoc::crest256() const {
    bm98::Rgba out = bm98::fit_in_box(bm98::crop_to_content(cutout()), 254, 254, 256, 256);
    for (size_t i = 0; i < out.px.size(); i += 4)
        for (int c = 0; c < 3; ++c) out.px[i + size_t(c)] = uint8_t(std::lround(out.px[i + size_t(c)] * s.background_dim));
    return out;
}

bm98::Rgba Bm98CrestDoc::icon24() const { return bm98::fit_in_box(bm98::crop_to_content(cutout()), 24, 24, 24, 24); }

std::vector<int> Bm98CrestDoc::crest_numbers(const fs::path& game) {
    std::vector<int> out;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(game / "WAPPEN", ec)) {
        const std::string n = e.path().filename().string();
        if (n.size() >= 5 && (n[0] == 'W' || n[0] == 'w') && std::isdigit(static_cast<unsigned char>(n[1])) && (e.path().extension() == ".ALL" || e.path().extension() == ".all"))
            out.push_back(std::atoi(n.c_str() + 1));
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<fs::path> Bm98CrestDoc::caches(const fs::path& game) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (const char* name : {"wap_sup.bin", "lomemwap.img"})
        for (const fs::path& dir : {game, game / "WAPPEN", game / "GRAFIK", game / "TMP"})
            for (auto& e : fs::directory_iterator(dir, ec)) {
                std::string n = e.path().filename().string();
                std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::tolower(c)); });
                if (n == name) out.push_back(e.path());
            }
    return out;
}

int Bm98CrestDoc::remove_caches(const fs::path& game) {
    int n = 0;
    for (const auto& p : caches(game)) {
        std::error_code ec;
        if (fs::remove(p, ec)) ++n;
    }
    return n;
}

namespace {

uint16_t dominant(const bm98::Bytes& px, size_t count) {   // most common 16 bit value (the key colour of a picture)
    std::map<uint16_t, size_t> h;
    for (size_t i = 0; i < count; ++i) ++h[uint16_t(px[2 * i] | (px[2 * i + 1] << 8))];
    uint16_t best = 0;
    size_t bn = 0;
    for (auto& kv : h)
        if (kv.second > bn) best = kv.first, bn = kv.second;
    return best;
}

void put16(bm98::Bytes& d, size_t o, uint16_t v) { d[o] = uint8_t(v), d[o + 1] = uint8_t(v >> 8); }

std::string w_name(int n) {
    char b[32];
    std::snprintf(b, sizeof b, "W%02d.ALL", n);
    return b;
}

} // namespace

Bm98CrestDoc::Result Bm98CrestDoc::apply(const fs::path& game, int n) const {
    Result r;
    if (!has_source()) { r.message = "Es ist noch kein Logo geladen."; return r; }
    if (n < 0 || n > 999) { r.message = "Ungültige Wappennummer."; return r; }
    try {
        const auto fr = frames();
        // --- W<n>.ALL: strip of 64 frames ---------------------------------------------------------------------------------------------
        {
            fs::path path = game / "WAPPEN" / w_name(n);
            fs::path tmpl = path;
            if (!fs::exists(tmpl)) {
                auto nums = crest_numbers(game);
                if (nums.empty()) { r.message = "Im Ordner WAPPEN gibt es keine Wnn.ALL als Vorlage."; return r; }
                tmpl = game / "WAPPEN" / w_name(nums.front());
            }
            auto pic = bm98::decode_allf(em::read_file(tmpl));
            if (pic.width != 3584 || pic.height != 56 || !pic.rgb565.present) { r.message = "Die Vorlage " + tmpl.filename().string() + " hat nicht das erwartete Format (3584 x 56)."; return r; }
            const uint16_t k565 = dominant(pic.rgb565.pixels, 3584 * 56);
            const uint16_t k555 = pic.rgb555.present ? dominant(pic.rgb555.pixels, 3584 * 56) : uint16_t(0x03E0);
            for (int f = 0; f < 64; ++f)
                for (int y = 0; y < 56; ++y)
                    for (int x = 0; x < 56; ++x) {
                        const uint8_t* px = fr[size_t(f)].at(x, y);
                        const size_t o = (size_t(y) * 3584 + size_t(f) * 56 + size_t(x)) * 2;
                        put16(pic.rgb565.pixels, o, bm98::to_rgb565(px, k565));
                        if (pic.rgb555.present) put16(pic.rgb555.pixels, o, bm98::to_rgb555(px, k555));
                    }
            safe_write(path, bm98::encode_allf(pic));
            r.written.push_back(path.filename().string());
        }
        // --- nnnT.ALL: 256 x 256 background crest ---------------------------------------------------------------------------------------
        {
            char nm[32];
            std::snprintf(nm, sizeof nm, "%03dT.ALL", n);
            fs::path path = game / "WAPPEN" / nm;
            fs::path tmpl = path;
            if (!fs::exists(tmpl)) {   // new crest number: take any existing background crest as template for the file format
                std::error_code ec;
                for (auto& e : fs::directory_iterator(game / "WAPPEN", ec)) {
                    std::string fn = e.path().filename().string();
                    std::transform(fn.begin(), fn.end(), fn.begin(), [](unsigned char c) { return char(std::toupper(c)); });
                    if (fn.size() == 8 && fn.compare(3, 5, "T.ALL") == 0 && std::isdigit(static_cast<unsigned char>(fn[0]))) { tmpl = e.path(); break; }
                }
            }
            if (fs::exists(tmpl)) {
                auto pic = bm98::decode_allf(em::read_file(tmpl));
                if (pic.width == 256 && pic.height == 256 && pic.rgb565.present) {
                    const bm98::Rgba big = crest256();
                    const uint16_t k565 = 0x07E0, k555 = 0x03E0;
                    for (int y = 0; y < 256; ++y)
                        for (int x = 0; x < 256; ++x) {
                            const uint8_t* px = big.at(x, y);
                            const size_t o = (size_t(y) * 256 + size_t(x)) * 2;
                            put16(pic.rgb565.pixels, o, bm98::to_rgb565(px, k565));
                            if (pic.rgb555.present) put16(pic.rgb555.pixels, o, bm98::to_rgb555(px, k555));
                        }
                    safe_write(path, bm98::encode_allf(pic));
                    r.written.push_back(path.filename().string());
                }
            }
        }
        // --- WAPICONS.ALL: 24 x 24 icon in cell n - 1 (26 per row) ----------------------------------------------------------------------
        {
            fs::path path = game / "GRAFIK" / "WAPICONS.ALL";
            if (fs::exists(path) && n >= 1) {
                auto pic = bm98::decode_allf(em::read_file(path));
                const int cell = n - 1, cx = (cell % 26) * 24, cy = (cell / 26) * 24;
                if (pic.rgb565.present && cx + 24 <= pic.width && cy + 24 <= pic.height) {
                    const uint16_t k565 = 0x07E0, k555 = 0x03E0;
                    const bm98::Rgba ic = icon24();
                    for (int y = 0; y < 24; ++y)
                        for (int x = 0; x < 24; ++x) {
                            const uint8_t* px = ic.at(x, y);
                            const size_t o = (size_t(cy + y) * size_t(pic.width) + size_t(cx + x)) * 2;
                            put16(pic.rgb565.pixels, o, bm98::to_rgb565(px, k565));
                            if (pic.rgb555.present) put16(pic.rgb555.pixels, o, bm98::to_rgb555(px, k555));
                        }
                    safe_write(path, bm98::encode_allf(pic));
                    r.written.push_back("WAPICONS.ALL");
                }
            }
        }
        // --- WAPPEN.IMG: picture n = frame 0 (RGB555 at n * 12544, RGB565 behind it, 0 = transparent) -------------------------------------
        {
            fs::path path = game / "WAPPEN" / "WAPPEN.IMG";
            if (fs::exists(path)) {
                auto d = em::read_file(path);
                if (size_t(n + 1) * 12544 <= d.size()) {
                    for (int y = 0; y < 56; ++y)
                        for (int x = 0; x < 56; ++x) {
                            const uint8_t* px = fr[0].at(x, y);
                            const size_t o = size_t(n) * 12544 + (size_t(y) * 56 + size_t(x)) * 2;
                            put16(d, o, bm98::to_rgb555(px, 0));
                            put16(d, o + 6272, bm98::to_rgb565(px, 0));
                        }
                    safe_write(path, d);
                    r.written.push_back("WAPPEN.IMG");
                }
            }
        }
        r.ok = true;
        r.message = std::to_string(r.written.size()) + " Dateien geschrieben";
    } catch (const std::exception& e) {
        r.message = std::string("Fehler: ") + e.what();
    }
    return r;
}

} // namespace eddi
