// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// "ALLF" picture files of Bundesliga Manager 97/98 (FASTGFX\*.ALL, WAPPEN\*.ALL, GRAFIK\*.ALL ...), as read by the game's loader
// (BM98.EXE sub_40E4C7, unpacker sub_4DB554):
//
//   0x00 "ALLF"            0x04 u32 width       0x08 u32 height
//   0x0C 13 x u32 offsets (-1 = not present): [1] 16 bit (RGB565) data, [2] 15 bit (RGB555) data, [3] 8 bit data, [4] palette (768 raw bytes)
//   at a data offset: u32 mode (0 = raw, 1 = packed), u32 size of what follows (v34), then
//     raw:    width * height * 2 bytes (16/15 bit) or width * height bytes (8 bit)
//     packed: a 24 byte pack header h0..h5 (h0 = bytes copied literally from the end, h1 = unpacked size, h2 = packed size),
//             h2 packed bytes, and, if h2 + 24 < v34, a 4 byte checksum = h1 + h0 + v34 + h2 + h3 + sum of the packed bytes
//
// The packed form is a backwards LZ: the packed bytes are read from the end towards the start while the output is written from the end
// towards the start. Control byte c: bit 7 clear = copy with offset (next byte << 2 | c >> 5) and length (c & 31) + 2;
// 0xFF = long copy (length (b1 & 31) + 2 + b3 + b4 * 256, offset from b1 and b2); other values with bit 7 set = (c & 0x7F) + 1 literal bytes.
// A copy reads from the already written output at distance offset + length. The game stores each picture twice, as RGB565 and as RGB555,
// because it takes the one that matches the display; an editor must keep both in step.
#include <array>
#include <cstdint>
#include <vector>

#include "formats/binary.hpp"

namespace bm98 {

using em::Bytes;

// Unpacks one packed block (pack header stripped): `packed` are the h2 bytes, `out_size` = h1, `literal_tail` = h0.
// Throws em::FormatError for a stream that does not fill the output exactly.
Bytes unpack_backward(const Bytes& packed, size_t out_size, size_t literal_tail);

// Packs `data` so that unpack_backward() restores it (greedy matcher, always valid, not as small as the original packer).
Bytes pack_backward(const Bytes& data);

struct AllfImage {
    bool present = false;
    bool packed = false;     // the file stored it packed
    Bytes pixels;            // unpacked: w*h*2 (16/15 bit) or w*h (8 bit)
    Bytes block;             // the bytes of the block as in the file (mode, size, data), for writing it back unchanged
    Bytes original_pixels;   // pixels as read, to tell whether the image changed
    bool changed() const { return pixels != original_pixels; }
};

struct AllfPicture {
    int width = 0, height = 0;
    Bytes header;            // the first 0x40 bytes as read
    AllfImage rgb565, rgb555, indexed;
    Bytes palette;           // 768 bytes if present
};

AllfPicture decode_allf(const Bytes& file);   // throws em::FormatError
Bytes encode_allf(const AllfPicture& pic);    // unchanged images keep their original block; changed ones are packed again if they were packed

// RGB565 <-> RGB555 (the 15 bit copy is derived from the 16 bit one after an edit; the key colour 0x07E0 maps to 0x03E0)
uint16_t rgb565_to_555(uint16_t v);

} // namespace bm98

namespace bm98 {

// "IMAG" files (GRAFIK\ALPHA<n>.IMG): overlay pictures of the game. Layout (BM98.EXE sub_40DC84):
//   "IMAG", u32 = file size - 9, u8 packed flag; flag 0: the data follows at 0x09; flag 1: a pack header h0 h1 h2 (3 x u32, as in ALLF),
//   12 more bytes, then h2 packed bytes (same backward LZ as ALLF). The unpacked data has five planes' worth of bytes for w * h pixels:
//   8 bit alpha (0..15, w*h bytes), then the colour image as RGB555 (2*w*h) and as RGB565 (2*w*h). The picture size is not in the file;
//   the game knows it per file number (table in sub_48B867, reproduced in imag_size()).
struct ImagPicture {
    int width = 0, height = 0;
    bool packed = false;
    bool headerless = false;   // ALPHA41.IMG: no "IMAG" header, the file is the 5 planes themselves
    Bytes skipped;           // the 12 bytes behind the pack header, kept as read
    Bytes data;              // 5 * w * h bytes: alpha, rgb555, rgb565
    Bytes original_data;
    bool changed() const { return data != original_data; }
    uint8_t* alpha() { return data.data(); }
    uint8_t* rgb555() { return data.data() + size_t(width) * size_t(height); }
    uint8_t* rgb565() { return data.data() + 3 * size_t(width) * size_t(height); }
};

// Size of ALPHA<file>.IMG's picture, false if the file number is not in the game's table.
bool imag_size(int file_number, int& width, int& height);
// Reads the picture; if the size is unknown pass width = height = 0 to let it be derived from the data size when `file_number` is not in the table
// (then width = data size / 5 and height = 1, i.e. not a real picture size).
ImagPicture decode_imag(const Bytes& file, int width, int height);
Bytes encode_imag(const ImagPicture& pic, const Bytes& original);

} // namespace bm98
