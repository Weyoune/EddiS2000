// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Icon sheets of Bundesliga Manager 97/98: FASTGFX\*.ALL, uncompressed "ALLF" files (verified on all BM98 and BM97 files):
//   0x00 "ALLF", 0x04 u32 width, 0x08 u32 height, 0x44 u32 bytes per frame (= width * height * 2), 72 byte header,
//   then n frames of width x height RGB565 little endian, then an 8 byte trailer. The colour 0x07E0 (pure green) is the key
//   colour the game treats as transparent. (The coats of arms in WAPPEN\*.ALL carry the same signature but are compressed and are
//   not handled here: such files are skipped.) Edits change pixels in place; header, trailer and file size stay as they are.
// No user interface.
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

class Bm98AllDoc {
public:
    explicit Bm98AllDoc(const std::filesystem::path& game_folder) : dir_(game_folder / "FASTGFX") {}
    static constexpr uint16_t kKey = 0x07E0;

    bool load();
    bool save();                   // writes changed files (one-time .bak each)
    bool dirty() const;
    size_t count() const { return files_.size(); }          // files
    const std::string& name(size_t f) const { return files_.at(f).name; }
    size_t frames(size_t f) const { return files_.at(f).frames; }
    int width(size_t f) const { return files_.at(f).w; }
    int height(size_t f) const { return files_.at(f).h; }
    bool changed(size_t f) const { return files_.at(f).data != files_.at(f).orig; }
    std::vector<uint8_t> export_bgra(size_t f, size_t frame) const;   // key colour gets alpha 0
    bool import_bgra(size_t f, size_t frame, const uint8_t* bgra, int w, int h);  // alpha < 128 becomes the key colour
    void reset(size_t f) { files_.at(f).data = files_.at(f).orig; }
    const std::string& status() const { return status_; }

private:
    struct File {
        std::string name;
        int w = 0, h = 0;
        size_t frames = 0;
        em::Bytes data, orig;
    };
    std::filesystem::path dir_;
    std::vector<File> files_;
    std::string status_;
};

} // namespace eddi
