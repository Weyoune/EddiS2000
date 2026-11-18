// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// BMH image files (KB\*.VGA, W\*.VGA), their palette (M3PC.COL) and sound banks (S\2000..2003).
// Ported from OpenBMH (src/formats/vga.cpp, palette.cpp, audio/container.cpp; docs/formats VGA.md,
// COL.md, SOUND.md). Unlike the 1993 Eishockey Manager (formats/vga.hpp) the RLE length is a u32
// and the picture is one continuous stream.
//
// .VGA: u16 width, u16 height, u32 length, `length` bytes RLE (c >= 0x80: next byte repeated
//       c - 0x7F times; c < 0x80: c + 1 literal bytes), the stream ends with one 0x80 marker byte.
//       Seven full screens carry 768 further bytes: a 256-colour palette (6 bit per channel).
#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

#include "formats/binary.hpp"
#include "formats/vga.hpp"  // em::Image, em::Palette

namespace bmh {

using em::Bytes;
using em::FormatError;
using em::Image;

struct VgaFile {
    Image image;
    bool has_palette = false;
    std::array<uint8_t, 768> palette{};  // raw 6-bit values, only if has_palette
};

VgaFile decode_bmh_vga(const Bytes& data);
// Inverse. `palette` (768 raw bytes) is appended when given. decode(encode(x)) gives the same pixels.
Bytes encode_bmh_vga(const Image& image, const std::array<uint8_t, 768>* palette = nullptr);

// M3PC.COL: 256 x (R, G, B), 6 bit per channel. Kept raw so unknown high bits survive a save.
struct Colors {
    std::array<uint8_t, 768> raw{};
    // 8-bit channel as the game's DAC shows it: (v6 * 255 + 31) / 63
    static int to8(int v6) { return ((v6 & 63) * 255 + 31) / 63; }
    std::array<int, 3> rgb8(int i) const { return {to8(raw[size_t(i) * 3]), to8(raw[size_t(i) * 3 + 1]), to8(raw[size_t(i) * 3 + 2])}; }
};
Colors decode_colors(const Bytes& data);  // needs >= 768 bytes, extra bytes are ignored by the game
Bytes encode_colors(const Colors& c, const Bytes& original);  // replaces the first 768 bytes, keeps any tail

// ---- Sound banks ----------------------------------------------------------------------------------
struct SoundSample {
    uint16_t rate = 22050;
    Bytes pcm;  // unsigned 8-bit mono
    std::array<uint8_t, 16> descriptor{};  // original descriptor; start/length/rate are rewritten on save
};

struct SoundBank {
    Bytes bytes;  // the original file; non-sample chunks stay byte-identical
    size_t samp_payload_at = 0, samp_payload_size = 0;
    uint16_t samp_word0 = 0;
    std::vector<SoundSample> samples;
    bool contiguous = false;  // samples lie back to back in descriptor order, so they can be replaced
    int32_t form_len_delta = 0;  // FORM length field minus (file size - 8): -8 .. 0 (2003 has the whole file size)
};

SoundBank decode_sound_bank(const Bytes& file);
// Rebuilds the file with the current samples. Throws FormatError if offsets/lengths exceed 16 bits.
Bytes encode_sound_bank(const SoundBank& bank);

// WAV helpers for the editor
Bytes make_wav(const SoundSample& s);
// 8/16-bit PCM, any channel count (mixed to mono); resampled linearly to `target_rate`.
Bytes pcm_from_wav(const Bytes& wav, uint16_t target_rate);

}  // namespace bmh
