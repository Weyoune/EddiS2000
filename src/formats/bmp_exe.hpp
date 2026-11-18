// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// BMP.EXE (= BMMAIN.EXE of Bundesliga Manager Professional) is a Microsoft EXEPACK executable. This module unpacks its load image and remembers, for every
// byte of the image, where it comes from in the packed file: bytes copied by EXEPACK "copy" commands can be patched in the packed file directly (same file
// size, the unpacked image changes accordingly); bytes produced by "fill" commands cannot. That is enough to edit the fonts compiled into the program
// (docs/re/font.md of the MIT licensed port "bundesliga-manager-rs": three 1-bit fonts micro4, flow and newbold in the graphics library segment 0x35ac).
#include <cstdint>
#include <vector>

#include "formats/binary.hpp"

namespace bmp {

using em::Bytes;

struct ExePack {
    Bytes packed;                  // the whole file as read
    size_t header = 0;             // load image starts at this file offset
    Bytes image;                   // unpacked load image (segment 0 based, relocations not applied)
    std::vector<int32_t> source;   // per image byte: offset in `packed`, or -1 if it was produced by a fill command

    // Patches one byte of the image; false if it cannot be changed (produced by a fill command and different from `value`)
    bool patch(size_t image_offset, uint8_t value);
};

ExePack unpack_exe(const Bytes& exe);        // throws em::FormatError

} // namespace bmp
