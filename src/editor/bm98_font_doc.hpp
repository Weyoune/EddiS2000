// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Fonts of Bundesliga Manager 97/98 (FONT\*.FNT, see formats/bm98_font.hpp): list, glyph pixels in palette colours, whole-strip export and import.
// Glyphs keep their position and width (changing widths would shift all following glyphs); only pixels change. No user interface.
#include <filesystem>
#include <string>
#include <vector>

#include "formats/bm98_font.hpp"

namespace eddi {

class Bm98FontDoc {
public:
    explicit Bm98FontDoc(const std::filesystem::path& game_folder) : dir_(game_folder / "FONT") {}
    bool load();
    bool save();                      // writes the changed fonts (one-time .bak each)
    bool dirty() const;
    size_t count() const { return files_.size(); }
    const std::string& name(size_t f) const { return files_.at(f).name; }
    bool changed(size_t f) const { return files_.at(f).font.pixels != files_.at(f).orig.pixels; }

    int height(size_t f) const { return files_.at(f).font.height; }
    int first(size_t f) const { return files_.at(f).font.first; }
    int last(size_t f) const { return files_.at(f).font.last; }
    int glyph_x(size_t f, int ch) const { return files_.at(f).font.x.at(size_t(ch - first(f))); }
    int glyph_w(size_t f, int ch) const { return files_.at(f).font.widths.at(size_t(ch - first(f))); }
    int strip_width(size_t f) const { return files_.at(f).font.strip_width; }
    // Palette indices actually used by the strip of the original file (the colours an edit may use)
    std::vector<int> used_colors(size_t f) const;
    uint32_t color(size_t f, int index) const;   // 0xRRGGBB
    int pixel(size_t f, int x, int y) const { return files_.at(f).font.pixels.at(size_t(y) * size_t(strip_width(f)) + size_t(x)); }
    // Sets a pixel inside the glyph `ch` (x, y relative to the glyph); false outside the glyph or for an unused palette index
    bool set_glyph_pixel(size_t f, int ch, int x, int y, int index);
    std::vector<uint8_t> strip_bgra(size_t f) const;                              // index 0 is shown as its palette colour
    bool import_strip_bgra(size_t f, const uint8_t* bgra, int w, int h);          // scaled to the strip, nearest used palette colour
    void reset(size_t f) { files_.at(f).font.pixels = files_.at(f).orig.pixels; }
    const std::string& status() const { return status_; }

private:
    // The game replaces an all-zero palette by black (index 0) and white (index 1, 2 and 3 bytes of 255)
    static bm98::Bytes effective_palette(const bm98::FontFile& f);
    struct File {
        std::filesystem::path path;
        std::string name;
        bm98::FontFile font, orig;
        bm98::Bytes original_bytes;
    };
    std::filesystem::path dir_;
    std::vector<File> files_;
    std::string status_;
};

} // namespace eddi
