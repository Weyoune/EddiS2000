// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Pictures of Bundesliga Manager Professional (PIC\*.VGA sprites, PIC\*.CP screens; see formats/bmp_pic.hpp): list, pixels in palette indices,
// PNG-style import by nearest palette colour, safe saving. The pictures carry no palette: the game's palettes are PIC\1.PAL (three of them) and,
// for the photos 200..229, a 16 colour grey ramp. No user interface.
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "formats/bmp_pic.hpp"

namespace eddi {

class BmpPicDoc {
public:
    explicit BmpPicDoc(const std::filesystem::path& game_folder) : dir_(game_folder / "PIC") {}
    bool load();
    bool save();                      // writes the changed pictures (one-time .bak each), the picture is read back before the file is replaced
    bool dirty() const;
    size_t count() const { return files_.size(); }
    int id(size_t i) const { return files_.at(i).id; }
    bool is_cp(size_t i) const { return files_.at(i).cp; }
    bool readable(size_t i);
    int width(size_t i);
    int height(size_t i);
    bool changed(size_t i) const;
    int index_of_id(int id, bool cp = false) const;    // position in the list, -1 if there is no such picture

    // Palette 0..2 of PIC\1.PAL; photos (ids 200..229) always use the grey ramp
    void set_palette(int p) { palette_ = std::clamp(p, 0, 2); }
    int palette() const { return palette_; }
    uint32_t color(size_t i, int index) const;          // 0xRRGGBB
    int max_index(size_t i) const;                      // highest palette index an edit may use (31 sprites, 15 photos, 254 screens)
    int pixel(size_t i, int x, int y);
    bool set_pixel(size_t i, int x, int y, int index);
    std::vector<uint8_t> export_bgra(size_t i);
    bool import_bgra(size_t i, const uint8_t* bgra, int w, int h);   // scaled to the size of the picture, nearest colour among 0..max_index
    void reset(size_t i);
    const std::string& status() const { return status_; }

private:
    struct File {
        std::filesystem::path path;
        int id = 0;
        bool cp = false;
        bool tried = false, ok = false;
        bmp::Picture pic, orig;
        bmp::Bytes original_bytes;
    };
    bool ensure(size_t i);
    std::filesystem::path dir_;
    std::vector<File> files_;
    bmp::Palettes pal_{};
    bool has_pal_ = false;
    int palette_ = 0;
    std::string status_;
};

} // namespace eddi
