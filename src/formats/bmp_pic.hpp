// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Pictures of Bundesliga Manager Professional (PIC\<n>.VGA sprites, PIC\<n>.CP full screens, PIC\1.PAL palettes). Formats as documented in the
// (MIT licensed) port "bundesliga-manager-rs" (docs/re/vga.md, cp.md, pal.md) and verified on the shipped files:
//   .VGA / .CP: u16 width, u16 height, u16 packed length, then an RLE stream of palette indices (control c: 0x00..0x7F copy c + 1 bytes,
//   0x80 end, 0x81..0xFF repeat the next byte (c & 0x7F) + 1 times); .CP is 320 x 240 (50.CP has 96 junk bytes behind the end marker).
//   Sprites 0..147 use palette indices 0..31, photos 200..229 indices 0..15 (a grey ramp), no palette is stored in the pictures.
//   1.PAL: 3 palettes x 256 x RGB, 6 bit VGA values 0..63 (entry 255 is forced to black by the game).
#include <cstdint>
#include <vector>

#include "formats/binary.hpp"

namespace bmp {

using em::Bytes;

struct Picture {
    int width = 0, height = 0;
    Bytes pixels;       // width * height palette indices
    Bytes tail;         // bytes behind the end marker (only 50.CP has some), kept as read
};

Picture decode_picture(const Bytes& file);     // .VGA and .CP, throws em::FormatError
Bytes encode_picture(const Picture& p);        // the game's own packer (reproduces the shipped files byte for byte)

// 3 x 256 colours, 8 bit RGB (6 bit values scaled), index [palette][entry] -> 0xRRGGBB
struct Palettes {
    uint32_t color[3][256];
};
Palettes decode_pal(const Bytes& file);
// The 16 colour grey ramp the game installs for the photos 200..229
uint32_t photo_color(int index);

} // namespace bmp
