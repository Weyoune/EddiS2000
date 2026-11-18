// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Goal scene animations of Bundesliga Manager Professional (TORE\<n>.T = goal, .V = missed chance, optional suffix E = penalty, J = joke scene).
// Format as documented in the (MIT licensed) port "bundesliga-manager-rs" (docs/re/tore.md, reconstructed from BMMAIN.EXE):
//   12 bytes "BM-Ed1.3-WK\0", 4 x u8 frame index at which sound 2, 3, 4, 5 starts (0xFF = never), u8 index of the last frame,
//   (last + 1) frames of 164 bytes (u8 camera x, u8 camera y, 27 objects of 6 bytes: u16 x, u8 y (relative to pitch row 0x23), u8 0, u16 sprite id),
//   u8 length n of the author block, n bytes author name (NUL terminated), then possibly a few extra bytes (kept as read).
// Sprite ids: 0..58 team A, 59..117 team B, 118..139 neutral (referee ...), >= 142 ball cells (4 pixels wide), 1000 left goal frame, > 1000 right goal frame.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace bmp {

using em::Bytes;

constexpr size_t kObjects = 27, kFrameSize = 164;

struct SceneObject {
    uint16_t x = 0;
    uint8_t y = 0;
    uint8_t pad = 0;      // always 0 in the shipped files, kept as read
    uint16_t sprite = 0;
};

struct SceneFrame {
    uint8_t camera_x = 0, camera_y = 0;
    std::array<SceneObject, kObjects> obj{};
};

struct Scene {
    std::array<uint8_t, 4> sound{{0xFF, 0xFF, 0xFF, 0xFF}};  // frame index of the sounds 2..5
    std::vector<SceneFrame> frames;                         // at least 1, at most 127
    uint8_t author_len = 0;                                  // the length byte as read (the author block is author_len bytes)
    Bytes author;                                            // the author block bytes
    Bytes tail;                                              // anything after the author block
    std::string author_text() const;                         // up to the first NUL
};

Scene parse_scene(const Bytes& file);       // throws em::FormatError
Bytes serialize_scene(const Scene& s);      // byte-identical for an unmodified scene

} // namespace bmp
