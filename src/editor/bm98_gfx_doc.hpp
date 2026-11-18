// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BM98 picture editor for GRAFIK\GFX.BIN: an archive of up to 4000 raw pictures (969 in the shipped file) (OpenBM98 notes, docs/media.md).
//   u32 table size (16000) = 4000 entries of u32 file offsets; block i runs up to the offset of block i + 1 (the last to the end).
//   block: u32 width, u32 height, width * height * 2 bytes RGB565 little endian (no palette, no compression).
// Pictures are edited in place: the size of a picture never changes, so the archive keeps its layout and only the touched
// blocks are written back. No user interface.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

class Bm98GfxDoc {
public:
    explicit Bm98GfxDoc(const std::filesystem::path& game_folder) : file_(game_folder / "GRAFIK" / "GFX.BIN") {}

    bool load();    // reads the whole archive (about 50 MB)
    bool save();    // one-time .bak copy of the archive, then the changed blocks are written in place
    void revert() { load(); }
    bool dirty() const { return !dirty_blocks_.empty(); }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

    size_t count() const { return offsets_.size(); }
    int width(size_t i) const { return int(w_.at(i)); }
    int height(size_t i) const { return int(h_.at(i)); }
    bool changed(size_t i) const;

    // Pixels as 0xRRGGBB (8 bit per channel, expanded from RGB565 by bit repetition)
    uint32_t pixel(size_t i, int x, int y) const;
    // Editing: begin_stroke() starts an undo step for the picture; colours are 0xRRGGBB and are reduced to RGB565
    void begin_stroke(size_t i);
    void put(size_t i, int x, int y, uint32_t rgb);
    void flood(size_t i, int x, int y, uint32_t rgb);
    bool undo();
    bool redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }

    // BGRA 4 bytes per pixel; import scales the image to the size of the picture (nearest neighbour), alpha < 128 keeps the old pixel
    bool import_bgra(size_t i, const uint8_t* bgra, int w, int h);
    std::vector<uint8_t> export_bgra(size_t i) const;
    // Brings a picture back to the state in the file
    bool reset(size_t i);

    static uint16_t to565(uint32_t rgb) { return uint16_t(((rgb >> 19 & 31) << 11) | ((rgb >> 10 & 63) << 5) | (rgb >> 3 & 31)); }
    static uint32_t from565(uint16_t v) {
        uint32_t r = v >> 11 & 31, g = v >> 5 & 63, b = v & 31;
        return ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    }

private:
    std::filesystem::path file_;
    em::Bytes data_;
    std::vector<uint32_t> offsets_, w_, h_;
    std::vector<uint8_t> dirty_flag_;
    std::vector<size_t> dirty_blocks_;
    struct Snap {
        size_t block;
        em::Bytes px;
    };
    std::vector<Snap> undo_, redo_;
    unsigned revision_ = 0;
    std::string status_;

    uint8_t* px(size_t i) { return data_.data() + offsets_[i] + 8; }
    const uint8_t* px(size_t i) const { return data_.data() + offsets_[i] + 8; }
    size_t bytes_of(size_t i) const { return size_t(w_[i]) * h_[i] * 2; }
    void mark(size_t i);
    Snap snapshot(size_t i) const;
};

} // namespace eddi
