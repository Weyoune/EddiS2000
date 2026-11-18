// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BMH crest editor: the club crests are 38 x 38 cells in the atlas files W\<n>.VGA
// (304 x 38 = 8 crests each). Crest number c lives in file c >> 3 at x = (c & 7) * 38; M3D.MAN stores the number
// per club (low 9 bits of the badge selector). No user interface.
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "formats/bmh_vga.hpp"

namespace eddi {

constexpr int kCrestSize = 38, kCrestsPerFile = 8, kCrestMax = 512;

class BmhCrestDoc {
public:
    explicit BmhCrestDoc(const std::filesystem::path& folder) : folder_(folder) { load_colors(); }

    void load_colors();                                   // M3PC.COL (read again when the palette changed)
    std::array<uint8_t, 3> color8(int index) const { return pal_[size_t(index) & 255]; }
    bool exists(int cell) const;                          // the atlas file of this cell exists (or was created)
    bmh::Image crest(int cell);                           // 38 x 38 indexed; an unknown cell gives the background colour

    // Editing a crest. begin_stroke() starts one undo step; all draw calls apply to `cell`.
    void begin_stroke(int cell);
    void put(int cell, int x, int y, uint8_t c);
    void flood(int cell, int x, int y, uint8_t c);
    bool undo();
    bool redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }

    // Replaces a crest by an image (BGRA 4 bytes per pixel, any size is scaled to 38 x 38 by nearest neighbour). Transparent
    // and half transparent pixels are mixed with the typical background of the crests (see background()).
    bool import_bgra(int cell, const uint8_t* bgra, int w, int h);
    std::vector<uint8_t> export_bgra(int cell);

    // Copies a crest to another cell (for "own copy" when several clubs share one crest)
    bool copy(int from, int to);
    // First cell that no club uses (`used` holds the cells of all clubs); creates the next atlas file if all cells of the
    // existing files are taken. Returns -1 if everything is used.
    int find_free_cell(const std::vector<int>& used);

    // Background colours under the crests (indices 92..95, a pattern): majority per pixel over the given cells
    void compute_background(const std::vector<int>& cells);

    bool dirty() const;
    bool save();
    void revert();
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

private:
    struct Atlas {
        bmh::Image image;
        bool dirty = false, created = false;
    };
    std::filesystem::path folder_;
    std::array<std::array<uint8_t, 3>, 256> pal_{};
    std::map<int, Atlas> atlases_;
    std::array<uint8_t, kCrestSize * kCrestSize> bg_{};
    bool have_bg_ = false;
    struct Snap {
        int cell;
        std::vector<uint8_t> px;
    };
    std::vector<Snap> undo_, redo_;
    unsigned revision_ = 0;
    std::string status_;

    Atlas* atlas(int file, bool create);
    Snap snapshot(int cell);
    void restore(const Snap& s);
};

} // namespace eddi
