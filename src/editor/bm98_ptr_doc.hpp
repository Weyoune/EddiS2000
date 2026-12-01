// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Mouse pointers of Bundesliga Manager 97/98 (PTR\STD.PTR, UHR.PTR, LOW.PTR, KRZ.PTR; no user interface). The game does not use Windows cursors
// but draws these pictures itself (OpenBM98 cursor.md): six little endian u32 (width of ONE picture, height, number of pictures, delay in
// 55 ms ticks, hot spot x, hot spot y), then (width * frames) * height palette indices (the pictures lie side by side in every row) and a palette of
// 32 entries of 3 bytes (6 bit VGA, 0..63). A pixel whose palette colour is black is transparent. UHR.PTR is the waiting pointer: a rotating
// "BM98" logo of 32 pictures of 32 x 32.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/bm98_crestgen.hpp"
#include "formats/binary.hpp"

namespace eddi {

class Bm98PtrDoc {
public:
    explicit Bm98PtrDoc(const std::filesystem::path& game_folder) : dir_(game_folder / "PTR") {}
    bool load();                                  // reads the PTR files that exist
    bool save();                                  // writes the changed files (one-time .bak each)
    bool dirty() const;
    size_t count() const { return files_.size(); }
    const std::string& name(size_t i) const { return files_.at(i).name; }
    int width(size_t i) const { return files_.at(i).w; }
    int height(size_t i) const { return files_.at(i).h; }
    int frames(size_t i) const { return files_.at(i).frames; }
    int delay(size_t i) const { return files_.at(i).delay; }
    int hot_x(size_t i) const { return files_.at(i).hx; }
    int hot_y(size_t i) const { return files_.at(i).hy; }
    bool changed(size_t i) const { return files_.at(i).data != files_.at(i).orig; }
    void set_hot_spot(size_t i, int x, int y, int delay);
    bm98::Rgba frame(size_t i, int f) const;      // picture f as BGRA (transparent = alpha 0)
    bm98::Rgba strip(size_t i) const;             // all pictures side by side
    // Replaces the pictures by a strip (frames * width) x height, or by one picture (width x height) for a pointer with one picture; at most 31 colours
    // plus black (= transparent) are used (median cut). The size and the number of pictures of the file stay as they are.
    bool import_strip(size_t i, const bm98::Rgba& strip);
    bool import_frames(size_t i, const std::vector<bm98::Rgba>& frames);   // one picture per frame, scaled to the size of the file
    void reset(size_t i) { files_.at(i).data = files_.at(i).orig; }
    const std::string& status() const { return status_; }

private:
    struct File {
        std::string name;
        std::filesystem::path path;
        em::Bytes orig, data;
        int w = 0, h = 0, frames = 0, delay = 0, hx = 0, hy = 0;
    };
    std::filesystem::path dir_;
    std::vector<File> files_;
    std::string status_;
    static bool parse(File& f);
    static size_t pixels_at() { return 24; }
    void refresh(File& f) const;
};

} // namespace eddi
