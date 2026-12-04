// SPDX-License-Identifier: GPL-3.0-only
#include "editor/portrait_doc.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>

#include "core/safe_write.hpp"
#include "editor/bm98_pcx_doc.hpp"
#include "formats/bmh_vga.hpp"
#include "formats/bmp_pic.hpp"
#include "formats/vga.hpp"

namespace fs = std::filesystem;

namespace eddi {

namespace {

// finds a file in a folder ignoring the case of the name (the games ship upper and lower case names)
fs::path find_ci(const fs::path& dir, const std::string& name) {
    std::error_code ec;
    auto lower = [](std::string s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); }); return s; };
    const std::string want = lower(name);
    for (auto& e : fs::directory_iterator(dir, ec))
        if (lower(e.path().filename().string()) == want) return e.path();
    return dir / name;
}

uint32_t pack_rgb(const uint8_t* bgra) { return uint32_t(bgra[2]) << 16 | uint32_t(bgra[1]) << 8 | bgra[0]; }

void set_pixel(bm98::Rgba& im, int x, int y, uint32_t rgb) {
    uint8_t* p = im.at(x, y);
    p[0] = uint8_t(rgb), p[1] = uint8_t(rgb >> 8), p[2] = uint8_t(rgb >> 16), p[3] = 255;
}

// ---- indexed targets (BMP, EM, BMH): one picture of palette indices ------------------------------------------------------------------
class IndexedTarget : public PortraitTarget {
public:
    std::string title() const override { return title_; }
    const std::vector<PortraitSlot>& slots() const override { return slots_; }
    const std::vector<uint32_t>& palette(int) const override { return usable_; }
    bm98::Rgba sheet(int) const override {
        bm98::Rgba out(w_, h_);
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) set_pixel(out, x, y, all_[pix_[size_t(y) * size_t(w_) + size_t(x)]]);
        return out;
    }
    bool put(size_t slot, const bm98::Rgba& tile) override {
        if (slot >= slots_.size() || tile.w != slots_[slot].w || tile.h != slots_[slot].h) return false;
        const PortraitSlot& s = slots_[slot];
        // colour -> index (exact: the tile consists of palette colours only)
        std::map<uint32_t, uint8_t> idx;
        for (size_t i = first_; i < last_; ++i) idx.emplace(all_[i], uint8_t(i));
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) {
                const auto it = idx.find(pack_rgb(tile.at(x, y)));
                if (it == idx.end()) return false;
                pix_[size_t(s.y + y) * size_t(w_) + size_t(s.x + x)] = it->second;
            }
        return true;
    }
    bool dirty() const override { return pix_ != orig_; }

protected:
    std::string title_;
    std::vector<PortraitSlot> slots_;
    std::vector<uint32_t> all_, usable_;     // all_: colour of every index; usable_: the part portraits may use
    size_t first_ = 1, last_ = 32;           // usable indices [first_, last_)
    int w_ = 0, h_ = 0;
    std::vector<uint8_t> pix_, orig_;
    void finish() {
        usable_.assign(all_.begin() + long(first_), all_.begin() + long(last_));
        orig_ = pix_;
    }
};

class BmpTarget : public IndexedTarget {
public:
    BmpTarget(const fs::path& dir) : path_(find_ci(dir / "PIC", "0.VGA")) {
        title_ = "Bundesliga Manager Professional";
        pic_ = bmp::decode_picture(em::read_file(path_));
        const bmp::Palettes pal = bmp::decode_pal(em::read_file(find_ci(dir / "PIC", "1.PAL")));
        all_.assign(pal.color[0], pal.color[0] + 256);
        w_ = pic_.width, h_ = pic_.height;
        pix_.assign(pic_.pixels.begin(), pic_.pixels.end());
        first_ = 1, last_ = 32;   // sprites use the indices 0..31; 0 stays free (transparent)
        for (int i = 0; i < 4; ++i) slots_.push_back({"Manager " + std::to_string(i + 1), 0, i * 41, 0, 40, 40});
        if (w_ != 163 || h_ != 40) throw std::runtime_error("PIC\\0.VGA hat nicht die erwartete Größe 163 x 40");
        finish();
    }
    bool save(std::string& message) override {
        if (!dirty()) return true;
        pic_.pixels.assign(pix_.begin(), pix_.end());
        safe_write(path_, bmp::encode_picture(pic_));
        orig_ = pix_;
        message = "PIC\\0.VGA gespeichert";
        return true;
    }

private:
    fs::path path_;
    bmp::Picture pic_;
};

class EmTarget : public IndexedTarget {
public:
    EmTarget(const fs::path& dir) : path_(find_ci(dir / "KB", "0.vga")) {
        title_ = "Eishockey Manager";
        raw_ = em::read_file(path_);
        em::Image img = em::decode_vga(raw_);
        const em::Palette pal = em::decode_palette(em::read_file(find_ci(dir / "KB", "21.vga")));
        all_.resize(256);
        for (size_t i = 0; i < 256; ++i) all_[i] = uint32_t(pal.rgb[i][0]) << 16 | uint32_t(pal.rgb[i][1]) << 8 | pal.rgb[i][2];
        w_ = img.width, h_ = img.height;
        pix_ = img.pixels;
        first_ = 1, last_ = 255;
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 3; ++c) slots_.push_back({std::string(r == 0 ? "Dame " : "Herr ") + std::to_string(r == 0 ? c + 1 : (r - 1) * 3 + c + 1), 0, c * 41, r * 41, 40, 40});
        if (w_ != 122 || h_ != 163) throw std::runtime_error("KB\\0.vga hat nicht die erwartete Größe 122 x 163");
        finish();
    }
    bool save(std::string& message) override {
        if (!dirty()) return true;
        em::Image img(w_, h_);
        img.pixels = pix_;
        em::Bytes out = em::encode_vga(img, nullptr);
        if (em::classify_vga(raw_) == em::VgaKind::ImageWithPalette) out.insert(out.end(), raw_.end() - 765, raw_.end());   // keep the palette tail as it was
        safe_write(path_, out);
        raw_ = out;
        orig_ = pix_;
        message = "KB\\0.vga gespeichert";
        return true;
    }

private:
    fs::path path_;
    em::Bytes raw_;
};

class BmhTarget : public IndexedTarget {
public:
    BmhTarget(const fs::path& dir) : path_(find_ci(dir / "KB", "26.VGA")) {
        title_ = "Bundesliga Manager Hattrick";
        raw_ = em::read_file(path_);
        const bmh::VgaFile f = bmh::decode_bmh_vga(raw_);
        has_palette_ = f.has_palette;
        pal_ = f.palette;
        const bmh::Colors col = bmh::decode_colors(em::read_file(find_ci(dir, "M3PC.COL")));
        all_.resize(256);
        for (size_t i = 0; i < 256; ++i) {
            const auto c = col.rgb8(int(i));
            all_[i] = uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | uint32_t(c[2]);
        }
        w_ = f.image.width, h_ = f.image.height;
        pix_ = f.image.pixels;
        first_ = 1, last_ = 256;
        if (w_ < 228 || h_ != 76) throw std::runtime_error("KB\\26.VGA hat nicht die erwartete Größe (256 x 76)");
        for (int p = 0; p < 12; ++p) slots_.push_back({"Bild " + std::to_string(p + 1), 0, (p % 6) * 38, (p / 6) * 38, 38, 38});
        finish();
    }
    bool save(std::string& message) override {
        if (!dirty()) return true;
        em::Image img(w_, h_);
        img.pixels = pix_;
        safe_write(path_, bmh::encode_bmh_vga(img, has_palette_ ? &pal_ : nullptr));
        orig_ = pix_;
        message = "KB\\26.VGA gespeichert";
        return true;
    }

private:
    fs::path path_;
    em::Bytes raw_;
    bool has_palette_ = false;
    std::array<uint8_t, 768> pal_{};
};

// ---- BM97 / BM98: one PCX per portrait ------------------------------------------------------------------------------------------------
class Bm98Target : public PortraitTarget {
public:
    explicit Bm98Target(const fs::path& dir) : doc_(dir) {
        if (!doc_.load() || doc_.count() == 0) throw std::runtime_error("Im Ordner MANAGER gibt es keine PCX-Bilder");
        for (size_t i = 0; i < doc_.count(); ++i) {
            slots_.push_back({"Manager " + std::to_string(i + 1) + " (" + doc_.name(i) + ")", int(i), 0, 0, doc_.width(i), doc_.height(i)});
            std::vector<uint32_t> pal;
            const auto& p = doc_.palette(i);
            for (size_t k = 1; k < 256 && k * 3 + 2 < p.size(); ++k) pal.push_back(uint32_t(p[k * 3]) << 16 | uint32_t(p[k * 3 + 1]) << 8 | p[k * 3 + 2]);
            pals_.push_back(std::move(pal));
        }
    }
    std::string title() const override { return "Bundesliga Manager 97/98"; }
    const std::vector<PortraitSlot>& slots() const override { return slots_; }
    bm98::Rgba sheet(int id) const override {
        const size_t i = size_t(id);
        bm98::Rgba out(doc_.width(i), doc_.height(i));
        out.px = doc_.export_bgra(i);
        return out;
    }
    const std::vector<uint32_t>& palette(int id) const override { return pals_.at(size_t(id)); }
    bool put(size_t slot, const bm98::Rgba& tile) override { return slot < slots_.size() && doc_.import_bgra(slot, tile.px.data(), tile.w, tile.h); }
    bool dirty() const override { return doc_.dirty(); }
    bool save(std::string& message) override {
        const bool ok = doc_.save();
        message = doc_.status();
        return ok;
    }

private:
    Bm98PcxDoc doc_;
    std::vector<PortraitSlot> slots_;
    std::vector<std::vector<uint32_t>> pals_;
};

// ---- BM97 / BM98: player photos 40 x 46 ------------------------------------------------------------------------------------------------
// BM98: SPBILDER\SPPIC.BIN, RGB565, 3680 bytes per picture, picture = player number % 2599.
// BM97: SPBILDER\nnnn.PCX, one 8 bit PCX per player (own 256 colour palette, standard PCX like the manager pictures).
class PlayerPhotoTarget : public PortraitTarget {
public:
    PlayerPhotoTarget(const fs::path& dir, const std::vector<std::pair<size_t, std::string>>& players) {
        const fs::path sp = find_ci(dir, "SPBILDER");
        bin_path_ = find_ci(sp, "SPPIC.BIN");
        std::error_code ec;
        bin_ = fs::is_regular_file(bin_path_, ec);
        if (bin_) {
            data_ = em::read_file(bin_path_);
            orig_ = data_;
        }
        for (const auto& pl : players) {
            const size_t n = bin_ ? pl.first % 2599 : pl.first;
            Entry e;
            e.player = pl.first;
            if (bin_) {
                if ((n + 1) * 3680 > data_.size()) continue;
                e.offset = n * 3680;
            } else {
                char nm[32];
                std::snprintf(nm, sizeof nm, "%04zu.PCX", n);
                e.path = find_ci(sp, nm);
                if (!fs::is_regular_file(e.path, ec)) continue;
                e.img = decode_pcx(em::read_file(e.path));
                e.orig = e.img.pixels;
                if (e.img.width != 40 || e.img.height != 46) continue;
                for (size_t k = 0; k < 256; ++k) e.pal.push_back(uint32_t(e.img.palette[k * 3]) << 16 | uint32_t(e.img.palette[k * 3 + 1]) << 8 | e.img.palette[k * 3 + 2]);
            }
            slots_.push_back({pl.second + " (Nr. " + std::to_string(pl.first) + ")", int(entries_.size()), 0, 0, 40, 46});
            entries_.push_back(std::move(e));
        }
        if (slots_.empty()) throw std::runtime_error(bin_ ? "In SPBILDER\\SPPIC.BIN gibt es keine Bilder dieser Spieler" : "Im Ordner SPBILDER gibt es keine Spielerbilder (nnnn.PCX)");
        sentinel_.push_back(0);
    }
    std::string title() const override { return bin_ ? "Spielerfotos (BM98, SPPIC.BIN)" : "Spielerfotos (BM97, SPBILDER)"; }
    const std::vector<PortraitSlot>& slots() const override { return slots_; }
    bool truecolor() const override { return bin_; }
    const std::vector<uint32_t>& palette(int id) const override { return bin_ ? sentinel_ : entries_.at(size_t(id)).pal; }
    bm98::Rgba sheet(int id) const override {
        const Entry& e = entries_.at(size_t(id));
        bm98::Rgba out(40, 46);
        for (int y = 0; y < 46; ++y)
            for (int x = 0; x < 40; ++x) {
                if (bin_) {
                    const size_t o = e.offset + (size_t(y) * 40 + size_t(x)) * 2;
                    const unsigned v = data_[o] | data_[o + 1] << 8;
                    set_pixel(out, x, y, uint32_t(((v >> 11) * 255 / 31) << 16 | ((v >> 5 & 63) * 255 / 63) << 8 | ((v & 31) * 255 / 31)));
                } else {
                    set_pixel(out, x, y, e.pal[e.img.pixels[size_t(y) * 40 + size_t(x)]]);
                }
            }
        return out;
    }
    bool put(size_t slot, const bm98::Rgba& tile) override {
        if (slot >= entries_.size() || tile.w != 40 || tile.h != 46) return false;
        Entry& e = entries_[slot];
        std::map<uint32_t, uint8_t> idx;
        if (!bin_)
            for (size_t k = 256; k-- > 0;) idx[e.pal[k]] = uint8_t(k);   // the first index of a colour wins
        for (int y = 0; y < 46; ++y)
            for (int x = 0; x < 40; ++x) {
                const uint32_t c = pack_rgb(tile.at(x, y));
                if (bin_) {
                    const unsigned r = (c >> 16 & 255), g = (c >> 8 & 255), b = (c & 255);
                    const unsigned v = ((r * 31 + 127) / 255) << 11 | ((g * 63 + 127) / 255) << 5 | ((b * 31 + 127) / 255);
                    const size_t o = e.offset + (size_t(y) * 40 + size_t(x)) * 2;
                    data_[o] = uint8_t(v), data_[o + 1] = uint8_t(v >> 8);
                } else {
                    const auto it = idx.find(c);
                    if (it == idx.end()) return false;
                    e.img.pixels[size_t(y) * 40 + size_t(x)] = it->second;
                }
            }
        return true;
    }
    bool dirty() const override {
        if (bin_) return data_ != orig_;
        for (const Entry& e : entries_)
            if (e.img.pixels != e.orig) return true;
        return false;
    }
    bool save(std::string& message) override {
        if (!dirty()) return true;
        if (bin_) {
            safe_write(bin_path_, data_);
            orig_ = data_;
            message = "SPBILDER\\SPPIC.BIN gespeichert";
            return true;
        }
        size_t n = 0;
        for (Entry& e : entries_) {
            if (e.img.pixels == e.orig) continue;
            em::Bytes out = encode_pcx(e.img);
            if (decode_pcx(out).pixels != e.img.pixels) throw WriteError("Kodierung stimmt nicht");
            safe_write(e.path, out);
            e.orig = e.img.pixels;
            ++n;
        }
        message = std::to_string(n) + " Spielerbilder gespeichert";
        return true;
    }

private:
    struct Entry {
        size_t player = 0, offset = 0;
        fs::path path;
        PcxImage img;
        std::vector<uint8_t> orig;
        std::vector<uint32_t> pal;
    };
    bool bin_ = false;
    fs::path bin_path_;
    em::Bytes data_, orig_;
    std::vector<Entry> entries_;
    std::vector<PortraitSlot> slots_;
    std::vector<uint32_t> sentinel_;
};

} // namespace

std::unique_ptr<PortraitTarget> open_player_photos(const fs::path& folder, const std::vector<std::pair<size_t, std::string>>& players, std::string* why) {
    try {
        return std::make_unique<PlayerPhotoTarget>(folder, players);
    } catch (const std::exception& e) {
        if (why) *why = e.what();
    }
    return nullptr;
}

bm98::Rgba PortraitTarget::tile(size_t slot) const {
    const PortraitSlot& s = slots().at(slot);
    const bm98::Rgba sh = sheet(s.sheet);
    bm98::Rgba out(s.w, s.h);
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x)
            if (s.x + x < sh.w && s.y + y < sh.h) std::copy_n(sh.at(s.x + x, s.y + y), 4, out.at(x, y));
    return out;
}

std::unique_ptr<PortraitTarget> open_portraits(PortraitGame game, const fs::path& folder, std::string* why) {
    try {
        switch (game) {
        case PortraitGame::BMP: return std::make_unique<BmpTarget>(folder);
        case PortraitGame::EM: return std::make_unique<EmTarget>(folder);
        case PortraitGame::BMH: return std::make_unique<BmhTarget>(folder);
        case PortraitGame::BM98: return std::make_unique<Bm98Target>(folder);
        }
    } catch (const std::exception& e) {
        if (why) *why = e.what();
    }
    return nullptr;
}

// ---- from photo to portrait ----------------------------------------------------------------------------------------------------------

PortraitParams default_crop(const bm98::Rgba& photo, int tw, int th) {
    PortraitParams p;
    const double aspect = double(tw) / double(th);
    double bw = photo.w, bh = bw / aspect;
    if (bh > photo.h) bh = photo.h, bw = bh * aspect;
    p.width = bw;
    p.cx = photo.w / 2.0;
    p.cy = std::min(photo.h - bh / 2.0, bh / 2.0 + (photo.h - bh) * 0.3);   // faces sit in the upper part of a photo
    return p;
}

bm98::Rgba render_portrait(const bm98::Rgba& photo, int tw, int th, const PortraitParams& p, const std::vector<uint32_t>& palette, bool rgb565) {
    bm98::Rgba out(tw, th);
    if (photo.w <= 0 || photo.h <= 0 || (palette.empty() && !rgb565)) return out;
    const double bw = std::max(2.0, p.width), bh = bw * th / tw;
    const double x0 = p.cx - bw / 2, y0 = p.cy - bh / 2;
    const double step = bw / tw;
    const int n = std::clamp(int(std::ceil(step)), 1, 6);
    const double bgr = double((p.background >> 16) & 255), bgg = double((p.background >> 8) & 255), bgb = double(p.background & 255);
    std::vector<float> rgb(size_t(tw) * size_t(th) * 3);
    for (int y = 0; y < th; ++y)
        for (int x = 0; x < tw; ++x) {
            double r = 0, g = 0, b = 0;
            for (int sy = 0; sy < n; ++sy)
                for (int sx = 0; sx < n; ++sx) {
                    double fx = x0 + (x + (sx + 0.5) / n) * step, fy = y0 + (y + (sy + 0.5) / n) * (bh / th);
                    if (p.mirror) fx = x0 + bw - (fx - x0);
                    const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
                    double pr = bgr, pg = bgg, pb = bgb;
                    if (ix >= 0 && iy >= 0 && ix < photo.w && iy < photo.h) {
                        const uint8_t* s = photo.at(ix, iy);
                        const double a = s[3] / 255.0;
                        pr = s[2] * a + bgr * (1 - a), pg = s[1] * a + bgg * (1 - a), pb = s[0] * a + bgb * (1 - a);
                    }
                    r += pr, g += pg, b += pb;
                }
            r /= n * n, g /= n * n, b /= n * n;
            // brightness, contrast, saturation
            const double lum = 0.299 * r + 0.587 * g + 0.114 * b;
            const double sat = p.saturation / 100.0;
            r = lum + (r - lum) * sat, g = lum + (g - lum) * sat, b = lum + (b - lum) * sat;
            const double cf = (100.0 + p.contrast) / 100.0, add = p.brightness * 2.55;
            r = (r - 128) * cf + 128 + add, g = (g - 128) * cf + 128 + add, b = (b - 128) * cf + 128 + add;
            float* d = &rgb[(size_t(y) * size_t(tw) + size_t(x)) * 3];
            d[0] = float(std::clamp(r, 0.0, 255.0)), d[1] = float(std::clamp(g, 0.0, 255.0)), d[2] = float(std::clamp(b, 0.0, 255.0));
        }
    // reduce to the palette (nearest colour, optional error diffusion)
    // truecolor games: the "palette" is the 5-6-5 grid; the colour is snapped to it (every channel to its bit depth, expanded like the game does)
    auto snap565 = [](float r, float g, float b) {
        const unsigned r5 = unsigned(std::lround(r * 31 / 255.0f)), g6 = unsigned(std::lround(g * 63 / 255.0f)), b5 = unsigned(std::lround(b * 31 / 255.0f));
        return uint32_t((r5 * 255 / 31) << 16 | (g6 * 255 / 63) << 8 | (b5 * 255 / 31));
    };
    auto nearest = [&](float r, float g, float b) {
        size_t best = 0;
        double bd = 1e18;
        for (size_t i = 0; i < palette.size(); ++i) {
            const double dr = r - double((palette[i] >> 16) & 255), dg = g - double((palette[i] >> 8) & 255), db = b - double(palette[i] & 255);
            const double d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
            if (d < bd) bd = d, best = i;
        }
        return best;
    };
    for (int y = 0; y < th; ++y)
        for (int x = 0; x < tw; ++x) {
            float* d = &rgb[(size_t(y) * size_t(tw) + size_t(x)) * 3];
            const uint32_t c = rgb565 ? snap565(d[0], d[1], d[2]) : palette[nearest(d[0], d[1], d[2])];
            set_pixel(out, x, y, c);
            if (!p.dither) continue;
            const float er = d[0] - float((c >> 16) & 255), eg = d[1] - float((c >> 8) & 255), eb = d[2] - float(c & 255);
            auto spread = [&](int xx, int yy, float f) {
                if (xx < 0 || yy < 0 || xx >= tw || yy >= th) return;
                float* q = &rgb[(size_t(yy) * size_t(tw) + size_t(xx)) * 3];
                q[0] += er * f, q[1] += eg * f, q[2] += eb * f;
            };
            spread(x + 1, y, 7 / 16.0f), spread(x - 1, y + 1, 3 / 16.0f), spread(x, y + 1, 5 / 16.0f), spread(x + 1, y + 1, 1 / 16.0f);
        }
    return out;
}

} // namespace eddi
