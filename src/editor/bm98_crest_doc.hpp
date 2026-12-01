// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Crest wizard of Bundesliga Manager 97/98 (no user interface): takes one logo, cuts the background away, builds the rotating crest and all
// the other versions the game uses (see formats/bm98_crestgen.hpp) and writes them into the game folder.
//
// Cutting out: a logo with transparency is used as it is. A picture without transparency is cut automatically (flood fill from the border
// with a colour tolerance, soft edge); afterwards the user can remove more with the magic wand (a connected area of similar colour) or
// the eraser, and bring parts back with the restore brush.
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "formats/bm98_crestgen.hpp"

namespace eddi {

class Bm98CrestDoc {
public:
    struct Settings {
        double thickness = 6;        // full thickness of the slab in frame pixels (0 = a flat sheet)
        double perspective = 100;    // camera distance in pixels; large = almost no perspective
        double size = 54;            // largest size of the logo in the 56 x 56 frames
        uint32_t edge_rgb = 0xF0F2F7;  // colour of the edge (0xRRGGBB)
        double gloss = 0;            // 0..1
        bool mirror_back = true;     // the back shows the logo mirrored, as in most original strips (measured); Dresden is an exception
        double background_dim = 0.75;  // the 256 x 256 background crest is shown darker in the original (measured 0.6 .. 0.85)
    };
    Settings s;

    // source ---------------------------------------------------------------------------------------------------------------------------
    bool set_source(bm98::Rgba img);             // keeps the picture; runs auto_cutout() when it has no transparency
    bool has_source() const { return src_.w > 0; }
    bool had_alpha() const { return had_alpha_; }
    const bm98::Rgba& source() const { return src_; }
    bm98::Rgba cutout() const;                   // source with the mask as alpha
    int mask_at(int x, int y) const { return mask_[size_t(y) * size_t(src_.w) + size_t(x)]; }

    // cutting out ----------------------------------------------------------------------------------------------------------------------
    void auto_cutout(int tolerance);             // background = the colour of the border; 0..100
    void wand(int x, int y, int tolerance);      // removes the connected area whose colour is close to the clicked pixel
    void brush(int x, int y, int radius, bool erase);   // erase = make transparent, else restore from the source
    void reset_cutout();                         // the transparency of the source (or a new automatic cut)
    void undo();                                 // one step back (each wand click or brush stroke start counts as a step)
    void begin_stroke();                         // call before the first brush() of a stroke
    int auto_tolerance = 28;

    // building -------------------------------------------------------------------------------------------------------------------------
    bm98::SpinParams spin_params() const;
    std::vector<bm98::Rgba> frames(int samples = 3) const;   // 64 frames of 56 x 56 (samples: anti-aliasing per pixel side; 2 is enough for a preview)
    std::vector<bm98::Rgba> spin_custom(int frames, int size, int samples) const;   // one full turn in `frames` pictures of size x size (mouse pointer)
    bm98::Rgba crest256() const;                 // background crest 256 x 256 (dimmed)
    bm98::Rgba icon24() const;                   // 24 x 24 icon

    // the game folder ------------------------------------------------------------------------------------------------------------------
    struct Slot { int number; std::string clubs; };
    static std::map<int, std::string> club_names(const std::filesystem::path& game);   // crest number -> names of the clubs that use it (M3D.MAN)
    static std::vector<int> crest_numbers(const std::filesystem::path& game);   // numbers of the existing WAPPEN\Wnn.ALL
    static std::vector<std::filesystem::path> caches(const std::filesystem::path& game);  // wap_sup.bin, lomemwap.img found in the game folder
    struct Result {
        bool ok = false;
        std::vector<std::string> written;        // names of the files that were written
        std::string message;
    };
    // writes W<n>.ALL, <nnn>T.ALL, WAPICONS.ALL (cell n - 1) and WAPPEN.IMG (picture n); each file keeps a one-time .bak. The caches are not touched.
    Result apply(const std::filesystem::path& game, int number) const;
    static int remove_caches(const std::filesystem::path& game);   // returns how many files were deleted

private:
    bm98::Rgba src_;
    std::vector<uint8_t> mask_, source_mask_;
    std::vector<std::vector<uint8_t>> undo_;
    bool had_alpha_ = false;
    void push_undo();
};

} // namespace eddi
