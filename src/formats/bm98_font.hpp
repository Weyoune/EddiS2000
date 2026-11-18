// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// FONT\*.FNT of Bundesliga Manager 97/98: one 8 bit picture strip with all glyphs side by side. Layout as read by the game
// (BM98.EXE sub_40B01A; verified by the exact file size of all FNT files of BM98 and BM97):
//
//   0x000  4 bytes  "FONT" ("TNOF" in AR20/AR24; the game does not look at it)
//   0x004  768 bytes palette RGB (the strip uses indices into it, index 0 = background)
//   0x304  u8 first character, u8 last character (0x20 .. 0xFF), n = last - first + 1
//   0x306  u16 height of the strip, u16 "extra" (6 in HELV08; probably the line spacing or the baseline, kept as read)
//   0x30A  n x u16 x offset of every glyph inside the strip
//          n x u8  width of every glyph (the advance is this width plus the letter spacing of the font object, 1)
//          u16 width of the strip, then width * height bytes (row by row), then one trailing byte
#include <cstdint>
#include <vector>

#include "formats/binary.hpp"

namespace bm98 {

using em::Bytes;

struct FontFile {
    Bytes magic;                  // 4 bytes
    Bytes palette;                // 768 bytes
    int first = 0x20, last = 0xFF;
    int height = 0, extra = 0;
    std::vector<uint16_t> x;      // per character
    Bytes widths;                 // per character
    int strip_width = 0;
    Bytes pixels;                 // strip_width * height palette indices
    uint8_t trailer = 0;
    size_t count() const { return size_t(last - first + 1); }
};

FontFile decode_font(const Bytes& file);   // throws em::FormatError
Bytes encode_font(const FontFile& f);      // byte-identical for an unchanged font

} // namespace bm98
