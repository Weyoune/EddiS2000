// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Manager portraits of the Software 2000 games (no user interface). Every game keeps the pictures a manager can choose in one or more picture
// files; this module describes them as "slots" and turns any photo into a picture in the colours of the game.
//
//   BMP   PIC\0.VGA          one strip 163 x 40: 4 portraits of 40 x 40 (separator columns at x = 40, 81, 122), palette indices 1..31 of PIC\1.PAL
//   EM    KB\0.vga           one sheet 122 x 163: 3 x 4 portraits of 40 x 40 (3 ladies, 9 gentlemen; separators on rows / columns 40, 81, 122), palette KB\21.vga
//   BMH   KB\26.VGA          one sheet 256 x 76: 2 x 6 portraits of 38 x 38 (the area right of x = 228 holds a tick and a cross and stays), palette M3PC.COL
//         (Football Limited and Diamond use the same files)
//   BM98  MANAGER\M01.PCX..  13 files of 104 x 112 with their own 256 colour palette (BM97 and BM98)
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "formats/bm98_crestgen.hpp"

namespace eddi {

struct PortraitSlot {
    std::string label;
    int sheet = 0;        // number of the picture the slot lies in (0 for most games)
    int x = 0, y = 0, w = 0, h = 0;
};

class PortraitTarget {
public:
    virtual ~PortraitTarget() = default;
    virtual std::string title() const = 0;                              // name of the game
    virtual const std::vector<PortraitSlot>& slots() const = 0;
    virtual bm98::Rgba sheet(int id) const = 0;                         // the picture as it is now (BGRA)
    virtual const std::vector<uint32_t>& palette(int id) const = 0;     // colours a portrait may use (0xRRGGBB), never empty
    virtual bool put(size_t slot, const bm98::Rgba& tile) = 0;          // writes a tile of palette colours into the slot (memory only)
    virtual bool dirty() const = 0;
    virtual bool save(std::string& message) = 0;                        // writes the changed files (one-time .bak each)
    virtual bool truecolor() const { return false; }                    // true: no palette, the game stores RGB565 (the palette() is then ignored)
    bm98::Rgba tile(size_t slot) const;                                 // the current picture of a slot
};

enum class PortraitGame { BMP, EM, BMH, BM98 };
// Opens the portraits of the game in this folder; nullptr (and a reason) if the files are missing or unreadable.
std::unique_ptr<PortraitTarget> open_portraits(PortraitGame game, const std::filesystem::path& folder, std::string* why = nullptr);

// Player photos of BM97/98 (40 x 46): BM98 keeps them in SPBILDER\SPPIC.BIN (RGB565, picture = player number modulo 2599), BM97 in SPBILDER\nnnn.PCX (one 8 bit
// PCX with its own palette per player). `players` are the players that become slots (player number, name), e.g. the squad of one club.
std::unique_ptr<PortraitTarget> open_player_photos(const std::filesystem::path& folder, const std::vector<std::pair<size_t, std::string>>& players, std::string* why = nullptr);

// ---- from photo to portrait ----------------------------------------------------------------------------------------------------------
struct PortraitParams {
    double cx = 0, cy = 0;          // centre of the cut-out in the photo (pixels)
    double width = 0;               // width of the cut-out in the photo (pixels); the height follows from the aspect ratio of the slot
    bool mirror = false;
    int brightness = 0;             // -100 .. 100
    int contrast = 0;               // -100 .. 100
    int saturation = 100;           // 0 .. 200 percent
    uint32_t background = 0x808080; // behind transparent parts of the photo (0xRRGGBB)
    bool dither = false;            // Floyd-Steinberg error diffusion
};
// largest cut-out of the aspect ratio tw : th that fits into the photo, centred horizontally and in the upper part vertically (faces)
PortraitParams default_crop(const bm98::Rgba& photo, int tw, int th);
// cuts, scales (area average), adjusts and reduces to `palette`; the result is opaque BGRA of palette colours only
// rgb565: instead of the palette the colours are reduced to the 5-6-5 bit grid (for games that store truecolor pictures)
bm98::Rgba render_portrait(const bm98::Rgba& photo, int tw, int th, const PortraitParams& p, const std::vector<uint32_t>& palette, bool rgb565 = false);

} // namespace eddi
