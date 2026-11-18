// SPDX-License-Identifier: GPL-3.0-only
#include "editor/font_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

using em::FormatError;
using em::le16;

// ---- FontDoc ------------------------------------------------------------------------------------------------

std::string FontDoc::glyph_label(size_t face, size_t glyph) const {
    const FontFace& f = faces_.at(face);
    if (f.has_replacement && glyph + 1 == f.glyphs.size()) return "Ersatz";
    int c = f.first_char + int(glyph);
    // ISO 646-DE: these seven ASCII slots hold the German special characters
    switch (c) {
    case '[': return "Ä  ( [ )";
    case '\\': return "Ö  ( \\ )";
    case ']': return "Ü  ( ] )";
    case '{': return "ä  ( { )";
    case '|': return "ö  ( | )";
    case '}': return "ü  ( } )";
    case '~': return "ß  ( ~ )";
    }
    if (c == 32) return "Leerzeichen";
    if (c >= 33 && c < 127) return std::string(1, char(c));
    return "Code " + std::to_string(c);
}

void FontDoc::begin_stroke(size_t face, size_t glyph) {
    if (face >= faces_.size() || glyph >= faces_[face].glyphs.size()) return;
    undo_.push_back({face, glyph, faces_[face].glyphs[glyph]});
    if (undo_.size() > 200) undo_.erase(undo_.begin());
    redo_.clear();
}

bool FontDoc::set_pixel(size_t face, size_t glyph, int x, int y, bool on) {
    if (face >= faces_.size() || glyph >= faces_[face].glyphs.size()) return false;
    FontFace& f = faces_[face];
    FontGlyph& g = f.glyphs[glyph];
    if (x < 0 || y < 0 || x >= g.width || y >= f.height) return false;
    uint8_t& p = g.px[size_t(y) * size_t(g.width) + size_t(x)];
    if (p == (on ? 1 : 0)) return false;
    p = on ? 1 : 0;
    touch();
    return true;
}

bool FontDoc::set_advance(size_t face, size_t glyph, int advance) {
    if (face >= faces_.size() || glyph >= faces_[face].glyphs.size() || !faces_[face].advance_editable) return false;
    if (advance < 0 || advance > 64) {
        status_ = "Der Vorschub liegt zwischen 0 und 64 Pixeln";
        return false;
    }
    FontGlyph& g = faces_[face].glyphs[glyph];
    if (g.advance == advance) return true;
    begin_stroke(face, glyph);
    g.advance = advance;
    touch();
    return true;
}

bool FontDoc::clear_glyph(size_t face, size_t glyph) {
    if (face >= faces_.size() || glyph >= faces_[face].glyphs.size()) return false;
    FontGlyph& g = faces_[face].glyphs[glyph];
    if (std::all_of(g.px.begin(), g.px.end(), [](uint8_t v) { return v == 0; })) return false;
    begin_stroke(face, glyph);
    std::fill(g.px.begin(), g.px.end(), 0);
    touch();
    return true;
}

bool FontDoc::paste_glyph(size_t face, size_t glyph, const FontGlyph& from) {
    if (face >= faces_.size() || glyph >= faces_[face].glyphs.size()) return false;
    FontFace& f = faces_[face];
    FontGlyph& g = f.glyphs[glyph];
    int fh = from.width > 0 ? int(from.px.size()) / from.width : 0;
    std::vector<uint8_t> n(g.px.size(), 0);
    for (int y = 0; y < f.height && y < fh; ++y)
        for (int x = 0; x < g.width && x < from.width; ++x) n[size_t(y) * size_t(g.width) + size_t(x)] = from.px[size_t(y) * size_t(from.width) + size_t(x)];
    if (n == g.px) return false;
    begin_stroke(face, glyph);
    g.px = std::move(n);
    touch();
    return true;
}

bool FontDoc::undo() {
    if (undo_.empty()) return false;
    Snap s = undo_.back();
    undo_.pop_back();
    redo_.push_back({s.face, s.glyph, faces_[s.face].glyphs[s.glyph]});
    faces_[s.face].glyphs[s.glyph] = s.g;
    touch();
    return true;
}

bool FontDoc::redo() {
    if (redo_.empty()) return false;
    Snap s = redo_.back();
    redo_.pop_back();
    undo_.push_back({s.face, s.glyph, faces_[s.face].glyphs[s.glyph]});
    faces_[s.face].glyphs[s.glyph] = s.g;
    touch();
    return true;
}

FontBitmap FontDoc::render(size_t face, const std::string& utf8) const {
    FontBitmap out;
    if (face >= faces_.size()) return out;
    const FontFace& f = faces_[face];
    std::vector<size_t> idx = map_text(face, utf8);
    int w = 0;
    for (size_t i : idx) w += std::max(f.glyphs[i].advance, 0);
    out.w = std::max(1, w);
    out.h = f.height;
    out.px.assign(size_t(out.w) * size_t(out.h), 0);
    int pen = 0;
    for (size_t i : idx) {
        const FontGlyph& g = f.glyphs[i];
        for (int y = 0; y < f.height; ++y)
            for (int x = 0; x < g.width; ++x)
                if (g.px[size_t(y) * size_t(g.width) + size_t(x)] && pen + x < out.w) out.px[size_t(y) * size_t(out.w) + size_t(pen + x)] = 1;
        pen += g.advance;
    }
    return out;
}

// ---- BMH ---------------------------------------------------------------------------------------------------------

bool BmhFontDoc::load() {
    faces_.clear();
    raw_.clear();
    reset_undo();
    for (const char* name : {"BMH2.FNT", "BMH3.FNT"}) {
        fs::path p = folder_ / "F" / name;
        std::error_code ec;
        if (!fs::is_regular_file(p, ec)) continue;
        try {
            Raw r;
            r.file = name;
            r.bytes = em::read_file(p);
            const em::Bytes& d = r.bytes;
            if (d.size() < 28) throw FormatError("Datei zu kurz");
            FontFace f;
            f.name = name;
            f.height = le16(d, 0);
            int flags = d[3];
            int nominal = le16(d, 4);
            f.baseline = le16(d, 6);
            f.first_char = d[8];
            int hi = d[9];
            r.modulo = le16(d, 16);
            size_t n = size_t(hi - f.first_char + 2);
            r.bitmap_at = 28;
            r.loc_at = r.bitmap_at + size_t(f.height) * size_t(r.modulo);
            r.spc_at = r.loc_at + n * 4;
            r.has_spacing = flags != 2;
            size_t end = r.spc_at + (r.has_spacing ? n * 2 : 0);
            if (end != d.size()) throw FormatError("Größe passt nicht zum Kopf");
            f.has_replacement = true;
            f.advance_editable = r.has_spacing;
            for (size_t i = 0; i < n; ++i) {
                FontGlyph g;
                size_t off = le16(d, r.loc_at + i * 4), wid = le16(d, r.loc_at + i * 4 + 2);
                if (wid > 0 && (off + wid + 7) / 8 > size_t(r.modulo)) throw FormatError("Zeichen liegt außerhalb der Bitmap");
                g.width = int(wid);
                g.advance = r.has_spacing ? int(int16_t(le16(d, r.spc_at + i * 2))) : nominal;
                g.px.assign(wid * size_t(f.height), 0);
                for (int y = 0; y < f.height; ++y)
                    for (size_t x = 0; x < wid; ++x) {
                        size_t bit = off + x;
                        g.px[size_t(y) * wid + x] = (d[r.bitmap_at + size_t(y) * size_t(r.modulo) + bit / 8] & (0x80 >> (bit % 8))) ? 1 : 0;
                    }
                f.glyphs.push_back(std::move(g));
            }
            faces_.push_back(std::move(f));
            raw_.push_back(std::move(r));
        } catch (const std::exception& e) {
            status_ = std::string(name) + ": " + e.what();
            return false;
        }
    }
    dirty_ = false;
    revision_++;
    status_ = std::to_string(faces_.size()) + " Schriften geladen";
    return !faces_.empty();
}

bool BmhFontDoc::save() {
    // Which faces changed? Compare the glyphs with what the raw bytes decode to.
    for (size_t fi = 0; fi < faces_.size(); ++fi) {
        Raw& r = raw_[fi];
        em::Bytes out = r.bytes;
        const FontFace& f = faces_[fi];
        for (size_t i = 0; i < f.glyphs.size(); ++i) {
            const FontGlyph& g = f.glyphs[i];
            size_t off = le16(out, r.loc_at + i * 4);
            for (int y = 0; y < f.height; ++y)
                for (int x = 0; x < g.width; ++x) {
                    size_t bit = off + size_t(x);
                    uint8_t& byte = out[r.bitmap_at + size_t(y) * size_t(r.modulo) + bit / 8];
                    uint8_t mask = uint8_t(0x80 >> (bit % 8));
                    if (g.px[size_t(y) * size_t(g.width) + size_t(x)]) byte |= mask;
                    else byte &= uint8_t(~mask);
                }
            if (r.has_spacing) {
                out[r.spc_at + i * 2] = uint8_t(g.advance);
                out[r.spc_at + i * 2 + 1] = uint8_t(g.advance >> 8);
            }
        }
        if (out == r.bytes) continue;
        try {
            safe_write(folder_ / "F" / r.file, out);
        } catch (const std::exception& e) {
            status_ = r.file + ": " + e.what();
            return false;
        }
        r.bytes = std::move(out);
    }
    dirty_ = false;
    revision_++;
    status_ = "Schriften gespeichert";
    return true;
}

std::vector<size_t> BmhFontDoc::map_text(size_t face, const std::string& utf8) const {
    const FontFace& f = faces_.at(face);
    std::string iso;
    try {
        iso = em::utf8_to_iso646de(utf8);
    } catch (const std::exception&) {
        for (char c : utf8)
            if (static_cast<unsigned char>(c) < 128) iso.push_back(c);
    }
    std::vector<size_t> out;
    int hi = f.first_char + int(f.glyphs.size()) - 2;
    for (unsigned char c : iso) out.push_back(c >= f.first_char && c <= hi ? size_t(c - f.first_char) : f.glyphs.size() - 1);
    return out;
}

// ---- EM ----------------------------------------------------------------------------------------------------------

namespace {
constexpr size_t kResidentFileBase = 0x1e00 + 0xbbf0;
constexpr size_t kFontTable = 0x6cd;
constexpr size_t kMapping = 0x6ba;
}

bool EmFontDoc::load() {
    faces_.clear();
    offsets_.clear();
    reset_undo();
    exe_ = folder_ / "EM.EXE";
    std::error_code ec;
    if (!fs::is_regular_file(exe_, ec)) exe_ = folder_ / "EM.exe";
    try {
        bytes_ = em::read_file(exe_);
        const em::Bytes& exe = bytes_;
        if (exe.size() < kResidentFileBase + 0x2121 || le16(exe, 0) != 0x5a4d || le16(exe, 8) * 16 != 0x1e00) throw FormatError("EM.EXE hat nicht den erwarteten Aufbau");
        auto word = [&](size_t offset) { return size_t(le16(exe, kResidentFileBase + offset)); };
        for (size_t c = 0; c < mapping_.size(); ++c) {
            uint8_t mapped = c < 32 || c >= 128 ? 32 : uint8_t(c);
            for (size_t n = 0; n < exe.at(kResidentFileBase + kMapping); ++n) {
                size_t p = kResidentFileBase + kMapping + 1 + n * 2;
                if (c >= 32 && c == exe.at(p)) {
                    mapped = exe.at(p + 1);
                    break;
                }
            }
            if (mapped < 32 || mapped >= 128) throw FormatError("Zeichenzuordnung ungültig");
            mapping_[c] = uint8_t(mapped - 32);
        }
        static const char* names[4] = {"Normal", "Mini", "Flow", "NewBold"};
        for (size_t id = 1; id < 4; ++id) {  // face 0 ("normal.font") has only a header in the executable
            size_t header = word(kFontTable + id * 2);
            FontFace f;
            f.name = names[id];
            f.height = int(word(header + 2));
            int descender = int(word(header + 4));
            if (f.height < 1 || f.height > 32 || descender >= f.height) throw FormatError("Schrift-Kopf ungültig");
            f.baseline = f.height - descender - 1;
            f.first_char = 32;
            std::vector<size_t> offs;
            for (size_t c = 0; c < 96; ++c) {
                size_t offset = word(header + 6 + c * 2);
                FontGlyph g;
                g.width = exe.at(kResidentFileBase + offset);
                if (g.width < 1 || g.width > 32) throw FormatError("Zeichenbreite ungültig");
                g.advance = g.width;
                int stride = (g.width + 7) / 8;
                g.px.assign(size_t(g.width) * size_t(f.height), 0);
                for (int y = 0; y < f.height; ++y)
                    for (int x = 0; x < g.width; ++x)
                        g.px[size_t(y) * size_t(g.width) + size_t(x)] = (exe.at(kResidentFileBase + offset + 1 + size_t(y) * size_t(stride) + size_t(x / 8)) & (0x80 >> (x & 7))) ? 1 : 0;
                f.glyphs.push_back(std::move(g));
                offs.push_back(kResidentFileBase + offset);
            }
            faces_.push_back(std::move(f));
            offsets_.push_back(std::move(offs));
        }
    } catch (const std::exception& e) {
        status_ = std::string("EM.EXE: ") + e.what();
        return false;
    }
    dirty_ = false;
    revision_++;
    status_ = "Schriften aus EM.EXE geladen";
    return true;
}

bool EmFontDoc::save() {
    em::Bytes out = bytes_;
    for (size_t fi = 0; fi < faces_.size(); ++fi) {
        const FontFace& f = faces_[fi];
        for (size_t i = 0; i < f.glyphs.size(); ++i) {
            const FontGlyph& g = f.glyphs[i];
            size_t at = offsets_[fi][i];
            int stride = (g.width + 7) / 8;
            for (int y = 0; y < f.height; ++y)
                for (int x = 0; x < g.width; ++x) {
                    uint8_t& byte = out[at + 1 + size_t(y) * size_t(stride) + size_t(x / 8)];
                    uint8_t mask = uint8_t(0x80 >> (x & 7));
                    if (g.px[size_t(y) * size_t(g.width) + size_t(x)]) byte |= mask;
                    else byte &= uint8_t(~mask);
                }
        }
    }
    if (out != bytes_) {
        try {
            safe_write(exe_, out);
        } catch (const std::exception& e) {
            status_ = std::string("EM.EXE: ") + e.what();
            return false;
        }
        bytes_ = std::move(out);
    }
    dirty_ = false;
    revision_++;
    status_ = "Schriften in EM.EXE gespeichert";
    return true;
}

std::vector<size_t> EmFontDoc::map_text(size_t face, const std::string& utf8) const {
    (void)face;
    std::string native;
    for (size_t i = 0; i < utf8.size();) {
        auto c = static_cast<uint8_t>(utf8[i++]);
        if (c < 0x80) {
            native.push_back(char(c));
            continue;
        }
        if (c == 0xc3 && i < utf8.size()) {
            uint8_t next = static_cast<uint8_t>(utf8[i]), v = 0;
            switch (next) {
            case 0x84: v = 0x8e; break;
            case 0x96: v = 0x99; break;
            case 0x9c: v = 0x9a; break;
            case 0xa4: v = 0x84; break;
            case 0xb6: v = 0x94; break;
            case 0xbc: v = 0x81; break;
            case 0x9f: v = 0xe1; break;
            }
            if (v) {
                native.push_back(char(v));
                ++i;
                continue;
            }
        }
        while (i < utf8.size() && (static_cast<uint8_t>(utf8[i]) & 0xc0) == 0x80) ++i;
        native.push_back(' ');
    }
    std::vector<size_t> out;
    for (unsigned char c : native) out.push_back(mapping_[c]);
    return out;
}

} // namespace eddi
