// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmp_font_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {
namespace {

constexpr size_t kSegment = 0x35ac0;     // image offset of the graphics library segment 35ac:0000
constexpr size_t kFontTable = 0x03fc;    // font count word, then near pointers to the descriptors
constexpr const char* kNames[3] = {"micro4", "flow", "newbold"};

} // namespace

bool BmpFontDoc::load() {
    fonts_.clear();
    dirty_ = false;
    std::error_code ec;
    exe_.clear();
    for (const char* n : {"BMP.EXE", "BMMAIN.EXE"})
        if (fs::is_regular_file(folder_ / n, ec)) {
            exe_ = folder_ / n;
            break;
        }
    if (exe_.empty()) {
        status_ = "BMP.EXE nicht gefunden";
        return false;
    }
    try {
        orig_packed_ = em::read_file(exe_);
        pack_ = bmp::unpack_exe(orig_packed_);
        const auto& im = pack_.image;
        if (im.size() < kSegment + 0x1000 || em::le16(im, kSegment + kFontTable) != 4) throw em::FormatError("keine Schrifttabelle an der erwarteten Stelle");
        for (size_t k = 1; k < 4; ++k) {  // index 0 (normal.font) is a stub without glyphs
            const size_t desc = kSegment + em::le16(im, kSegment + kFontTable + 2 + 2 * k);
            Font f;
            const size_t name_at = kSegment + em::le16(im, desc);
            f.name.assign(reinterpret_cast<const char*>(&im.at(name_at)));
            f.height = em::le16(im, desc + 2);
            f.descent = em::le16(im, desc + 4);
            if (f.name.size() < 6 || f.name.compare(f.name.size() - 5, 5, ".font") != 0 || f.height < 1 || f.height > 32) throw em::FormatError("Schriftbeschreibung unplausibel");
            f.name.resize(f.name.size() - 5);
            for (int c = 0; c < kGlyphs; ++c) f.ptr.push_back(em::le16(im, desc + 6 + 2 * size_t(c)));
            fonts_.push_back(std::move(f));
        }
        for (const Font& f : fonts_)
            if (f.name != kNames[0] && f.name != kNames[1] && f.name != kNames[2]) throw em::FormatError("unbekannte Schrift " + f.name);
    } catch (const std::exception& e) {
        fonts_.clear();
        status_ = std::string("Schriften nicht lesbar: ") + e.what();
        return false;
    }
    status_ = exe_.filename().string() + " gelesen: " + std::to_string(fonts_.size()) + " Schriften";
    return true;
}

size_t BmpFontDoc::glyph_at(size_t f, int ch) const { return kSegment + size_t(fonts_.at(f).ptr.at(size_t(ch - kFirst))); }

int BmpFontDoc::width(size_t f, int ch) const { return ch < kFirst || ch > kLast ? 0 : pack_.image.at(glyph_at(f, ch)); }

bool BmpFontDoc::pixel(size_t f, int ch, int x, int y) const {
    const int w = width(f, ch);
    if (x < 0 || y < 0 || x >= w || y >= fonts_.at(f).height) return false;
    const size_t stride = size_t((w + 7) / 8);
    return (pack_.image.at(glyph_at(f, ch) + 1 + size_t(y) * stride + size_t(x / 8)) & (0x80 >> (x & 7))) != 0;
}

bool BmpFontDoc::glyph_editable(size_t f, int ch) const {
    const int w = width(f, ch);
    const size_t n = size_t((w + 7) / 8) * size_t(fonts_.at(f).height);
    for (size_t k = 0; k < n; ++k)
        if (pack_.source.at(glyph_at(f, ch) + 1 + k) < 0) return false;
    return true;
}

int BmpFontDoc::shared_with(size_t f, int ch) const {
    const int p = fonts_.at(f).ptr.at(size_t(ch - kFirst));
    for (int c = kFirst; c <= kLast; ++c)
        if (c != ch && fonts_.at(f).ptr[size_t(c - kFirst)] == p) return c;
    return -1;
}

bool BmpFontDoc::set_pixel(size_t f, int ch, int x, int y, bool on) {
    const int w = width(f, ch);
    if (ch < kFirst || ch > kLast || x < 0 || y < 0 || x >= w || y >= fonts_.at(f).height) return false;
    const size_t stride = size_t((w + 7) / 8);
    const size_t at = glyph_at(f, ch) + 1 + size_t(y) * stride + size_t(x / 8);
    uint8_t v = pack_.image[at];
    const uint8_t mask = uint8_t(0x80 >> (x & 7));
    v = on ? uint8_t(v | mask) : uint8_t(v & ~mask);
    if (v == pack_.image[at]) return true;
    if (!pack_.patch(at, v)) {
        status_ = "Dieses Zeichen liegt in einem gepackten Lauf der EXE und lässt sich nicht ändern";
        return false;
    }
    dirty_ = true;
    return true;
}

bool BmpFontDoc::save() {
    try {
        if (!dirty_) {
            status_ = "Schriften unverändert";
            return true;
        }
        bmp::ExePack check = bmp::unpack_exe(pack_.packed);   // the patched file must unpack to exactly the edited image
        if (check.image != pack_.image || pack_.packed.size() != orig_packed_.size()) throw WriteError("EXE passt nicht zum bearbeiteten Abbild");
        safe_write(exe_, pack_.packed);
        orig_packed_ = pack_.packed;
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    dirty_ = false;
    status_ = exe_.filename().string() + " gespeichert";
    return true;
}

std::string BmpFontDoc::char_label(int ch) {
    switch (ch) {
    case '[': return "[  (Ä)";
    case '\\': return "\\  (Ö)";
    case ']': return "]  (Ü)";
    case '{': return "{  (ä)";
    case '|': return "|  (ö)";
    case '}': return "}  (ü)";
    case '~': return "~  (ß)";
    case ' ': return "(Leerzeichen)";
    default: return std::string(1, char(ch));
    }
}

} // namespace eddi
