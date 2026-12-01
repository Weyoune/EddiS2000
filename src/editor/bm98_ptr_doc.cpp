// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_ptr_doc.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

namespace {
uint32_t rd32(const em::Bytes& b, size_t at) { return uint32_t(b[at] | b[at + 1] << 8 | b[at + 2] << 16 | uint32_t(b[at + 3]) << 24); }
void wr32(em::Bytes& b, size_t at, uint32_t v) { for (int k = 0; k < 4; ++k) b[at + size_t(k)] = uint8_t(v >> (8 * k)); }
} // namespace

bool Bm98PtrDoc::parse(File& f) {
    if (f.data.size() < 24 + 96) return false;
    f.w = int(rd32(f.data, 0)), f.h = int(rd32(f.data, 4)), f.frames = int(rd32(f.data, 8)), f.delay = int(rd32(f.data, 12));
    f.hx = int(rd32(f.data, 16)), f.hy = int(rd32(f.data, 20));
    if (f.w <= 0 || f.h <= 0 || f.frames <= 0 || f.w > 256 || f.h > 256 || f.frames > 256) return false;
    return f.data.size() == 24 + size_t(f.w) * size_t(f.frames) * size_t(f.h) + 96;
}

bool Bm98PtrDoc::load() {
    files_.clear();
    for (const char* n : {"STD.PTR", "UHR.PTR", "LOW.PTR", "KRZ.PTR"}) {
        std::error_code ec;
        if (!fs::is_regular_file(dir_ / n, ec)) continue;
        File f;
        f.name = n;
        f.path = dir_ / n;
        f.orig = f.data = em::read_file(f.path);
        if (!parse(f)) {
            status_ = std::string(n) + " hat nicht das erwartete Format";
            continue;
        }
        files_.push_back(std::move(f));
    }
    status_ = std::to_string(files_.size()) + " Mauszeiger";
    return !files_.empty();
}

bool Bm98PtrDoc::dirty() const {
    for (const auto& f : files_)
        if (f.data != f.orig) return true;
    return false;
}

bool Bm98PtrDoc::save() {
    for (auto& f : files_)
        if (f.data != f.orig) {
            safe_write(f.path, f.data);
            f.orig = f.data;
        }
    status_ = "Mauszeiger gespeichert";
    return true;
}

void Bm98PtrDoc::set_hot_spot(size_t i, int x, int y, int delay) {
    File& f = files_.at(i);
    wr32(f.data, 12, uint32_t(std::clamp(delay, 0, 255)));
    wr32(f.data, 16, uint32_t(std::clamp(x, 0, 255)));
    wr32(f.data, 20, uint32_t(std::clamp(y, 0, 255)));
    refresh(f);
}

void Bm98PtrDoc::refresh(File& f) const {
    f.delay = int(rd32(f.data, 12)), f.hx = int(rd32(f.data, 16)), f.hy = int(rd32(f.data, 20));
}

bm98::Rgba Bm98PtrDoc::strip(size_t i) const {
    const File& f = files_.at(i);
    const size_t row = size_t(f.w) * size_t(f.frames);
    const size_t pal = 24 + row * size_t(f.h);
    bm98::Rgba out(int(row), f.h);
    for (int y = 0; y < f.h; ++y)
        for (size_t x = 0; x < row; ++x) {
            const uint8_t idx = f.data[24 + size_t(y) * row + x] & 31;
            const uint8_t r = f.data[pal + idx * 3], g = f.data[pal + idx * 3 + 1], b = f.data[pal + idx * 3 + 2];
            uint8_t* d = out.at(int(x), y);
            d[0] = uint8_t(std::min(255, b * 255 / 63)), d[1] = uint8_t(std::min(255, g * 255 / 63)), d[2] = uint8_t(std::min(255, r * 255 / 63));
            d[3] = (r | g | b) == 0 ? 0 : 255;   // black = transparent
        }
    return out;
}

bm98::Rgba Bm98PtrDoc::frame(size_t i, int fr) const {
    const File& f = files_.at(i);
    const bm98::Rgba all = strip(i);
    bm98::Rgba out(f.w, f.h);
    fr = std::clamp(fr, 0, f.frames - 1);
    for (int y = 0; y < f.h; ++y) std::copy_n(all.at(fr * f.w, y), size_t(f.w) * 4, out.at(0, y));
    return out;
}

bool Bm98PtrDoc::import_strip(size_t i, const bm98::Rgba& in) {
    File& f = files_.at(i);
    const int W = f.w * f.frames, H = f.h;
    if (in.w <= 0 || in.h <= 0) return false;
    // resample to the size of the strip (nearest neighbour; the common case has exactly this size)
    bm98::Rgba s(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) std::copy_n(in.at(x * in.w / W, y * in.h / H), 4, s.at(x, y));
    // palette: black (transparent) + up to 31 colours by median cut on the opaque pixels
    std::vector<std::array<int, 3>> cols;
    std::map<uint32_t, int> hist;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint8_t* p = s.at(x, y);
            if (p[3] < 128) continue;
            ++hist[uint32_t(p[2] >> 2) << 12 | uint32_t(p[1] >> 2) << 6 | uint32_t(p[0] >> 2)];   // 6 bit per channel like the VGA palette
        }
    struct Box { std::vector<std::pair<uint32_t, int>> c; };
    std::vector<Box> boxes(1);
    for (auto& kv : hist) boxes[0].c.push_back(kv);
    auto chan = [](uint32_t k, int ch) { return int(ch == 0 ? (k >> 12) & 63 : ch == 1 ? (k >> 6) & 63 : k & 63); };
    while (boxes.size() < 31) {
        size_t bi = 0;
        int best = -1, bch = 0;
        for (size_t b = 0; b < boxes.size(); ++b) {
            if (boxes[b].c.size() < 2) continue;
            for (int ch = 0; ch < 3; ++ch) {
                int lo = 63, hi = 0;
                for (auto& e : boxes[b].c) lo = std::min(lo, chan(e.first, ch)), hi = std::max(hi, chan(e.first, ch));
                if (hi - lo > best) best = hi - lo, bi = b, bch = ch;
            }
        }
        if (best < 0) break;
        auto& c = boxes[bi].c;
        std::sort(c.begin(), c.end(), [&](auto& a, auto& b) { return chan(a.first, bch) < chan(b.first, bch); });
        long total = 0, acc = 0;
        for (auto& e : c) total += e.second;
        size_t cut = 1;
        for (size_t k = 0; k < c.size(); ++k) {
            acc += c[k].second;
            if (acc * 2 >= total) { cut = std::max<size_t>(1, std::min(k + 1, c.size() - 1)); break; }
        }
        Box nb;
        nb.c.assign(c.begin() + long(cut), c.end());
        c.resize(cut);
        boxes.push_back(std::move(nb));
    }
    em::Bytes pal(96, 0);   // entry 0 = black = transparent
    for (size_t b = 0; b < boxes.size(); ++b) {
        long n = 0, r = 0, g = 0, bl = 0;
        for (auto& e : boxes[b].c) n += e.second, r += long(chan(e.first, 0)) * e.second, g += long(chan(e.first, 1)) * e.second, bl += long(chan(e.first, 2)) * e.second;
        if (n == 0) continue;
        int R = int(r / n), G = int(g / n), B = int(bl / n);
        if ((R | G | B) == 0) R = 1;   // an opaque pixel must not turn black (= transparent)
        pal[(b + 1) * 3] = uint8_t(R), pal[(b + 1) * 3 + 1] = uint8_t(G), pal[(b + 1) * 3 + 2] = uint8_t(B);
    }
    const size_t usable = boxes.size() + 1;
    const size_t row = size_t(W);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const uint8_t* p = s.at(x, y);
            uint8_t idx = 0;
            if (p[3] >= 128) {
                int bestd = 1 << 30;
                for (size_t k = 1; k < usable; ++k) {
                    const int dr = p[2] / 4 - pal[k * 3], dg = p[1] / 4 - pal[k * 3 + 1], db = p[0] / 4 - pal[k * 3 + 2];
                    const int d = dr * dr + dg * dg + db * db;
                    if (d < bestd) bestd = d, idx = uint8_t(k);
                }
            }
            f.data[24 + size_t(y) * row + size_t(x)] = idx;
        }
    std::copy(pal.begin(), pal.end(), f.data.begin() + long(24 + row * size_t(H)));
    status_ = "Zeiger ersetzt (" + std::to_string(usable) + " Farben)";
    return true;
}

bool Bm98PtrDoc::import_frames(size_t i, const std::vector<bm98::Rgba>& frames) {
    File& f = files_.at(i);
    bm98::Rgba s(f.w * f.frames, f.h);
    for (int fr = 0; fr < f.frames; ++fr) {
        const bm98::Rgba& src = frames.at(size_t(fr) % frames.size());
        for (int y = 0; y < f.h; ++y)
            for (int x = 0; x < f.w; ++x) std::copy_n(src.at(x * src.w / f.w, y * src.h / f.h), 4, s.at(fr * f.w + x, y));
    }
    return import_strip(i, s);
}

} // namespace eddi
